#include "app.hpp"
#include "artifacts.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/png_writer.hpp"

#include "imgui.h"
#include "imgui_internal.h"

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
#include <string_view>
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

// Speed selector glyphs (the UI fonts carry no lightning / clock symbols): a bolt for
// worker pacing (1x RT / Turbo) and a clock face for client-side slow motion.
void draw_speed_glyph(ImDrawList* dl, ImVec2 c, float sz, ImU32 col, bool slow) {
    if (dl == nullptr) {
        return;
    }
    const float h = sz * 0.5f;
    if (slow) {
        const float r = h * 0.92f;
        dl->AddCircle(c, r, col, 20, std::max(1.0f, sz * 0.11f));
        dl->AddLine(c, ImVec2(c.x, c.y - r * 0.62f), col, std::max(1.0f, sz * 0.11f));
        dl->AddLine(c, ImVec2(c.x + r * 0.48f, c.y + r * 0.10f), col, std::max(1.0f, sz * 0.11f));
        return;
    }
    const std::array<ImVec2, 6> bolt{
        ImVec2(c.x + h * 0.22f, c.y - h),
        ImVec2(c.x + h * 0.02f, c.y - h * 0.14f),
        ImVec2(c.x + h * 0.52f, c.y - h * 0.14f),
        ImVec2(c.x - h * 0.22f, c.y + h),
        ImVec2(c.x - h * 0.02f, c.y + h * 0.14f),
        ImVec2(c.x - h * 0.52f, c.y + h * 0.14f),
    };
    dl->AddConcavePolyFilled(bolt.data(), static_cast<int>(bolt.size()), col);
}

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
    const bool slow_active = slow_clock_.active();
    const bool slow_run = slow_active && slow_running_;
    if (!board_power_on_) {
        // SW8 off: the board is dead whatever the session is doing.
        status_full = "POWERED OFF";
        status_short = "OFF";
        status_dot = t.text_muted;
    } else if (opts_.demo_mode) {
        const bool demo_run = demo_running_ || slow_run;
        status_full = demo_run ? "DEMO \xC2\xB7 RUNNING" : "DEMO \xC2\xB7 PAUSED";
        status_dot = demo_run ? t.accent_live : t.accent_primary;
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
        if (snapshot_.state == State::paused && slow_run && slow_motion_available()) {
            status_full = "LIVE \xC2\xB7 RUNNING"; // client-driven slow-motion clock
            status_dot = t.accent_live;
        } else if (snapshot_.state == State::paused) {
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

    const bool is_running = board_power_on_ &&
        (opts_.demo_mode ? (demo_running_ || slow_run)
                         : (live() && (snapshot_.state == State::running ||
                                       (slow_run && slow_motion_available()))));
    const bool can_run = board_power_on_ && (opts_.demo_mode || live());
    const bool can_step = board_power_on_ && (opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u));
    const bool can_reset = opts_.demo_mode || static_cast<bool>(client_);
    const bool has_pacing = pacing_available();
    const bool pacing_rt = (pacing_mode_ == ipc::SimPacingMode::RealTime1x);
    const bool speed_enabled = has_pacing || slow_motion_available();
    const SpeedMode speed_mode = current_speed_mode();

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
    static constexpr std::array<const char*, 9> kStatusFull{
        "DEMO \xC2\xB7 RUNNING", "DEMO \xC2\xB7 PAUSED", "LIVE \xC2\xB7 RUNNING", "LIVE \xC2\xB7 PAUSED",
        "LIVE \xC2\xB7 FAULTED", "LIVE \xC2\xB7 EXITED", "OFFLINE", "SYNCING", "POWERED OFF"};
    static constexpr std::array<const char*, 5> kStatusShort{"DEMO", "LIVE", "OFFLINE", "SYNC", "OFF"};
    static constexpr std::array<const char*, 3> kWsLabels{"Bench", "Scope", "Video"};
    static constexpr std::array<const char*, 3> kWsTips{
        "Bench \xC2\xB7 board only (Ctrl+1)",
        "Scope \xC2\xB7 board + logic analyzer (Ctrl+2)",
        "Video \xC2\xB7 board + VGA monitor (Ctrl+3)"};
    constexpr float kWsPadFull = 12.0f;
    constexpr float kWsPadCompact = 7.0f;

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
    // Speed Selector pill: glyph + widest short label + chevron (110..134 pt).
    {
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        float lbl_w = 0.0f;
        for (const SpeedMode sm : kSpeedMenuOrder) {
            lbl_w = std::max(lbl_w, ImGui::CalcTextSize(speed_mode_short_label(sm)).x);
        }
        ImGui::PopFont();
        const float need = (lbl_w + ui_ctx_.px(12.0f + 14.0f + 7.0f + 7.0f + 8.0f + 12.0f)) / s;
        m.pacing = std::clamp(need, 110.0f, 134.0f);
    }
    m.workspace_full = segmented_width(ui_ctx_, kWsLabels.data(), 3, kWsPadFull) / s;
    m.workspace_compact = segmented_width(ui_ctx_, kWsLabels.data(), 3, kWsPadCompact) / s;
    m.inspector_label = pill_width(ui_ctx_, "Inspector", true) / s;

    // Slow motion counts as non-default speed so a hidden selection badges the ••• button.
    const TopBarPlan plan = plan_top_bar(r.w / s, 1.0f, speed_enabled, pacing_rt || slow_active, m);
    // render_frame keeps resizable windows at least this wide (x ui scale); monotonic so the
    // minimum never flaps as the clock string grows.
    top_bar_min_pt_ = std::max(top_bar_min_pt_, top_bar_min_width(m));

    const float ctrl_h = ui_ctx_.px(32.0f);
    const float ctrl_y = std::round(mid_y - ctrl_h * 0.5f);
    const float gap_sm = ui_ctx_.px(m.tight_gap);
    const float gap_md = ui_ctx_.px(m.item_gap);

    // ---- Left zone: Z emblem + optional wordmark + status chip (+ design chip) ----
    float lx = r.x + ui_ctx_.px(m.edge_pad);
    const float emblem_sz = ui_ctx_.px(m.logo);
    // The design chip (RTL top / profile) is more useful than the decorative wordmark: when both
    // cannot sit left of the centred transport, the wordmark yields (the Z emblem stays).
    const std::string design = design_chip_text();
    std::string design_shown = design;
    if (design_shown.size() > 28u) {
        std::size_t cut = 27u;
        while (cut > 0u && (static_cast<unsigned char>(design_shown[cut]) & 0xC0u) == 0x80u) {
            --cut;
        }
        design_shown = design_shown.substr(0, cut) + "\xE2\x80\xA6";
    }
    float design_chip_w = 0.0f;
    if (!design_shown.empty()) {
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        design_chip_w = std::round(ImGui::CalcTextSize(design_shown.c_str()).x + ui_ctx_.px(7.0f + 9.0f + 6.0f + 10.0f));
        ImGui::PopFont();
    }
    bool draw_wordmark = plan.show_wordmark;
    if (draw_wordmark && design_chip_w > 0.0f) {
        const float status_w = plan.show_status_chip
            ? ui_ctx_.px(12.0f) + status_chip_width(ui_ctx_, plan.status_compact ? status_short : status_full)
            : 0.0f;
        // Where the transport will sit: centred, unless the right zone pushes it left.
        const float ideal_center_x = std::min(
            r.x + (r.w - plan.center_w * s) * 0.5f,
            r.x + r.w - plan.right_w * s - ui_ctx_.px(m.zone_gap) - plan.center_w * s);
        const float need = ui_ctx_.px(10.0f) + design_chip_w + ui_ctx_.px(m.zone_gap) * 0.5f;
        const float base = lx + emblem_sz + status_w;
        if (base + ui_ctx_.px(m.item_gap) + title_sz.x + need > ideal_center_x && base + need <= ideal_center_x) {
            draw_wordmark = false;
        }
    }
    ui::draw_vector_icon(dl, ui::IconId::ChipZ, ImVec2(lx + emblem_sz * 0.5f, mid_y), emblem_sz, ui::to_imu32(t.accent_primary));
    lx += emblem_sz;
    if (draw_wordmark) {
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
        // Speed Selector pill: always laid out (never reflows between Demo and Live); slow motion
        // works in Demo and live PL sessions, 1x RT / Turbo pacing in live PL sessions only.
        const float pw = ui_ctx_.px(m.pacing);
        const ImVec2 sp0(rx, ctrl_y);
        const ImVec2 sp1(rx + pw, ctrl_y + ctrl_h);
        ImGui::SetCursorScreenPos(sp0);
        const bool popup_open = ImGui::IsPopupOpen("##SpeedMenu");
        bool clicked = false;
        if (speed_enabled) {
            clicked = ImGui::InvisibleButton("##TopSpeed", ImVec2(pw, ctrl_h), ImGuiButtonFlags_EnableNav);
        } else {
            ImGui::Dummy(ImVec2(pw, ctrl_h));
        }
        const bool hovered = speed_enabled && ImGui::IsItemHovered();
        const bool held = speed_enabled && ImGui::IsItemActive();
        const bool focus_ring = ui::show_keyboard_focus_ring() && ImGui::IsItemFocused();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ui_ctx_.animate_id(ImGui::GetID("##TopSpeedHover"), hovered || popup_open || focus_ring, 0.14f);
        const float rr = ui_ctx_.px(7.0f);
        ColorRgba fg = t.text_primary;
        if (!speed_enabled) {
            ui::crisp_frame(dl, ui_ctx_, sp0, sp1, ui::to_imu32(t.surface2), ui::to_imu32(t.border_control, 0.55f), rr);
            fg = t.text_muted;
        } else if (slow_active) {
            // Slow motion is a deliberate, visible mode: signal-cyan tint like an active segment.
            ui::crisp_frame(
                dl, ui_ctx_, sp0, sp1, ui::to_imu32(ui::lerp_rgba(t.surface3, t.accent_signal, t.is_dark ? 0.16f : 0.10f)),
                ui::to_imu32(t.accent_signal, 0.85f), rr);
            fg = t.is_dark ? t.text_primary : t.accent_signal;
        } else {
            const ColorRgba bg = held ? t.surface2 : ui::lerp_rgba(t.surface3, t.surface_hover, ht);
            ui::crisp_frame(dl, ui_ctx_, sp0, sp1, ui::to_imu32(bg), ui::to_imu32(t.border_control), rr);
            if (!held) {
                ui::top_bevel(dl, ui_ctx_, sp0, sp1, ui::raised_bevel_col(t), rr);
            }
        }
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, sp0, sp1, rr);
        }
        const float g_sz = ui_ctx_.px(14.0f);
        const ColorRgba glyph_col = !speed_enabled ? t.text_muted
                                    : slow_active   ? t.accent_signal
                                    : (speed_mode == SpeedMode::RealTime1x ? t.accent_primary : t.text_secondary);
        draw_speed_glyph(
            dl, ui_ctx_.snap(ImVec2(sp0.x + ui_ctx_.px(12.0f) + g_sz * 0.5f, mid_y)), g_sz, ui::to_imu32(glyph_col),
            slow_active);
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        const char* sp_lbl = speed_mode_short_label(speed_mode);
        const ImVec2 sp_sz = ImGui::CalcTextSize(sp_lbl);
        dl->AddText(
            ImVec2(ui_ctx_.snap(sp0.x + ui_ctx_.px(12.0f + 7.0f) + g_sz), ui_ctx_.snap(mid_y - sp_sz.y * 0.5f)),
            ui::to_imu32(fg), sp_lbl);
        ImGui::PopFont();
        ui::draw_chevron_down(
            dl, ui_ctx_.snap(ImVec2(sp1.x - ui_ctx_.px(12.0f + 4.0f), mid_y)), ui_ctx_.px(8.0f),
            ui::to_imu32(speed_enabled ? t.text_secondary : t.text_muted));
        if (ImGui::IsItemHovered() && !popup_open && !clicked) {
            ui::studio_tooltip(
                ui_ctx_, speed_enabled ? "Simulation speed \xC2\xB7 slow motion 0.5\xE2\x80\x93" "100 Hz, 1\xC3\x97 real-time or Turbo"
                                       : "Simulation speed applies in Demo and live PL sessions");
        }
        if (clicked) {
            ImGui::OpenPopup("##SpeedMenu");
        }
        ImGui::SetNextWindowPos(ImVec2(sp0.x, sp1.y + ui_ctx_.px(6.0f)), ImGuiCond_Appearing);
        ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(244.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface2, 0.99f));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
        if (ImGui::BeginPopup("##SpeedMenu")) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            ui::section_label(ui_ctx_, "SIM SPEED", false);
            draw_speed_menu_items();
            ImGui::PopFont();
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        rx += pw + gap_md;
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
            plan.overflow_badge ? (slow_active ? "More actions \xC2\xB7 slow-motion clock is active"
                                               : "More actions \xC2\xB7 1\xC3\x97 real-time pacing is active")
                                : "More actions",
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

    // Design chip: the loaded RTL top module (bindings.tsv) or the session profile label. Drawn
    // only when it fits between the status chip and the transport, so the bar never reflows.
    if (design_chip_w > 0.0f) {
        const std::string& shown = design_shown;
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        const ImVec2 dsz = ImGui::CalcTextSize(shown.c_str());
        const float sq = ui_ctx_.px(7.0f);
        const float chip_w = design_chip_w;
        const float chip_h = ui_ctx_.px(22.0f);
        const float x0 = std::round(left_end_x + ui_ctx_.px(10.0f));
        if (x0 + chip_w + ui_ctx_.px(m.zone_gap) * 0.5f <= cx) {
            const bool is_rtl = !rtl_bindings_.top_module().empty();
            const ImVec2 c0(x0, std::round(mid_y - chip_h * 0.5f));
            const ImVec2 c1(x0 + chip_w, c0.y + chip_h);
            ui::crisp_frame(dl, ui_ctx_, c0, c1, ui::to_imu32(t.surface_well), ui::to_imu32(ui::readout_border_col(t)), chip_h * 0.5f);
            const ImVec2 q0(c0.x + ui_ctx_.px(9.0f), mid_y - sq * 0.5f);
            dl->AddRectFilled(ui_ctx_.snap(q0), ui_ctx_.snap(ImVec2(q0.x + sq, q0.y + sq)),
                              ui::to_imu32(is_rtl ? t.accent_signal : t.text_muted), ui_ctx_.px(1.5f));
            dl->AddText(
                ImVec2(ui_ctx_.snap(q0.x + sq + ui_ctx_.px(6.0f)), ui_ctx_.snap(mid_y - dsz.y * 0.5f)),
                ui::to_imu32(t.text_secondary), shown.c_str());
            ImGui::SetCursorScreenPos(c0);
            ImGui::Dummy(ImVec2(chip_w, chip_h));
            if (ImGui::IsItemHovered()) {
                std::string tip;
                if (is_rtl) {
                    tip = "RTL top: " + design + " \xC2\xB7 " + std::to_string(rtl_bindings_.board_pin_count()) +
                          " board pins bound (P cycles pin labels)";
                } else {
                    tip = "Session profile: " + design;
                }
                ui::studio_tooltip(ui_ctx_, tip.c_str());
            }
        }
        ImGui::PopFont();
    }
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
                !board_power_on_ ? bench::d3d::board_power_run_blocked_tooltip()
                                 : (is_running ? "Pause simulation (Space)" : "Run simulation (Space)"),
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
                !board_power_on_ ? bench::d3d::board_power_run_blocked_tooltip()
                                 : (can_step ? "Step one cycle (S)" : "Step is available in PL-only sessions"),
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

        // Clock Heartbeat Dot: flashes signal-cyan on every slow-motion cycle, breathes at a
        // log-scaled rate while running at 1x RT / Turbo, and is static in deterministic runs.
        const float dot_r = ui_ctx_.px(3.0f);
        const ImVec2 dot_c(cp0.x + ui_ctx_.px(12.0f) + dot_r, mid_y);
        ColorRgba dot_col = is_running ? t.accent_live : (can_run ? t.accent_primary : t.text_muted);
        float beat = 0.0f;
        if (!opts_.deterministic) {
            if (slow_active) {
                beat = slow_pulse_t_;
                if (beat > 0.0f) {
                    dot_col = ui::lerp_rgba(dot_col, t.accent_signal, std::min(1.0f, beat * 1.4f));
                }
            } else if (is_running) {
                double hz = 0.0;
                if (opts_.demo_mode) {
                    hz = 1e5; // the demo advances ~1 ms of sim time per wall second
                } else {
                    hz = (pacing_rt || !(std::isfinite(throughput_) && throughput_ > 0.0)) ? 1e8 : throughput_;
                }
                const float rate = std::clamp(0.6f + 0.3f * static_cast<float>(std::log10(std::max(1.0, hz))), 0.6f, 3.5f);
                const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
                heartbeat_phase_ = std::fmod(heartbeat_phase_ + dt * rate, 1.0f);
                const float sv = std::sin(heartbeat_phase_ * 6.2831853f);
                beat = 0.5f * (sv * sv * sv * sv);
            }
        }
        dl->AddCircleFilled(dot_c, dot_r * (1.7f + 1.1f * beat), ui::to_imu32(dot_col, 0.24f + 0.30f * beat), 16);
        dl->AddCircleFilled(dot_c, dot_r * (1.0f + 0.22f * beat), ui::to_imu32(dot_col), 14);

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
            section("SIM SPEED");
            draw_speed_menu_items();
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

void Bench3dApp::draw_speed_menu_items() {
    const ThemeTokens& t = *ui_ctx_.theme;
    const SpeedMode cur = current_speed_mode();
    const bool slow_ok = slow_motion_available();
    const bool pacing_ok = pacing_available();
    for (std::size_t i = 0; i < kSpeedMenuOrder.size(); ++i) {
        const SpeedMode m = kSpeedMenuOrder[i];
        if (i == 4u) {
            ImGui::Separator();
        }
        // RT / Turbo are worker pacing (live PL only); in Demo, Turbo returns to the normal
        // free-running demo clock after slow motion.
        const bool enabled = is_slow_motion(m) ? slow_ok
                           : (m == SpeedMode::MaxSpeed ? (pacing_ok || (opts_.demo_mode && slow_clock_.active()))
                                                       : pacing_ok);
        const bool selected = (m == cur) && (is_slow_motion(m) ? slow_ok : (pacing_ok || opts_.demo_mode));
        if (ImGui::MenuItem(speed_mode_menu_label(m), nullptr, selected, enabled) && !selected) {
            set_speed_mode(m);
        }
    }
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(232.0f));
    if (!slow_ok) {
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Speed control applies in Demo and live PL sessions");
    } else if (!pacing_ok) {
        ImGui::TextColored(ui::to_imvec4(t.text_secondary),
                           "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Turbo returns to normal Demo speed \xC2\xB7 1\xC3\x97 RT needs a live PL simulation");
    } else {
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Space pauses");
    }
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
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

    // No stale hover (and no hover card) under an open popup / palette / help.
    const bool overlay_blocking = palette_open_ || help_open_ || ui::any_popup_open();
    std::optional<PickHit> current_hover;
    if (overlay_blocking) {
        // keep current_hover empty
    } else if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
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
            }
            // OLED / SSD cards are click-to-inspect only: a drag over them still orbits.
        } else if (current_hover && current_hover->kind == PickHit::Kind::Part) {
            if (const PartSpec* part = find_part_by_id(current_hover->id)) {
                if (part->kind == PartKind::TactButton && part->bit_index >= 0) {
                    pressed_interactive_part_ = true;
                    held_3d_button_ = static_cast<unsigned>(part->bit_index);
                    press_button(*held_3d_button_, true, ButtonSource::Pointer3d);
                    if (!opts_.deterministic) {
                        // HighlightBus: 180 ms ring pulse on the matching Deck key / analyzer lane.
                        click_pulse_ = highlight_from_part(part->id);
                        click_pulse_t_ = 0.18f;
                    }
                } else if (part->id == kPartIdPowerSwitch ||
                           (part->kind == PartKind::SlideSwitch && part->interactive)) {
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
            scene_.camera().pan_screen(d.x, d.y, r.h);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
            orbit_drag_active_ = true;
            external_dirty_ = true;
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
            } else if (pressed_hit_->kind == PickHit::Kind::PmodCard) {
                if (pressed_hit_->card_part_id != kPmodCardPartIdAcl) {
                    // OLED / SSD cards: a plain click opens the Inspector Pmod tab.
                    active_right_tab_ = 1;
                    layout_.right_open = true;
                    external_dirty_ = true;
                }
            } else if (pressed_hit_->kind == PickHit::Kind::Part) {
                if (const PartSpec* part = find_part_by_id(pressed_hit_->id)) {
                    if (part->id == kPartIdPowerSwitch) {
                        toggle_board_power();
                        if (!opts_.deterministic) {
                            click_pulse_ = highlight_from_part(part->id);
                            click_pulse_t_ = 0.18f;
                        }
                    } else if (part->kind == PartKind::SlideSwitch && part->interactive && part->bit_index >= 0) {
                        toggle_switch(static_cast<unsigned>(part->bit_index));
                        if (!opts_.deterministic) {
                            click_pulse_ = highlight_from_part(part->id);
                            click_pulse_t_ = 0.18f;
                        }
                    } else if (part->kind == PartKind::OledModule) {
                        active_right_tab_ = 1;
                        layout_.right_open = true;
                        external_dirty_ = true;
                    } else if (part->kind == PartKind::VgaPort) {
                        open_vga_monitor();
                        external_dirty_ = true;
                    } else if (part->kind != PartKind::TactButton && part->kind != PartKind::PcbSlab) {
                        open_inspector_for_part(part->id);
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
            scene_.camera().pan_screen(d.x, d.y, r.h);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
            orbit_drag_active_ = true;
            external_dirty_ = true;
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
        const std::optional<Vec3> pivot = scene_.cursor_pivot(io.MousePos.x, io.MousePos.y, r, safe_r);
        if (pivot.has_value()) {
            const Vec3 pv = *pivot;
            scene_.camera().zoom(io.MouseWheel, &pv, opts_.deterministic);
        } else {
            scene_.camera().zoom(io.MouseWheel, nullptr, opts_.deterministic);
        }
        external_dirty_ = true;
    }

    // Yaw magnet: a finished orbit drag in plan view springs to the nearest cardinal direction.
    if (orbit_drag_active_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        orbit_drag_active_ = false;
        if (!opts_.deterministic) {
            if (scene_.camera().release_orbit()) {
                external_dirty_ = true;
            }
        }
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

void Bench3dApp::open_inspector_for_part(uint32_t part_id) noexcept {
    const PartSpec* part = find_part_by_id(part_id);
    const bool pmod_header = part != nullptr && part->kind == PartKind::PmodHeader2x6 &&
                             part_id >= 28u && part_id <= 31u; // JA..JD
    layout_.right_open = true;
    active_right_tab_ = pmod_header ? 1 : 0;
    external_dirty_ = true;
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
    // Live XDC binding: "SW0 \xC2\xB7 F22 \xC2\xB7 en" (board pin, package ball, student RTL port). The
    // ball then lives in the badge, so the title does not repeat it.
    bool pin_in_badge = false;
    if (!rtl_bindings_.empty()) {
        const RtlPinBinding* rb = nullptr;
        if (part->id >= 1u && part->id <= 8u) {
            rb = rtl_bindings_.switch_bit(static_cast<int>(8u - part->id));
        } else if (part->id >= 9u && part->id <= 16u) {
            rb = rtl_bindings_.led_bit(static_cast<int>(16u - part->id));
        } else if (part->id >= 18u && part->id <= 22u) {
            rb = rtl_bindings_.button_bit(static_cast<int>(part->id - 18u));
        } else if (part->id == 50u) {
            rb = rtl_bindings_.clock();
        }
        if (rb != nullptr) {
            d.badge += " \xC2\xB7 " + rb->ball + " \xC2\xB7 " + rtl_bindings_.bit_label(*rb);
            pin_in_badge = true;
        } else if (part->id >= 28u && part->id <= 31u) {
            const std::size_t n = rtl_bindings_.pmod_bay_count(static_cast<int>(part->id - 28u));
            if (n > 0u) {
                d.status_line = std::to_string(n) + (n == 1u ? " RTL pin bound" : " RTL pins bound");
            }
        }
    }

    auto append_pin = [&](std::string& dst) {
        if (!part->pin_label.empty() && !pin_in_badge) {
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
        } else if (part->id == kPartIdPowerSwitch) {
            d.title = "Power Switch \xC2\xB7 SW8 \xC2\xB7 ";
            d.title += board_power_on_ ? "ON" : "OFF";
            d.hint = board_power_on_ ? "Click to power off" : "Click to power on";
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
        if (part->id == 25u) {
            d.hint = "Click to reconfigure PL";
        } else if (part->id == 26u) {
            d.hint = "Click to reset board";
        } else if ((part->id == 23u || part->id == 24u) && !opts_.demo_mode) {
            d.hint = "PS MIO ARM/PS mode only (not wired to PL)";
        } else if (part->id == 23u || part->id == 24u) {
            d.hint = "Hold to press \xC2\xB7 PS MIO (not wired to PL)";
        }
        break;
    case PartKind::OledModule:
        d.title = "128x32 OLED \xC2\xB7 SPI Display";
        d.hint = "Click to open Pmod OLED";
        break;
    case PartKind::VgaPort:
        d.title = "DE-15 VGA \xC2\xB7 12-bit 4:4:4";
        if (!board_power_on_) {
            d.status_line = "NO SIGNAL";
        } else if (opts_.demo_mode) {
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
        d.hint = (part->id >= 28u && part->id <= 31u) ? "Click for Pmod tab \xC2\xB7 hover pins"
                                                      : "Hover individual pins";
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
    const bench::d3d::HudRegionAllocator& hud_alloc,
    const ImVec2& cursor_px,
    std::optional<ArRect>* card_bounds_out) {
    if (!frame.hovered.has_value() || hud_dl_ == nullptr) {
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

    // The card goes into the free space left by the fixed HUD elements (dock, toast, hint chip,
    // telemetry...), never over the cursor or the anchor dot.
    const std::optional<bench::d3d::HudRect> placed = hud_alloc.place_card(
        card_w, card_h, {ax, ay}, {cursor_px.x, cursor_px.y}, ui_ctx_.px(44.0f));
    if (!placed.has_value()) {
        return;
    }
    const ImVec2 anchor_pt(ax, ay);
    const ImVec2 cp0(std::round(placed->x0), std::round(placed->y0));
    const ImVec2 cp1(std::round(placed->x0 + card_w), std::round(placed->y0 + card_h));
    if (card_bounds_out != nullptr) {
        *card_bounds_out = ArRect{cp0.x, cp0.y, cp1.x, cp1.y};
    }
    const bool card_right = (cp0.x + cp1.x) * 0.5f >= ax;
    const float dir_x = card_right ? 1.0f : -1.0f;
    const float dir_y = ((cp0.y + cp1.y) * 0.5f < ay) ? -1.0f : 1.0f;
    const ImVec2 attach_pt(
        card_right ? cp0.x : cp1.x,
        std::clamp(ay + dir_y * elbow_dy, cp0.y + ui_ctx_.px(8.0f), cp1.y - ui_ctx_.px(8.0f)));
    const float reach = std::max(0.0f, std::abs(attach_pt.x - ax));
    const ImVec2 elbow_pt(ax + dir_x * std::min(elbow_dx, reach), attach_pt.y);
    hover_card_visible_ = true;

    ImDrawList* fg = hud_dl_;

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

    // The window is the dock's exact interactive bounds (+1 px for the border AA); the soft
    // shadow lives in the HUD window so no invisible padding ever steals clicks.
    const float shadow_pad = ui_ctx_.px(1.0f);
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
        hud_dl_ != nullptr ? hud_dl_ : pdl, p0, p1, dock_r,
        t.shadow_color.with_alpha(t.shadow_color.a * shadow_mul), ui_ctx_.px(12.0f), ui_ctx_.px(3.0f));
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
    const float shadow_pad = ui_ctx_.px(1.0f);
    ui::draw_soft_shadow(
        hud_dl_ != nullptr ? hud_dl_ : ImGui::GetBackgroundDrawList(), pos, ImVec2(pos.x + w, pos.y + h),
        ui_ctx_.px(7.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
    ImGui::SetNextWindowPos(ImVec2(pos.x - shadow_pad, pos.y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(w + shadow_pad * 2.0f, h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##LaunchVisibilityChip", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);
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

void Bench3dApp::draw_viewport_overlays(
    const Rect& vp_r,
    const Rect& safe_r,
    const SceneFrame& frame,
    const SceneInput& sin,
    const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (safe_r.w < ui_ctx_.px(120.0f) || safe_r.h < ui_ctx_.px(80.0f)) {
        return;
    }

    // ---- 0. The single viewport HUD window (z-order contract L2, see hud_layout.hpp) ----
    // One NoInputs window right after "##Viewport3D", clipped to the viewport: the hover card,
    // selection badge, hint chip, telemetry, toast and rim pulse all draw into it, so popups,
    // menus and tooltips (separate windows) always paint above them.
    hover_card_visible_ = false;
    ImGui::SetNextWindowPos(ImVec2(vp_r.x, vp_r.y));
    ImGui::SetNextWindowSize(ImVec2(vp_r.w, vp_r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin(
        "##ViewportHUD", nullptr,
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings);
    hud_dl_ = ImGui::GetWindowDrawList();
    // The window is closed at once (so the interactive dock / strip windows are never nested in
    // it); its draw list stays valid for the whole frame and keeps the L2 position in the
    // window order, directly above "##Viewport3D".
    ImGui::End();
    ImGui::PopStyleVar(2);

    // ---- 1. Bottom-left Camera Dock: [Hero|Top|I/O|Pmod|Ports] | [Fit] [Ortho] ----
    float dock_right_x = safe_r.x;
    const float dock_y = draw_camera_dock(safe_r, io, dock_right_x);
    // HUD exclusion rects for the AR pin labels (and the reserved rects of the hover-card placer).
    std::vector<ArRect> ar_hud;

    // ---- 1a. Launch visibility acknowledgement chip (launcher sessions only) ----
    draw_launch_visibility_chip(safe_r);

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
            ar_hud.push_back({bp0.x, bp0.y, bp1.x, bp1.y});
            ImDrawList* fg = hud_dl_;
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
            ar_hud.push_back({hp0.x, hp0.y, hp1.x, hp1.y});
            ImDrawList* fg = hud_dl_;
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
            ar_hud.push_back({tp0.x, tp0.y, tp1.x, tp1.y});
            ImDrawList* fg = hud_dl_;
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
        ar_hud.push_back({tp0.x, tp0.y, tp1.x, tp1.y});

        ImDrawList* fg = hud_dl_;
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

    // ---- 1b. 3D projected leader-line hardware callout: placed last into the free HUD space ----
    // Suppressed while any popup / palette / help is open (the card would float over it) and the
    // hover stays valid for --hover-part captures when nothing is open.
    {
        const bool blocked = palette_open_ || help_open_ || ui::any_popup_open();
        bench::d3d::HudRegionAllocator hud_alloc(
            bench::d3d::HudRect::from_size(safe_r.x, safe_r.y, safe_r.w, safe_r.h), ui_ctx_.px(10.0f));
        hud_alloc.reserve(bench::d3d::HudRect{
            safe_r.x, dock_y - ui_ctx_.px(8.0f), dock_right_x + ui_ctx_.px(8.0f), safe_r.y + safe_r.h});
        for (const ArRect& h : ar_hud) {
            hud_alloc.reserve(bench::d3d::HudRect{h.x0 - ui_ctx_.px(6.0f), h.y0 - ui_ctx_.px(6.0f), h.x1 + ui_ctx_.px(6.0f), h.y1 + ui_ctx_.px(6.0f)});
        }
        for (const char* nm : {"##QuickStartStrip", "##LaunchVisibilityChip"}) {
            if (const ImGuiWindow* w = ImGui::FindWindowByName(nm); w != nullptr && w->Active && !w->Hidden) {
                hud_alloc.reserve(bench::d3d::HudRect::from_size(w->Pos.x, w->Pos.y, w->Size.x, w->Size.y));
            }
        }
        std::optional<ArRect> hover_card_bounds;
        if (!blocked) {
            draw_hover_leader_callout(vp_r, safe_r, frame, hud_alloc, io.MousePos, &hover_card_bounds);
        }
        if (hover_card_bounds.has_value()) {
            ar_hud.push_back(*hover_card_bounds);
        }
    }

    // ---- 5. AR pin labels (P): drawn into the 3D viewport window, beneath every HUD element ----
    if (ar_pin_mode_ != ArPinMode::Off && !help_open_ && !palette_open_) {
        const ArRect safe_ar{safe_r.x, safe_r.y, safe_r.x + safe_r.w, safe_r.y + safe_r.h};
        for (ImGuiWindow* w : GImGui->Windows) {
            if (w == nullptr || !(w->Active || w->WasActive) || w->Hidden ||
                (w->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip)) != 0) {
                continue;
            }
            const std::string_view nm(w->Name != nullptr ? w->Name : "");
            if (nm == "##Viewport3D" || nm == "##ViewportHUD" || nm.starts_with("Debug##") || (!help_open_ && nm == "##HelpOverlay")) {
                continue;
            }
            const ArRect wr{w->Pos.x, w->Pos.y, w->Pos.x + w->Size.x, w->Pos.y + w->Size.y};
            if (wr.overlaps(safe_ar)) {
                ar_hud.push_back(wr);
            }
        }
        draw_ar_pin_layer(vp_r, safe_r, frame, sin, ar_hud);
    }

    hud_dl_ = nullptr;
}

void Bench3dApp::draw_ar_pin_layer(
    const Rect& vp_r,
    const Rect& safe_r,
    const SceneFrame& frame,
    const SceneInput& sin,
    const std::vector<ArRect>& hud) {
    ImGuiWindow* vw = ImGui::FindWindowByName("##Viewport3D");
    if (vw == nullptr || vw->DrawList == nullptr) {
        return;
    }
    ImDrawList* dl = vw->DrawList;
    const ThemeTokens& t = *ui_ctx_.theme;
    const bool all_mode = ar_pin_mode_ == ArPinMode::All;
    const std::vector<ArBusRun> runs = infer_ar_bus_runs(rtl_bindings_.pin_bits(all_mode));
    if (runs.empty()) {
        return;
    }
    const HighlightTarget focus = active_highlight();
    static constexpr std::array<const char*, 5> kBtnNames{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
    static constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};

    struct Item {
        ArBusRun run;
        std::string primary;
        std::string secondary;
        ImVec2 a_lo{};
        ImVec2 a_hi{};
        bool high{false};
        bool is_x{false};
        bool is_z{false};
        bool neutral_dot{false};
        HighlightTarget target{};
    };
    std::vector<Item> items;
    std::vector<ArLabelRequest> reqs;
    items.reserve(runs.size());
    reqs.reserve(runs.size());

    ImFont* f_primary = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    const float fpx = ui_ctx_.font_px(12);
    const float pad_x = ui_ctx_.px(8.0f);
    const float dot_d = ui_ctx_.px(5.0f);
    const float dot_gap = ui_ctx_.px(5.0f);
    const float pill_h = ui_ctx_.px(20.0f);

    auto merge = [](HighlightTarget a, const HighlightTarget& b) {
        if (!a.valid()) {
            return b;
        }
        a.part_min = std::min(a.part_min, b.part_min);
        a.part_max = std::max(a.part_max, b.part_max);
        a.net_min = std::min(a.net_min, b.net_min);
        a.net_max = std::max(a.net_max, b.net_max);
        a.sw_mask = static_cast<uint8_t>(a.sw_mask | b.sw_mask);
        a.led_mask = static_cast<uint8_t>(a.led_mask | b.led_mask);
        a.btn_mask = static_cast<uint8_t>(a.btn_mask | b.btn_mask);
        a.pmod_mask = static_cast<uint8_t>(a.pmod_mask | b.pmod_mask);
        return a;
    };

    for (const ArBusRun& run : runs) {
        if (items.size() >= 32u) {
            break;
        }
        const uint32_t part_lo = ar_part_for(run.group, run.pos_lo);
        const uint32_t part_hi = ar_part_for(run.group, run.pos_hi);
        const auto alo = project_part_top(frame, vp_r, part_lo);
        const auto ahi = project_part_top(frame, vp_r, part_hi);
        if (!alo.has_value() || !ahi.has_value()) {
            continue;
        }
        Item it{};
        it.run = run;
        it.a_lo = alo->pos;
        it.a_hi = ahi->pos;
        it.primary = run.label;
        const bool bound = !run.port.empty();
        switch (run.group) {
        case ArPinGroup::Switch:
        case ArPinGroup::Led: {
            const bool sw = run.group == ArPinGroup::Switch;
            const uint8_t vals = sw ? sin.switches_val : sin.leds_val;
            const uint8_t xm = sw ? sin.switches_x : sin.leds_x;
            const uint8_t zm = sw ? sin.switches_z : sin.leds_z;
            for (int p = run.pos_lo; p <= run.pos_hi; ++p) {
                const bool bx = ((xm >> p) & 1u) != 0u;
                const bool bz = ((zm >> p) & 1u) != 0u;
                it.is_x = it.is_x || bx;
                it.is_z = it.is_z || bz;
                it.high = it.high || (!bx && !bz && ((vals >> p) & 1u) != 0u);
                it.target = merge(it.target, sw ? highlight_from_deck_sw(p, HighlightSource::ArLabel)
                                                : highlight_from_deck_led(p, HighlightSource::ArLabel));
            }
            const char* pfx = sw ? "SW" : "LD";
            if (bound && run.count == 1) {
                it.secondary = std::string(pfx) + std::to_string(run.pos_lo) + " " +
                               zedboard_ball_for(run.group, run.pos_lo);
            } else if (bound) {
                // Live bus value in port-bit order ("LD5\xE2\x80\x93LD0 \xC2\xB7 0x2A", preserving X/Z nibbles).
                uint32_t v = 0u;
                uint32_t vx = 0u;
                uint32_t vz = 0u;
                for (int p = run.pos_lo; p <= run.pos_hi; ++p) {
                    const RtlPinBinding* b = sw ? rtl_bindings_.switch_bit(p) : rtl_bindings_.led_bit(p);
                    if (b != nullptr && b->port_bit >= run.bit_lo && b->port_bit - run.bit_lo < 31) {
                        const uint32_t bm = 1u << static_cast<unsigned>(b->port_bit - run.bit_lo);
                        if (((xm >> p) & 1u) != 0u) {
                            vx |= bm;
                        } else if (((zm >> p) & 1u) != 0u) {
                            vz |= bm;
                        } else if (((vals >> p) & 1u) != 0u) {
                            v |= bm;
                        }
                    }
                }
                static constexpr char kHex[] = "0123456789ABCDEF";
                const int digits = std::clamp((run.count + 3) / 4, 1, 2); // SW / LD buses are <= 8 bits
                std::string hex_str = " \xC2\xB7 0x";
                for (int nib = digits - 1; nib >= 0; --nib) {
                    const unsigned shift = static_cast<unsigned>(nib) * 4u;
                    const uint32_t nmask = 0xFu << shift;
                    if ((vx & nmask) != 0u) {
                        hex_str.push_back('X');
                    } else if ((vz & nmask) != 0u) {
                        hex_str.push_back('Z');
                    } else {
                        hex_str.push_back(kHex[(v >> shift) & 0xFu]);
                    }
                }
                it.secondary = std::string(pfx) + std::to_string(run.pos_hi) + "\xE2\x80\x93" + pfx +
                               std::to_string(run.pos_lo) + hex_str;
            }
            break;
        }
        case ArPinGroup::Button:
            it.high = ((sin.buttons_val >> run.pos_lo) & 1u) != 0u;
            it.target = highlight_from_deck_btn(run.pos_lo, HighlightSource::ArLabel);
            if (bound && run.pos_lo >= 0 && run.pos_lo < 5) {
                it.secondary = std::string(kBtnNames[static_cast<std::size_t>(run.pos_lo)]) + " " +
                               zedboard_ball_for(run.group, run.pos_lo);
            }
            break;
        case ArPinGroup::Pmod:
            it.neutral_dot = true;
            it.target = highlight_from_deck_pmod(run.pos_lo, HighlightSource::ArLabel);
            if (run.pos_lo >= 0 && run.pos_lo < 4) {
                it.secondary = bound ? std::string(kBayNames[static_cast<std::size_t>(run.pos_lo)]) : std::string("Pmod");
            }
            break;
        case ArPinGroup::Vga:
            it.target = highlight_from_part(kHlPartVga, HighlightSource::ArLabel);
            if (bound) {
                it.secondary = "J10";
            }
            break;
        case ArPinGroup::Clock:
            it.high = true;
            it.target = highlight_from_part(kHlPartZynq, HighlightSource::ArLabel);
            it.secondary = "Y9 100 MHz";
            break;
        }

        ImGui::PushFont(f_primary, fpx);
        const float w1 = ImGui::CalcTextSize(it.primary.c_str()).x;
        ImGui::PopFont();
        float w2 = 0.0f;
        if (!it.secondary.empty()) {
            ImGui::PushFont(fonts_.sans, fpx);
            w2 = ImGui::CalcTextSize((" \xC2\xB7 " + it.secondary).c_str()).x;
            ImGui::PopFont();
        }
        ArLabelRequest q{};
        q.id = static_cast<uint32_t>(items.size());
        q.w = std::round(pad_x * 2.0f + dot_d + dot_gap + w1 + w2);
        q.h = pill_h;
        if (run.is_bus()) {
            q.is_bus = true;
            q.span_x0 = std::min(it.a_lo.x, it.a_hi.x);
            q.span_x1 = std::max(it.a_lo.x, it.a_hi.x);
            q.span_y0 = std::min(it.a_lo.y, it.a_hi.y);
            q.span_y1 = std::max(it.a_lo.y, it.a_hi.y);
            q.ax = (it.a_lo.x + it.a_hi.x) * 0.5f;
            q.ay = (it.a_lo.y + it.a_hi.y) * 0.5f;
        } else {
            q.ax = q.span_x0 = q.span_x1 = it.a_lo.x;
            q.ay = it.a_lo.y;
        }
        switch (run.group) {
        case ArPinGroup::Switch: q.prefer = ArSide::Below; break;
        case ArPinGroup::Led: q.prefer = ArSide::Above; break;
        case ArPinGroup::Button: {
            static constexpr std::array<ArSide, 5> kDpad{ArSide::Left, ArSide::Below, ArSide::Left, ArSide::Right, ArSide::Above};
            q.prefer = (run.pos_lo >= 0 && run.pos_lo < 5) ? kDpad[static_cast<std::size_t>(run.pos_lo)] : ArSide::Above;
            break;
        }
        case ArPinGroup::Pmod: q.prefer = ArSide::Right; break;
        case ArPinGroup::Vga:
        case ArPinGroup::Clock: q.prefer = ArSide::Above; break;
        }
        q.priority = bound ? 0 : 1;
        reqs.push_back(q);
        items.push_back(std::move(it));
    }
    if (reqs.empty()) {
        return;
    }

    const ArRect safe{safe_r.x + ui_ctx_.px(8.0f), safe_r.y + ui_ctx_.px(8.0f),
                      safe_r.x + safe_r.w - ui_ctx_.px(8.0f), safe_r.y + safe_r.h - ui_ctx_.px(8.0f)};
    ArLayoutParams params{};
    params.gap = ui_ctx_.px(12.0f);
    params.step = ui_ctx_.px(5.0f);
    params.margin = ui_ctx_.px(4.0f);
    params.anchor_r = ui_ctx_.px(4.0f);
    params.bracket_h = ui_ctx_.px(10.0f);
    const std::vector<ArLabelPlacement> placed = solve_ar_labels(reqs, safe, hud, params);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool vp_hovered = GImGui->HoveredWindow == vw;
    const float hair = std::max(1.0f, ui_ctx_.stroke(1.0f));
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const ArLabelPlacement& pl = placed[i];
        if (!pl.visible) {
            continue;
        }
        const Item& it = items[i];
        const ArLabelRequest& q = reqs[i];
        const ImVec2 p0(ui_ctx_.snap(pl.rect.x0), ui_ctx_.snap(pl.rect.y0));
        const ImVec2 p1(ui_ctx_.snap(pl.rect.x1), ui_ctx_.snap(pl.rect.y1));
        const bool hovered = vp_hovered && mouse.x >= p0.x && mouse.x <= p1.x && mouse.y >= p0.y && mouse.y <= p1.y;
        if (hovered) {
            ar_hover_next_ = it.target;
        }
        const bool lit = hovered || (focus.valid() && focus.source != HighlightSource::ArLabel &&
                                     focus.has_parts() && it.target.has_parts() &&
                                     focus.part_min <= it.target.part_max && it.target.part_min <= focus.part_max);
        const bool active_out = it.run.output && it.high;
        const ColorRgba accent = (active_out || lit) ? t.accent_signal
                               : (it.run.port.empty() ? t.text_muted : t.text_secondary);
        const ImU32 line_col = ui::to_imu32(accent, (active_out || lit) ? 0.95f : 0.70f);

        // Bus bracket (between the end anchors, offset towards the pill) or the pin anchor dot.
        // Every stroke gets a glass underlay so it stays legible over the busy PCB silkscreen.
        const ImU32 under_col = ui::to_imu32(t.hud_glass, 0.78f);
        auto stroke = [&](ImVec2 a, ImVec2 b, float w) {
            dl->AddLine(a, b, under_col, w + ui_ctx_.px(2.0f));
            dl->AddLine(a, b, line_col, w);
        };
        ImVec2 target(q.ax, q.ay);
        if (q.is_bus) {
            const bool above = pl.side == ArSide::Above || (pl.side != ArSide::Below && pl.rect.y1 <= q.ay);
            const float off = ui_ctx_.px(8.0f) * (above ? -1.0f : 1.0f);
            const ImVec2 b0(it.a_lo.x, it.a_lo.y + off);
            const ImVec2 b1(it.a_hi.x, it.a_hi.y + off);
            target = ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f);
            stroke(ImVec2(pl.attach_x, pl.attach_y), target, hair * 1.25f);
            stroke(b0, b1, ui_ctx_.px(2.0f));
            stroke(b0, ImVec2(it.a_lo.x, it.a_lo.y + off * 0.25f), ui_ctx_.px(1.5f));
            stroke(b1, ImVec2(it.a_hi.x, it.a_hi.y + off * 0.25f), ui_ctx_.px(1.5f));
        } else {
            stroke(ImVec2(pl.attach_x, pl.attach_y), target, hair * 1.25f);
            dl->AddCircleFilled(target, ui_ctx_.px(3.6f), under_col, 12);
            dl->AddCircleFilled(target, ui_ctx_.px(2.2f), line_col, 12);
        }

        // Pill: glass body, theme border (signal cyan when active / cross-highlighted).
        const float rr = pill_h * 0.5f;
        ui::draw_soft_shadow(dl, p0, p1, rr, t.shadow_color.with_alpha(t.shadow_color.a * 0.6f), ui_ctx_.px(5.0f), ui_ctx_.px(1.0f));
        ui::crisp_frame(
            dl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass, 0.94f),
            ui::to_imu32((lit || active_out) ? t.accent_signal : t.border, lit ? 1.0f : 0.9f), rr, lit ? 1.5f : 1.0f);
        const ImVec2 dc(p0.x + pad_x + dot_d * 0.5f, (p0.y + p1.y) * 0.5f);
        if (it.neutral_dot) {
            dl->AddCircleFilled(dc, dot_d * 0.36f, ui::to_imu32(t.text_secondary), 12);
        } else if (it.is_x) {
            dl->AddCircleFilled(dc, dot_d * 0.5f, ui::to_imu32(t.accent_primary), 12);
        } else if (it.is_z) {
            dl->AddCircleFilled(dc, dot_d * 0.5f, ui::to_imu32(ColorRgba::from_hex_string("#4EA8FF")), 12);
        } else if (it.high) {
            dl->AddCircleFilled(dc, dot_d * 0.5f, ui::to_imu32(it.run.output ? t.accent_signal : t.accent_live), 12);
        } else {
            dl->AddCircle(dc, dot_d * 0.5f - hair * 0.5f, ui::to_imu32(t.text_muted), 12, hair);
        }
        float tx = p0.x + pad_x + dot_d + dot_gap;
        ImGui::PushFont(f_primary, fpx);
        const ImVec2 psz = ImGui::CalcTextSize(it.primary.c_str());
        dl->AddText(ImVec2(ui_ctx_.snap(tx), ui_ctx_.snap(dc.y - psz.y * 0.5f)),
                    ui::to_imu32(it.run.port.empty() ? t.text_secondary : t.text_primary), it.primary.c_str());
        ImGui::PopFont();
        tx += psz.x;
        if (!it.secondary.empty()) {
            const std::string sec = " \xC2\xB7 " + it.secondary;
            ImGui::PushFont(fonts_.sans, fpx);
            const ImVec2 ssz = ImGui::CalcTextSize(sec.c_str());
            dl->AddText(ImVec2(ui_ctx_.snap(tx), ui_ctx_.snap(dc.y - ssz.y * 0.5f)), ui::to_imu32(t.text_secondary),
                        sec.c_str());
            ImGui::PopFont();
        }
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
            HelpRow{{"Middle-drag", nullptr}, "Pan camera"},
            HelpRow{{"Right-drag", nullptr}, "Orbit camera"},
            HelpRow{{"Scroll", nullptr}, "Zoom toward the cursor"},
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

    const float shadow_pad = ui_ctx_.px(1.0f);
    ui::draw_soft_shadow(
        hud_dl_ != nullptr ? hud_dl_ : ImGui::GetBackgroundDrawList(), p0, p1, h * 0.5f, t.shadow_color,
        ui_ctx_.px(10.0f), ui_ctx_.px(2.0f));
    ImGui::SetNextWindowPos(ImVec2(p0.x - shadow_pad, p0.y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(w + shadow_pad * 2.0f, h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##QuickStartStrip", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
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
    ImDrawList* fg = hud_dl_;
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
