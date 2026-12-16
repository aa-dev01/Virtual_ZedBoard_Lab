#include "app.hpp"
#include "artifacts.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/png_writer.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

// Width of a segmented_pills() control (track padding + per-segment label padding).
float segmented_width(ui::StudioUiContext& ctx, const char* const* labels, int n, float item_pad_logical) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    float w = ctx.px(3.0f) * 2.0f;
    for (int i = 0; i < n; ++i) {
        w += ImGui::CalcTextSize(labels[i]).x + ctx.px(item_pad_logical) * 2.0f;
    }
    ImGui::PopFont();
    return w;
}

// Width of a ui::status_chip() with the given label.
float status_chip_width(ui::StudioUiContext& ctx, const char* label) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(12));
    const float tw = ImGui::CalcTextSize(label).x;
    ImGui::PopFont();
    return ctx.px(9.0f) * 2.0f + ctx.px(3.2f) * 2.0f + ctx.px(6.0f) + tw;
}

// Width of a ui::pill_button() measured in its widest (semibold) face so the control never
// reflows when it toggles between resting and active styling.
float pill_width(ui::StudioUiContext& ctx, const char* label, bool has_icon) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    const float tw = ImGui::CalcTextSize(label).x;
    ImGui::PopFont();
    return ctx.px(12.0f) * 2.0f + (has_icon ? ctx.px(20.0f) : 0.0f) + tw;
}

std::string group_thousands(uint64_t v) {
    const std::string digits = std::to_string(v);
    const std::size_t n = digits.size();
    std::string out;
    out.reserve(n + n / 3u);
    for (std::size_t i = 0; i < n; ++i) {
        if (i != 0u && ((n - i) % 3u) == 0u) {
            out.push_back(',');
        }
        out.push_back(digits[i]);
    }
    return out;
}

// UI-facing lighting rig labels (internal enum values and CLI flags are unchanged).
const char* lighting_rig_ui_label(LightingRig rig) noexcept {
    switch (rig) {
    case LightingRig::Studio: return "Studio";
    case LightingRig::KeyShot: return "Bright";
    case LightingRig::DarkLab: return "Dramatic";
    }
    return "Studio";
}

constexpr uint64_t kPlClockPeriodPs = 10'000ULL; // FCLK_CLK0 = 100 MHz

// Screen-space anchor on the top face of a board part (same projection as the hover callout).
// nullopt when the part is behind the camera, outside the viewport, or seen from below the board.
struct PartAnchor {
    ImVec2 pos{};
    float radius{0.0f};
};

std::optional<PartAnchor> project_part_top(const SceneFrame& frame, const Rect& vp_r, uint32_t part_id) noexcept {
    const PartSpec* part = find_part_by_id(part_id);
    if (part == nullptr || vp_r.w <= 1.0f || vp_r.h <= 1.0f) {
        return std::nullopt;
    }
    const Vec3 top{part->center_mm.x, part->center_mm.y + part->size_mm.y * 0.5f, part->center_mm.z};
    if (frame.camera_pos.y <= top.y) {
        return std::nullopt; // camera under the PCB: the part's top face is occluded
    }
    auto to_screen = [&](const Vec3& p, ImVec2& out) noexcept {
        const Vec4 clip = frame.view_proj.transform_vec4({p.x, p.y, p.z, 1.0f});
        if (!(clip.w > 1e-4f)) {
            return false;
        }
        const float nx = clip.x / clip.w;
        const float ny = clip.y / clip.w;
        if (!std::isfinite(nx) || !std::isfinite(ny) || nx < -1.0f || nx > 1.0f || ny < -1.0f || ny > 1.0f) {
            return false;
        }
        out = ImVec2(vp_r.x + (nx * 0.5f + 0.5f) * vp_r.w, vp_r.y + (0.5f - ny * 0.5f) * vp_r.h);
        return true;
    };
    PartAnchor a{};
    if (!to_screen(top, a.pos)) {
        return std::nullopt;
    }
    ImVec2 e{};
    if (to_screen({top.x + part->size_mm.x * 0.5f, top.y, top.z}, e)) {
        a.radius = std::max(a.radius, std::hypot(e.x - a.pos.x, e.y - a.pos.y));
    }
    if (to_screen({top.x, top.y, top.z + part->size_mm.z * 0.5f}, e)) {
        a.radius = std::max(a.radius, std::hypot(e.x - a.pos.x, e.y - a.pos.y));
    }
    return a;
}

} // namespace

void Bench3dApp::draw_top_bar(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float s = (std::isfinite(ui_ctx_.dpi_scale) && ui_ctx_.dpi_scale > 0.0f) ? ui_ctx_.dpi_scale : 1.0f;
    if (ImDrawList* bg_dl = ImGui::GetBackgroundDrawList()) {
        ui::draw_soft_shadow(
            bg_dl,
            ImVec2(r.x, r.y),
            ImVec2(r.x + r.w, r.y + r.h),
            0.0f,
            t.shadow_color,
            ui_ctx_.px(10.0f),
            ui_ctx_.px(2.0f));
    }

    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
    ImGui::Begin(
        "##TopBar", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float mid_y = r.y + r.h * 0.5f;
    // Crisp bottom border: 1 pt rounded to whole physical pixels, snapped to the pixel grid.
    {
        const float hl = ui_ctx_.stroke(1.0f);
        const float y1 = ui_ctx_.snap(r.y + r.h);
        dl->AddRectFilled(ImVec2(r.x, y1 - hl), ImVec2(r.x + r.w, y1), ui::to_imu32(t.border));
    }

    // ---- Session state (truthful: status chip, Run/Pause and clock always agree) ----
    const char* status_full = "DEMO \xC2\xB7 PAUSED";
    const char* status_short = "DEMO";
    ColorRgba status_dot = t.accent_primary;
    if (opts_.demo_mode) {
        status_full = demo_running_ ? "DEMO \xC2\xB7 RUNNING" : "DEMO \xC2\xB7 PAUSED";
        status_dot = demo_running_ ? t.accent_live : t.accent_primary;
    } else if (!client_) {
        status_full = "OFFLINE";
        status_short = "OFFLINE";
        status_dot = t.accent_danger;
    } else if (!has_snapshot_) {
        status_full = "SYNCING";
        status_short = "SYNC";
        status_dot = t.accent_primary;
    } else {
        status_short = "LIVE";
        if (snapshot_.state == State::paused) {
            status_full = "LIVE \xC2\xB7 PAUSED";
            status_dot = t.accent_primary;
        } else if (snapshot_.state == State::faulted) {
            status_full = "LIVE \xC2\xB7 FAULTED";
            status_dot = t.accent_danger;
        } else if (snapshot_.state == State::exited) {
            status_full = "LIVE \xC2\xB7 EXITED";
            status_dot = t.text_muted;
        } else {
            status_full = "LIVE \xC2\xB7 RUNNING";
            status_dot = t.accent_live;
        }
    }

    const bool is_running = opts_.demo_mode ? demo_running_ : (live() && snapshot_.state == State::running);
    const bool can_run = opts_.demo_mode || live();
    const bool can_step = opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u);
    const bool can_reset = opts_.demo_mode || static_cast<bool>(client_);
    const bool has_pacing = pacing_available();
    const bool pacing_rt = (pacing_mode_ == ipc::SimPacingMode::RealTime1x);

    const char* kc_run = shortcut_keycap(ShortcutAction::RunPause);
    const char* kc_step = shortcut_keycap(ShortcutAction::Step);
    const char* kc_reset = shortcut_keycap(ShortcutAction::Reset);

    // Dual-unit sim clock: "64.000 µs · 6,400 cyc" (PL FCLK0 cycles at 100 MHz).
    const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
    const std::string time_str = format_clock_ps(clk_ps);
    const std::string cyc_str = group_thousands(clk_ps / kPlClockPeriodPs) + " cyc";
    ImFont* clk_font = fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono;
    ImGui::PushFont(clk_font, ui_ctx_.font_px(15));
    const ImVec2 time_sz = ImGui::CalcTextSize(time_str.c_str());
    ImGui::PopFont();
    ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
    const ImVec2 cyc_sz = ImGui::CalcTextSize(cyc_str.c_str());
    const ImVec2 sep_sz = ImGui::CalcTextSize("\xC2\xB7");
    ImGui::PopFont();
    const float clk_inner_gap = ui_ctx_.px(7.0f);
    const float clk_lead = ui_ctx_.px(12.0f) + ui_ctx_.px(6.0f) + ui_ctx_.px(10.0f); // pad + dot + gap
    const float clk_trail = ui_ctx_.px(12.0f);

    // ---- Measured metrics (logical points) -> deterministic tier plan ----
    static constexpr std::array<const char*, 8> kStatusFull{
        "DEMO \xC2\xB7 RUNNING", "DEMO \xC2\xB7 PAUSED", "LIVE \xC2\xB7 RUNNING", "LIVE \xC2\xB7 PAUSED",
        "LIVE \xC2\xB7 FAULTED", "LIVE \xC2\xB7 EXITED", "OFFLINE", "SYNCING"};
    static constexpr std::array<const char*, 4> kStatusShort{"DEMO", "LIVE", "OFFLINE", "SYNC"};
    static constexpr std::array<const char*, 2> kPacingLabels{"1\xC3\x97 RT", "Turbo"};
    static constexpr std::array<const char*, 2> kPacingTips{
        "PL pacing: 1\xC3\x97 real-time (100 MHz FCLK0)",
        "PL pacing: Turbo \xC2\xB7 run as fast as the host allows"};
    static constexpr std::array<const char*, 3> kWsLabels{"Bench", "Scope", "Video"};
    static constexpr std::array<const char*, 3> kWsTips{
        "Bench \xC2\xB7 board only (Ctrl+1)",
        "Scope \xC2\xB7 board + logic analyzer (Ctrl+2)",
        "Video \xC2\xB7 board + VGA monitor (Ctrl+3)"};
    constexpr float kWsPadFull = 12.0f;
    constexpr float kWsPadCompact = 7.0f;
    constexpr float kPacingPad = 10.0f;

    ImFont* title_font = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    const char* title = "Virtual ZedBoard";
    ImGui::PushFont(title_font, ui_ctx_.font_px(16));
    const ImVec2 title_sz = ImGui::CalcTextSize(title);
    ImGui::PopFont();

    TopBarMetrics m{};
    m.wordmark = title_sz.x / s;
    m.status_full = 0.0f;
    for (const char* lbl : kStatusFull) {
        m.status_full = std::max(m.status_full, status_chip_width(ui_ctx_, lbl) / s);
    }
    m.status_compact = 0.0f;
    for (const char* lbl : kStatusShort) {
        m.status_compact = std::max(m.status_compact, status_chip_width(ui_ctx_, lbl) / s);
    }
    const float run_plain = ui::action_pill_width(ui_ctx_, ui::IconId::Pause, "Pause", nullptr, 90.0f);
    m.run = run_plain / s;
    m.run_keycap_extra = (ui::action_pill_width(ui_ctx_, ui::IconId::Pause, "Pause", kc_run, 90.0f) - run_plain) / s;
    m.icon_btn = 34.0f;
    m.step_keycap_extra = std::max(0.0f, ui::action_pill_width(ui_ctx_, ui::IconId::Step, nullptr, kc_step, 34.0f) / s - 34.0f);
    m.reset_keycap_extra = std::max(0.0f, ui::action_pill_width(ui_ctx_, ui::IconId::Reset, nullptr, kc_reset, 34.0f) / s - 34.0f);
    const float clk_dual_need = clk_lead + time_sz.x + clk_inner_gap * 2.0f + sep_sz.x + cyc_sz.x + clk_trail;
    const float clk_single_need = clk_lead + time_sz.x + clk_trail;
    m.clock_dual = std::max(184.0f, clk_dual_need / s);
    m.clock_single = std::max(124.0f, clk_single_need / s);
    m.pacing = segmented_width(ui_ctx_, kPacingLabels.data(), 2, kPacingPad) / s;
    m.workspace_full = segmented_width(ui_ctx_, kWsLabels.data(), 3, kWsPadFull) / s;
    m.workspace_compact = segmented_width(ui_ctx_, kWsLabels.data(), 3, kWsPadCompact) / s;
    m.inspector_label = pill_width(ui_ctx_, "Inspector", true) / s;

    const TopBarPlan plan = plan_top_bar(r.w / s, 1.0f, has_pacing, pacing_rt, m);
    // render_frame keeps resizable windows at least this wide (x ui scale); monotonic so the
    // minimum never flaps as the clock string grows.
    top_bar_min_pt_ = std::max(top_bar_min_pt_, top_bar_min_width(m));

    const float ctrl_h = ui_ctx_.px(32.0f);
    const float ctrl_y = std::round(mid_y - ctrl_h * 0.5f);
    const float gap_sm = ui_ctx_.px(m.tight_gap);
    const float gap_md = ui_ctx_.px(m.item_gap);

    // ---- Left zone: Z emblem + optional wordmark + status chip ----
    float lx = r.x + ui_ctx_.px(m.edge_pad);
    const float emblem_sz = ui_ctx_.px(m.logo);
    ui::draw_vector_icon(dl, ui::IconId::ChipZ, ImVec2(lx + emblem_sz * 0.5f, mid_y), emblem_sz, ui::to_imu32(t.accent_primary));
    lx += emblem_sz;
    if (plan.show_wordmark) {
        lx += gap_md;
        ImGui::PushFont(title_font, ui_ctx_.font_px(16));
        dl->AddText(ImVec2(std::round(lx), std::round(mid_y - title_sz.y * 0.5f)), ui::to_imu32(t.text_primary), title);
        ImGui::PopFont();
        lx += title_sz.x;
    }
    if (plan.show_status_chip) {
        lx += ui_ctx_.px(12.0f);
        ImGui::SetCursorScreenPos(ImVec2(lx, std::round(mid_y - ui_ctx_.px(11.0f))));
        ui::status_chip(ui_ctx_, plan.status_compact ? status_short : status_full, status_dot);
        if (plan.status_compact && ImGui::IsItemHovered()) {
            ui::studio_tooltip(ui_ctx_, status_full);
        }
        lx = ImGui::GetItemRectMax().x;
    }
    const float left_end_x = lx;

    // ---- Right zone (right-aligned, exact plan widths) ----
    // Below the planned minimum (only reachable in fixed-size capture windows) the right zone is
    // pushed past the centre zone and clipped at the edge instead of overlapping the transport.
    const float center_w = plan.center_w * s;
    const float right_start_x = std::max(
        r.x + r.w - plan.right_w * s, left_end_x + ui_ctx_.px(m.zone_gap) * 2.0f + center_w);
    float rx = right_start_x;

    if (plan.search_field) {
        const float cmd_w = ui_ctx_.px(m.search_field);
        const ImVec2 fp0(rx, ctrl_y);
        const ImVec2 fp1(rx + cmd_w, ctrl_y + ctrl_h);
        ImGui::SetCursorScreenPos(fp0);
        const bool clicked = ImGui::InvisibleButton("##TopCmdTrigger", ImVec2(cmd_w, ctrl_h), ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ui_ctx_.animate_id(ImGui::GetID("##TopCmdTrigger"), hovered || focus_ring, 0.14f);
        const ColorRgba fbg = ui::lerp_rgba(t.surface_well, t.surface2, ht);
        ui::crisp_frame(
            dl, ui_ctx_, fp0, fp1, ui::to_imu32(fbg),
            ui::to_imu32(hovered ? t.text_muted : t.border_control), ui_ctx_.px(7.0f));
        ui::top_bevel(dl, ui_ctx_, fp0, fp1, ui::recessed_lip_col(t), ui_ctx_.px(7.0f));
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, fp0, fp1, ui_ctx_.px(7.0f));
        }
        const float s_icon = ui_ctx_.px(14.0f);
        ui::draw_vector_icon(
            dl, ui::IconId::Search, ImVec2(fp0.x + ui_ctx_.px(10.0f) + s_icon * 0.5f, mid_y), s_icon, ui::to_imu32(t.text_muted));
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const char* ph = "Search commands\xE2\x80\xA6";
        const ImVec2 ph_sz = ImGui::CalcTextSize(ph);
        dl->AddText(
            ImVec2(std::round(fp0.x + ui_ctx_.px(30.0f)), std::round(mid_y - ph_sz.y * 0.5f)),
            ui::to_imu32(t.text_muted),
            ph);
        ImGui::PopFont();
        const char* kcap = shortcut_keycap(ShortcutAction::CommandPalette);
        const float kh = ui_ctx_.px(20.0f);
        const float kw = ui::keycap_width(ui_ctx_, kcap);
        ui::draw_keycap(
            dl, ui_ctx_, ImVec2(fp1.x - kw - ui_ctx_.px(6.0f), std::round(mid_y - kh * 0.5f)), kcap, kh,
            ui::to_imu32(t.surface3), ui::to_imu32(t.border), ui::to_imu32(t.text_secondary));
        if (hovered) {
            ui::studio_tooltip(ui_ctx_, "Open Command Palette (Ctrl+K)");
        }
        if (clicked) {
            open_command_palette();
        }
        rx += cmd_w + gap_md;
    } else if (plan.show_search_button) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        if (ui::icon_button(ui_ctx_, "##TopCmdIcon", ui::IconId::Search, palette_open_, "Command Palette (Ctrl+K)", m.search_icon)) {
            if (palette_open_) {
                palette_open_ = false;
                external_dirty_ = true;
            } else {
                open_command_palette();
            }
        }
        rx += ui_ctx_.px(m.search_icon) + gap_md;
    }

    if (plan.pacing_inline) {
        // Always laid out (never reflows between Demo and Live); disabled outside live RTL sessions.
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        const int pclk = ui::segmented_pills(
            ui_ctx_, "##TopPacing", kPacingLabels.data(), 2, pacing_rt ? 0 : 1, 32.0f, false, false,
            kPacingTips.data(), true, !has_pacing,
            "Real-time pacing applies in live RTL/firmware sessions", kPacingPad);
        if (pclk >= 0 && (pclk == 0) != pacing_rt) {
            toggle_pl_pacing();
        }
        rx += ui_ctx_.px(m.pacing) + gap_md;
    }

    {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        const int wclk = ui::segmented_pills(
            ui_ctx_, "##TopWorkspace", kWsLabels.data(), 3, static_cast<int>(layout_.mode), 32.0f, false, false,
            kWsTips.data(), true, false, nullptr, plan.workspace_full_labels ? kWsPadFull : kWsPadCompact);
        if (wclk >= 0 && wclk != static_cast<int>(layout_.mode)) {
            set_workspace_mode(workspace_mode_from_int(wclk));
        }
        rx += ui_ctx_.px(plan.workspace_full_labels ? m.workspace_full : m.workspace_compact) + gap_md;
    }

    if (plan.show_inspector) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        bool clicked = false;
        if (plan.inspector_label) {
            clicked = ui::pill_button(
                ui_ctx_, "##TopInspector", "Inspector", layout_.right_open, ui::IconId::PanelRight, false, false,
                "Toggle Hardware Inspector (I)", 32.0f, m.inspector_label);
            rx += ui_ctx_.px(m.inspector_label) + gap_md;
        } else {
            clicked = ui::icon_button(
                ui_ctx_, "##TopInspectorIcon", ui::IconId::PanelRight, layout_.right_open,
                "Toggle Hardware Inspector (I)", m.inspector_icon);
            rx += ui_ctx_.px(m.inspector_icon) + gap_md;
        }
        if (clicked) {
            layout_.right_open = !layout_.right_open;
            external_dirty_ = true;
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::pill_button(
            ui_ctx_, "##TopHelp", "?", help_open_, std::nullopt, false, false,
            "Help & keyboard shortcuts (F1 or ?)", 32.0f, m.small_btn)) {
        toggle_help_overlay();
    }
    rx += ui_ctx_.px(m.small_btn) + gap_sm;

    const bool is_dark = (active_theme_ == ThemeId::ObsidianStudio);
    if (plan.show_theme_button) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        if (ui::icon_button(
                ui_ctx_,
                "##TopTheme",
                is_dark ? ui::IconId::Sun : ui::IconId::Moon,
                false,
                is_dark ? "Switch to Precision Lab (light)" : "Switch to Obsidian Studio (dark)",
                m.small_btn)) {
            set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
        }
        rx += ui_ctx_.px(m.small_btn) + gap_sm;
    }

    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::icon_button(
            ui_ctx_, "##TopOverflow", ui::IconId::OverflowDots, ImGui::IsPopupOpen("##StudioOverflowMenu"),
            plan.overflow_badge ? "More actions \xC2\xB7 1\xC3\x97 real-time pacing is active" : "More actions",
            m.small_btn)) {
        ImGui::OpenPopup("##StudioOverflowMenu");
    }
    if (plan.overflow_badge) {
        const float br = ui_ctx_.px(3.5f);
        const ImVec2 bc(rx + ui_ctx_.px(m.small_btn) - ui_ctx_.px(5.0f), ctrl_y + ui_ctx_.px(5.0f));
        dl->AddCircleFilled(bc, br + ui_ctx_.px(1.5f), ui::to_imu32(t.surface1), 14);
        dl->AddCircleFilled(bc, br, ui::to_imu32(t.accent_primary), 14);
    }

    // ---- Center zone: Run/Pause + Step + Reset + dual-unit Sim Clock (Tier 0, never dropped) ----
    const float ideal_cx = r.x + (r.w - center_w) * 0.5f;
    const float lo_cx = left_end_x + ui_ctx_.px(m.zone_gap);
    const float hi_cx = right_start_x - ui_ctx_.px(m.zone_gap) - center_w;
    float cx = (hi_cx >= lo_cx) ? std::clamp(ideal_cx, lo_cx, hi_cx) : lo_cx;
    cx = std::round(cx);
    const float t_h = ui_ctx_.px(34.0f);
    const float t_y = std::round(mid_y - t_h * 0.5f);

    {
        ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
        const float run_min = m.run + (plan.inline_keycaps ? m.run_keycap_extra : 0.0f);
        // Run (paused) = vivid live green; Pause (running) = warm amber. Never both green.
        if (ui::action_pill(
                ui_ctx_,
                "##TopRunPause",
                is_running ? ui::IconId::Pause : ui::IconId::Play,
                is_running ? "Pause" : "Run",
                plan.inline_keycaps ? kc_run : nullptr,
                is_running ? "Pause simulation (Space)" : "Run simulation (Space)",
                34.0f,
                run_min,
                is_running ? ui::ActionFill::Accent : ui::ActionFill::Live,
                !can_run)) {
            trigger_run_pause();
        }
        cx += ui_ctx_.px(run_min) + gap_sm;

        const float step_w = m.icon_btn + (plan.inline_keycaps ? m.step_keycap_extra : 0.0f);
        ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
        if (ui::action_pill(
                ui_ctx_, "##TopStep", ui::IconId::Step, nullptr, plan.inline_keycaps ? kc_step : nullptr,
                can_step ? "Step one cycle (S)" : "Step is available in PL-only sessions",
                34.0f, step_w, ui::ActionFill::Raised, !can_step)) {
            trigger_step();
        }
        cx += ui_ctx_.px(step_w) + gap_sm;

        const float reset_w = m.icon_btn + (plan.inline_keycaps ? m.reset_keycap_extra : 0.0f);
        ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
        if (ui::action_pill(
                ui_ctx_, "##TopReset", ui::IconId::Reset, nullptr, plan.inline_keycaps ? kc_reset : nullptr,
                "Reset board (Ctrl+R)", 34.0f, reset_w, ui::ActionFill::Raised, !can_reset)) {
            trigger_reset();
        }
        cx += ui_ctx_.px(reset_w) + gap_md;

        // Read-only sim clock: recessed display well, never styled like a button.
        const float clk_w = ui_ctx_.px(plan.clock_dual_unit ? m.clock_dual : m.clock_single);
        const ImVec2 cp0(cx, t_y);
        const ImVec2 cp1(cx + clk_w, t_y + t_h);
        ui::readout_well(dl, ui_ctx_, cp0, cp1, ui_ctx_.px(7.0f));
        ImGui::SetCursorScreenPos(cp0);
        ImGui::Dummy(ImVec2(clk_w, t_h));
        if (ImGui::IsItemHovered()) {
            ui::studio_tooltip(
                ui_ctx_,
                plan.clock_dual_unit
                    ? "Simulated time \xC2\xB7 PL clock cycles (FCLK0, 100 MHz)"
                    : "Simulated time (widen the window for PL cycle count)");
        }

        const float dot_r = ui_ctx_.px(3.0f);
        const ImVec2 dot_c(cp0.x + ui_ctx_.px(12.0f) + dot_r, mid_y);
        const ColorRgba dot_col = is_running ? t.accent_live : (can_run ? t.accent_primary : t.text_muted);
        dl->AddCircleFilled(dot_c, dot_r * 1.7f, ui::to_imu32(dot_col, 0.24f), 14);
        dl->AddCircleFilled(dot_c, dot_r, ui::to_imu32(dot_col), 14);

        float tx = cp1.x - clk_trail;
        if (plan.clock_dual_unit) {
            tx -= cyc_sz.x;
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
            dl->AddText(
                ImVec2(ui_ctx_.snap(tx), ui_ctx_.snap(mid_y - cyc_sz.y * 0.5f)),
                ui::to_imu32(t.text_secondary),
                cyc_str.c_str());
            tx -= clk_inner_gap + sep_sz.x;
            dl->AddText(
                ImVec2(ui_ctx_.snap(tx), ui_ctx_.snap(mid_y - sep_sz.y * 0.5f)),
                ui::to_imu32(t.text_muted),
                "\xC2\xB7");
            ImGui::PopFont();
            tx -= clk_inner_gap;
        }
        tx -= time_sz.x;
        ImGui::PushFont(clk_font, ui_ctx_.font_px(15));
        dl->AddText(
            ImVec2(ui_ctx_.snap(tx), ui_ctx_.snap(mid_y - time_sz.y * 0.5f)),
            ui::to_imu32(t.text_primary),
            time_str.c_str());
        ImGui::PopFont();
    }

    // ---- Overflow popup menu (•••) ----
    ImGui::SetNextWindowPos(
        ImVec2(r.x + r.w - ui_ctx_.px(m.edge_pad), r.y + r.h + ui_ctx_.px(6.0f)), ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(252.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface2, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
    if (ImGui::BeginPopup("##StudioOverflowMenu")) {
        bool first_section = true;
        auto section = [&](const char* title_txt) {
            ui::section_label(ui_ctx_, title_txt, !first_section);
            first_section = false;
        };
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));

        if (!plan.pacing_inline) {
            section("PL PACING");
            if (ImGui::MenuItem("1\xC3\x97 Real-time (100 MHz)", nullptr, has_pacing && pacing_rt, has_pacing) && !pacing_rt) {
                toggle_pl_pacing();
            }
            if (ImGui::MenuItem("Turbo (max speed)", nullptr, has_pacing && !pacing_rt, has_pacing) && pacing_rt) {
                toggle_pl_pacing();
            }
            if (!has_pacing) {
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
                ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Real-time pacing applies in live RTL/firmware sessions");
                ImGui::PopFont();
            }
        }

        section("LIGHTING");
        for (int i = 0; i < 3; ++i) {
            const auto rig = static_cast<LightingRig>(i);
            if (ImGui::MenuItem(lighting_rig_ui_label(rig), nullptr, active_rig_ == rig)) {
                set_lighting_rig(rig);
            }
        }

        section("VIEW");
        if (ImGui::MenuItem("Fit Board", shortcut_keycap(ShortcutAction::FitBoard))) {
            fit_board_to_view();
        }
        bool ortho = scene_.camera().ortho_mode;
        if (ImGui::MenuItem("Orthographic Projection", shortcut_keycap(ShortcutAction::ToggleOrtho), &ortho)) {
            scene_.camera().ortho_mode = ortho;
            if (auto_frame_) {
                request_board_fit(false);
            }
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Telemetry Overlay", shortcut_keycap(ShortcutAction::TelemetryHud), &show_telemetry_)) {
            external_dirty_ = true;
        }
        if (ImGui::BeginMenu("Quality Tier")) {
            if (ImGui::MenuItem("Auto Detect", nullptr, tier_choice_ == 0)) {
                tier_choice_ = 0;
                renderer_.set_tier_override(std::nullopt);
                external_dirty_ = true;
            }
            if (ImGui::MenuItem("GPU (4x MSAA)", nullptr, tier_choice_ == 1)) {
                tier_choice_ = 1;
                renderer_.set_tier_override(QualityTier::Gpu);
                external_dirty_ = true;
            }
            if (ImGui::MenuItem("Software (FXAA)", nullptr, tier_choice_ == 2)) {
                tier_choice_ = 2;
                renderer_.set_tier_override(QualityTier::Software);
                external_dirty_ = true;
            }
            ImGui::EndMenu();
        }

        section("PANELS");
        if (ImGui::MenuItem("Hardware Inspector", shortcut_keycap(ShortcutAction::ToggleInspector), layout_.right_open)) {
            layout_.right_open = !layout_.right_open;
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Hardware Deck", nullptr, layout_.deck_open)) {
            layout_.deck_open = !layout_.deck_open;
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Logic Analyzer", shortcut_keycap(ShortcutAction::WorkspaceScope), layout_.bottom_open)) {
            set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Bench : WorkspaceMode::Scope);
        }
        if (ImGui::MenuItem("VGA Monitor", shortcut_keycap(ShortcutAction::WorkspaceVideo), vga_.open)) {
            toggle_vga_monitor();
        }
        if (vga_.open) {
            if (layout_.vga_popped_out) {
                if (ImGui::MenuItem("Dock VGA Monitor")) {
                    layout_.vga_popped_out = false;
                    set_workspace_mode(WorkspaceMode::Video);
                }
            } else if (ImGui::MenuItem("Pop Out VGA Monitor")) {
                layout_.vga_popped_out = true;
                set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
                vga_.open = true;
            }
        }

        section("TOOLS");
        if (ImGui::MenuItem("Command Palette", shortcut_keycap(ShortcutAction::CommandPalette))) {
            open_command_palette();
        }
        if (ImGui::MenuItem("Quick-Start Guide", nullptr, !quick_start_dismissed_, onboarding_interactive())) {
            quick_start_dismissed_ = !quick_start_dismissed_;
            if (!quick_start_dismissed_ &&
                std::all_of(quick_start_done_.begin(), quick_start_done_.end(), [](bool d) { return d; })) {
                quick_start_done_.fill(false); // finished tour: start over
                has_last_seen_leds_ = false;
            }
            save_onboarding_state();
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Help & Keyboard Shortcuts", "F1")) {
            if (!help_open_) {
                toggle_help_overlay();
            }
        }
        if (ImGui::MenuItem("Export Viewport Screenshot")) {
            export_viewport_screenshot();
        }
        if (!plan.show_theme_button) {
            if (ImGui::MenuItem(is_dark ? "Light Theme (Precision Lab)" : "Dark Theme (Obsidian Studio)")) {
                set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
            }
        }
        ImGui::PopFont();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_viewport(const Rect& r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io, float dt_s) {
    (void)frame;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##Viewport3D", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    if (renderer_.color_texture_id() != 0u && avail.x > 1.0f && avail.y > 1.0f) {
        ImGui::Image(
            static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.color_texture_id())),
            avail, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }

    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton(
        "##ViewportInteract", ImVec2(std::max(1.0f, avail.x), std::max(1.0f, avail.y)),
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    std::optional<PickHit> current_hover;
    if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        current_hover = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r);
    } else if (!hovered && opts_.hover_part_id.has_value()) {
        if (const PartSpec* forced = find_part_by_id(*opts_.hover_part_id)) {
            current_hover = PickHit{PickHit::Kind::Part, forced->id, 0.0f, forced->center_mm};
        }
    }
    scene_.set_hovered(current_hover);
    if (hovered && is_actionable_hover(current_hover)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        note_viewport_interaction();
        pressed_hit_ = current_hover;
        left_dragging_ = false;
        pressed_interactive_part_ = false;
        if (current_hover && current_hover->kind == PickHit::Kind::PmodCard) {
            if (current_hover->card_part_id == kPmodCardPartIdAcl) {
                dragging_acl_card_ = true;
                pressed_interactive_part_ = true;
                scene_.set_selected(current_hover);
            } else if (current_hover->card_part_id == kPmodCardPartIdOled ||
                       current_hover->card_part_id == kPmodCardPartIdSsd) {
                pressed_interactive_part_ = true;
                scene_.set_selected(current_hover);
            }
        } else if (current_hover && current_hover->kind == PickHit::Kind::Part) {
            if (const PartSpec* part = find_part_by_id(current_hover->id)) {
                if (part->kind == PartKind::TactButton && part->bit_index >= 0) {
                    pressed_interactive_part_ = true;
                    held_3d_button_ = static_cast<unsigned>(part->bit_index);
                    press_button(*held_3d_button_, true, ButtonSource::Pointer3d);
                } else if (part->kind == PartKind::SlideSwitch && part->interactive) {
                    pressed_interactive_part_ = true;
                }
            }
        }
    }

    if (dragging_acl_card_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        const ImVec2 d = io.MouseDelta;
        if (std::abs(d.x) > 1e-4f || std::abs(d.y) > 1e-4f) {
            left_dragging_ = true;
            apply_acl_drag_delta(d.x, d.y, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg);
            mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
            sync_demo_acl_from_state();
            external_dirty_ = true;
            if (!opts_.demo_mode) {
                const uint64_t now_ns = monotonic_ns();
                if ((now_ns - last_acl_drag_send_ns_) >= 50'000'000ULL) {
                    send_pmod_cards_command();
                    last_acl_drag_send_ns_ = now_ns;
                }
            }
        }
    } else if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && !pressed_interactive_part_) {
        left_dragging_ = true;
        auto_frame_ = false; // manual camera: stop following layout changes until Fit (Home)
        const ImVec2 d = io.MouseDelta;
        if (io.KeyShift) {
            const float pan_s = scene_.camera().distance_mm * 0.0014f;
            scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
        }
    }

    if (dragging_acl_card_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        dragging_acl_card_ = false;
        send_pmod_cards_command();
        last_acl_drag_send_ns_ = monotonic_ns();
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (dragging_acl_card_) {
            dragging_acl_card_ = false;
            send_pmod_cards_command();
            last_acl_drag_send_ns_ = monotonic_ns();
        }
        if (held_3d_button_.has_value()) {
            press_button(*held_3d_button_, false, ButtonSource::Pointer3d);
            held_3d_button_.reset();
        }
        if (!left_dragging_ && pressed_hit_.has_value() && is_card_hit_valid(*pressed_hit_)) {
            scene_.set_selected(pressed_hit_);
            if (pressed_hit_->kind == PickHit::Kind::PmodPin) {
                toggle_probe_net(pressed_hit_->id);
            } else if (pressed_hit_->kind == PickHit::Kind::Part) {
                if (const PartSpec* part = find_part_by_id(pressed_hit_->id)) {
                    if (part->kind == PartKind::SlideSwitch && part->interactive && part->bit_index >= 0) {
                        toggle_switch(static_cast<unsigned>(part->bit_index));
                    } else if (part->kind == PartKind::OledModule) {
                        active_right_tab_ = 1;
                        layout_.right_open = true;
                        external_dirty_ = true;
                    } else if (part->kind == PartKind::VgaPort) {
                        open_vga_monitor();
                        external_dirty_ = true;
                    }
                }
            }
        }
        pressed_hit_.reset();
        left_dragging_ = false;
        pressed_interactive_part_ = false;
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        note_viewport_interaction();
        rmb_press_pos_ = io.MousePos;
        rmb_press_hit_ = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r);
        rmb_tracking_ = true;
        rmb_dragged_ = false;
    }

    if (rmb_tracking_ && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x;
        const float dy = io.MousePos.y - rmb_press_pos_.y;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || (dx * dx + dy * dy) >= 9.0f) {
            rmb_dragged_ = true;
        }
    }

    if ((hovered || active) &&
        (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) ||
         ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f))) {
        if (rmb_tracking_ && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f)) {
            rmb_dragged_ = true;
        }
        auto_frame_ = false;
        const ImVec2 d = io.MouseDelta;
        if (io.KeyShift || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f)) {
            const float pan_s = scene_.camera().distance_mm * 0.0014f;
            scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
        }
    }

    if (rmb_tracking_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x;
        const float dy = io.MousePos.y - rmb_press_pos_.y;
        if (!rmb_dragged_ &&
            (dx * dx + dy * dy) < 25.0f &&
            rmb_press_hit_.has_value() &&
            rmb_press_hit_->kind == PickHit::Kind::PmodPin) {
            context_menu_pin_net_ = rmb_press_hit_->id;
            scene_.set_selected(rmb_press_hit_);
            ImGui::OpenPopup("##PinContextMenu");
            external_dirty_ = true;
        }
        rmb_tracking_ = false;
        rmb_dragged_ = false;
        rmb_press_hit_.reset();
    }

    if (hovered && std::abs(io.MouseWheel) > 1e-4f) {
        if (auto_frame_) {
            note_viewport_interaction();
        }
        auto_frame_ = false;
        scene_.camera().zoom(io.MouseWheel);
    }

    // Themed per-pin right-click context menu (Probe / Trigger / Fault Injection)
    {
        const ThemeTokens& t = *ui_ctx_.theme;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(10.0f), ui_ctx_.px(8.0f)));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface1, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
        if (ImGui::BeginPopup("##PinContextMenu")) {
            if (context_menu_pin_net_.has_value()) {
                const uint32_t net_id = *context_menu_pin_net_;
                const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
                const bool pmod_valid = has_valid_pmod_visual();
                const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(net_id) : ipc::PmodPinVisual{};
                const uint8_t active_fault = pmod_valid
                    ? pv.fault
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << net_id)) != 0ULL)
                        ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[net_id]))
                        : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                const bool probed = is_pmod_net_probed(net_id);
                const bool can_fault = opts_.demo_mode || live();

                if (meta != nullptr) {
                    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
                    ImGui::TextColored(
                        ui::to_imvec4(t.text_primary),
                        "%s \xC2\xB7 Pin %u \xC2\xB7 Net %u (%s)",
                        meta->name,
                        static_cast<unsigned>(meta->pin_number),
                        net_id,
                        meta->ball);
                    ImGui::PopFont();
                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                    if (!pmod_valid) {
                        if (active_fault != ipc::PmodPinFault::kNone) {
                            ImGui::TextColored(
                                ui::to_imvec4(t.accent_danger),
                                "%s \xC2\xB7 FAULT: %s",
                                pmod_unavailable_label(),
                                pmod_fault_label(active_fault));
                        } else {
                            ImGui::TextColored(
                                ui::to_imvec4(t.text_secondary),
                                "%s \xC2\xB7 %s",
                                pmod_unavailable_label(),
                                meta->role);
                        }
                    } else if (active_fault != ipc::PmodPinFault::kNone) {
                        ImGui::TextColored(
                            ui::to_imvec4(t.accent_danger),
                            "%s \xC2\xB7 %s \xC2\xB7 FAULT: %s",
                            pmod_level_label(pv.level),
                            pmod_dir_label(pv.direction),
                            pmod_fault_label(active_fault));
                    } else {
                        ImGui::TextColored(
                            ui::to_imvec4(t.text_secondary),
                            "%s \xC2\xB7 %s \xC2\xB7 %s",
                            pmod_level_label(pv.level),
                            pmod_dir_label(pv.direction),
                            meta->role);
                    }
                    ImGui::PopFont();
                }
                ImGui::Separator();

                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
                if (ImGui::MenuItem(probed ? "Remove Probe" : "Probe in Analyzer")) {
                    toggle_probe_net(net_id);
                }
                if (ImGui::MenuItem("Set as Analyzer Trigger")) {
                    selected_net_ = static_cast<int>(net_id);
                    if (!layout_.bottom_open) {
                        set_workspace_mode(WorkspaceMode::Scope);
                    }
                    show_toast(std::string("Analyzer trigger set to ") + (meta ? meta->name : ("Net " + std::to_string(net_id))));
                    external_dirty_ = true;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Inject Stuck-0", nullptr, active_fault == ipc::PmodPinFault::kStuck0, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_0);
                }
                if (ImGui::MenuItem("Inject Stuck-1", nullptr, active_fault == ipc::PmodPinFault::kStuck1, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_1);
                }
                if (ImGui::MenuItem("Inject Open (Float Z)", nullptr, active_fault == ipc::PmodPinFault::kOpen, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::open_z);
                }
                if (ImGui::MenuItem("Inject Stuck-X", nullptr, active_fault == ipc::PmodPinFault::kStuckX, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::force_x);
                }
                if (ImGui::MenuItem("Inject Invert", nullptr, active_fault == ipc::PmodPinFault::kInvert, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::invert);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Clear Fault", nullptr, false, can_fault && active_fault != ipc::PmodPinFault::kNone)) {
                    clear_pin_fault(net_id);
                }
                ImGui::PopFont();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
    }

    ImGui::End();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::show_toast(std::string message, bool is_error, float duration_s) {
    toast_msg_ = std::move(message);
    toast_is_error_ = is_error;
    toast_remaining_s_ = is_error ? std::max(duration_s, 4.5f) : duration_s;
    external_dirty_ = true;
}

void Bench3dApp::export_viewport_screenshot() {
    uint32_t w = 0u;
    uint32_t h = 0u;
    std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || w == 0u || h == 0u) {
        show_toast("Screenshot export failed (viewport unavailable)", true);
        return;
    }
    const auto dir = ensure_private_screenshot_dir();
    if (!dir.has_value()) {
        show_toast("Screenshot export failed (private cache directory unavailable)", true);
        return;
    }
    const std::time_t now_t = std::time(nullptr);
    std::tm local_tm{};
    localtime_r(&now_t, &local_tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);

    const std::string base_name = std::string("zedboard_") + stamp;
    std::filesystem::path saved_path;
    std::string err;
    // read_rgba_pixels already converts OpenGL bottom-up rows to top-down scanlines.
    if (write_png_rgba_unique(*dir, base_name, w, h, rgba.data(), saved_path, err, false, 100)) {
        show_toast("Saved " + saved_path.filename().string());
    } else {
        show_toast("Failed to save screenshot PNG: " + err, true);
    }
}

std::optional<Bench3dApp::CalloutDetails> Bench3dApp::describe_hover_callout(const PickHit& hit) const {
    if (hit.kind == PickHit::Kind::PmodCard) {
        const char* pname = pmod_port_name(hit.card_port);
        CalloutDetails d{};
        if (hit.card_part_id == kPmodCardPartIdOled) {
            const bool on = opts_.demo_mode
                ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
            const unsigned contrast = opts_.demo_mode
                ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);
            d.badge = std::string("Pmod OLED \xC2\xB7 Port ") + pname;
            d.title = "128x32 SSD1306 Snap-On Display";
            d.status_line = std::string(on ? "ON" : "OFF") + " \xC2\xB7 Contrast " + std::to_string(contrast);
            d.hint = "Click to select Pmod OLED";
            if (const auto tf = pmod_oled_card_transform(hit.card_port)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdAcl) {
            char tbuf[64];
            std::snprintf(
                tbuf, sizeof(tbuf),
                "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0",
                static_cast<double>(pmod_cards_.acl_pitch_deg),
                static_cast<double>(pmod_cards_.acl_roll_deg));
            d.badge = std::string("Pmod ACL (ADXL345) \xC2\xB7 Port ") + pname;
            d.title = tbuf;
            if (opts_.demo_mode) {
                const bench::Vec3 g = pmod_acl_demo_.gravity_vector();
                char sbuf[72];
                std::snprintf(
                    sbuf, sizeof(sbuf),
                    "X %+.2fg  Y %+.2fg  Z %+.2fg",
                    static_cast<double>(g.x),
                    static_cast<double>(g.y),
                    static_cast<double>(g.z));
                d.status_line = sbuf;
            } else if (has_matching_live_pmod_acl(hit.card_port)) {
                const float gx = static_cast<float>(live_pmod_acl_.raw_x) / 256.0f;
                const float gy = static_cast<float>(live_pmod_acl_.raw_y) / 256.0f;
                const float gz = static_cast<float>(live_pmod_acl_.raw_z) / 256.0f;
                char sbuf[72];
                std::snprintf(
                    sbuf, sizeof(sbuf),
                    "X %+.2fg  Y %+.2fg  Z %+.2fg",
                    static_cast<double>(gx),
                    static_cast<double>(gy),
                    static_cast<double>(gz));
                d.status_line = sbuf;
            } else {
                d.status_line = "Waiting for worker";
            }
            d.hint = "Drag LMB to tilt";
            if (const auto tf = pmod_acl_card_transform(hit.card_port, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdSsd) {
            const bool dual = (pmod_cards_.ssd_dual_port >= 0);
            const std::string port_lbl = dual
                ? (std::string(pname) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port))
                : std::string(pname);
            const bool live_ssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ &&
                                  live_pmod_ssd_.port == static_cast<uint8_t>(hit.card_port);
            const uint8_t m0 = opts_.demo_mode
                ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu)
                : (live_ssd ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
            const uint8_t m1 = opts_.demo_mode
                ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu)
                : (live_ssd ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
            const bool mux_active = live_ssd && ((live_pmod_ssd_.flags & ipc::kPmodSsdVisualMuxActive) != 0u);
            char tbuf[48];
            std::snprintf(tbuf, sizeof(tbuf), "Dual 7-Segment [%c%c]",
                          ssd_decode_seg_char(m1), ssd_decode_seg_char(m0));
            d.badge = "Pmod SSD \xC2\xB7 Port " + port_lbl;
            d.title = tbuf;
            if (opts_.demo_mode) {
                char sbuf[48];
                std::snprintf(sbuf, sizeof(sbuf), "Demo 0x%02X \xC2\xB7 7-Seg POV", static_cast<unsigned>(demo_ssd_value_));
                d.status_line = sbuf;
            } else if (live_ssd) {
                char sbuf[48];
                std::snprintf(sbuf, sizeof(sbuf), "%s \xC2\xB7 D1:0x%02X D0:0x%02X",
                              mux_active ? "POV Mux" : "Static",
                              static_cast<unsigned>(m1),
                              static_cast<unsigned>(m0));
                d.status_line = sbuf;
            } else {
                d.status_line = "Waiting for worker";
            }
            d.hint = "Click to select Pmod SSD";
            if (const auto tf = pmod_ssd_card_transform(hit.card_port)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        return std::nullopt;
    }
    if (hit.kind == PickHit::Kind::PmodPin) {
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == hit.id) {
                const PmodPinMeta* meta = find_pmod_pin_meta(pin.net_id);
                const bool pmod_valid = has_valid_pmod_visual();
                const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(pin.net_id) : ipc::PmodPinVisual{};
                const uint8_t active_fault = pmod_valid
                    ? pv.fault
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << pin.net_id)) != 0ULL)
                        ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[pin.net_id]))
                        : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                CalloutDetails d{};
                if (meta != nullptr) {
                    d.badge = std::string(meta->name) + " \xC2\xB7 Pin " +
                              std::to_string(static_cast<unsigned>(meta->pin_number)) +
                              " (" + meta->ball + ")";
                    d.title = "Net " + std::to_string(pin.net_id) + " \xC2\xB7 " + meta->role;
                } else {
                    d.badge = std::string(pin.port_name) + " \xC2\xB7 Pin " +
                              std::to_string(static_cast<unsigned>(pin.pin_number));
                    d.title = "Pmod Signal \xC2\xB7 Net " + std::to_string(pin.net_id);
                }
                if (pmod_valid) {
                    d.status_line = std::string(pmod_level_label(pv.level)) + " \xC2\xB7 " + pmod_dir_label(pv.direction);
                    d.logic_level = pv.level;
                    d.has_logic_level = true;
                } else {
                    d.status_line = pmod_unavailable_label();
                    d.has_logic_level = false;
                }
                if (active_fault != ipc::PmodPinFault::kNone) {
                    d.fault_badge = std::string("FAULT: ") + pmod_fault_label(active_fault);
                }
                d.probed_badge = is_pmod_net_probed(pin.net_id);
                d.hint = "Click: Probe \xC2\xB7 Right-click: Fault";
                d.world_anchor = {pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.6f, pin.pin_tip_mm.z};
                return d;
            }
        }
        return std::nullopt;
    }
    const PartSpec* part = find_part_by_id(hit.id);
    if (part == nullptr || part->id == 0u) {
        return std::nullopt;
    }
    CalloutDetails d{};
    d.badge = std::string(part->name);
    d.world_anchor = {
        part->center_mm.x,
        part->center_mm.y + part->size_mm.y * 0.5f + 0.6f,
        part->center_mm.z,
    };

    auto append_pin = [&](std::string& dst) {
        if (!part->pin_label.empty()) {
            dst += " \xC2\xB7 ";
            dst.append(part->pin_label);
        }
    };

    switch (part->kind) {
    case PartKind::SlideSwitch:
        if (part->interactive && part->bit_index >= 0) {
            d.title = "Slide Switch";
            append_pin(d.title);
            d.title += " \xC2\xB7 ";
            d.title += (format_net_bit(16u, static_cast<uint32_t>(part->bit_index)) == "1") ? "ON" : "OFF";
            d.hint = "Click to toggle";
        } else {
            d.title = "Power Switch";
            append_pin(d.title);
            d.hint = "Click to inspect";
        }
        break;
    case PartKind::TactButton:
        d.title = "Pushbutton";
        append_pin(d.title);
        d.hint = "Hold to press";
        break;
    case PartKind::OledModule:
        d.title = "128x32 OLED \xC2\xB7 SPI Display";
        d.hint = "Click to open Pmod OLED";
        break;
    case PartKind::VgaPort:
        d.title = "DE-15 VGA \xC2\xB7 12-bit 4:4:4";
        if (opts_.demo_mode) {
            d.status_line = "DEMO \xC2\xB7 640x480";
        } else if (client_ && client_->vga_attached() &&
                   vga_.source == static_cast<uint32_t>(ipc::VgaSource::Live)) {
            if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
                d.status_line = std::to_string(vga_.info.width) + "x" + std::to_string(vga_.info.height);
            } else {
                d.status_line = "LIVE";
            }
        } else {
            d.status_line = "NO SIGNAL";
        }
        d.hint = "Click to open VGA Monitor";
        break;
    case PartKind::LedSmd:
        d.title = "SMD LED";
        append_pin(d.title);
        if (part->signal_net_id >= 0 && part->bit_index >= 0) {
            d.title += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
        }
        d.hint = "Click to inspect";
        break;
    case PartKind::Heatsink:
        d.title = "Zynq-7000 XC7Z020";
        append_pin(d.title);
        d.hint = "Click to inspect SoC";
        break;
    case PartKind::PmodHeader2x6:
        d.badge = std::string(part->silkscreen.empty() ? part->name : part->silkscreen);
        d.title = "2x6 Pmod Header";
        append_pin(d.title);
        d.hint = "Hover individual pins";
        break;
    case PartKind::Rj45Jack:
        d.title = "Gigabit Ethernet RJ-45";
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    case PartKind::FmcConnector:
        d.title = "FMC-LPC Expansion";
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    default:
        d.title = std::string(part->silkscreen.empty() ? part->name : part->silkscreen);
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    }
    return d;
}

void Bench3dApp::draw_hover_leader_callout(
    const Rect& vp_r,
    const Rect& safe_r,
    const SceneFrame& frame,
    float cam_pill_y) {
    if (!frame.hovered.has_value()) {
        return;
    }
    const auto details = describe_hover_callout(*frame.hovered);
    if (!details.has_value()) {
        return;
    }

    const Vec4 clip = frame.view_proj.transform_vec4({
        details->world_anchor.x,
        details->world_anchor.y,
        details->world_anchor.z,
        1.0f,
    });
    if (clip.w <= 1e-4f) {
        return;
    }
    const float ndc_x = clip.x / clip.w;
    const float ndc_y = clip.y / clip.w;
    if (ndc_x < -1.05f || ndc_x > 1.05f || ndc_y < -1.05f || ndc_y > 1.05f) {
        return;
    }

    const float ax = vp_r.x + (ndc_x * 0.5f + 0.5f) * vp_r.w;
    const float ay = vp_r.y + (0.5f - ndc_y * 0.5f) * vp_r.h;
    if (ax < safe_r.x + ui_ctx_.px(8.0f) || ax > safe_r.x + safe_r.w - ui_ctx_.px(8.0f) ||
        ay < safe_r.y + ui_ctx_.px(8.0f) || ay > safe_r.y + safe_r.h - ui_ctx_.px(8.0f)) {
        return;
    }

    const ThemeTokens& t = *ui_ctx_.theme;
    const ColorRgba amber = t.accent_primary;

    ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
    const ImVec2 badge_sz = ImGui::CalcTextSize(details->badge.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    const ImVec2 title_sz = ImGui::CalcTextSize(details->title.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    const ImVec2 hint_sz = ImGui::CalcTextSize(details->hint.c_str());
    ImGui::PopFont();

    const bool has_mid_row = !details->status_line.empty() || !details->fault_badge.empty() || details->probed_badge;
    ImVec2 status_sz(0.0f, 0.0f);
    ImVec2 fault_sz(0.0f, 0.0f);
    ImVec2 probed_sz(0.0f, 0.0f);
    if (has_mid_row) {
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
        if (!details->status_line.empty()) {
            status_sz = ImGui::CalcTextSize(details->status_line.c_str());
        }
        if (!details->fault_badge.empty()) {
            fault_sz = ImGui::CalcTextSize(details->fault_badge.c_str());
        }
        if (details->probed_badge) {
            probed_sz = ImGui::CalcTextSize("PROBED");
        }
        ImGui::PopFont();
    }

    const float pad_x = ui_ctx_.px(11.0f);
    const float pad_y = ui_ctx_.px(8.0f);
    const float chip_px = ui_ctx_.px(7.0f);
    const float chip_h = badge_sz.y + ui_ctx_.px(4.0f);
    const float chip_w = badge_sz.x + chip_px * 2.0f;
    const float top_gap = ui_ctx_.px(8.0f);
    const float top_row_w = chip_w + top_gap + title_sz.x;
    const float top_row_h = std::max(chip_h, title_sz.y);
    const float row_gap = ui_ctx_.px(4.0f);

    const float tag_px = ui_ctx_.px(6.0f);
    const float tag_gap = ui_ctx_.px(6.0f);
    float mid_row_w = 0.0f;
    float mid_row_h = 0.0f;
    if (has_mid_row) {
        if (!details->status_line.empty()) {
            mid_row_w += status_sz.x;
            mid_row_h = std::max(mid_row_h, status_sz.y + ui_ctx_.px(4.0f));
        }
        if (details->probed_badge) {
            if (mid_row_w > 0.0f) mid_row_w += tag_gap;
            mid_row_w += probed_sz.x + tag_px * 2.0f;
            mid_row_h = std::max(mid_row_h, probed_sz.y + ui_ctx_.px(4.0f));
        }
        if (!details->fault_badge.empty()) {
            if (mid_row_w > 0.0f) mid_row_w += tag_gap;
            mid_row_w += fault_sz.x + tag_px * 2.0f;
            mid_row_h = std::max(mid_row_h, fault_sz.y + ui_ctx_.px(4.0f));
        }
    }

    const float card_w = std::max({top_row_w, mid_row_w, hint_sz.x}) + pad_x * 2.0f;
    const float card_h = top_row_h + (has_mid_row ? (row_gap + mid_row_h) : 0.0f) + row_gap + hint_sz.y + pad_y * 2.0f;

    const float elbow_dx = ui_ctx_.px(26.0f);
    const float elbow_dy = ui_ctx_.px(26.0f);
    const float shelf_dx = ui_ctx_.px(18.0f);

    const bool place_right = (ax + elbow_dx + shelf_dx + card_w <= safe_r.x + safe_r.w - ui_ctx_.px(14.0f));
    const float dir_x = place_right ? 1.0f : -1.0f;
    const bool place_above = (ay - elbow_dy - card_h * 0.5f >= safe_r.y + ui_ctx_.px(12.0f));
    const float dir_y = place_above ? -1.0f : 1.0f;

    const ImVec2 anchor_pt(ax, ay);
    const ImVec2 elbow_pt(ax + dir_x * elbow_dx, ay + dir_y * elbow_dy);
    const ImVec2 shelf_pt(elbow_pt.x + dir_x * shelf_dx, elbow_pt.y);

    float card_x = place_right ? shelf_pt.x : (shelf_pt.x - card_w);
    float card_y = shelf_pt.y - card_h * 0.5f;
    card_x = std::clamp(card_x, safe_r.x + ui_ctx_.px(10.0f), std::max(safe_r.x + ui_ctx_.px(10.0f), safe_r.x + safe_r.w - card_w - ui_ctx_.px(10.0f)));
    const float max_card_y = std::max(safe_r.y + ui_ctx_.px(10.0f), cam_pill_y - card_h - ui_ctx_.px(10.0f));
    card_y = std::clamp(card_y, safe_r.y + ui_ctx_.px(10.0f), max_card_y);

    const ImVec2 cp0(std::round(card_x), std::round(card_y));
    const ImVec2 cp1(std::round(card_x + card_w), std::round(card_y + card_h));
    const ImVec2 attach_pt(place_right ? cp0.x : cp1.x, std::clamp(shelf_pt.y, cp0.y + ui_ctx_.px(8.0f), cp1.y - ui_ctx_.px(8.0f)));

    ImDrawList* fg = ImGui::GetForegroundDrawList();

    const ImU32 line_shadow = IM_COL32(0, 0, 0, t.is_dark ? 130 : 55);
    const ImU32 line_col = ui::to_imu32(amber, 0.94f);
    const ImVec2 pts[3]{anchor_pt, elbow_pt, attach_pt};
    fg->AddPolyline(pts, 3, line_shadow, ImDrawFlags_None, ui_ctx_.px(3.0f));
    fg->AddPolyline(pts, 3, line_col, ImDrawFlags_None, ui_ctx_.px(1.5f));

    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(7.0f), ui::to_imu32(amber, 0.24f), 20);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(3.8f), ui::to_imu32(amber, 0.98f), 16);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(1.6f), IM_COL32(255, 255, 255, 235), 12);

    const float rounding = ui_ctx_.px(9.0f);
    ui::draw_soft_shadow(fg, cp0, cp1, rounding, t.shadow_color, ui_ctx_.px(12.0f), ui_ctx_.px(3.0f));
    ui::crisp_frame(fg, ui_ctx_, cp0, cp1, ui::to_imu32(t.hud_glass.with_alpha(t.is_dark ? 0.95f : 0.97f)), ui::to_imu32(t.border), rounding);

    const ImVec2 chip_p0(cp0.x + pad_x, std::round(cp0.y + pad_y + (top_row_h - chip_h) * 0.5f));
    const ImVec2 chip_p1(chip_p0.x + chip_w, chip_p0.y + chip_h);
    fg->AddRectFilled(chip_p0, chip_p1, ui::to_imu32(amber), ui_ctx_.px(4.5f));

    ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
    fg->AddText(
        ImVec2(std::round(chip_p0.x + chip_px), std::round(chip_p0.y + (chip_h - badge_sz.y) * 0.5f)),
        ui::to_imu32(t.text_on_accent),
        details->badge.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    fg->AddText(
        ImVec2(std::round(chip_p1.x + top_gap), std::round(cp0.y + pad_y + (top_row_h - title_sz.y) * 0.5f)),
        ui::to_imu32(t.text_primary),
        details->title.c_str());
    ImGui::PopFont();

    float row_y = cp0.y + pad_y + top_row_h + row_gap;
    if (has_mid_row) {
        float mx = cp0.x + pad_x;
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
        if (!details->status_line.empty()) {
            ColorRgba st_col = t.text_primary;
            if (details->has_logic_level) {
                switch (details->logic_level) {
                case ipc::PmodPinLevel::kHigh: st_col = ColorRgba::from_hex_string("#22D47E"); break;
                case ipc::PmodPinLevel::kLow:  st_col = t.text_secondary; break;
                case ipc::PmodPinLevel::kX:    st_col = ColorRgba::from_hex_string("#F5A524"); break;
                case ipc::PmodPinLevel::kZ:    st_col = ColorRgba::from_hex_string("#8B949E"); break;
                default: break;
                }
            }
            fg->AddText(
                ImVec2(std::round(mx), std::round(row_y + (mid_row_h - status_sz.y) * 0.5f)),
                ui::to_imu32(st_col),
                details->status_line.c_str());
            mx += status_sz.x + tag_gap;
        }
        if (details->probed_badge) {
            const float pw = probed_sz.x + tag_px * 2.0f;
            const float ph = probed_sz.y + ui_ctx_.px(3.0f);
            const ImVec2 pp0(std::round(mx), std::round(row_y + (mid_row_h - ph) * 0.5f));
            const ImVec2 pp1(pp0.x + pw, pp0.y + ph);
            const ColorRgba cyan = t.accent_signal;
            ui::crisp_frame(
                fg, ui_ctx_, pp0, pp1, ui::to_imu32(cyan.with_alpha(t.is_dark ? 0.22f : 0.16f)),
                ui::to_imu32(cyan.with_alpha(0.80f)), ui_ctx_.px(4.0f));
            fg->AddText(
                ImVec2(ui_ctx_.snap(pp0.x + tag_px), ui_ctx_.snap(pp0.y + (ph - probed_sz.y) * 0.5f)),
                ui::to_imu32(cyan),
                "PROBED");
            mx += pw + tag_gap;
        }
        if (!details->fault_badge.empty()) {
            const float fw = fault_sz.x + tag_px * 2.0f;
            const float fh = fault_sz.y + ui_ctx_.px(3.0f);
            const ImVec2 fp0(std::round(mx), std::round(row_y + (mid_row_h - fh) * 0.5f));
            const ImVec2 fp1(fp0.x + fw, fp0.y + fh);
            const ColorRgba crimson = ColorRgba::from_hex_string("#EF4444");
            ui::crisp_frame(
                fg, ui_ctx_, fp0, fp1, ui::to_imu32(crimson.with_alpha(t.is_dark ? 0.26f : 0.18f)),
                ui::to_imu32(crimson.with_alpha(0.88f)), ui_ctx_.px(4.0f));
            fg->AddText(
                ImVec2(std::round(fp0.x + tag_px), std::round(fp0.y + (fh - fault_sz.y) * 0.5f)),
                ui::to_imu32(t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C")),
                details->fault_badge.c_str());
        }
        ImGui::PopFont();
        row_y += mid_row_h + row_gap;
    }

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    fg->AddText(
        ImVec2(std::round(cp0.x + pad_x), std::round(row_y)),
        ui::to_imu32(t.text_secondary),
        details->hint.c_str());
    ImGui::PopFont();
}

float Bench3dApp::draw_camera_dock(const Rect& safe_r, const ImGuiIO& io, float& dock_right_x) {
    const ThemeTokens& t = *ui_ctx_.theme;
    static constexpr std::array<const char*, 5> kCamLabels{"Hero", "Top", "I/O", "Pmod", "Ports"};
    static constexpr std::array<const char*, 5> kCamTips{
        "Hero 3/4 view (Alt+1)",
        "Top-down overview (Alt+2)",
        "OLED & I/O close-up (Alt+3)",
        "Pmod headers close-up (Alt+4)",
        "Ethernet & rear ports close-up (Alt+5)",
    };
    static constexpr std::array<int, 5> kCamEnumMap{
        static_cast<int>(CameraPreset::IsometricDesk),
        static_cast<int>(CameraPreset::TopDown),
        static_cast<int>(CameraPreset::OledIoCloseUp),
        static_cast<int>(CameraPreset::PmodEdge),
        static_cast<int>(CameraPreset::EthernetPorts),
    };

    const float edge = ui_ctx_.px(12.0f);
    const float pad_x = ui_ctx_.px(8.0f);
    const float pad_y = ui_ctx_.px(5.0f);
    const float seg_h_l = 30.0f;
    const float icon_sz = ui_ctx_.px(15.0f);
    const float icon_gap = ui_ctx_.px(6.0f);
    const float div_gap = ui_ctx_.px(12.0f);
    const float btn_gap = ui_ctx_.px(4.0f);

    const bool ortho_on = scene_.camera().ortho_mode;
    const float fit_w = pill_width(ui_ctx_, "Fit", false);
    const float ortho_w = pill_width(ui_ctx_, "Ortho", true);

    // Full dock first; compact (tighter segments, no camera glyph) when the safe viewport is narrow.
    float seg_pad = 12.0f;
    bool show_icon = true;
    auto dock_width = [&]() {
        return pad_x * 2.0f + (show_icon ? icon_sz + icon_gap : 0.0f) +
               segmented_width(ui_ctx_, kCamLabels.data(), 5, seg_pad) - ui_ctx_.px(6.0f) +
               div_gap + ui_ctx_.stroke(1.0f) + fit_w + btn_gap + ortho_w;
    };
    float dock_w = dock_width();
    if (dock_w > safe_r.w - edge * 2.0f) {
        seg_pad = 7.0f;
        show_icon = false;
        dock_w = dock_width();
    }
    const float dock_h = ui_ctx_.px(seg_h_l) + pad_y * 2.0f;
    const float dock_x = std::round(safe_r.x + edge);
    const float dock_y = std::round(safe_r.y + safe_r.h - dock_h - edge);
    dock_right_x = dock_x + dock_w;

    const bool mouse_near =
        io.MousePos.x >= dock_x - edge && io.MousePos.x <= dock_x + dock_w + edge &&
        io.MousePos.y >= dock_y - edge && io.MousePos.y <= dock_y + dock_h + edge;

    const float shadow_pad = ui_ctx_.px(16.0f);
    ImGui::SetNextWindowPos(ImVec2(dock_x - shadow_pad, dock_y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(dock_w + shadow_pad * 2.0f, dock_h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##CameraDock", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);

    const float hover_t = ui_ctx_.animate_id(ImGui::GetID("##CamDockFade"), mouse_near, 0.16f);
    const float bg_alpha = opts_.deterministic ? 0.90f : (0.88f + 0.08f * hover_t);
    const float shadow_mul = opts_.deterministic ? 1.0f : (0.78f + 0.22f * hover_t);

    ImDrawList* pdl = ImGui::GetWindowDrawList();
    const ImVec2 p0(dock_x, dock_y);
    const ImVec2 p1(dock_x + dock_w, dock_y + dock_h);
    const float dock_r = ui_ctx_.px(10.0f);
    ui::draw_soft_shadow(
        pdl, p0, p1, dock_r, t.shadow_color.with_alpha(t.shadow_color.a * shadow_mul), ui_ctx_.px(12.0f), ui_ctx_.px(3.0f));
    ui::crisp_frame(pdl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass.with_alpha(bg_alpha)), ui::to_imu32(t.border), dock_r);

    int active_idx = -1;
    for (int i = 0; i < 5; ++i) {
        if (kCamEnumMap[static_cast<std::size_t>(i)] == active_preset_) {
            active_idx = i;
            break;
        }
    }

    float cx = dock_x + pad_x;
    const float cy = dock_y + pad_y;
    const float mid_y = dock_y + dock_h * 0.5f;
    if (show_icon) {
        ui::draw_vector_icon(pdl, ui::IconId::Camera, ImVec2(cx + icon_sz * 0.5f, mid_y), icon_sz, ui::to_imu32(t.text_secondary));
        cx += icon_sz + icon_gap;
    }
    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
    if (const int clicked = ui::segmented_pills(
            ui_ctx_, "##CamPresets", kCamLabels.data(), 5, active_idx, seg_h_l, false, false, kCamTips.data(), false,
            false, nullptr, seg_pad);
        clicked >= 0) {
        select_preset(kCamEnumMap[static_cast<std::size_t>(clicked)]);
        note_viewport_interaction();
    }
    cx += segmented_width(ui_ctx_, kCamLabels.data(), 5, seg_pad) - ui_ctx_.px(6.0f) + div_gap * 0.5f;

    pdl->AddRectFilled(
        ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(mid_y - ui_ctx_.px(10.0f))),
        ImVec2(ui_ctx_.snap(cx) + ui_ctx_.stroke(1.0f), ui_ctx_.snap(mid_y + ui_ctx_.px(10.0f))),
        ui::to_imu32(t.border_control, 0.55f));
    cx += ui_ctx_.stroke(1.0f) + div_gap * 0.5f;

    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
    if (ui::pill_button(
            ui_ctx_, "##DockFit", "Fit", false, std::nullopt, false, false,
            "Fit the whole board in view (Home)", seg_h_l, fit_w / ui_ctx_.dpi_scale, false, true)) {
        fit_board_to_view();
        note_viewport_interaction();
    }
    cx += fit_w + btn_gap;

    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
    if (ui::pill_button(
            ui_ctx_, "##DockOrtho", "Ortho", ortho_on,
            ortho_on ? std::make_optional(ui::IconId::Check) : std::nullopt, false, false,
            "Orthographic projection (O)", seg_h_l, ortho_w / ui_ctx_.dpi_scale, false, !ortho_on)) {
        scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
        if (auto_frame_) {
            request_board_fit(false);
        }
        note_viewport_interaction();
        external_dirty_ = true;
    }

    ImGui::End();
    ImGui::PopStyleVar(1);
    return dock_y;
}

void Bench3dApp::draw_launch_visibility_chip(const Rect& safe_r) {
    if (opts_.launch_report.empty() || opts_.display_probe || visibility_confirmed_) {
        return;
    }
    const ThemeTokens& t = *ui_ctx_.theme;
    const char* label = "Verify window visibility: F2";
    const float w = pill_width(ui_ctx_, label, true);
    const float h = ui_ctx_.px(30.0f);
    const ImVec2 pos(std::round(safe_r.x + ui_ctx_.px(12.0f)), std::round(safe_r.y + ui_ctx_.px(12.0f)));
    const float shadow_pad = ui_ctx_.px(12.0f);
    ImGui::SetNextWindowPos(ImVec2(pos.x - shadow_pad, pos.y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(w + shadow_pad * 2.0f, h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##LaunchVisibilityChip", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);
    ui::draw_soft_shadow(
        ImGui::GetWindowDrawList(), pos, ImVec2(pos.x + w, pos.y + h), ui_ctx_.px(7.0f), t.shadow_color,
        ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
    ImGui::SetCursorScreenPos(pos);
    if (ui::pill_button(
            ui_ctx_, "##LaunchVisChip", label, true, ui::IconId::Check, false, false,
            "Press F2 (or click) once you can actually see this window and its controls", 30.0f,
            w / ui_ctx_.dpi_scale)) {
        set_visibility_confirmed(true);
    }
    ImGui::End();
    ImGui::PopStyleVar(1);
}

void Bench3dApp::draw_viewport_overlays(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (safe_r.w < ui_ctx_.px(120.0f) || safe_r.h < ui_ctx_.px(80.0f)) {
        return;
    }

    // ---- 1. Bottom-left Camera Dock: [Hero|Top|I/O|Pmod|Ports] | [Fit] [Ortho] ----
    float dock_right_x = safe_r.x;
    const float dock_y = draw_camera_dock(safe_r, io, dock_right_x);

    // ---- 1a. Launch visibility acknowledgement chip (launcher sessions only) ----
    draw_launch_visibility_chip(safe_r);

    // ---- 1b. 3D Projected Leader-Line Hardware Callout ----
    draw_hover_leader_callout(vp_r, safe_r, frame, dock_y);

    // ---- 1c. First-launch onboarding: rim pulse + Quick-Start strip (interactive sessions only) ----
    const bool quick_start_visible =
        !quick_start_dismissed_ && onboarding_interactive() && !help_open_ && !palette_open_;
    if (!help_open_ && !palette_open_) {
        draw_launch_rim_pulse(vp_r, safe_r, frame);
    }
    if (quick_start_visible) {
        draw_quick_start_strip(safe_r);
    }

    // ---- 2. Selection micro-badge (stacked just above the Camera Dock) ----
    if (!frame.hovered.has_value() && frame.selected.has_value()) {
        const std::string badge = format_pick_badge(frame.selected);
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 b_sz = ImGui::CalcTextSize(badge.c_str());
        ImGui::PopFont();

        const float bw = std::min(safe_r.w - ui_ctx_.px(24.0f), b_sz.x + ui_ctx_.px(28.0f));
        const float bh = b_sz.y + ui_ctx_.px(12.0f);
        const ImVec2 bp0(std::round(safe_r.x + ui_ctx_.px(12.0f)), std::round(dock_y - bh - ui_ctx_.px(8.0f)));
        const ImVec2 bp1(bp0.x + bw, bp0.y + bh);
        if (bp0.y > safe_r.y + ui_ctx_.px(8.0f)) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ui::draw_soft_shadow(fg, bp0, bp1, ui_ctx_.px(8.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
            ui::crisp_frame(fg, ui_ctx_, bp0, bp1, ui::to_imu32(t.hud_glass), ui::to_imu32(t.border), ui_ctx_.px(8.0f));
            fg->AddCircleFilled(
                ImVec2(bp0.x + ui_ctx_.px(10.0f), bp0.y + bh * 0.5f),
                ui_ctx_.px(3.0f),
                ui::to_imu32(t.accent_live),
                12);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            fg->PushClipRect(bp0, ImVec2(bp1.x - ui_ctx_.px(6.0f), bp1.y), true);
            fg->AddText(
                ImVec2(std::round(bp0.x + ui_ctx_.px(18.0f)), std::round(bp0.y + (bh - b_sz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                badge.c_str());
            fg->PopClipRect();
            ImGui::PopFont();
        }
    }

    // ---- 2b. Bottom-right first-run hint chip (only with clearance past the dock) ----
    const bool toast_visible = !palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty();
    if (!toast_visible && !palette_open_ && !help_open_ && !quick_start_visible && viewport_interactions_ < 3u) {
        const char* hint = "Click 3D switches & buttons \xC2\xB7 Drag to orbit \xC2\xB7 Scroll to zoom \xC2\xB7 ? shortcuts";
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const ImVec2 h_sz = ImGui::CalcTextSize(hint);
        ImGui::PopFont();
        const float hw = h_sz.x + ui_ctx_.px(24.0f);
        const float hh = ui_ctx_.px(28.0f);
        const ImVec2 hp1(std::round(safe_r.x + safe_r.w - ui_ctx_.px(12.0f)), std::round(safe_r.y + safe_r.h - ui_ctx_.px(12.0f) - ui_ctx_.px(6.0f)));
        const ImVec2 hp0(hp1.x - hw, hp1.y - hh);
        if (hp0.x >= dock_right_x + ui_ctx_.px(16.0f)) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ui::crisp_frame(
                fg, ui_ctx_, hp0, hp1, ui::to_imu32(t.hud_glass.with_alpha(0.86f)), ui::to_imu32(t.border, 0.85f), hh * 0.5f);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
            fg->AddText(
                ImVec2(ui_ctx_.snap(hp0.x + ui_ctx_.px(12.0f)), ui_ctx_.snap(hp0.y + (hh - h_sz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                hint);
            ImGui::PopFont();
        }
    }

    // ---- 3. Dev Telemetry Overlay (behind F3, OFF by default) ----
    if (!palette_open_ && show_telemetry_) {
        const auto& st = renderer_.stats();
        char stats_buf[256];
        char aa_buf[32];
        char rate_lbl[24];
        if (st.msaa_samples > 1u) {
            std::snprintf(aa_buf, sizeof(aa_buf), "GPU %uxMSAA", st.msaa_samples);
        } else if (st.tier == QualityTier::Gpu) {
            std::snprintf(aa_buf, sizeof(aa_buf), "GPU FXAA");
        } else {
            std::snprintf(aa_buf, sizeof(aa_buf), "SW FXAA");
        }
        std::snprintf(
            stats_buf, sizeof(stats_buf),
            "%ux%u \xC2\xB7 %u tris \xC2\xB7 PCB %upx%s \xC2\xB7 Sh %u \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s",
            st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res,
            st.pcb_baked ? "" : " (bake)",
            st.shadow_map_res,
            aa_buf,
            fonts_.backend ? fonts_.backend : "builtin",
            format_render_rate(rate_lbl, sizeof(rate_lbl)));

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 st_sz = ImGui::CalcTextSize(stats_buf);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(14.0f), safe_r.y + ui_ctx_.px(12.0f) + st_sz.y + ui_ctx_.px(10.0f));
        const ImVec2 tp0(tp1.x - st_sz.x - ui_ctx_.px(18.0f), safe_r.y + ui_ctx_.px(12.0f));
        if (tp0.x > safe_r.x + ui_ctx_.px(10.0f)) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(7.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
            ui::crisp_frame(fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.hud_glass), ui::to_imu32(t.border), ui_ctx_.px(7.0f));
            fg->AddText(
                ImVec2(std::round(tp0.x + ui_ctx_.px(9.0f)), std::round(tp0.y + ui_ctx_.px(5.0f))),
                ui::to_imu32(t.text_secondary),
                stats_buf);
        }
        ImGui::PopFont();
    }

    // ---- 4. Bottom-Right Studio Toast Notification ----
    if (!palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty()) {
        const float fade_out = std::clamp(toast_remaining_s_ / 0.35f, 0.0f, 1.0f);
        const float alpha = opts_.deterministic ? 1.0f : fade_out;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 msg_sz = ImGui::CalcTextSize(toast_msg_.c_str());
        ImGui::PopFont();

        const float t_pad_x = ui_ctx_.px(12.0f);
        const float t_icon_sz = ui_ctx_.px(14.0f);
        const float gap = ui_ctx_.px(7.0f);
        const float max_tw = std::max(ui_ctx_.px(120.0f), safe_r.w - ui_ctx_.px(28.0f));
        const float tw = std::min(max_tw, t_pad_x * 2.0f + t_icon_sz + gap + msg_sz.x);
        const float th = msg_sz.y + ui_ctx_.px(14.0f);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(14.0f), safe_r.y + safe_r.h - ui_ctx_.px(16.0f));
        const ImVec2 tp0(tp1.x - tw, tp1.y - th);

        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(8.0f), t.shadow_color.with_alpha(t.shadow_color.a * alpha), ui_ctx_.px(10.0f), ui_ctx_.px(2.0f));
        const ColorRgba border_col = toast_is_error_ ? t.accent_danger : t.border;
        ui::crisp_frame(
            fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.hud_glass.with_alpha(0.96f * alpha)),
            ui::to_imu32(border_col, alpha), ui_ctx_.px(8.0f), toast_is_error_ ? 1.5f : 1.0f);

        const ImVec2 icon_c(tp0.x + t_pad_x + t_icon_sz * 0.5f, tp0.y + th * 0.5f);
        if (toast_is_error_) {
            fg->AddCircleFilled(icon_c, t_icon_sz * 0.52f, ui::to_imu32(t.accent_danger, alpha), 16);
            const float r = t_icon_sz * 0.28f;
            const float stroke = std::max(1.5f, ui_ctx_.px(1.6f));
            const ImU32 bang_col = ui::to_imu32(t.text_on_danger, alpha);
            fg->AddLine(ImVec2(icon_c.x, icon_c.y - r), ImVec2(icon_c.x, icon_c.y + r * 0.25f), bang_col, stroke);
            fg->AddCircleFilled(ImVec2(icon_c.x, icon_c.y + r * 0.85f), std::max(1.0f, stroke * 0.62f), bang_col, 10);
        } else {
            ui::draw_vector_icon(fg, ui::IconId::Check, icon_c, t_icon_sz, ui::to_imu32(t.accent_live, alpha));
        }
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const float text_x = std::round(tp0.x + t_pad_x + t_icon_sz + gap);
        fg->PushClipRect(ImVec2(text_x, tp0.y), ImVec2(tp1.x - t_pad_x, tp1.y), true);
        fg->AddText(
            ImVec2(text_x, std::round(tp0.y + (th - msg_sz.y) * 0.5f)),
            ui::to_imu32(t.text_primary, alpha),
            toast_msg_.c_str());
        fg->PopClipRect();
        ImGui::PopFont();
    }
}

std::string Bench3dApp::format_pick_badge(const std::optional<PickHit>& hit) const {
    if (!hit) {
        return {};
    }
    if (hit->kind == PickHit::Kind::PmodCard) {
        const char* pname = pmod_port_name(hit->card_port);
        if (hit->card_part_id == kPmodCardPartIdOled) {
            return std::string("Pmod OLED \xC2\xB7 Port ") + pname;
        }
        if (hit->card_part_id == kPmodCardPartIdAcl) {
            char buf[96];
            std::snprintf(
                buf, sizeof(buf),
                "Pmod ACL \xC2\xB7 Port %s \xC2\xB7 P %+.1f\xC2\xB0 R %+.1f\xC2\xB0",
                pname,
                static_cast<double>(pmod_cards_.acl_pitch_deg),
                static_cast<double>(pmod_cards_.acl_roll_deg));
            return buf;
        }
        if (hit->card_part_id == kPmodCardPartIdSsd) {
            if (pmod_cards_.ssd_dual_port >= 0) {
                return std::string("Pmod SSD \xC2\xB7 Port ") + pname + "+" + pmod_port_name(pmod_cards_.ssd_dual_port);
            }
            return std::string("Pmod SSD \xC2\xB7 Port ") + pname;
        }
        return std::string("Pmod Card \xC2\xB7 Port ") + pname;
    }
    if (hit->kind == PickHit::Kind::PmodPin) {
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == hit->id) {
                char buf[96];
                std::snprintf(
                    buf, sizeof(buf),
                    "%.*s Pin %u \xC2\xB7 Net %u \xC2\xB7 %s",
                    static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                    static_cast<unsigned>(pin.pin_number),
                    pin.net_id,
                    format_net_bit(pin.net_id, 0u).c_str());
                return buf;
            }
        }
        return "Pmod Pin \xC2\xB7 Net " + std::to_string(hit->id);
    }
    const PartSpec* part = find_part_by_id(hit->id);
    if (part == nullptr) {
        return "Part #" + std::to_string(hit->id);
    }
    std::string out(part->name);
    if (!part->pin_label.empty()) {
        out += " \xC2\xB7 ";
        out.append(part->pin_label);
    }
    if (part->signal_net_id >= 0) {
        out += " \xC2\xB7 Net " + std::to_string(part->signal_net_id);
        if (part->bit_index >= 0) {
            out += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
        }
    }
    return out;
}

std::string Bench3dApp::format_net_bit(uint32_t net_id, uint32_t bit) const {
    if (bit >= 64u) {
        return "?";
    }
    if (opts_.demo_mode) {
        if (net_id == 16u) return (bit < 8u && ((demo_switches_ >> bit) & 1u)) ? "1" : "0";
        if (net_id == 17u) return (bit < 16u && ((demo_buttons_ >> bit) & 1u)) ? "1" : "0";
        if (net_id == 18u) return (bit < 8u && (((demo_switches_ ^ demo_press_count_) >> bit) & 1u)) ? "1" : "0";
        if (net_id >= ipc::kPmodBaseNetId && net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount && bit == 0u) {
            return pmod_level_short(current_pmod_pin_visual(net_id).level);
        }
        return "0";
    }
    if (net_id >= ipc::kPmodBaseNetId && net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
        if (bit == 0u && has_valid_pmod_visual()) {
            return pmod_level_short(current_pmod_pin_visual(net_id).level);
        }
        return "?";
    }
    if (has_snapshot_ && net_id < ipc::signal_count) {
        const Value& v = snapshot_.signals[net_id];
        if (!v.width) return "?";
        if ((v.x >> bit) & 1ULL) return "X";
        if ((v.z >> bit) & 1ULL) return "Z";
        return ((v.bits >> bit) & 1ULL) ? "1" : "0";
    }
    return "?";
}

void Bench3dApp::draw_bottom_splitter(const Rect& r, float current_bottom_px, float win_h, float dpi_scale) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##BottomSplit", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton("##BottomSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const float delta_logical = ImGui::GetIO().MouseDelta.y / dpi_scale;
        layout_.bottom_px = std::clamp(current_bottom_px - delta_logical, 100.0f, std::max(120.0f, win_h / dpi_scale - 280.0f));
        external_dirty_ = true;
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##BottomSplitHover"), hot, 0.14f);
    if (ht > 0.01f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float mid_y = r.y + r.h * 0.5f;
        dl->AddRectFilled(
            ImVec2(r.x, mid_y - ui_ctx_.px(1.0f)),
            ImVec2(r.x + r.w, mid_y + ui_ctx_.px(1.0f)),
            ui::to_imu32(t.accent_primary, ht * 0.85f));
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_right_splitter(const Rect& r, float current_right_px, float win_w, float dpi_scale) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##RightSplit", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton("##RightSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const float delta_logical = ImGui::GetIO().MouseDelta.x / dpi_scale;
        layout_.right_px = std::clamp(current_right_px - delta_logical, 300.0f, std::max(320.0f, win_w / dpi_scale - 360.0f));
        external_dirty_ = true;
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##RightSplitHover"), hot, 0.14f);
    if (ht > 0.01f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float mid_x = r.x + r.w * 0.5f;
        dl->AddRectFilled(
            ImVec2(mid_x - ui_ctx_.px(1.0f), r.y),
            ImVec2(mid_x + ui_ctx_.px(1.0f), r.y + r.h),
            ui::to_imu32(t.accent_primary, ht * 0.85f));
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_help_overlay(
    const Rect& vp_r,
    const Rect& safe_r,
    const SceneFrame& frame,
    float win_w,
    float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;

    // ---- Table-driven content: every row comes from kStudioKeymap (grouped rows collapse) ----
    struct HelpRow {
        std::array<const char*, 2> caps{};
        const char* label{nullptr};
    };
    struct HelpSection {
        const char* title{nullptr};
        std::vector<HelpRow> rows;
    };
    std::vector<HelpSection> sections;
    sections.reserve(kStudioKeymapCategories.size() + 1u);
    for (const char* cat : kStudioKeymapCategories) {
        HelpSection sec{cat, {}};
        const char* last_group = nullptr;
        const KeymapEntry* prev = nullptr;
        for (const KeymapEntry& e : kStudioKeymap) {
            if (std::strcmp(e.category, cat) != 0) {
                continue;
            }
            if (e.group != nullptr) {
                if (last_group == nullptr || std::strcmp(last_group, e.group) != 0) {
                    sec.rows.push_back(HelpRow{{e.group_keycap, nullptr}, e.group});
                    last_group = e.group;
                }
                prev = &e;
                continue;
            }
            last_group = nullptr;
            if (prev != nullptr && prev->group == nullptr && prev->action == e.action && !sec.rows.empty() &&
                sec.rows.back().caps[1] == nullptr) {
                sec.rows.back().caps[1] = e.keycap; // e.g. Help: F1 + ?
            } else {
                sec.rows.push_back(HelpRow{{e.keycap, nullptr}, e.label});
            }
            prev = &e;
        }
        sections.push_back(std::move(sec));
    }
    sections.push_back(HelpSection{
        "Mouse",
        {
            HelpRow{{"Click", nullptr}, "Flip switches \xC2\xB7 hold buttons"},
            HelpRow{{"Shift+Click", nullptr}, "Latch a Deck / Inspector button"},
            HelpRow{{"Drag", nullptr}, "Orbit camera"},
            HelpRow{{"Shift+Drag", nullptr}, "Pan camera"},
            HelpRow{{"Scroll", nullptr}, "Zoom"},
            HelpRow{{"Right-click", nullptr}, "Pmod pin menu (probe, faults)"},
        }});

    const float margin = ui_ctx_.px(32.0f);
    const float card_w = std::max(ui_ctx_.px(300.0f), std::min(ui_ctx_.px(900.0f), win_w - margin * 2.0f));
    const int n_cols = card_w >= ui_ctx_.px(820.0f) ? 3 : (card_w >= ui_ctx_.px(540.0f) ? 2 : 1);
    static constexpr std::array<std::array<int, 4>, 3> kCols3{{{0, 2, 5, -1}, {1, 3, -1, -1}, {4, 6, -1, -1}}};
    static constexpr std::array<std::array<int, 4>, 2> kCols2{{{0, 2, 3, 5}, {1, 4, 6, -1}}};

    const float row_h = ui_ctx_.px(26.0f);
    const float title_h = ui_ctx_.px(24.0f);
    const float section_gap = ui_ctx_.px(14.0f);
    const float pad = ui_ctx_.px(22.0f);
    const float header_h = ui_ctx_.px(58.0f);
    const float cap_h = ui_ctx_.px(20.0f);
    const float cap_gap = ui_ctx_.px(4.0f);

    // Mini keyboard strip (board keys -> 3D parts) in the card footer.
    struct StripKey {
        const char* cap;
        const char* label;
        const char* label_short;
        uint32_t part_id; // 0 = no leader line
    };
    static constexpr std::array<StripKey, 13> kStripKeys{{
        {"1", "SW7", "7", 1u},
        {"2", "SW6", "6", 2u},
        {"3", "SW5", "5", 3u},
        {"4", "SW4", "4", 4u},
        {"5", "SW3", "3", 5u},
        {"6", "SW2", "2", 6u},
        {"7", "SW1", "1", 7u},
        {"8", "SW0", "0", 8u},
        {"\xE2\x86\x91", "BTNU", "U", 0u},
        {"\xE2\x86\x90", "BTNL", "L", 0u},
        {"\xE2\x86\xB5", "BTNC", "C", 18u},
        {"\xE2\x86\x92", "BTNR", "R", 0u},
        {"\xE2\x86\x93", "BTND", "D", 0u},
    }};
    const float strip_lead = ui_ctx_.px(14.0f);
    const float strip_title_h = ui_ctx_.px(20.0f);
    const float strip_cap_h = ui_ctx_.px(22.0f);
    const float strip_lbl_h = ui_ctx_.px(15.0f);
    const float strip_h = strip_lead + strip_title_h + strip_cap_h + ui_ctx_.px(3.0f) + strip_lbl_h;

    auto caps_width = [&](const HelpRow& row) {
        float w = 0.0f;
        for (const char* c : row.caps) {
            if (c != nullptr) {
                w += ui::keycap_width(ui_ctx_, c) + (w > 0.0f ? cap_gap : 0.0f);
            }
        }
        return w;
    };

    auto section_height = [&](int idx) {
        const HelpSection& sec = sections[static_cast<std::size_t>(idx)];
        return title_h + row_h * static_cast<float>(sec.rows.size());
    };
    auto column_sections = [&](int col, std::array<int, 8>& out) {
        out.fill(-1);
        if (n_cols == 3) {
            for (std::size_t i = 0; i < 4u; ++i) out[i] = kCols3[static_cast<std::size_t>(col)][i];
        } else if (n_cols == 2) {
            for (std::size_t i = 0; i < 4u; ++i) out[i] = kCols2[static_cast<std::size_t>(col)][i];
        } else {
            for (std::size_t i = 0; i < sections.size() && i < out.size(); ++i) out[i] = static_cast<int>(i);
        }
    };
    float body_h = 0.0f;
    for (int c = 0; c < n_cols; ++c) {
        std::array<int, 8> ids{};
        column_sections(c, ids);
        float h = 0.0f;
        for (const int id : ids) {
            if (id >= 0) {
                h += section_height(id) + section_gap;
            }
        }
        body_h = std::max(body_h, h - section_gap);
    }
    float card_h = std::min(win_h - margin * 2.0f, header_h + body_h + strip_h + pad * 2.0f);
    float card_y = std::max(margin, (win_h - card_h) * 0.42f);

    // Project the switch row + BTNC. When they are visible, lift the card above them so every
    // leader line has a clear run from its keycap down to the part (the body scrolls if needed).
    std::array<std::optional<PartAnchor>, kStripKeys.size()> anchors{};
    float min_anchor_y = FLT_MAX;
    for (std::size_t k = 0; k < kStripKeys.size(); ++k) {
        if (kStripKeys[k].part_id == 0u) {
            continue;
        }
        auto a = project_part_top(frame, vp_r, kStripKeys[k].part_id);
        if (!a.has_value() || a->pos.x < safe_r.x + ui_ctx_.px(4.0f) || a->pos.x > safe_r.x + safe_r.w - ui_ctx_.px(4.0f) ||
            a->pos.y < safe_r.y + ui_ctx_.px(4.0f) || a->pos.y > safe_r.y + safe_r.h - ui_ctx_.px(4.0f)) {
            continue;
        }
        anchors[k] = a;
        min_anchor_y = std::min(min_anchor_y, a->pos.y);
    }
    if (min_anchor_y < FLT_MAX) {
        const float max_bottom = min_anchor_y - ui_ctx_.px(40.0f);
        if (card_y + card_h > max_bottom) {
            if (max_bottom - card_h >= margin) {
                card_y = max_bottom - card_h;
            } else {
                const float min_card_h = header_h + strip_h + pad * 2.0f + ui_ctx_.px(150.0f);
                if (max_bottom - margin >= min_card_h) {
                    card_h = max_bottom - margin;
                    card_y = margin;
                }
            }
        }
    }
    const ImVec2 cpos(std::round((win_w - card_w) * 0.5f), std::round(card_y));

    // One full-screen root window hosts both the dimmed scrim and the card, so the Close press and
    // an outside-click dismissal stay in a single focus scope (no per-frame focus ping-pong between
    // two root windows clearing the active item before release).
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)), ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, t.is_dark ? 0.50f : 0.30f));
    ImGui::Begin(
        "##HelpOverlay", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 cmax(cpos.x + card_w, cpos.y + card_h);
    const float card_round = ui_ctx_.px(14.0f);
    ui::draw_soft_shadow(dl, cpos, cmax, card_round, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
    dl->AddRectFilled(cpos, cmax, ui::to_imu32(t.surface1, 0.99f), card_round);
    dl->AddRect(cpos, cmax, ui::to_imu32(t.border), card_round, 0, 1.0f);
    const ImVec2 origin(cpos.x + pad, cpos.y + pad);
    const float inner_w = card_w - pad * 2.0f;

    // Header: title + subtitle + [Close  Esc]
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(17));
    dl->AddText(ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(origin.y)), ui::to_imu32(t.text_primary), "Keyboard & mouse");
    const float title_line = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    dl->AddText(
        ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(origin.y + title_line + ui_ctx_.px(4.0f))),
        ui::to_imu32(t.text_secondary),
        "Board keys work whenever no text field or focused control owns them. Ctrl+K searches every command.");
    ImGui::PopFont();
    const float close_w = ui::action_pill_width(ui_ctx_, std::nullopt, "Close", "Esc", 0.0f);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + inner_w - close_w, origin.y - ui_ctx_.px(2.0f)));
    if (ui::action_pill(
            ui_ctx_, "##HelpClose", std::nullopt, "Close", "Esc", "Close help (Esc, F1 or ?)", 30.0f, 0.0f,
            ui::ActionFill::Raised, false)) {
        help_open_ = false;
        external_dirty_ = true;
    }
    ui::crisp_hline(dl, ui_ctx_, origin.x, origin.x + inner_w, origin.y + header_h - ui_ctx_.px(12.0f), ui::to_imu32(t.border));

    // Body columns
    const float body_y = origin.y + header_h;
    const float col_gap = ui_ctx_.px(28.0f);
    const float col_w = (inner_w - col_gap * static_cast<float>(n_cols - 1)) / static_cast<float>(n_cols);
    ImGui::SetCursorScreenPos(ImVec2(origin.x, body_y));
    ImGui::BeginChild(
        "##HelpBody", ImVec2(inner_w, std::max(ui_ctx_.px(60.0f), card_h - pad * 2.0f - header_h - strip_h)),
        ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImDrawList* bdl = ImGui::GetWindowDrawList();
    const ImVec2 body_origin = ImGui::GetCursorScreenPos();
    float max_y = body_origin.y;
    for (int c = 0; c < n_cols; ++c) {
        std::array<int, 8> ids{};
        column_sections(c, ids);
        const float x0 = body_origin.x + static_cast<float>(c) * (col_w + col_gap);
        float y = body_origin.y;
        // Keycap column sized per column so labels line up without a page-wide gutter.
        float key_col_w = 0.0f;
        for (const int id : ids) {
            if (id >= 0) {
                for (const HelpRow& row : sections[static_cast<std::size_t>(id)].rows) {
                    key_col_w = std::max(key_col_w, caps_width(row));
                }
            }
        }
        key_col_w = std::min(key_col_w + ui_ctx_.px(12.0f), col_w * 0.5f);
        for (const int id : ids) {
            if (id < 0) {
                continue;
            }
            const HelpSection& sec = sections[static_cast<std::size_t>(id)];
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(11));
            std::string upper(sec.title);
            for (char& ch : upper) {
                ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            }
            bdl->AddText(ImVec2(ui_ctx_.snap(x0), ui_ctx_.snap(y + ui_ctx_.px(2.0f))), ui::to_imu32(t.accent_primary), upper.c_str());
            ImGui::PopFont();
            y += title_h;
            for (const HelpRow& row : sec.rows) {
                float kx = x0;
                for (const char* cap : row.caps) {
                    if (cap == nullptr) {
                        continue;
                    }
                    ui::draw_keycap(
                        bdl, ui_ctx_, ImVec2(kx, y + (row_h - cap_h) * 0.5f), cap, cap_h,
                        ui::to_imu32(t.surface_well), ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary));
                    kx += ui::keycap_width(ui_ctx_, cap) + cap_gap;
                }
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
                const float ty = y + (row_h - ImGui::GetTextLineHeight()) * 0.5f;
                const float lx = x0 + std::max(key_col_w, kx - x0 + ui_ctx_.px(8.0f));
                bdl->PushClipRect(ImVec2(lx, y), ImVec2(x0 + col_w, y + row_h), true);
                bdl->AddText(ImVec2(ui_ctx_.snap(lx), ui_ctx_.snap(ty)), ui::to_imu32(t.text_primary), row.label);
                bdl->PopClipRect();
                ImGui::PopFont();
                y += row_h;
            }
            y += section_gap;
        }
        max_y = std::max(max_y, y - section_gap);
    }
    ImGui::SetCursorScreenPos(body_origin);
    ImGui::Dummy(ImVec2(inner_w, std::max(1.0f, max_y - body_origin.y)));
    {
        // When the card is lifted above the switch row the body scrolls: fade the cut-off edge.
        const float scroll_max = ImGui::GetScrollMaxY();
        if (scroll_max > 0.5f && ImGui::GetScrollY() < scroll_max - 0.5f) {
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            const float fade_h = ui_ctx_.px(32.0f);
            const float fade_w = std::max(0.0f, ws.x - ImGui::GetStyle().ScrollbarSize);
            const ImU32 clear = ui::to_imu32(t.surface1, 0.0f);
            const ImU32 solid = ui::to_imu32(t.surface1, 0.99f);
            bdl->AddRectFilledMultiColor(
                ImVec2(wp.x, wp.y + ws.y - fade_h), ImVec2(wp.x + fade_w, wp.y + ws.y), clear, clear, solid, solid);
        }
    }
    ImGui::EndChild();

    // ---- Footer: mini keyboard strip with leader lines to the 3D parts ----
    {
        const float strip_top = cmax.y - pad - strip_h;
        ui::crisp_hline(dl, ui_ctx_, origin.x, origin.x + inner_w, strip_top + ui_ctx_.px(4.0f), ui::to_imu32(t.border));
        const float title_y = strip_top + strip_lead;
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(11));
        dl->AddText(ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(title_y)), ui::to_imu32(t.accent_primary), "BOARD KEYS");
        const float title_w = ImGui::CalcTextSize("BOARD KEYS").x;
        ImGui::PopFont();
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const char* sub = "Lines point at the matching switch or button on the board";
        if (ImGui::CalcTextSize(sub).x + title_w + ui_ctx_.px(14.0f) <= inner_w) {
            dl->AddText(
                ImVec2(ui_ctx_.snap(origin.x + title_w + ui_ctx_.px(14.0f)), ui_ctx_.snap(title_y - ui_ctx_.px(1.0f))),
                ui::to_imu32(t.text_secondary), sub);
        }
        ImGui::PopFont();

        const float group_gap = ui_ctx_.px(22.0f);
        const float slot_w = std::clamp(
            (inner_w - group_gap) / static_cast<float>(kStripKeys.size()), ui_ctx_.px(18.0f), ui_ctx_.px(40.0f));
        const bool long_labels = slot_w >= ui_ctx_.px(30.0f);
        const float caps_y = title_y + strip_title_h;
        const float lbl_y = caps_y + strip_cap_h + ui_ctx_.px(3.0f);
        const ImU32 amber = ui::to_imu32(t.accent_primary);
        const ImU32 amber_soft = ui::to_imu32(t.accent_primary, 0.85f);
        const float line_w = ui_ctx_.stroke(ui_ctx_.px(1.25f));
        for (std::size_t k = 0; k < kStripKeys.size(); ++k) {
            const StripKey& sk = kStripKeys[k];
            const float slot_x = origin.x + static_cast<float>(k) * slot_w + (k >= 8u ? group_gap : 0.0f);
            const float cx = slot_x + slot_w * 0.5f;
            const bool has_leader = anchors[k].has_value() && anchors[k]->pos.y > cmax.y + ui_ctx_.px(6.0f);
            const float kw = ui::keycap_width(ui_ctx_, sk.cap);
            ui::draw_keycap(
                dl, ui_ctx_, ImVec2(cx - kw * 0.5f, caps_y), sk.cap, strip_cap_h, ui::to_imu32(t.surface_well),
                has_leader ? amber : ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary));
            const char* lbl = long_labels ? sk.label : sk.label_short;
            ImGui::PushFont(fonts_.mono != nullptr ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(10));
            const ImVec2 lts = ImGui::CalcTextSize(lbl);
            dl->AddText(
                ImVec2(ui_ctx_.snap(cx - lts.x * 0.5f), ui_ctx_.snap(lbl_y)), ui::to_imu32(t.text_secondary), lbl);
            ImGui::PopFont();
            if (!has_leader) {
                continue;
            }
            // Leader: from under the key label, out of the card, onto the part's top face.
            const ImVec2 a(ui_ctx_.snap(cx), ui_ctx_.snap(lbl_y + strip_lbl_h + ui_ctx_.px(1.0f)));
            const ImVec2 b = anchors[k]->pos;
            const float ring_r = std::clamp(anchors[k]->radius * 1.15f, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f));
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len <= ring_r + ui_ctx_.px(2.0f)) {
                continue;
            }
            const ImVec2 b_edge(b.x - dx / len * ring_r, b.y - dy / len * ring_r);
            dl->AddLine(a, b_edge, amber_soft, line_w);
            dl->AddCircleFilled(a, ui_ctx_.px(2.0f), amber, 10);
            dl->AddCircle(b, ring_r, amber, 24, ui_ctx_.stroke(ui_ctx_.px(1.5f)));
            dl->AddCircleFilled(b, ui_ctx_.px(2.0f), amber, 10);
        }
    }

    // Outside-click dismissal: a press on the scrim (not on the card) closes Help.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool on_card = mouse.x >= cpos.x && mouse.y >= cpos.y && mouse.x < cmax.x && mouse.y < cmax.y;
    if (!on_card && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        help_open_ = false;
        external_dirty_ = true;
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void Bench3dApp::draw_quick_start_strip(const Rect& safe_r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    struct Step {
        const char* num;
        const char* full;
        const char* compact;
        const char* tip;
    };
    static constexpr std::array<Step, 3> kSteps{{
        {"\xE2\x91\xA0", "Flip a switch (click 3D or 1\xE2\x80\x93" "8)", "Flip a switch",
         "Click a slide switch on the 3D board or the Hardware Deck, or press 1\xE2\x80\x93" "8"},
        {"\xE2\x91\xA1", "Press a button or watch LEDs", "Press a button",
         "Hold a D-pad button (arrow keys / Enter), or watch LD7..LD0 react"},
        {"\xE2\x91\xA2", "Run/Pause (Space) & Step (S)", "Run & Step",
         "Space runs or pauses the simulation; S advances a single step"},
    }};

    ImFont* semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    const float h = ui_ctx_.px(32.0f);
    const float pad_x = ui_ctx_.px(12.0f);
    const float num_gap = ui_ctx_.px(6.0f);
    const float step_gap = ui_ctx_.px(22.0f);
    const float close_sz = ui_ctx_.px(22.0f);
    const char* title = "Quick start";

    ImGui::PushFont(semi, ui_ctx_.font_px(12));
    const float title_w = ImGui::CalcTextSize(title).x;
    ImGui::PopFont();
    auto measure = [&](bool compact, bool with_title, int only_step) {
        float w = pad_x * 2.0f + close_sz + ui_ctx_.px(10.0f);
        if (with_title) {
            w += title_w + step_gap;
        }
        int n = 0;
        for (int i = 0; i < 3; ++i) {
            if (only_step >= 0 && i != only_step) {
                continue;
            }
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const float num_w = ImGui::CalcTextSize(kSteps[static_cast<std::size_t>(i)].num).x;
            ImGui::PopFont();
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
            const float lbl_w = ImGui::CalcTextSize(compact ? kSteps[static_cast<std::size_t>(i)].compact
                                                            : kSteps[static_cast<std::size_t>(i)].full).x;
            ImGui::PopFont();
            w += std::max(num_w, ui_ctx_.px(14.0f)) + num_gap + lbl_w + (n > 0 ? step_gap : 0.0f);
            ++n;
        }
        return w;
    };

    // Leave room for the launcher's visibility chip (top-left) when it is showing.
    float left_bound = safe_r.x + ui_ctx_.px(12.0f);
    if (!opts_.launch_report.empty() && !opts_.display_probe && !visibility_confirmed_) {
        left_bound += pill_width(ui_ctx_, "Verify window visibility: F2", true) + ui_ctx_.px(12.0f);
    }
    const float right_bound = safe_r.x + safe_r.w - ui_ctx_.px(12.0f);
    const float avail = right_bound - left_bound;
    int next_step = 0;
    for (int i = 0; i < 3; ++i) {
        if (!quick_start_done_[static_cast<std::size_t>(i)]) {
            next_step = i;
            break;
        }
    }
    bool compact = false;
    bool with_title = true;
    int only_step = -1;
    float w = measure(false, true, -1);
    if (w > avail) {
        compact = true;
        w = measure(true, true, -1);
    }
    if (w > avail) {
        with_title = false;
        w = measure(true, false, -1);
    }
    if (w > avail) {
        only_step = next_step;
        w = measure(true, false, only_step);
    }
    if (w > avail) {
        return;
    }
    const float x = std::max(left_bound, std::round(safe_r.x + (safe_r.w - w) * 0.5f));
    const ImVec2 p0(std::round(x), std::round(safe_r.y + ui_ctx_.px(12.0f)));
    const ImVec2 p1(p0.x + w, p0.y + h);

    const float shadow_pad = ui_ctx_.px(12.0f);
    ImGui::SetNextWindowPos(ImVec2(p0.x - shadow_pad, p0.y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(w + shadow_pad * 2.0f, h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##QuickStartStrip", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::draw_soft_shadow(dl, p0, p1, h * 0.5f, t.shadow_color, ui_ctx_.px(10.0f), ui_ctx_.px(2.0f));
    ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass.with_alpha(0.96f)), ui::to_imu32(t.border), h * 0.5f);

    float cx = p0.x + pad_x;
    const float mid_y = p0.y + h * 0.5f;
    if (with_title) {
        ImGui::PushFont(semi, ui_ctx_.font_px(12));
        const ImVec2 ts = ImGui::CalcTextSize(title);
        dl->AddText(ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(mid_y - ts.y * 0.5f)), ui::to_imu32(t.accent_primary), title);
        ImGui::PopFont();
        cx += title_w + step_gap * 0.5f;
        ui::crisp_vline(dl, ui_ctx_, cx, p0.y + ui_ctx_.px(8.0f), p1.y - ui_ctx_.px(8.0f), ui::to_imu32(t.border));
        cx += step_gap * 0.5f;
    }
    int drawn = 0;
    for (int i = 0; i < 3; ++i) {
        if (only_step >= 0 && i != only_step) {
            continue;
        }
        const Step& st = kSteps[static_cast<std::size_t>(i)];
        const bool done = quick_start_done_[static_cast<std::size_t>(i)];
        if (drawn > 0) {
            cx += step_gap;
        }
        const float step_x0 = cx;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 nts = ImGui::CalcTextSize(st.num);
        const float num_w = std::max(nts.x, ui_ctx_.px(14.0f));
        if (done) {
            ui::draw_vector_icon(
                dl, ui::IconId::Check, ui_ctx_.snap(ImVec2(cx + num_w * 0.5f, mid_y)), ui_ctx_.px(14.0f),
                ui::to_imu32(t.accent_live));
        } else {
            dl->AddText(
                ImVec2(ui_ctx_.snap(cx + (num_w - nts.x) * 0.5f), ui_ctx_.snap(mid_y - nts.y * 0.5f)),
                ui::to_imu32(t.accent_primary), st.num);
        }
        ImGui::PopFont();
        cx += num_w + num_gap;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const char* lbl = compact ? st.compact : st.full;
        const ImVec2 lts = ImGui::CalcTextSize(lbl);
        dl->AddText(
            ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(mid_y - lts.y * 0.5f)),
            ui::to_imu32(done ? t.text_secondary : t.text_primary), lbl);
        ImGui::PopFont();
        cx += lts.x;
        ImGui::SetCursorScreenPos(ImVec2(step_x0, p0.y));
        char sid[24];
        std::snprintf(sid, sizeof(sid), "##QsStep%d", i);
        ImGui::InvisibleButton(sid, ImVec2(std::max(1.0f, cx - step_x0), h));
        if (ImGui::IsItemHovered()) {
            ui::studio_tooltip(ui_ctx_, st.tip);
        }
        ++drawn;
    }

    // Dismiss (persists in the XDG onboarding state).
    const ImVec2 c0(p1.x - pad_x * 0.5f - close_sz, mid_y - close_sz * 0.5f);
    ImGui::SetCursorScreenPos(c0);
    const bool close_clicked = ImGui::InvisibleButton("##QsClose", ImVec2(close_sz, close_sz));
    const bool close_hover = ImGui::IsItemHovered();
    if (close_hover) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddCircleFilled(
            ImVec2(c0.x + close_sz * 0.5f, mid_y), close_sz * 0.5f, ui::to_imu32(t.surface_hover), 20);
        ui::studio_tooltip(ui_ctx_, "Hide the Quick-Start guide (\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2 menu \xE2\x86\x92 Quick-Start Guide brings it back)");
    }
    ui::draw_vector_icon(
        dl, ui::IconId::Close, ui_ctx_.snap(ImVec2(c0.x + close_sz * 0.5f, mid_y)), ui_ctx_.px(11.0f),
        ui::to_imu32(close_hover ? t.text_primary : t.text_secondary));
    if (close_clicked) {
        quick_start_dismissed_ = true;
        save_onboarding_state();
        external_dirty_ = true;
    }
    ImGui::End();
    ImGui::PopStyleVar(1);
}

void Bench3dApp::draw_launch_rim_pulse(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame) {
    if (launch_pulse_t_ <= 0.0f || ui_ctx_.deterministic || !onboarding_interactive()) {
        return;
    }
    const ThemeTokens& t = *ui_ctx_.theme;
    constexpr float kPulseS = 1.2f;
    const float p = 1.0f - std::clamp(launch_pulse_t_ / kPulseS, 0.0f, 1.0f); // 0 -> 1
    const float phase = std::fmod(p * 2.0f, 1.0f);                             // two soft rings
    const float fade = std::clamp((1.0f - p) * 3.0f, 0.0f, 1.0f);
    const float alpha = (1.0f - phase) * fade;
    if (alpha <= 0.01f) {
        return;
    }
    static constexpr std::array<uint32_t, 13> kPulseParts{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 18u, 19u, 20u, 21u, 22u};
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->PushClipRect(ImVec2(safe_r.x, safe_r.y), ImVec2(safe_r.x + safe_r.w, safe_r.y + safe_r.h), true);
    for (const uint32_t id : kPulseParts) {
        const auto a = project_part_top(frame, vp_r, id);
        if (!a.has_value()) {
            continue;
        }
        const ColorRgba col = id >= 18u ? t.accent_live : t.accent_primary;
        const float base_r = std::clamp(a->radius, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f));
        const float rr = base_r + ui_ctx_.px(2.0f) + phase * ui_ctx_.px(7.0f);
        fg->AddCircle(a->pos, rr + ui_ctx_.px(2.5f), ui::to_imu32(col, 0.28f * alpha), 32, ui_ctx_.px(4.0f));
        fg->AddCircle(a->pos, rr, ui::to_imu32(col, 0.92f * alpha), 32, ui_ctx_.stroke(ui_ctx_.px(2.0f)));
    }
    fg->PopClipRect();
}

} // namespace vzlab::bench3d_app
