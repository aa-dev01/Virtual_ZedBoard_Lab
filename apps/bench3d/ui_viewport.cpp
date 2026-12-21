#include "app.hpp"
#include "bench/3d/scope_truth.hpp"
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

// Width of a ui::pill_button() measured in its widest (semibold) face so the control never
// reflows when it toggles between resting and active styling.
float pill_width(ui::StudioUiContext& ctx, const char* label, bool has_icon) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    const float tw = ImGui::CalcTextSize(label).x;
    ImGui::PopFont();
    return ctx.px(12.0f) * 2.0f + (has_icon ? ctx.px(20.0f) : 0.0f) + tw;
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

bool equals_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// True when `needle` already appears in `hay` (case-insensitive) as a whole token -- bounded by
// non-alphanumeric characters -- so "SW8" is found in "Power Switch \xC2\xB7 SW8 \xC2\xB7 ON" but "ON" is not
// found inside "Button". An empty needle counts as contained (nothing to show).
bool contains_token_ci(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    auto alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    if (hay.size() < needle.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool match = true;
        for (std::size_t k = 0; k < needle.size(); ++k) {
            if (lower(hay[i + k]) != lower(needle[k])) {
                match = false;
                break;
            }
        }
        if (!match) {
            continue;
        }
        const bool left_ok = i == 0u || !alnum(hay[i - 1]) || !alnum(needle.front());
        const std::size_t end = i + needle.size();
        const bool right_ok = end == hay.size() || !alnum(hay[end]) || !alnum(needle.back());
        if (left_ok && right_ok) {
            return true;
        }
    }
    return false;
}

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

    // Flat `chrome` fill + ONE 1 px bottom hairline (no drop shadow, no double separation).
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome));
    ImGui::Begin(
        "##TopBar", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float mid_y = r.y + r.h * 0.5f;
    const float hl = ui_ctx_.stroke(1.0f);
    const float bar_bottom = ui_ctx_.snap(r.y + r.h);
    dl->AddRectFilled(ImVec2(r.x, bar_bottom - hl), ImVec2(r.x + r.w, bar_bottom), ui::to_imu32(composite_over(t.hairline, t.chrome)));

    // ---- Session state (truthful: status text, Run/Pause and clock always agree) ----
    const bool slow_active = slow_clock_.active();
    const bool slow_run = slow_active && slow_running_;
    const char* status_label = "Paused";
    ColorRgba status_col = t.text_tertiary; // Paused is neutral grey, never amber
    bool status_semantic = false;
    if (!board_power_on_) {
        status_label = "Powered off";
        status_col = t.fault;
        status_semantic = true;
    } else if (opts_.demo_mode) {
        if (demo_running_ || slow_run) {
            status_label = "Running";
            status_col = t.live;
            status_semantic = true;
        }
    } else if (!client_) {
        status_label = "Offline";
        status_col = t.fault;
        status_semantic = true;
    } else if (!has_snapshot_) {
        status_label = "Syncing";
    } else if (snapshot_.state == State::paused && slow_run && slow_motion_available()) {
        status_label = "Running"; // client-driven slow-motion clock
        status_col = t.live;
        status_semantic = true;
    } else if (snapshot_.state == State::paused) {
        status_label = "Paused";
    } else if (snapshot_.state == State::faulted) {
        status_label = "Faulted";
        status_col = t.fault;
        status_semantic = true;
    } else if (snapshot_.state == State::exited) {
        status_label = "Exited";
    } else {
        status_label = "Running";
        status_col = t.live;
        status_semantic = true;
    }

    // Persistent session source: Demo, PL (worker in PL mode), ARM (PS / Arm session), Offline.
    const SessionSource session_src = opts_.demo_mode ? SessionSource::Demo
        : (!client_ ? SessionSource::Offline
                    : ((has_snapshot_ && snapshot_.mode != 0u) ? SessionSource::Arm : SessionSource::Pl));

    const bool is_running = board_power_on_ &&
        (opts_.demo_mode ? (demo_running_ || slow_run)
                         : (live() && (snapshot_.state == State::running ||
                                       (slow_run && slow_motion_available()))));
    const bool can_run = board_power_on_ && (opts_.demo_mode || live());
    const bool can_step = board_power_on_ && (opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u));
    const bool can_reset = opts_.demo_mode || static_cast<bool>(client_);
    const bool pacing_rt = (pacing_mode_ == ipc::SimPacingMode::RealTime1x);
    const bool speed_enabled = pacing_available() || slow_motion_available();
    const SpeedMode speed_mode = current_speed_mode();

    const char* kc_run = shortcut_keycap(ShortcutAction::RunPause);
    const char* kc_step = shortcut_keycap(ShortcutAction::Step);
    const char* kc_reset = shortcut_keycap(ShortcutAction::Reset);
    const char* kc_palette = shortcut_keycap(ShortcutAction::CommandPalette);
    const char* kc_inspector = shortcut_keycap(ShortcutAction::ToggleInspector);
    const char* kc_help = shortcut_keycap(ShortcutAction::Help);

    // Sim clock readout: "64.000 µs  6,400 cyc" (PL FCLK0 cycles at 100 MHz).
    const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
    const std::string time_str = format_clock_ps(clk_ps);
    const std::string cyc_str = group_thousands(clk_ps / kPlClockPeriodPs) + " cycles";
    ImFont* clk_font = fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono;
    ImFont* sans = fonts_.sans;
    ImFont* semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(clk_font, ui_ctx_.font_px(17));
    const ImVec2 time_sz = ImGui::CalcTextSize(time_str.c_str());
    ImGui::PopFont();
    ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(13));
    const ImVec2 cyc_sz = ImGui::CalcTextSize(cyc_str.c_str());
    ImGui::PopFont();
    const float hb_slot = ui_ctx_.px(14.0f); // heartbeat dot + gap before the numerals

    const std::string design = design_chip_text();
    const std::string project_label = project_button_label();

    // ---- Measured metrics (logical points) -> deterministic plan ----
    static constexpr std::array<const char*, 3> kWsLabels{"Bench", "Scope", "Video"};
    static constexpr std::array<const char*, 3> kWsTips{
        "Bench \xC2\xB7 board only", "Scope \xC2\xB7 board + logic analyzer", "Video \xC2\xB7 board + VGA monitor"};
    const std::array<const char*, 3> kWsKeys{
        shortcut_keycap(ShortcutAction::WorkspaceBench), shortcut_keycap(ShortcutAction::WorkspaceScope),
        shortcut_keycap(ShortcutAction::WorkspaceVideo)};
    static constexpr std::array<const char*, 8> kStatusLabels{
        "Running", "Paused", "Powered off", "Offline", "Syncing", "Faulted", "Exited", "Paused"};
    constexpr float kTabPadFull = 12.0f;
    constexpr float kTabPadCompact = 6.0f;
    const char* wordmark = "Virtual ZedBoard";
    ImGui::PushFont(semi, ui_ctx_.font_px(15));
    const ImVec2 wordmark_sz = ImGui::CalcTextSize(wordmark);
    ImGui::PopFont();

    TopBarMetrics m{};
    m.wordmark = wordmark_sz.x / s;
    m.tabs = ui::nav_tabs_width(ui_ctx_, kWsLabels.data(), 3, kTabPadFull) / s;
    m.tabs_compact = ui::nav_tabs_width(ui_ctx_, kWsLabels.data(), 3, kTabPadCompact) / s;
    m.run = std::max(ui::ghost_button_width(ui_ctx_, ui::IconId::Pause, "Pause", 76.0f),
                     ui::ghost_button_width(ui_ctx_, ui::IconId::Play, "Run", 76.0f)) / s;
    m.clock = std::max(84.0f, (hb_slot + time_sz.x) / s);
    m.cycles = std::max(64.0f, cyc_sz.x / s);
    {
        ImGui::PushFont(sans, ui_ctx_.font_px(13));
        float lbl_w = 0.0f;
        for (const SpeedMode sm : kSpeedMenuOrder) {
            lbl_w = std::max(lbl_w, ImGui::CalcTextSize(speed_mode_short_label(sm)).x);
        }
        float status_w = 0.0f;
        for (const char* lbl : kStatusLabels) {
            status_w = std::max(status_w, ImGui::CalcTextSize(lbl).x);
        }
        float source_w = 0.0f;
        for (const SessionSource src : {SessionSource::Demo, SessionSource::Pl, SessionSource::Arm, SessionSource::Offline}) {
            const std::string_view lbl = session_source_label(src);
            source_w = std::max(source_w, ImGui::CalcTextSize(lbl.data(), lbl.data() + lbl.size()).x);
        }
        const float sep_w = ImGui::CalcTextSize(" \xC2\xB7 ").x;
        ImGui::PopFont();
        m.speed = std::max(70.0f, (lbl_w + ui_ctx_.px(6.0f + 8.0f + 8.0f)) / s);
        const float dot_w = ui_ctx_.px(6.0f + 7.0f);
        m.status_source = (source_w + dot_w) / s;
        m.status_short = (source_w + sep_w + status_w + dot_w) / s;
    }
    m.project = ui::ghost_button_width(ui_ctx_, ui::IconId::Folder, project_label.c_str(), 0.0f) / s;

    const TopBarPlan plan = plan_top_bar(r.w / s, 1.0f, m);
    // render_frame keeps resizable windows at least this wide (x ui scale); monotonic so the
    // minimum never flaps as the clock string grows.
    top_bar_min_pt_ = std::max(top_bar_min_pt_, top_bar_min_width(m));

    const float ctrl_h = ui_ctx_.px(32.0f);
    const float ctrl_y = std::round(mid_y - ctrl_h * 0.5f);
    const float icon_gap = ui_ctx_.px(m.icon_gap);

    // ---- Left zone: monochrome Z mark (+ wordmark) + Bench | Scope | Video nav tabs ----
    float lx = r.x + ui_ctx_.px(plan.edge_pad);
    const float mark_sz = ui_ctx_.px(m.mark);
    ui::draw_vector_icon(dl, ui::IconId::ChipZ, ui_ctx_.snap(ImVec2(lx + mark_sz * 0.5f, mid_y)), mark_sz, ui::to_imu32(t.text_primary));
    lx += mark_sz;
    if (plan.show_wordmark) {
        lx += ui_ctx_.px(m.wordmark_gap);
        ImGui::PushFont(semi, ui_ctx_.font_px(15));
        dl->AddText(ui_ctx_.snap(ImVec2(lx, mid_y - wordmark_sz.y * 0.5f)), ui::to_imu32(t.text_primary), wordmark);
        ImGui::PopFont();
        lx += wordmark_sz.x;
    }
    lx += ui_ctx_.px(m.mark_gap);
    {
        ImGui::SetCursorScreenPos(ImVec2(lx, r.y));
        const int wclk = ui::nav_tabs(
            ui_ctx_, "##TopWorkspace", kWsLabels.data(), 3, static_cast<int>(layout_.mode), r.y, bar_bottom, hl,
            plan.tabs_full ? kTabPadFull : kTabPadCompact, kWsTips.data(), kWsKeys.data());
        if (wclk >= 0 && wclk != static_cast<int>(layout_.mode)) {
            set_workspace_mode(workspace_mode_from_int(wclk));
        }
        lx += ui_ctx_.px(plan.tabs_full ? m.tabs : m.tabs_compact);
    }
    const float left_end_x = lx;

    // ---- Right zone (right-aligned, exact plan widths) ----
    // Below the planned minimum (only reachable in fixed-size capture windows) the right zone is
    // pushed past the centre zone and clipped at the edge instead of overlapping the transport.
    const float center_w = plan.center_w * s;
    const float right_start_x = std::max(
        r.x + r.w - plan.right_w * s, left_end_x + ui_ctx_.px(m.zone_gap) * 2.0f + center_w);
    float rx = right_start_x;
    {
        // The open project (or an invitation to open one): one click to the project sheet.
        const float pw = plan.show_design_name ? m.project : m.icon_btn;
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        const std::string tip = opts_.project_path.empty() ? std::string("Open a Vivado project or HDL files")
                                                           : "Open or rebuild a project \xC2\xB7 " + opts_.project_path.string();
        if (ui::ghost_button(
                ui_ctx_, "##TopProject", ui::IconId::Folder, plan.show_design_name ? project_label.c_str() : nullptr,
                tip.c_str(), shortcut_keycap(ShortcutAction::OpenProject), 32.0f, pw,
                project_open_ ? ui::GhostTone::Selected : ui::GhostTone::Ghost, false)) {
            toggle_project_sheet();
        }
        rx += ui_ctx_.px(pw + m.project_gap);

        // Plain status text with a persistent source: "Demo · Paused ●" (source secondary,
        // state + 6 pt dot semantic).
        const float sw = ui_ctx_.px(plan.status_text ? m.status_short
                                                     : (plan.show_source ? m.status_source : m.status_dot));
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        ImGui::Dummy(ImVec2(sw, ctrl_h));
        const bool st_hovered = ImGui::IsItemHovered();
        ImGui::PushFont(sans, ui_ctx_.font_px(13));
        float tx = rx;
        const float line_h = ImGui::GetTextLineHeight();
        const float ty = ui_ctx_.snap(mid_y - line_h * 0.5f);
        const char* sep = " \xC2\xB7 ";
        auto put = [&](const std::string& txt, ColorRgba col) {
            dl->AddText(ImVec2(ui_ctx_.snap(tx), ty), ui::to_imu32(col), txt.c_str());
            tx += ImGui::CalcTextSize(txt.c_str()).x;
        };
        const std::string src_lbl(session_source_label(session_src));
        const bool offline_src = session_src == SessionSource::Offline;
        if (plan.status_text || plan.show_source) {
            put(src_lbl, offline_src ? (status_semantic ? status_col : t.text_secondary) : t.text_secondary);
            if (plan.status_text && !offline_src) {
                put(sep, t.text_tertiary);
                put(status_label, status_semantic ? status_col : t.text_secondary);
            }
            tx += ui_ctx_.px(7.0f);
        } else {
            tx += ui_ctx_.px(3.0f);
        }
        ImGui::PopFont();
        dl->AddCircleFilled(ui_ctx_.snap(ImVec2(tx + ui_ctx_.px(3.0f), mid_y)), ui_ctx_.px(3.0f), ui::to_imu32(status_col), 14);
        if (st_hovered) {
            std::string tip = top_bar_status_text(session_src, status_label, {}, false);
            if (!design.empty()) {
                if (!rtl_bindings_.top_module().empty()) {
                    tip = "RTL top: " + design + " \xC2\xB7 " + std::to_string(rtl_bindings_.board_pin_count()) +
                          " board pins bound \xC2\xB7 " + tip;
                } else {
                    tip = "Session profile: " + design + " \xC2\xB7 " + tip;
                }
            }
            ui::item_tooltip(ui_ctx_, tip.c_str());
        }
        rx += sw + ui_ctx_.px(m.status_gap);
    }

    if (plan.show_search && plan.search_field) {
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
        // Tonal field: `selected` at rest, `pressed` on hover; no border, no bevel.
        ui::crisp_frame(dl, ui_ctx_, fp0, fp1, ui::to_imu32(hovered ? t.pressed : t.selected), IM_COL32(0, 0, 0, 0), ui_ctx_.px(6.0f));
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, fp0, fp1, ui_ctx_.px(6.0f));
        }
        const float s_icon = ui_ctx_.px(14.0f);
        ui::draw_vector_icon(
            dl, ui::IconId::Search, ui_ctx_.snap(ImVec2(fp0.x + ui_ctx_.px(10.0f) + s_icon * 0.5f, mid_y)), s_icon,
            ui::to_imu32(t.text_tertiary));
        ImGui::PushFont(sans, ui_ctx_.font_px(13));
        const char* ph = "Search commands";
        const ImVec2 ph_sz = ImGui::CalcTextSize(ph);
        dl->AddText(ui_ctx_.snap(ImVec2(fp0.x + ui_ctx_.px(32.0f), mid_y - ph_sz.y * 0.5f)), ui::to_imu32(t.text_tertiary), ph);
        ImGui::PopFont();
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
        const ImVec2 k_sz = ImGui::CalcTextSize(kc_palette);
        dl->AddText(ui_ctx_.snap(ImVec2(fp1.x - ui_ctx_.px(10.0f) - k_sz.x, mid_y - k_sz.y * 0.5f)), ui::to_imu32(t.text_tertiary), kc_palette);
        ImGui::PopFont();
        if (hovered) {
            ui::item_tooltip(ui_ctx_, "Command palette", kc_palette);
        }
        ui::xray_last_item(ui_ctx_, kc_palette);
        if (clicked) {
            open_command_palette();
        }
        rx += cmd_w + icon_gap;
    } else if (plan.show_search) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        if (ui::ghost_icon_button(ui_ctx_, "##TopCmdIcon", ui::IconId::Search, "Command palette", kc_palette, m.icon_btn, palette_open_)) {
            if (palette_open_) {
                palette_open_ = false;
                external_dirty_ = true;
            } else {
                open_command_palette();
            }
        }
        rx += ui_ctx_.px(m.icon_btn) + icon_gap;
    }

    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::ghost_icon_button(
            ui_ctx_, "##TopInspector", ui::IconId::PanelRight, "Hardware Inspector", kc_inspector, m.icon_btn,
            layout_.right_open)) {
        layout_.right_open = !layout_.right_open;
        external_dirty_ = true;
    }
    rx += ui_ctx_.px(m.icon_btn) + icon_gap;

    // 1-click borderless theme toggle (stays on the bar; Appearance also lives in •••).
    const bool is_dark = (active_theme_ == ThemeId::ObsidianStudio);
    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::ghost_icon_button(
            ui_ctx_, "##TopTheme", is_dark ? ui::IconId::Sun : ui::IconId::Moon,
            is_dark ? "Switch to the light theme" : "Switch to the dark theme", nullptr, m.icon_btn)) {
        set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
    }
    rx += ui_ctx_.px(m.icon_btn) + icon_gap;

    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::ghost_icon_button(
            ui_ctx_, "##TopOverflow", ui::IconId::OverflowDots, "More \xC2\xB7 view, panels, appearance, shortcuts",
            kc_help, m.icon_btn, ImGui::IsPopupOpen("##StudioOverflowMenu"))) {
        ImGui::OpenPopup("##StudioOverflowMenu");
    }

    // ---- Center zone: Run/Pause + Step + Reset + clock readout + inline speed (Tier 0) ----
    const float ideal_cx = r.x + (r.w - center_w) * 0.5f;
    const float lo_cx = left_end_x + ui_ctx_.px(m.zone_gap);
    const float hi_cx = right_start_x - ui_ctx_.px(m.zone_gap) - center_w;
    float cx = std::round((hi_cx >= lo_cx) ? std::clamp(ideal_cx, lo_cx, hi_cx) : lo_cx);
    {
        // Run is the ONLY filled control while paused; running calms it to a neutral tonal Pause.
        const float run_w = plan.run_label ? m.run : m.transport_btn;
        const char* run_tip = !board_power_on_ ? bench::d3d::board_power_run_blocked_tooltip()
                            : (is_running ? "Pause simulation" : "Run simulation");
        ImGui::SetCursorScreenPos(ImVec2(cx, ctrl_y));
        if (ui::ghost_button(
                ui_ctx_, "##TopRunPause", is_running ? ui::IconId::Pause : ui::IconId::Play,
                plan.run_label ? (is_running ? "Pause" : "Run") : nullptr, run_tip, kc_run, 32.0f, run_w,
                is_running ? ui::GhostTone::Selected : ui::GhostTone::Run, !can_run)) {
            trigger_run_pause();
        }
        cx += ui_ctx_.px(run_w + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, ctrl_y));
        if (ui::ghost_button(
                ui_ctx_, "##TopStep", ui::IconId::Step, nullptr,
                !board_power_on_ ? bench::d3d::board_power_run_blocked_tooltip()
                                 : (can_step ? "Step one cycle" : "Step is available in PL-only sessions"),
                kc_step, 32.0f, m.transport_btn, ui::GhostTone::Ghost, !can_step)) {
            trigger_step();
        }
        cx += ui_ctx_.px(m.transport_btn + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, ctrl_y));
        if (ui::ghost_button(
                ui_ctx_, "##TopReset", ui::IconId::Reset, nullptr, "Reset board", kc_reset, 32.0f, m.transport_btn,
                ui::GhostTone::Ghost, !can_reset)) {
            trigger_reset();
        }
        cx += ui_ctx_.px(m.transport_btn + m.readout_gap);

        // Bare tabular readout: heartbeat dot (running only) + mono clock, cycles, speed dropdown.
        const float clk_w = ui_ctx_.px(m.clock);
        ImGui::SetCursorScreenPos(ImVec2(cx, ctrl_y));
        ImGui::Dummy(ImVec2(clk_w + (plan.show_cycles ? ui_ctx_.px(m.readout_inner_gap + m.cycles) : 0.0f), ctrl_h));
        if (ImGui::IsItemHovered()) {
            const std::string tip = plan.show_cycles
                ? std::string("Simulated time \xC2\xB7 PL clock cycles (FCLK0, 100 MHz)")
                : "Simulated time \xC2\xB7 " + cyc_str + " (FCLK0, 100 MHz)";
            ui::item_tooltip(ui_ctx_, tip.c_str());
        }
        if (is_running || (slow_active && slow_pulse_t_ > 0.0f)) {
            const float dot_r = ui_ctx_.px(3.0f);
            const ImVec2 dot_c = ui_ctx_.snap(ImVec2(cx + dot_r, mid_y));
            ColorRgba dot_col = t.live;
            float beat = 0.0f;
            if (!opts_.deterministic) {
                if (slow_active) {
                    beat = slow_pulse_t_;
                    if (beat > 0.0f) {
                        dot_col = ui::lerp_rgba(dot_col, t.signal, std::min(1.0f, beat * 1.4f));
                    }
                } else {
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
            dl->AddCircleFilled(dot_c, dot_r * (1.6f + 1.0f * beat), ui::to_imu32(dot_col, 0.20f + 0.28f * beat), 16);
            dl->AddCircleFilled(dot_c, dot_r, ui::to_imu32(dot_col), 14);
        }
        ImGui::PushFont(clk_font, ui_ctx_.font_px(17));
        dl->AddText(ui_ctx_.snap(ImVec2(cx + hb_slot, mid_y - time_sz.y * 0.5f)), ui::to_imu32(t.text_primary), time_str.c_str());
        ImGui::PopFont();
        cx += clk_w;
        if (plan.show_cycles) {
            cx += ui_ctx_.px(m.readout_inner_gap);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(13));
            dl->AddText(ui_ctx_.snap(ImVec2(cx, mid_y - cyc_sz.y * 0.5f)), ui::to_imu32(t.text_secondary), cyc_str.c_str());
            ImGui::PopFont();
            cx += ui_ctx_.px(m.cycles);
        }
        cx += ui_ctx_.px(m.readout_inner_gap);

        // Speed: borderless text dropdown merged into the readout ("Turbo ▾"), glyph when tight.
        const float pw = ui_ctx_.px(plan.speed_text ? m.speed : m.speed_glyph);
        const ImVec2 sp0(cx, ctrl_y);
        const ImVec2 sp1(cx + pw, ctrl_y + ctrl_h);
        ImGui::SetCursorScreenPos(sp0);
        const bool popup_open = ImGui::IsPopupOpen("##SpeedMenu");
        bool clicked = false;
        if (speed_enabled) {
            clicked = ImGui::InvisibleButton("##TopSpeed", ImVec2(pw, ctrl_h), ImGuiButtonFlags_EnableNav);
        } else {
            ImGui::Dummy(ImVec2(pw, ctrl_h));
        }
        const bool hovered = speed_enabled && ImGui::IsItemHovered();
        const bool focus_ring = speed_enabled && ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (hovered || popup_open) {
            ui::crisp_frame(dl, ui_ctx_, sp0, sp1, ui::to_imu32(popup_open ? t.selected : t.hover), IM_COL32(0, 0, 0, 0), ui_ctx_.px(6.0f));
        }
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, sp0, sp1, ui_ctx_.px(6.0f));
        }
        const ColorRgba fg = !speed_enabled ? t.text_disabled
                           : slow_active    ? t.signal
                           : (hovered || popup_open ? t.text_primary : t.text_secondary);
        const float chev = ui_ctx_.px(8.0f);
        if (plan.speed_text) {
            ImGui::PushFont(sans, ui_ctx_.font_px(13));
            const char* sp_lbl = speed_mode_short_label(speed_mode);
            const ImVec2 sp_sz = ImGui::CalcTextSize(sp_lbl);
            dl->AddText(ui_ctx_.snap(ImVec2(sp0.x + ui_ctx_.px(6.0f), mid_y - sp_sz.y * 0.5f)), ui::to_imu32(fg), sp_lbl);
            ImGui::PopFont();
            if (speed_enabled) { // no dropdown affordance on a disabled selector
                ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(sp0.x + ui_ctx_.px(6.0f) + sp_sz.x + ui_ctx_.px(6.0f) + chev * 0.5f, mid_y)), chev, ui::to_imu32(fg));
            }
        } else {
            const float g_sz = ui_ctx_.px(13.0f);
            draw_speed_glyph(dl, ui_ctx_.snap(ImVec2(sp0.x + ui_ctx_.px(4.0f) + g_sz * 0.5f, mid_y)), g_sz, ui::to_imu32(fg), slow_active);
            if (speed_enabled) {
                ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(sp1.x - ui_ctx_.px(4.0f) - chev * 0.5f, mid_y)), chev, ui::to_imu32(fg));
            }
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !popup_open && !clicked) {
            ui::item_tooltip(
                ui_ctx_, speed_enabled ? "Simulation speed \xC2\xB7 slow motion 0.5\xE2\x80\x93" "100 Hz, 1\xC3\x97 real-time or Turbo"
                                       : "Speed mode available in Live PL or Demo");
        }
        if (clicked) {
            ImGui::OpenPopup("##SpeedMenu");
        }
        ImGui::SetNextWindowPos(ImVec2(sp0.x, bar_bottom + ui_ctx_.px(6.0f)), ImGuiCond_Appearing);
        ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(244.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
        if (ImGui::BeginPopup("##SpeedMenu")) {
            ImGui::PushFont(sans, ui_ctx_.font_px(13));
            ui::section_label(ui_ctx_, "Simulation speed", false);
            draw_speed_menu_items();
            ImGui::PopFont();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // ---- Overflow popup menu (•••): view, panels, appearance, help ----
    ImGui::SetNextWindowPos(
        ImVec2(r.x + r.w - ui_ctx_.px(plan.edge_pad), bar_bottom + ui_ctx_.px(6.0f)), ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(260.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    if (ImGui::BeginPopup("##StudioOverflowMenu")) {
        bool first_section = true;
        auto section = [&](const char* title_txt) {
            ui::section_label(ui_ctx_, title_txt, !first_section);
            first_section = false;
        };
        ImGui::PushFont(sans, ui_ctx_.font_px(13));

        section("Project");
        if (ImGui::MenuItem("Open\xE2\x80\xA6", shortcut_keycap(ShortcutAction::OpenProject))) {
            open_project_sheet();
        }
        if (ImGui::MenuItem("Rebuild", shortcut_keycap(ShortcutAction::RebuildProject), false, !opts_.project_path.empty())) {
            rebuild_project();
        }

        if (!plan.speed_text) {
            section("Simulation speed");
            draw_speed_menu_items();
        }

        section("View");
        if (ImGui::MenuItem("Fit board in view", shortcut_keycap(ShortcutAction::FitBoard))) {
            fit_board_to_view();
        }
        bool ortho = scene_.camera().ortho_mode;
        if (ImGui::MenuItem("Flat (orthographic) view", shortcut_keycap(ShortcutAction::ToggleOrtho), &ortho)) {
            scene_.camera().ortho_mode = ortho;
            if (auto_frame_) {
                request_board_fit(false);
            }
            external_dirty_ = true;
        }
        if (ImGui::BeginMenu("Pin labels")) {
            static constexpr std::array<const char*, 3> kArModes{"Off", "Bound pins", "All pins"};
            for (int i = 0; i < 3; ++i) {
                if (ImGui::MenuItem(kArModes[static_cast<std::size_t>(i)], nullptr, static_cast<int>(ar_pin_mode_) == i)) {
                    ar_pin_mode_ = static_cast<ArPinMode>(i);
                    external_dirty_ = true;
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Lighting")) {
            for (int i = 0; i < 3; ++i) {
                const auto rig = static_cast<LightingRig>(i);
                if (ImGui::MenuItem(lighting_rig_ui_label(rig), nullptr, active_rig_ == rig)) {
                    set_lighting_rig(rig);
                }
            }
            ImGui::EndMenu();
        }

        section("Panels");
        if (ImGui::MenuItem("Inspector", kc_inspector, layout_.right_open)) {
            layout_.right_open = !layout_.right_open;
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Switch and LED panel", nullptr, layout_.deck_open)) {
            layout_.deck_open = !layout_.deck_open;
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Logic analyzer", shortcut_keycap(ShortcutAction::WorkspaceScope), layout_.bottom_open)) {
            set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Bench : WorkspaceMode::Scope);
        }
        if (ImGui::MenuItem("VGA monitor", shortcut_keycap(ShortcutAction::WorkspaceVideo), vga_.open)) {
            toggle_vga_monitor();
        }
        if (vga_.open) {
            if (layout_.vga_popped_out) {
                if (ImGui::MenuItem("Dock the VGA monitor")) {
                    layout_.vga_popped_out = false;
                    set_workspace_mode(WorkspaceMode::Video);
                }
            } else if (ImGui::MenuItem("Pop out the VGA monitor")) {
                layout_.vga_popped_out = true;
                set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
                vga_.open = true;
            }
        }
        if (ImGui::MenuItem("Reset layout")) {
            const WorkspaceMode keep_mode = layout_.mode;
            const bool keep_vga = vga_.open;
            const bool keep_popped = layout_.vga_popped_out;
            layout_ = WorkbenchLayoutState{};
            layout_.vga_popped_out = keep_popped; // a popped-out VGA stays popped out over Bench / Scope
            set_workspace_mode(keep_mode);
            if (keep_vga && !vga_.open) {
                open_vga_monitor();
            }
            request_board_fit(false);
            external_dirty_ = true;
        }

        section("Appearance");
        if (ImGui::MenuItem("Dark theme", nullptr, is_dark) && !is_dark) {
            set_theme(ThemeId::ObsidianStudio);
        }
        if (ImGui::MenuItem("Light theme", nullptr, !is_dark) && is_dark) {
            set_theme(ThemeId::PrecisionLab);
        }

        if (ImGui::BeginMenu("Text size")) {
            for (const int pct : {80, 90, 100, 110, 125, 150, 175}) {
                char lbl[24];
                std::snprintf(lbl, sizeof(lbl), pct == 100 ? "%d%% (default)" : "%d%%", pct);
                const float z = static_cast<float>(pct) / 100.0f;
                if (ImGui::MenuItem(lbl, nullptr, std::abs(text_zoom_ - z) < 0.005f)) {
                    set_text_zoom(z);
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Larger", shortcut_keycap(ShortcutAction::TextLarger))) {
                set_text_zoom(step_user_zoom(text_zoom_, 1));
            }
            if (ImGui::MenuItem("Smaller", shortcut_keycap(ShortcutAction::TextSmaller))) {
                set_text_zoom(step_user_zoom(text_zoom_, -1));
            }
            ImGui::EndMenu();
        }

        section("Help and diagnostics");
        if (ImGui::MenuItem("Keyboard shortcuts", kc_help)) {
            if (!help_open_) {
                toggle_help_overlay();
            }
        }
        if (ImGui::MenuItem("Search commands", kc_palette)) {
            open_command_palette();
        }
        if (ImGui::MenuItem("Quick start", nullptr, !quick_start_dismissed_, onboarding_interactive())) {
            quick_start_dismissed_ = !quick_start_dismissed_;
            if (!quick_start_dismissed_ &&
                std::all_of(quick_start_done_.begin(), quick_start_done_.end(), [](bool d) { return d; })) {
                quick_start_done_.fill(false); // finished tour: start over
                has_last_seen_leds_ = false;
            }
            save_onboarding_state();
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Frame rate and render details", shortcut_keycap(ShortcutAction::TelemetryHud), &show_telemetry_)) {
            external_dirty_ = true;
        }
        if (ImGui::BeginMenu("Graphics quality")) {
            if (ImGui::MenuItem("Automatic", nullptr, tier_choice_ == 0)) {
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
        if (ImGui::MenuItem("Save a picture of the board")) {
            export_viewport_screenshot();
        }
        ImGui::PopFont();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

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
    const bool overlay_blocking = modal_open() || ui::any_popup_open();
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
            note_hint_orbit();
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
                    if (part->kind != PartKind::PcbSlab) {
                        note_hint_part_click();
                    }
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
            note_hint_orbit();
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
                                "%s \xC2\xB7 Fault: %s",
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
                            "%s \xC2\xB7 %s \xC2\xB7 Fault: %s",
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
                if (ImGui::MenuItem(probed ? "Remove from the Scope" : "Show in the Scope")) {
                    toggle_probe_net(net_id);
                }
                if (ImGui::MenuItem("Trigger the Scope on this pin")) {
                    selected_net_ = static_cast<int>(net_id);
                    if (!layout_.bottom_open) {
                        set_workspace_mode(WorkspaceMode::Scope);
                    }
                    show_toast(std::string("The Scope now triggers on ") + (meta ? meta->name : ("Net " + std::to_string(net_id))));
                    external_dirty_ = true;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Break: stuck at 0", nullptr, active_fault == ipc::PmodPinFault::kStuck0, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_0);
                }
                if (ImGui::MenuItem("Break: stuck at 1", nullptr, active_fault == ipc::PmodPinFault::kStuck1, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_1);
                }
                if (ImGui::MenuItem("Break: not connected", nullptr, active_fault == ipc::PmodPinFault::kOpen, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::open_z);
                }
                if (ImGui::MenuItem("Break: unknown (X)", nullptr, active_fault == ipc::PmodPinFault::kStuckX, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::force_x);
                }
                if (ImGui::MenuItem("Break: inverted", nullptr, active_fault == ipc::PmodPinFault::kInvert, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::invert);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Repair", nullptr, false, can_fault && active_fault != ipc::PmodPinFault::kNone)) {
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
                    d.fault_badge = std::string("Fault: ") + pmod_fault_label(active_fault);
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
            d.hint = board_power_on_ ? "Click to power off \xC2\xB7 Power-on resets board" : "Click to power on \xC2\xB7 Power-on resets board";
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

    // v2 hover card: raised surface + 1 px hairline_float + radius 10 + shadow_float. Title 13 pt
    // (semibold), meta row in mono 12 (designator · live status · PROBED · fault as plain text, no
    // chips), hint 12 pt text_secondary (>= 7:1 on raised). Leader: 1 px text_secondary @ 70 % with a 3 pt anchor dot.
    ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImFont* f_mono = fonts_.mono ? fonts_.mono : fonts_.sans;
    ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
    const ImVec2 title_sz = ImGui::CalcTextSize(details->title.c_str());
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    const ImVec2 hint_sz = ImGui::CalcTextSize(details->hint.c_str());
    ImGui::PopFont();

    struct MetaSpan {
        std::string text;
        ColorRgba col;
    };
    std::vector<MetaSpan> meta;
    // The subtitle (designator badge) is dropped when empty or already part of the title, so
    // "Power Switch \xC2\xB7 SW8 \xC2\xB7 ON" never repeats "SW8" underneath.
    if (!details->badge.empty() && !contains_token_ci(details->title, details->badge)) {
        meta.push_back({details->badge, t.text_secondary});
    }
    if (!details->status_line.empty()) {
        ColorRgba st_col = t.text_primary;
        if (details->has_logic_level) {
            switch (details->logic_level) {
            case ipc::PmodPinLevel::kHigh: st_col = t.live; break;
            case ipc::PmodPinLevel::kLow:  st_col = t.text_secondary; break;
            case ipc::PmodPinLevel::kX:    st_col = t.warn; break;
            case ipc::PmodPinLevel::kZ:    st_col = t.text_secondary; break;
            default: break;
            }
        }
        meta.push_back({details->status_line, st_col});
    }
    if (details->probed_badge) {
        meta.push_back({"PROBED", t.signal});
    }
    if (!details->fault_badge.empty()) {
        meta.push_back({details->fault_badge, t.fault});
    }
    const char* kSep = " \xC2\xB7 ";
    ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(12));
    float meta_w = 0.0f;
    float meta_h = 0.0f;
    const float sep_w = ImGui::CalcTextSize(kSep).x;
    for (std::size_t i = 0; i < meta.size(); ++i) {
        const ImVec2 sz = ImGui::CalcTextSize(meta[i].text.c_str());
        meta_w += sz.x + (i > 0u ? sep_w : 0.0f);
        meta_h = std::max(meta_h, sz.y);
    }
    ImGui::PopFont();

    const float pad_x = ui_ctx_.px(12.0f);
    const float pad_y = ui_ctx_.px(10.0f);
    const float row_gap = ui_ctx_.px(4.0f);
    const bool has_meta = !meta.empty();
    const bool has_hint = !details->hint.empty();
    const float card_w = std::round(std::max({title_sz.x, meta_w, hint_sz.x}) + pad_x * 2.0f);
    const float card_h = std::round(
        title_sz.y + (has_meta ? row_gap + meta_h : 0.0f) + (has_hint ? row_gap + hint_sz.y : 0.0f) + pad_y * 2.0f);

    const float elbow_dx = ui_ctx_.px(24.0f);
    const float elbow_dy = ui_ctx_.px(24.0f);

    // The card goes into the free space left by the fixed HUD elements (strip, puck, toast,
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
        std::clamp(ay + dir_y * elbow_dy, cp0.y + ui_ctx_.px(10.0f), cp1.y - ui_ctx_.px(10.0f)));
    const float reach = std::max(0.0f, std::abs(attach_pt.x - ax));
    const ImVec2 elbow_pt(ax + dir_x * std::min(elbow_dx, reach), attach_pt.y);
    hover_card_visible_ = true;

    ImDrawList* fg = hud_dl_;
    const float hair = ui_ctx_.stroke(1.0f);
    const ImU32 halo = ui::to_imu32(t.canvas_edge, t.is_dark ? 0.55f : 0.35f);
    const ImU32 line_col = ui::to_imu32(t.text_secondary, 0.70f);
    const ImVec2 pts[3]{anchor_pt, elbow_pt, attach_pt};
    fg->AddPolyline(pts, 3, halo, ImDrawFlags_None, hair + ui_ctx_.px(2.0f));
    fg->AddPolyline(pts, 3, line_col, ImDrawFlags_None, hair);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(2.5f), halo, 14);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(1.5f), ui::to_imu32(t.text_primary), 12);

    const float rounding = ui_ctx_.px(10.0f);
    ui::draw_soft_shadow(
        fg, cp0, cp1, rounding, t.shadow_float, ui_ctx_.px(t.shadow_float_blur * 0.5f), ui_ctx_.px(t.shadow_float_y * 0.5f));
    ui::crisp_frame(fg, ui_ctx_, cp0, cp1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), rounding);

    float row_y = cp0.y + pad_y;
    ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
    fg->AddText(ui_ctx_.snap(ImVec2(cp0.x + pad_x, row_y)), ui::to_imu32(t.text_primary), details->title.c_str());
    ImGui::PopFont();
    row_y += title_sz.y;

    if (has_meta) {
        row_y += row_gap;
        float mx = cp0.x + pad_x;
        ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(12));
        for (std::size_t i = 0; i < meta.size(); ++i) {
            if (i > 0u) {
                fg->AddText(ui_ctx_.snap(ImVec2(mx, row_y)), ui::to_imu32(t.text_secondary), kSep);
                mx += sep_w;
            }
            fg->AddText(ui_ctx_.snap(ImVec2(mx, row_y)), ui::to_imu32(meta[i].col), meta[i].text.c_str());
            mx += ImGui::CalcTextSize(meta[i].text.c_str()).x;
        }
        ImGui::PopFont();
        row_y += meta_h;
    }

    if (has_hint) {
        row_y += row_gap;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        fg->AddText(ui_ctx_.snap(ImVec2(cp0.x + pad_x, row_y)), ui::to_imu32(t.text_secondary), details->hint.c_str());
        ImGui::PopFont();
    }
}

float Bench3dApp::draw_camera_strip(const Rect& safe_r, float& strip_right_x) {
    const ThemeTokens& t = *ui_ctx_.theme;
    static constexpr std::array<const char*, 5> kCamLabels{"Angle", "Top", "I/O", "Pmod", "Ports"};
    static constexpr std::array<const char*, 5> kCamTips{
        "Three-quarter view",
        "Straight from above",
        "Close-up of switches, LEDs and display",
        "Close-up of the Pmod ports",
        "Close-up of the rear connectors",
    };
    static constexpr std::array<ShortcutAction, 5> kCamKeys{
        ShortcutAction::CameraHero, ShortcutAction::CameraTop, ShortcutAction::CameraIo,
        ShortcutAction::CameraPmod, ShortcutAction::CameraPorts};
    static constexpr std::array<int, 5> kCamEnumMap{
        static_cast<int>(CameraPreset::IsometricDesk),
        static_cast<int>(CameraPreset::TopDown),
        static_cast<int>(CameraPreset::OledIoCloseUp),
        static_cast<int>(CameraPreset::PmodEdge),
        static_cast<int>(CameraPreset::EthernetPorts),
    };

    // 72 pt bottom scrim (canvas_edge 0 % -> 70 %): the only "panel" -- the board breathes.
    const float scrim_h = std::min(ui_ctx_.px(72.0f), safe_r.h * 0.5f);
    const float y1 = safe_r.y + safe_r.h;
    if (hud_dl_ != nullptr) {
        const ImU32 clear = ui::to_imu32(t.canvas_edge, 0.0f);
        const ImU32 dense = ui::to_imu32(t.canvas_edge, 0.70f);
        hud_dl_->AddRectFilledMultiColor(
            ImVec2(safe_r.x, y1 - scrim_h), ImVec2(safe_r.x + safe_r.w, y1), clear, clear, dense, dense);
    }

    const float edge = ui_ctx_.px(16.0f);
    const float row_h = ui_ctx_.px(28.0f);
    const float pad = ui_ctx_.px(8.0f);
    const float icon_btn = 28.0f;
    // The first preset's *text* (not its 8 pt hit padding) sits on the same 16 pt edge pad as the
    // top bar's leading element, scaling with ui_scale identically.
    const float x0 = std::round(safe_r.x + edge - pad);
    const float row_y = std::round(y1 - edge - row_h);

    ImFont* semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(semi, ui_ctx_.font_px(13));
    std::array<float, 5> label_w{};
    float presets_w = 0.0f;
    for (std::size_t i = 0; i < kCamLabels.size(); ++i) {
        label_w[i] = std::round(ImGui::CalcTextSize(kCamLabels[i]).x + pad * 2.0f);
        presets_w += label_w[i];
    }
    ImGui::PopFont();
    const float icons_gap = ui_ctx_.px(12.0f);
    const float strip_w = presets_w + icons_gap + ui_ctx_.px(icon_btn) * 2.0f + ui_ctx_.px(4.0f);
    strip_right_x = x0 + strip_w;

    // The interactive window is exactly the control row, so it never steals orbit drags.
    ImGui::SetNextWindowPos(ImVec2(x0, row_y));
    ImGui::SetNextWindowSize(ImVec2(strip_w, row_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##CameraStrip", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    float cx = x0;
    for (std::size_t i = 0; i < kCamLabels.size(); ++i) {
        const bool active = kCamEnumMap[i] == active_preset_;
        ImGui::SetCursorScreenPos(ImVec2(cx, row_y));
        ImGui::PushID(static_cast<int>(i));
        const bool clicked = ImGui::InvisibleButton("##CamPreset", ImVec2(label_w[i], row_h), ImGuiButtonFlags_EnableNav);
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float hover_t = ui_ctx_.animate_id(id, hovered || focus_ring, 0.12f);
        const ColorRgba fg = active ? t.text_primary : ui::lerp_rgba(t.text_secondary, t.text_primary, hover_t);
        ImGui::PushFont(active ? semi : fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 ts = ImGui::CalcTextSize(kCamLabels[i]);
        const float ty = row_y + (row_h - ts.y) * 0.5f - ui_ctx_.px(2.0f);
        dl->AddText(ui_ctx_.snap(ImVec2(cx + (label_w[i] - ts.x) * 0.5f, ty)), ui::to_imu32(fg), kCamLabels[i]);
        ImGui::PopFont();
        if (active) {
            // Crisp 4 pt dot under the active preset.
            dl->AddCircleFilled(
                ui_ctx_.snap(ImVec2(cx + label_w[i] * 0.5f, ty + ts.y + ui_ctx_.px(4.0f))), ui_ctx_.px(2.0f),
                ui::to_imu32(t.text_primary), 12);
        }
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, ImVec2(cx, row_y), ImVec2(cx + label_w[i], row_y + row_h), ui_ctx_.px(6.0f));
        }
        const char* key = shortcut_keycap(kCamKeys[i]);
        if (hovered) {
            ui::item_tooltip(ui_ctx_, kCamTips[i], key);
        }
        ui::xray_last_item(ui_ctx_, key);
        if (clicked) {
            select_preset(kCamEnumMap[i]);
            note_viewport_interaction();
        }
        cx += label_w[i];
    }
    cx += icons_gap;

    ImGui::SetCursorScreenPos(ImVec2(cx, row_y));
    if (ui::ghost_icon_button(
            ui_ctx_, "##StripFit", ui::IconId::Fit, "Fit the whole board in view",
            shortcut_keycap(ShortcutAction::FitBoard), icon_btn)) {
        fit_board_to_view();
        note_viewport_interaction();
    }
    cx += ui_ctx_.px(icon_btn) + ui_ctx_.px(4.0f);

    const bool ortho_on = scene_.camera().ortho_mode;
    ImGui::SetCursorScreenPos(ImVec2(cx, row_y));
    if (ui::ghost_icon_button(
            ui_ctx_, "##StripOrtho", ui::IconId::Ortho,
            ortho_on ? "Orthographic projection (on)" : "Orthographic projection",
            shortcut_keycap(ShortcutAction::ToggleOrtho), icon_btn, ortho_on)) {
        scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
        if (auto_frame_) {
            request_board_fit(false);
        }
        note_viewport_interaction();
        external_dirty_ = true;
    }

    ImGui::End();
    ImGui::PopStyleVar(1);
    return y1 - scrim_h;
}

HudRect Bench3dApp::draw_orientation_puck(const Rect& safe_r, const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float sz = ui_ctx_.px(56.0f);
    const float cap_h = ui_ctx_.px(16.0f); // compact "Top" / "Hero" affordance under the puck
    const float inset = ui_ctx_.px(16.0f);
    if (safe_r.w < sz + inset * 2.0f || safe_r.h < sz + cap_h + inset * 2.0f) {
        return HudRect{};
    }
    const ImVec2 p0(std::round(safe_r.x + safe_r.w - inset - sz), std::round(safe_r.y + inset));
    const ImVec2 p1(p0.x + sz, p0.y + sz);
    const ImVec2 pc1(p1.x, p1.y + cap_h); // puck + caption

    ImGui::SetNextWindowPos(p0);
    ImGui::SetNextWindowSize(ImVec2(sz, sz + cap_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##OrientationPuck", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("##PuckHit", ImVec2(sz, sz + cap_h), ImGuiButtonFlags_MouseButtonLeft);
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) {
        puck_dragged_ = false;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
        // Drag on the puck orbits the board directly.
        const ImVec2 d = io.MouseDelta;
        if (std::abs(d.x) > 1e-4f || std::abs(d.y) > 1e-4f) {
            puck_dragged_ = true;
            auto_frame_ = false;
            scene_.camera().orbit(-d.x * 0.6f, d.y * 0.6f, std::max(ui_ctx_.dt_s, 1e-3f));
            note_viewport_interaction();
            note_hint_orbit();
            external_dirty_ = true;
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    if (ImGui::IsItemDeactivated() && !puck_dragged_ && hovered) {
        // Click toggles between the Top plan view and the Hero 3/4 view.
        const int top = static_cast<int>(CameraPreset::TopDown);
        select_preset(active_preset_ == top ? static_cast<int>(CameraPreset::IsometricDesk) : top);
        note_viewport_interaction();
    }
    // Subtle 56x56 radius-10 `hover` fill, on hover (or drag) only.
    const float hover_t = ui_ctx_.animate_id(ImGui::GetID("##PuckHover"), hovered || ImGui::IsItemActive(), 0.12f);
    if (hover_t > 0.01f) {
        ui::crisp_frame(dl, ui_ctx_, p0, pc1, ui::to_imu32(t.hover, hover_t), IM_COL32(0, 0, 0, 0), ui_ctx_.px(10.0f));
    }

    // Board silhouette projected with the live camera rotation (orthographic, rotation only).
    const OrbitCamera& cam = scene_.camera();
    Vec3 right{};
    Vec3 up{};
    Vec3 fwd{};
    OrbitCamera::view_basis(cam.yaw_deg, cam.pitch_deg, right, up, fwd);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float hw = kBoardWidthMm * 0.5f;
    const float hd = kBoardDepthMm * 0.5f;
    const float k = (sz * 0.5f - ui_ctx_.px(6.0f)) / std::hypot(hw, hd);
    auto proj = [&](float x, float z) {
        const Vec3 p{x, 0.0f, z};
        return ImVec2(c.x + dot(p, right) * k, c.y - dot(p, up) * k);
    };
    const std::array<ImVec2, 4> quad{proj(-hw, -hd), proj(hw, -hd), proj(hw, hd), proj(-hw, hd)};
    const float area = (quad[1].x - quad[0].x) * (quad[2].y - quad[0].y) - (quad[2].x - quad[0].x) * (quad[1].y - quad[0].y);
    const ColorRgba base = t.text_secondary;
    if (std::abs(area) > 1.0f) {
        // ImGui's anti-aliased fill expects clockwise winding in screen space.
        std::array<ImVec2, 4> poly = quad;
        if (area < 0.0f) {
            std::reverse(poly.begin(), poly.end());
        }
        dl->AddConvexPolyFilled(poly.data(), 4, ui::to_imu32(base, 0.16f + 0.08f * hover_t));
    }
    dl->AddPolyline(quad.data(), 4, ui::to_imu32(base, 0.75f + 0.25f * hover_t), ImDrawFlags_Closed, ui_ctx_.stroke(1.0f));
    // Ports edge (Ethernet / HDMI / VGA, board -Z) as a bright signal bar: the single orientation
    // cue (no secondary nub on the switch edge).
    dl->AddLine(proj(-hw * 0.70f, -hd), proj(hw * 0.70f, -hd), ui::to_imu32(t.signal), ui_ctx_.px(2.5f));
    // Persistent landmark: the red SW8 power slider corner (breaks the remaining symmetry, so the
    // board's handedness reads at every yaw).
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const ImVec2 lm = ui_ctx_.snap(proj(pwr->center_mm.x, pwr->center_mm.z));
        dl->AddCircleFilled(lm, ui_ctx_.px(2.5f), ui::to_imu32(t.fault, 0.90f), 12);
    }

    // Compact affordance: the view a click switches to, always visible (11 pt tertiary).
    {
        const bool at_top = active_preset_ == static_cast<int>(CameraPreset::TopDown);
        const char* cap = at_top ? "Angle" : "Top";
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(11));
        const ImVec2 csz = ImGui::CalcTextSize(cap);
        dl->AddText(ImVec2(ui_ctx_.snap((p0.x + p1.x - csz.x) * 0.5f), ui_ctx_.snap(p1.y + (cap_h - csz.y) * 0.5f)),
                    ui::to_imu32(hover_t > 0.5f ? t.text_secondary : t.text_tertiary), cap);
        ImGui::PopFont();
    }

    if (hovered && !ImGui::IsItemActive()) {
        ui::item_tooltip(ui_ctx_, "Click to switch between top and angled view, drag to turn the board", "");
    }
    ImGui::End();
    ImGui::PopStyleVar(1);
    return HudRect{p0.x, p0.y, pc1.x, pc1.y};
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

    // ---- 1. Bottom strip: scrim + borderless camera presets + Fit / Ortho ghost icons ----
    float strip_right_x = safe_r.x;
    const float strip_y = draw_camera_strip(safe_r, strip_right_x);
    const float strip_row_y = safe_r.y + safe_r.h - ui_ctx_.px(16.0f + 28.0f);
    // HUD exclusion rects for the AR pin labels (and the reserved rects of the hover-card placer).
    std::vector<ArRect> ar_hud;
    ar_hud.push_back({safe_r.x, strip_row_y - ui_ctx_.px(6.0f), strip_right_x + ui_ctx_.px(6.0f), safe_r.y + safe_r.h});

    // ---- 1a. Live orientation puck (top-right, 16 pt inset) ----
    const HudRect puck = draw_orientation_puck(safe_r, io);
    if (!puck.empty()) {
        ar_hud.push_back({puck.x0, puck.y0, puck.x1, puck.y1});
    }

    // ---- 1b. Launch visibility acknowledgement chip (launcher sessions only) ----
    draw_launch_visibility_chip(safe_r);

    // ---- 1c. First-launch onboarding: rim pulse + Quick-Start strip (interactive sessions only) ----
    const bool quick_start_visible =
        !quick_start_dismissed_ && onboarding_interactive() && !modal_open();
    if (!modal_open()) {
        draw_launch_rim_pulse(vp_r, safe_r, frame);
    }
    if (quick_start_visible) {
        draw_quick_start_strip(safe_r);
    }

    // ---- 2. Selection micro-badge (floats just above the bottom strip) ----
    if (!frame.hovered.has_value() && frame.selected.has_value()) {
        const std::string badge = format_pick_badge(frame.selected);
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
        const ImVec2 b_sz = ImGui::CalcTextSize(badge.c_str());
        ImGui::PopFont();

        const float bw = std::min(safe_r.w - ui_ctx_.px(32.0f), b_sz.x + ui_ctx_.px(30.0f));
        const float bh = b_sz.y + ui_ctx_.px(12.0f);
        const ImVec2 bp0(std::round(safe_r.x + ui_ctx_.px(16.0f)), std::round(strip_row_y - bh - ui_ctx_.px(10.0f)));
        const ImVec2 bp1(bp0.x + bw, bp0.y + bh);
        if (bp0.y > safe_r.y + ui_ctx_.px(8.0f)) {
            ar_hud.push_back({bp0.x, bp0.y, bp1.x, bp1.y});
            ImDrawList* fg = hud_dl_;
            ui::draw_soft_shadow(fg, bp0, bp1, ui_ctx_.px(10.0f), t.shadow_float, ui_ctx_.px(10.0f), ui_ctx_.px(3.0f));
            ui::crisp_frame(fg, ui_ctx_, bp0, bp1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), ui_ctx_.px(10.0f));
            fg->AddCircleFilled(
                ImVec2(bp0.x + ui_ctx_.px(11.0f), bp0.y + bh * 0.5f), ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 12);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
            fg->PushClipRect(bp0, ImVec2(bp1.x - ui_ctx_.px(6.0f), bp1.y), true);
            fg->AddText(
                ImVec2(std::round(bp0.x + ui_ctx_.px(20.0f)), std::round(bp0.y + (bh - b_sz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                badge.c_str());
            fg->PopClipRect();
            ImGui::PopFont();
        }
    }

    // ---- 2b. Bottom-right first-run hint: plain 12 pt tertiary text, no pill. It fades out for
    // good after the first orbit AND the first part click (persisted with the onboarding state).
    const bool toast_visible = !palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty();
    if (viewport_hint_dismissed() && hint_alpha_ > 0.0f) {
        hint_alpha_ = opts_.deterministic ? 0.0f : std::max(0.0f, hint_alpha_ - ui_ctx_.dt_s / 0.40f);
    }
    if (hint_alpha_ > 0.0f && !toast_visible && !modal_open() && !quick_start_visible) {
        const char* hint = "Drag to orbit \xC2\xB7 Scroll to zoom \xC2\xB7 F1";
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const ImVec2 h_sz = ImGui::CalcTextSize(hint);
        const ImVec2 hp1(std::round(safe_r.x + safe_r.w - ui_ctx_.px(16.0f)), std::round(strip_row_y + ui_ctx_.px(28.0f) * 0.5f + h_sz.y * 0.5f));
        const ImVec2 hp0(hp1.x - h_sz.x, hp1.y - h_sz.y);
        if (hp0.x >= strip_right_x + ui_ctx_.px(24.0f)) {
            ar_hud.push_back({hp0.x, hp0.y, hp1.x, hp1.y});
            hud_dl_->AddText(ui_ctx_.snap(hp0), ui::to_imu32(t.text_tertiary, hint_alpha_), hint);
        }
        ImGui::PopFont();
    }

    // ---- 3. Dev Telemetry Overlay (behind F3, OFF by default): top-right, below the puck ----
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

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(12));
        const ImVec2 st_sz = ImGui::CalcTextSize(stats_buf);
        const float top_y = puck.empty() ? safe_r.y + ui_ctx_.px(16.0f) : puck.y1 + ui_ctx_.px(10.0f);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), top_y + st_sz.y + ui_ctx_.px(12.0f));
        const ImVec2 tp0(tp1.x - st_sz.x - ui_ctx_.px(20.0f), top_y);
        if (tp0.x > safe_r.x + ui_ctx_.px(10.0f)) {
            ar_hud.push_back({tp0.x, tp0.y, tp1.x, tp1.y});
            ImDrawList* fg = hud_dl_;
            ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(10.0f), t.shadow_float, ui_ctx_.px(10.0f), ui_ctx_.px(3.0f));
            ui::crisp_frame(fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), ui_ctx_.px(10.0f));
            fg->AddText(
                ImVec2(std::round(tp0.x + ui_ctx_.px(10.0f)), std::round(tp0.y + ui_ctx_.px(6.0f))),
                ui::to_imu32(t.text_secondary),
                stats_buf);
        }
        ImGui::PopFont();
    }

    // ---- 4. Bottom-Right Studio Toast Notification (floats above the strip) ----
    if (toast_visible) {
        const float fade_out = std::clamp(toast_remaining_s_ / 0.35f, 0.0f, 1.0f);
        const float alpha = opts_.deterministic ? 1.0f : fade_out;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 msg_sz = ImGui::CalcTextSize(toast_msg_.c_str());
        ImGui::PopFont();

        const float t_pad_x = ui_ctx_.px(12.0f);
        const float t_icon_sz = ui_ctx_.px(14.0f);
        const float gap = ui_ctx_.px(8.0f);
        const float max_tw = std::max(ui_ctx_.px(120.0f), safe_r.w - ui_ctx_.px(32.0f));
        const float tw = std::min(max_tw, t_pad_x * 2.0f + t_icon_sz + gap + msg_sz.x);
        const float th = msg_sz.y + ui_ctx_.px(16.0f);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(16.0f));
        const ImVec2 tp0(tp1.x - tw, tp1.y - th);
        ar_hud.push_back({tp0.x, tp0.y, tp1.x, tp1.y});

        ImDrawList* fg = hud_dl_;
        ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(10.0f), t.shadow_float.with_alpha(t.shadow_float.a * alpha), ui_ctx_.px(12.0f), ui_ctx_.px(4.0f));
        ui::crisp_frame(
            fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.raised, alpha),
            ui::to_imu32(composite_over(t.hairline_float, t.raised), alpha), ui_ctx_.px(10.0f));

        const ImVec2 icon_c(tp0.x + t_pad_x + t_icon_sz * 0.5f, tp0.y + th * 0.5f);
        if (toast_is_error_) {
            fg->AddCircleFilled(icon_c, t_icon_sz * 0.52f, ui::to_imu32(t.fault, alpha), 16);
            const float r = t_icon_sz * 0.28f;
            const float stroke = std::max(1.5f, ui_ctx_.px(1.6f));
            const ImU32 bang_col = ui::to_imu32(t.text_on_danger, alpha);
            fg->AddLine(ImVec2(icon_c.x, icon_c.y - r), ImVec2(icon_c.x, icon_c.y + r * 0.25f), bang_col, stroke);
            fg->AddCircleFilled(ImVec2(icon_c.x, icon_c.y + r * 0.85f), std::max(1.0f, stroke * 0.62f), bang_col, 10);
        } else {
            ui::draw_vector_icon(fg, ui::IconId::Check, icon_c, t_icon_sz, ui::to_imu32(t.live, alpha));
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

    // ---- 1d. 3D projected leader-line hardware callout: placed last into the free HUD space ----
    // Suppressed while any popup / palette / help is open (the card would float over it) and the
    // hover stays valid for --hover-part captures when nothing is open.
    {
        const bool blocked = modal_open() || ui::any_popup_open();
        bench::d3d::HudRegionAllocator hud_alloc(
            bench::d3d::HudRect::from_size(safe_r.x, safe_r.y, safe_r.w, safe_r.h), ui_ctx_.px(10.0f));
        // The scrim's control row and the orientation puck are fixed HUD regions.
        hud_alloc.reserve(bench::d3d::HudRect{
            safe_r.x, strip_row_y - ui_ctx_.px(8.0f), strip_right_x + ui_ctx_.px(8.0f), safe_r.y + safe_r.h});
        if (!puck.empty()) {
            hud_alloc.reserve(puck.inflated(ui_ctx_.px(6.0f)));
        }
        for (const ArRect& h : ar_hud) {
            hud_alloc.reserve(bench::d3d::HudRect{h.x0 - ui_ctx_.px(6.0f), h.y0 - ui_ctx_.px(6.0f), h.x1 + ui_ctx_.px(6.0f), h.y1 + ui_ctx_.px(6.0f)});
        }
        for (const char* nm : {"##QuickStartStrip", "##LaunchVisibilityChip"}) {
            if (const ImGuiWindow* w = ImGui::FindWindowByName(nm); w != nullptr && w->Active && !w->Hidden) {
                hud_alloc.reserve(bench::d3d::HudRect::from_size(w->Pos.x, w->Pos.y, w->Size.x, w->Size.y));
            }
        }
        std::optional<ArRect> hover_card_bounds;
        // 250 ms dwell before the hover card appears (bypassed in deterministic / --hover-part runs).
        const bool same_hit = frame.hovered.has_value() && hover_card_hit_.has_value() &&
                              frame.hovered->kind == hover_card_hit_->kind && frame.hovered->id == hover_card_hit_->id &&
                              frame.hovered->card_part_id == hover_card_hit_->card_part_id;
        if (!same_hit) {
            hover_card_dwell_s_ = 0.0f;
        } else {
            hover_card_dwell_s_ += std::max(0.0f, ui_ctx_.dt_s);
        }
        hover_card_hit_ = frame.hovered;
        const bool dwell_ok = opts_.deterministic || opts_.hover_part_id.has_value() || hover_card_dwell_s_ >= 0.25f;
        hover_card_pending_ = frame.hovered.has_value() && !dwell_ok && !blocked;
        if (!blocked && dwell_ok) {
            draw_hover_leader_callout(vp_r, safe_r, frame, hud_alloc, io.MousePos, &hover_card_bounds);
        }
        if (hover_card_bounds.has_value()) {
            ar_hud.push_back(*hover_card_bounds);
        }
    }
    (void)strip_y;

    // ---- 5. AR pin labels (P): drawn into the 3D viewport window, beneath every HUD element ----
    if (ar_pin_mode_ != ArPinMode::Off && !modal_open()) {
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
    static constexpr const char* kDot = " \xC2\xB7 ";

    // Datasheet margin callouts: net name (signal) + hardware pins (tertiary mono 12) and the live
    // value (secondary, primary while linked), text only over a 1 px readability halo. `·` separates every field (pins · value),
    // `–` is reserved for pin ranges. A part name equal to the net name is not repeated.
    struct Item {
        ArBusRun run;
        std::string net;   // RTL net / port label
        std::string pins;  // "SW2–SW0", "BTNC · P16", "JA"
        std::string value; // "0b101", "0x2A", "1"
        ImVec2 a_lo{};
        ImVec2 a_hi{};
        bool high{false};
        bool is_x{false};
        bool is_z{false};
        HighlightTarget target{};
    };
    std::vector<Item> items;
    std::vector<ArMarginRequest> reqs;
    items.reserve(runs.size());
    reqs.reserve(runs.size());

    ImFont* f_net = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImFont* f_mono = fonts_.mono ? fonts_.mono : fonts_.sans;
    const float net_px = ui_ctx_.font_px(12);
    const float mono_px = ui_ctx_.font_mono_px(12);
    const float field_gap = ui_ctx_.px(8.0f);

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
    // Screen-space bounding box of a board part (nullopt when any corner is behind the camera).
    auto part_bbox = [&](uint32_t part_id) -> std::optional<ArRect> {
        const PartSpec* part = find_part_by_id(part_id);
        if (part == nullptr) {
            return std::nullopt;
        }
        ArRect bb{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p{
                part->center_mm.x + part->size_mm.x * ((corner & 1) ? 0.5f : -0.5f),
                part->center_mm.y + part->size_mm.y * ((corner & 2) ? 0.5f : -0.5f),
                part->center_mm.z + part->size_mm.z * ((corner & 4) ? 0.5f : -0.5f)};
            const Vec4 clip = frame.view_proj.transform_vec4({p.x, p.y, p.z, 1.0f});
            if (!(clip.w > 1e-4f)) {
                return std::nullopt;
            }
            const float sx = vp_r.x + (clip.x / clip.w * 0.5f + 0.5f) * vp_r.w;
            const float sy = vp_r.y + (0.5f - clip.y / clip.w * 0.5f) * vp_r.h;
            bb.x0 = std::min(bb.x0, sx);
            bb.y0 = std::min(bb.y0, sy);
            bb.x1 = std::max(bb.x1, sx);
            bb.y1 = std::max(bb.y1, sy);
        }
        return bb;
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
        it.net = run.label;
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
                const int p = run.pos_lo;
                it.pins = std::string(pfx) + std::to_string(p) + kDot + zedboard_ball_for(run.group, p);
                it.value = ((xm >> p) & 1u) ? "X" : ((zm >> p) & 1u) ? "Z" : (((vals >> p) & 1u) ? "1" : "0");
            } else if (bound) {
                // Live bus value in port-bit order: binary up to 4 bits, hex above (X / Z kept).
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
                if (run.count <= 4) {
                    std::string bin = "0b";
                    for (int bit = run.count - 1; bit >= 0; --bit) {
                        const uint32_t bm = 1u << static_cast<unsigned>(bit);
                        bin.push_back((vx & bm) ? 'X' : (vz & bm) ? 'Z' : ((v & bm) ? '1' : '0'));
                    }
                    it.value = bin;
                } else {
                    static constexpr char kHex[] = "0123456789ABCDEF";
                    const int digits = std::clamp((run.count + 3) / 4, 1, 2); // SW / LD buses are <= 8 bits
                    std::string hex_str = "0x";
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
                    it.value = hex_str;
                }
                it.pins = std::string(pfx) + std::to_string(run.pos_hi) + "\xE2\x80\x93" + pfx + std::to_string(run.pos_lo);
            }
            break;
        }
        case ArPinGroup::Button:
            it.high = ((sin.buttons_val >> run.pos_lo) & 1u) != 0u;
            it.target = highlight_from_deck_btn(run.pos_lo, HighlightSource::ArLabel);
            if (bound && run.pos_lo >= 0 && run.pos_lo < 5) {
                it.pins = std::string(kBtnNames[static_cast<std::size_t>(run.pos_lo)]) + kDot +
                          zedboard_ball_for(run.group, run.pos_lo);
                it.value = it.high ? "1" : "0";
            }
            break;
        case ArPinGroup::Pmod:
            it.target = highlight_from_deck_pmod(run.pos_lo, HighlightSource::ArLabel);
            if (run.pos_lo >= 0 && run.pos_lo < 4) {
                it.pins = bound ? std::string(kBayNames[static_cast<std::size_t>(run.pos_lo)]) : std::string("Pmod");
            }
            break;
        case ArPinGroup::Vga:
            it.target = highlight_from_part(kHlPartVga, HighlightSource::ArLabel);
            if (bound) {
                it.pins = "J10";
            }
            break;
        case ArPinGroup::Clock:
            it.high = true;
            it.target = highlight_from_part(kHlPartZynq, HighlightSource::ArLabel);
            it.pins = std::string("Y9") + kDot + "100 MHz";
            break;
        }

        // "ja  JA" / "BTNC  BTNC · P16": drop a leading part name that repeats the net name.
        if (equals_ci(it.pins, it.net)) {
            it.pins.clear();
        } else if (it.pins.size() > it.net.size() + std::strlen(kDot) &&
                   equals_ci(std::string_view(it.pins).substr(0, it.net.size()), it.net) &&
                   it.pins.compare(it.net.size(), std::strlen(kDot), kDot) == 0) {
            it.pins.erase(0, it.net.size() + std::strlen(kDot));
        }

        ImGui::PushFont(f_net, net_px);
        const ImVec2 net_sz = ImGui::CalcTextSize(it.net.c_str());
        ImGui::PopFont();
        float w = net_sz.x;
        float h = net_sz.y;
        float fields_w = 0.0f; // metadata line of the two-line form
        float fields_h = 0.0f;
        ImGui::PushFont(f_mono, mono_px);
        const float dot_w = ImGui::CalcTextSize(kDot).x;
        bool first_field = true;
        for (const std::string* field : {&it.pins, &it.value}) {
            if (!field->empty()) {
                const ImVec2 fs = ImGui::CalcTextSize(field->c_str());
                w += (first_field ? field_gap : dot_w) + fs.x;
                h = std::max(h, fs.y);
                fields_w += (first_field ? 0.0f : dot_w) + fs.x;
                fields_h = std::max(fields_h, fs.y);
                first_field = false;
            }
        }
        ImGui::PopFont();

        ArMarginRequest q{};
        q.id = static_cast<uint32_t>(items.size());
        q.w = std::ceil(w + ui_ctx_.px(2.0f));
        q.h = std::ceil(h + ui_ctx_.px(2.0f));
        if (fields_w > 0.0f) {
            // Two tidy lines when the single line outgrows the gutter: name, then pins + value.
            q.w2 = std::ceil(std::max(net_sz.x, fields_w) + ui_ctx_.px(2.0f));
            q.h2 = std::ceil(net_sz.y + fields_h + ui_ctx_.px(4.0f));
        }
        q.priority = bound ? 0 : 1;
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
        const auto bb_lo = part_bbox(part_lo);
        const auto bb_hi = part_bbox(part_hi);
        if (bb_lo.has_value() && bb_hi.has_value()) {
            q.part = {std::min(bb_lo->x0, bb_hi->x0), std::min(bb_lo->y0, bb_hi->y0),
                      std::max(bb_lo->x1, bb_hi->x1), std::max(bb_lo->y1, bb_hi->y1)};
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
        reqs.push_back(q);
        items.push_back(std::move(it));
    }
    if (reqs.empty()) {
        return;
    }

    // Board screen bounding box (PCB slab + the tallest connectors); the margin gutters lie outside.
    ArRect board{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    bool board_ok = true;
    for (int corner = 0; corner < 8 && board_ok; ++corner) {
        const Vec3 p{
            (corner & 1) ? kBoardWidthMm * 0.5f : -kBoardWidthMm * 0.5f,
            (corner & 2) ? 16.0f : 0.0f,
            (corner & 4) ? kBoardDepthMm * 0.5f : -kBoardDepthMm * 0.5f};
        const Vec4 clip = frame.view_proj.transform_vec4({p.x, p.y, p.z, 1.0f});
        if (!(clip.w > 1e-4f)) {
            board_ok = false;
            break;
        }
        const float sx = vp_r.x + (clip.x / clip.w * 0.5f + 0.5f) * vp_r.w;
        const float sy = vp_r.y + (0.5f - clip.y / clip.w * 0.5f) * vp_r.h;
        board.x0 = std::min(board.x0, sx);
        board.y0 = std::min(board.y0, sy);
        board.x1 = std::max(board.x1, sx);
        board.y1 = std::max(board.y1, sy);
    }
    const ArRect safe{safe_r.x + ui_ctx_.px(16.0f), safe_r.y + ui_ctx_.px(12.0f),
                      safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(12.0f)};
    if (!board_ok) {
        board = safe; // no gutters: the greedy fallback places the labels
    }
    ArMarginParams params{};
    params.gap = ui_ctx_.px(20.0f);
    params.spacing = ui_ctx_.px(4.0f);
    params.min_gutter = ui_ctx_.px(120.0f);
    params.lead_pad = ui_ctx_.px(6.0f);
    params.fallback.gap = ui_ctx_.px(12.0f);
    params.fallback.step = ui_ctx_.px(5.0f);
    params.fallback.margin = ui_ctx_.px(4.0f);
    params.fallback.anchor_r = ui_ctx_.px(4.0f);
    params.fallback.bracket_h = ui_ctx_.px(10.0f);
    for (const PartSpec& part : kBoardParts) {
        if (part.interactive) {
            if (const auto bb = part_bbox(part.id)) {
                params.interactive.push_back(*bb);
            }
        }
    }
    const std::vector<ArMarginPlacement> placed = solve_ar_margin_labels(reqs, safe, board, hud, params);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool vp_hovered = GImGui->HoveredWindow == vw;
    const float hair = ui_ctx_.stroke(1.0f);
    const ImU32 halo = ui::to_imu32(t.is_dark ? t.canvas_edge : t.canvas_center, t.is_dark ? 0.85f : 0.90f);
    auto halo_text = [&](ImVec2 pos, ImU32 col, const char* txt) {
        const float o = hair;
        dl->AddText(ImVec2(pos.x - o, pos.y), halo, txt);
        dl->AddText(ImVec2(pos.x + o, pos.y), halo, txt);
        dl->AddText(ImVec2(pos.x, pos.y - o), halo, txt);
        dl->AddText(ImVec2(pos.x, pos.y + o), halo, txt);
        dl->AddText(pos, col, txt);
    };
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const ArMarginPlacement& pl = placed[i];
        if (!pl.visible) {
            continue;
        }
        const Item& it = items[i];
        const ArMarginRequest& q = reqs[i];
        const ImVec2 p0(ui_ctx_.snap(pl.rect.x0), ui_ctx_.snap(pl.rect.y0));
        const ImVec2 p1(ui_ctx_.snap(pl.rect.x1), ui_ctx_.snap(pl.rect.y1));
        const bool hovered = vp_hovered && mouse.x >= p0.x && mouse.x <= p1.x && mouse.y >= p0.y && mouse.y <= p1.y;
        if (hovered) {
            ar_hover_next_ = it.target;
        }
        const bool lit = hovered || (focus.valid() && focus.source != HighlightSource::ArLabel &&
                                     focus.has_parts() && it.target.has_parts() &&
                                     focus.part_min <= it.target.part_max && it.target.part_min <= focus.part_max);
        // Uniform leader: neutral text_secondary for every net, signal only while hovered / linked.
        const ImU32 line_col = lit ? ui::to_imu32(t.signal, 0.95f) : ui::to_imu32(t.text_secondary, 0.70f);

        // Leader (orthogonal out of the label, then 45 degrees onto the anchor) over a 1 px halo.
        ImVec2 target(q.ax, q.ay);
        auto stroke = [&](ImVec2 a, ImVec2 b) {
            dl->AddLine(a, b, halo, hair + ui_ctx_.px(2.0f));
            dl->AddLine(a, b, line_col, hair);
        };
        if (q.is_bus) {
            // Thin bus bracket between the end anchors, offset away from the board edge.
            const bool above = (pl.rect.y0 + pl.rect.y1) * 0.5f <= q.ay;
            const float off = ui_ctx_.px(7.0f) * (above ? -1.0f : 1.0f);
            const ImVec2 b0(it.a_lo.x, it.a_lo.y + off);
            const ImVec2 b1(it.a_hi.x, it.a_hi.y + off);
            target = ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f);
            stroke(b0, b1);
            stroke(b0, it.a_lo);
            stroke(b1, it.a_hi);
        }
        if (pl.margin) {
            const ImVec2 attach(pl.attach_x, pl.attach_y);
            const ImVec2 elbow(pl.elbow_x, pl.elbow_y);
            // Recompute the 45 degree elbow against the drawn target (bus brackets shift it).
            const float dy = std::abs(target.y - attach.y);
            const bool left = pl.side == ArSide::Left;
            float ex = left ? target.x - dy : target.x + dy;
            ex = left ? std::max(ex, attach.x) : std::min(ex, attach.x);
            (void)elbow;
            const ImVec2 e2(ex, attach.y);
            stroke(attach, e2);
            stroke(e2, target);
        } else {
            stroke(ImVec2(pl.attach_x, pl.attach_y), target);
        }
        // 3 pt anchor dot (state-tinted) -- the only mark on the board itself.
        ColorRgba dot = t.text_secondary;
        if (it.is_x) {
            dot = t.warn;
        } else if (it.is_z) {
            dot = t.text_tertiary;
        } else if (it.high) {
            dot = t.live; // one encoding for inputs and outputs: lit = live, idle = neutral
        }
        for (const ImVec2& a : q.is_bus ? std::vector<ImVec2>{it.a_lo, it.a_hi} : std::vector<ImVec2>{it.a_lo}) {
            dl->AddCircleFilled(a, ui_ctx_.px(2.5f), halo, 12);
            dl->AddCircleFilled(a, ui_ctx_.px(1.5f), ui::to_imu32(dot), 10);
        }

        // A label that fell back onto the board (no gutter could hold it) gets a quiet raised
        // pill so its text never renders raw over the white PCB silkscreen.
        if (!pl.margin) {
            const float pad = ui_ctx_.px(3.0f);
            const ImVec2 b0(p0.x - pad, p0.y - ui_ctx_.px(1.0f));
            const ImVec2 b1(p1.x + pad, p1.y + ui_ctx_.px(1.0f));
            dl->AddRectFilled(b0, b1, ui::to_imu32(t.raised, 0.90f), ui_ctx_.px(4.0f));
            dl->AddRect(b0, b1, ui::to_imu32(t.hairline_float), ui_ctx_.px(4.0f), 0, hair);
        }

        // Text only: net (signal) · pins (tertiary mono 12) · value (secondary); right-aligned in the left gutter.
        // The wrapped form stacks the name over "pins · value", both flush to the board-facing edge.
        const bool right_align = pl.margin && pl.side == ArSide::Left;
        const float text_w = pl.wrapped ? q.w2 : q.w;
        float tx = right_align ? p1.x - (text_w - ui_ctx_.px(2.0f)) : p0.x + ui_ctx_.px(1.0f);
        float mid = (p0.y + p1.y) * 0.5f;
        ImGui::PushFont(f_net, net_px);
        const ImVec2 nsz = ImGui::CalcTextSize(it.net.c_str());
        if (pl.wrapped) {
            const float net_x = right_align ? p1.x - nsz.x - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f);
            halo_text(ui_ctx_.snap(ImVec2(net_x, p0.y + ui_ctx_.px(1.0f))),
                      ui::to_imu32(it.run.port.empty() ? t.text_secondary : t.signal), it.net.c_str());
            mid = p1.y - (p1.y - p0.y - nsz.y - ui_ctx_.px(2.0f)) * 0.5f;
            float line_w = 0.0f;
            ImGui::PopFont();
            ImGui::PushFont(f_mono, mono_px);
            bool fw_first = true;
            for (const std::string* field : {&it.pins, &it.value}) {
                if (!field->empty()) {
                    line_w += (fw_first ? 0.0f : ImGui::CalcTextSize(kDot).x) + ImGui::CalcTextSize(field->c_str()).x;
                    fw_first = false;
                }
            }
            ImGui::PopFont();
            ImGui::PushFont(f_net, net_px);
            tx = right_align ? p1.x - line_w - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f);
        } else {
            halo_text(ui_ctx_.snap(ImVec2(tx, mid - nsz.y * 0.5f)),
                      ui::to_imu32(it.run.port.empty() ? t.text_secondary : t.signal), it.net.c_str());
            tx += nsz.x;
        }
        ImGui::PopFont();
        ImGui::PushFont(f_mono, mono_px);
        bool first_field = true;
        for (const std::string* field : {&it.pins, &it.value}) {
            if (field->empty()) {
                continue;
            }
            if (first_field) {
                if (!pl.wrapped) {
                    tx += field_gap;
                }
            } else {
                halo_text(ui_ctx_.snap(ImVec2(tx, mid - ImGui::CalcTextSize(kDot).y * 0.5f)),
                          ui::to_imu32(t.text_tertiary), kDot);
                tx += ImGui::CalcTextSize(kDot).x;
            }
            first_field = false;
            const ImVec2 fs = ImGui::CalcTextSize(field->c_str());
            const bool is_value = field == &it.value;
            ColorRgba fc = t.text_tertiary;
            if (is_value && it.is_x) {
                fc = t.warn;
            } else if (is_value) {
                fc = lit ? t.text_primary : t.text_secondary; // live values read above the metadata
            }
            halo_text(ui_ctx_.snap(ImVec2(tx, mid - fs.y * 0.5f)), ui::to_imu32(fc), field->c_str());
            tx += fs.x;
        }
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
    if (net_id == 16u && (opts_.demo_mode || has_snapshot_ || !board_power_on_)) {
        // One authoritative physical position (Demo, frozen while SW8 is off, or the worker).
        return (bit < 8u && ((physical_switches() >> bit) & 1u)) ? "1" : "0";
    }
    if (opts_.demo_mode) {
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
        // Dragging taller than the lanes need hands the height to the user; dragging back below
        // it returns to auto-size.
        scope_drawer_user_sized_ = scope_content_h_pt_ > 0.0f && layout_.bottom_px > scope_content_h_pt_ + 0.5f;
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
    const float card_w = std::max(ui_ctx_.px(300.0f), std::min(ui_ctx_.px(1040.0f), win_w - margin * 2.0f));
    const int n_cols = card_w >= ui_ctx_.px(820.0f) ? 3 : (card_w >= ui_ctx_.px(540.0f) ? 2 : 1);
    static constexpr std::array<std::array<int, 4>, 3> kCols3{{{0, 2, 5, -1}, {1, 3, -1, -1}, {4, 6, -1, -1}}};
    static constexpr std::array<std::array<int, 4>, 2> kCols2{{{0, 2, 3, 5}, {1, 4, 6, -1}}};

    const float row_h = ui_ctx_.px(28.0f);
    const float title_h = ui_ctx_.px(26.0f);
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
    float strip_h = strip_lead + strip_title_h + strip_cap_h + ui_ctx_.px(3.0f) + strip_lbl_h;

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
    // leader line has a clear run from its keycap down to the part. If the full shortcut list and
    // the leaders cannot both fit, the list wins: a sheet that never scrolls beats a diagram.
    bool show_strip = true;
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
                show_strip = false;
            }
        }
    }
    show_strip = show_strip && min_anchor_y < FLT_MAX;
    if (!show_strip) {
        strip_h = 0.0f;
        card_h = std::min(win_h - margin * 2.0f, header_h + body_h + pad * 2.0f);
        card_y = std::max(margin, (win_h - card_h) * 0.42f);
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
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(20));
    dl->AddText(ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(origin.y)), ui::to_imu32(t.text_primary), "Keyboard & mouse");
    const float title_line = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    dl->AddText(
        ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(origin.y + title_line + ui_ctx_.px(4.0f))),
        ui::to_imu32(t.text_secondary),
        "Press Ctrl+K to search every command.");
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
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            bdl->AddText(ImVec2(ui_ctx_.snap(x0), ui_ctx_.snap(y)), ui::to_imu32(t.accent_primary), sec.title);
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
    if (show_strip) {
        const float strip_top = cmax.y - pad - strip_h;
        ui::crisp_hline(dl, ui_ctx_, origin.x, origin.x + inner_w, strip_top + ui_ctx_.px(4.0f), ui::to_imu32(t.border));
        const float title_y = strip_top + strip_lead;
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        dl->AddText(ImVec2(ui_ctx_.snap(origin.x), ui_ctx_.snap(title_y)), ui::to_imu32(t.accent_primary), "Board keys");
        const float title_w = ImGui::CalcTextSize("Board keys").x;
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
            ImGui::PushFont(fonts_.mono != nullptr ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(11));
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
    // Leave room for the 56 pt orientation puck (top-right, 16 pt inset).
    const float right_bound = safe_r.x + safe_r.w - ui_ctx_.px(16.0f + 56.0f + 12.0f);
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
