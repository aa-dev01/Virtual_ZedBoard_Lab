#include "app.hpp"
#include "artifacts.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/scope_truth.hpp"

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

constexpr uint64_t kPlClockPeriodPs = 10'000ULL;

const char* lighting_rig_ui_label(LightingRig rig) noexcept {
    return rig == LightingRig::KeyShot ? "Bright" : (rig == LightingRig::DarkLab ? "Dramatic" : "Studio");
}

bool equals_ci(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

bool contains_token_ci(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    auto alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        if (!equals_ci(hay.substr(i, needle.size()), needle)) continue;
        const bool l = (i == 0u) || !alnum(hay[i - 1u]) || !alnum(needle.front());
        const bool r = (i + needle.size() == hay.size()) || !alnum(hay[i + needle.size()]) || !alnum(needle.back());
        if (l && r) return true;
    }
    return false;
}

void draw_speed_glyph(ImDrawList* dl, ImVec2 c, float sz, ImU32 col, bool slow) {
    if (!dl) return;
    const float h = sz * 0.5f, st = std::max(1.0f, sz * 0.11f);
    if (slow) {
        const float r = h * 0.92f;
        dl->AddCircle(c, r, col, 20, st);
        dl->AddLine(c, ImVec2(c.x, c.y - r * 0.62f), col, st);
        dl->AddLine(c, ImVec2(c.x + r * 0.48f, c.y + r * 0.10f), col, st);
        return;
    }
    const ImVec2 bolt[6]{{c.x + h * 0.22f, c.y - h}, {c.x + h * 0.02f, c.y - h * 0.14f}, {c.x + h * 0.52f, c.y - h * 0.14f},
                         {c.x - h * 0.22f, c.y + h}, {c.x - h * 0.02f, c.y + h * 0.14f}, {c.x - h * 0.52f, c.y + h * 0.14f}};
    dl->AddConcavePolyFilled(bolt, 6, col);
}

struct PartAnchor { ImVec2 pos{}; float radius{0.0f}; };

bool project_pt(const SceneFrame& frame, const Rect& vp, const Vec3& p, ImVec2& out, float clip_lim = 1.0f) noexcept {
    const Vec4 c = frame.view_proj.transform_vec4({p.x, p.y, p.z, 1.0f});
    if (!(c.w > 1e-4f)) return false;
    const float nx = c.x / c.w, ny = c.y / c.w;
    if (!std::isfinite(nx) || !std::isfinite(ny) || nx < -clip_lim || nx > clip_lim || ny < -clip_lim || ny > clip_lim) return false;
    out = ImVec2(vp.x + (nx * 0.5f + 0.5f) * vp.w, vp.y + (0.5f - ny * 0.5f) * vp.h);
    return true;
}

std::optional<PartAnchor> project_part_top(const SceneFrame& frame, const Rect& vp, uint32_t part_id) noexcept {
    const PartSpec* p = find_part_by_id(part_id);
    if (!p || vp.w <= 1.0f || vp.h <= 1.0f) return std::nullopt;
    const Vec3 top{p->center_mm.x, p->center_mm.y + p->size_mm.y * 0.5f, p->center_mm.z};
    if (frame.camera_pos.y <= top.y) return std::nullopt;
    PartAnchor a{};
    if (!project_pt(frame, vp, top, a.pos)) return std::nullopt;
    ImVec2 e{};
    if (project_pt(frame, vp, {top.x + p->size_mm.x * 0.5f, top.y, top.z}, e)) a.radius = std::max(a.radius, std::hypot(e.x - a.pos.x, e.y - a.pos.y));
    if (project_pt(frame, vp, {top.x, top.y, top.z + p->size_mm.z * 0.5f}, e)) a.radius = std::max(a.radius, std::hypot(e.x - a.pos.x, e.y - a.pos.y));
    return a;
}

// Bug #7 fix: project rotated OBB corners (not axis-aligned corners) for yawed parts.
std::optional<ArRect> project_part_bbox(const SceneFrame& frame, const Rect& vp, uint32_t part_id) noexcept {
    const PartSpec* part = find_part_by_id(part_id);
    if (!part) return std::nullopt;
    const OBB obb = OBB::from_center_size_yaw(part->center_mm, part->size_mm, part->yaw_deg);
    ArRect bb{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 p = obb.center
            + obb.axis_x * (((corner & 1) ? 1.0f : -1.0f) * obb.half_extents.x)
            + obb.axis_y * (((corner & 2) ? 1.0f : -1.0f) * obb.half_extents.y)
            + obb.axis_z * (((corner & 4) ? 1.0f : -1.0f) * obb.half_extents.z);
        ImVec2 s{};
        if (!project_pt(frame, vp, p, s, 1e6f)) return std::nullopt;
        bb.x0 = std::min(bb.x0, s.x); bb.y0 = std::min(bb.y0, s.y);
        bb.x1 = std::max(bb.x1, s.x); bb.y1 = std::max(bb.y1, s.y);
    }
    return bb;
}

} // namespace

void Bench3dApp::draw_top_bar(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float s = (std::isfinite(ui_ctx_.dpi_scale) && ui_ctx_.dpi_scale > 0.0f) ? ui_ctx_.dpi_scale : 1.0f;
    ui::ScopedWindow win("##TopBar", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse, ImVec2(0, 0), 0.0f, -1.0f, t.chrome);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float mid_y = r.y + r.h * 0.5f, hl = ui_ctx_.stroke(1.0f), bar_bot = ui_ctx_.snap(r.y + r.h);
    dl->AddRectFilled(ImVec2(r.x, bar_bot - hl), ImVec2(r.x + r.w, bar_bot), ui::to_imu32(composite_over(t.hairline, t.chrome)));

    const bool slow_act = slow_clock_.active(), slow_run = slow_act && slow_running_;
    const char* st_lbl = "Paused"; ColorRgba st_col = t.text_tertiary; bool st_sem = false;
    if (!board_power_on_) { st_lbl = "Powered off"; st_col = t.fault; st_sem = true; }
    else if (opts_.demo_mode) { if (demo_running_ || slow_run) { st_lbl = "Running"; st_col = t.live; st_sem = true; } }
    else if (!client_) { st_lbl = "Offline"; st_col = t.fault; st_sem = true; }
    else if (!has_snapshot_) st_lbl = "Syncing";
    else if (snapshot_.state == State::paused && slow_run && slow_motion_available()) { st_lbl = "Running"; st_col = t.live; st_sem = true; }
    else if (snapshot_.state == State::paused) st_lbl = "Paused";
    else if (snapshot_.state == State::faulted) { st_lbl = "Faulted"; st_col = t.fault; st_sem = true; }
    else if (snapshot_.state == State::exited) st_lbl = "Exited";
    else { st_lbl = "Running"; st_col = t.live; st_sem = true; }

    const SessionSource ssrc = opts_.demo_mode ? SessionSource::Demo
        : (!client_ ? SessionSource::Offline : ((has_snapshot_ && snapshot_.mode != 0u) ? SessionSource::Arm : SessionSource::Pl));
    const bool is_run = board_power_on_ && (opts_.demo_mode ? (demo_running_ || slow_run) : (live() && (snapshot_.state == State::running || (slow_run && slow_motion_available()))));
    const bool can_run = board_power_on_ && (opts_.demo_mode || live());
    const bool can_step = board_power_on_ && (opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u));
    const bool can_rst = opts_.demo_mode || static_cast<bool>(client_);
    const bool spd_en = pacing_available() || slow_motion_available();
    const SpeedMode smode = current_speed_mode();

    const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
    const std::string tstr = format_clock_ps(clk_ps), cstr = group_thousands(clk_ps / kPlClockPeriodPs) + " cycles";
    const std::string design = design_chip_text(), plbl = project_button_label();
    ImVec2 tsz, csz, wmsz;
    { ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(17)); tsz = ImGui::CalcTextSize(tstr.c_str()); }
    { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(13)); csz = ImGui::CalcTextSize(cstr.c_str()); }
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); wmsz = ImGui::CalcTextSize("Virtual ZedBoard"); }
    const float hb_slot = ui_ctx_.px(14.0f);

    static constexpr std::array<const char*, 3> kWsL{"Bench", "Scope", "Video"};
    static constexpr std::array<const char*, 3> kWsT{"Bench \xC2\xB7 board only", "Scope \xC2\xB7 board + logic analyzer", "Video \xC2\xB7 board + VGA monitor"};
    const std::array<const char*, 3> kWsK{shortcut_keycap(ShortcutAction::WorkspaceBench), shortcut_keycap(ShortcutAction::WorkspaceScope), shortcut_keycap(ShortcutAction::WorkspaceVideo)};

    TopBarMetrics m{};
    m.wordmark = wmsz.x / s;
    m.tabs = ui::studio_segments_width(ui_ctx_, kWsL.data(), 3, 12.0f) / s;
    m.tabs_compact = ui::studio_segments_width(ui_ctx_, kWsL.data(), 3, 6.0f) / s;
    m.run = std::max(ui::studio_button_width(ui_ctx_, {.label = "Pause", .icon = ui::IconId::Pause, .min_w = 76.0f}),
                     ui::studio_button_width(ui_ctx_, {.label = "Run", .icon = ui::IconId::Play, .min_w = 76.0f})) / s;
    m.clock = std::max(84.0f, (hb_slot + tsz.x) / s);
    m.cycles = std::max(64.0f, csz.x / s);
    {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
        float lw = 0, sw = 0, srcw = 0;
        for (const SpeedMode sm : kSpeedMenuOrder) lw = std::max(lw, ImGui::CalcTextSize(speed_mode_short_label(sm)).x);
        for (const char* l : {"Running", "Paused", "Powered off", "Offline", "Syncing", "Faulted", "Exited"}) sw = std::max(sw, ImGui::CalcTextSize(l).x);
        for (const SessionSource sc : {SessionSource::Demo, SessionSource::Pl, SessionSource::Arm, SessionSource::Offline}) {
            const auto sv = session_source_label(sc); srcw = std::max(srcw, ImGui::CalcTextSize(sv.data(), sv.data() + sv.size()).x);
        }
        const float sepw = ImGui::CalcTextSize(" \xC2\xB7 ").x, dw = ui_ctx_.px(13.0f);
        m.speed = std::max(70.0f, (lw + ui_ctx_.px(22.0f)) / s);
        m.status_source = (srcw + dw) / s;
        m.status_short = (srcw + sepw + sw + dw) / s;
    }
    m.project = ui::studio_button_width(ui_ctx_, {.label = plbl.c_str(), .icon = ui::IconId::Folder}) / s;

    const TopBarPlan plan = plan_top_bar(r.w / s, 1.0f, m);
    top_bar_min_pt_ = std::max(top_bar_min_pt_, top_bar_min_width(m));
    const float ch = ui_ctx_.px(32.0f), cy = std::round(mid_y - ch * 0.5f), igap = ui_ctx_.px(m.icon_gap);

    // Left zone
    float lx = r.x + ui_ctx_.px(plan.edge_pad);
    const float msz = ui_ctx_.px(m.mark);
    ui::draw_vector_icon(dl, ui::IconId::ChipZ, ui_ctx_.snap(ImVec2(lx + msz * 0.5f, mid_y)), msz, ui::to_imu32(t.text_primary));
    lx += msz;
    if (plan.show_wordmark) {
        lx += ui_ctx_.px(m.wordmark_gap);
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); dl->AddText(ui_ctx_.snap(ImVec2(lx, mid_y - wmsz.y * 0.5f)), ui::to_imu32(t.text_primary), "Virtual ZedBoard"); }
        lx += wmsz.x;
    }
    lx += ui_ctx_.px(m.mark_gap);
    ImGui::SetCursorScreenPos(ImVec2(lx, r.y));
    if (const int wc = ui::studio_segments(ui_ctx_, "##TopWorkspace", kWsL.data(), 3, static_cast<int>(layout_.mode),
                                           ui::SegStyle::Underline, r.y, bar_bot, hl, plan.tabs_full ? 12.0f : 6.0f, kWsT.data(), kWsK.data());
        wc >= 0 && wc != static_cast<int>(layout_.mode)) {
        set_workspace_mode(workspace_mode_from_int(wc));
    }
    const float left_end = lx + ui_ctx_.px(plan.tabs_full ? m.tabs : m.tabs_compact);

    // Right zone
    const float cw = plan.center_w * s;
    const float right_start = std::max(r.x + r.w - plan.right_w * s, left_end + ui_ctx_.px(m.zone_gap) * 2.0f + cw);
    float rx = right_start;
    {
        const float pw = plan.show_design_name ? m.project : m.icon_btn;
        const std::string ptip = opts_.project_path.empty() ? "Open a Vivado project or HDL files" : ("Open or rebuild a project \xC2\xB7 " + opts_.project_path.string());
        ImGui::SetCursorScreenPos(ImVec2(rx, cy));
        if (ui::studio_button(ui_ctx_, "##TopProject", {.label = plan.show_design_name ? plbl.c_str() : nullptr, .icon = ui::IconId::Folder, .tooltip = ptip.c_str(),
                                                        .shortcut = shortcut_keycap(ShortcutAction::OpenProject), .tone = project_open_ ? ui::BtnTone::Selected : ui::BtnTone::Ghost, .height = 32.0f, .min_w = pw})) {
            toggle_project_sheet();
        }
        rx += ui_ctx_.px(pw + m.project_gap);

        const float sw = ui_ctx_.px(plan.status_text ? m.status_short : (plan.show_source ? m.status_source : m.status_dot));
        ImGui::SetCursorScreenPos(ImVec2(rx, cy)); ImGui::Dummy(ImVec2(sw, ch));
        const bool sh = ImGui::IsItemHovered();
        float tx = rx;
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const float ty = ui_ctx_.snap(mid_y - ImGui::GetTextLineHeight() * 0.5f);
            auto put = [&](std::string_view s0, ColorRgba col) {
                dl->AddText(ImVec2(ui_ctx_.snap(tx), ty), ui::to_imu32(col), s0.data(), s0.data() + s0.size());
                tx += ImGui::CalcTextSize(s0.data(), s0.data() + s0.size()).x;
            };
            const bool off = ssrc == SessionSource::Offline;
            if (plan.status_text || plan.show_source) {
                put(session_source_label(ssrc), off ? (st_sem ? st_col : t.text_secondary) : t.text_secondary);
                if (plan.status_text && !off) { put(" \xC2\xB7 ", t.text_tertiary); put(st_lbl, st_sem ? st_col : t.text_secondary); }
                tx += ui_ctx_.px(7.0f);
            } else tx += ui_ctx_.px(3.0f);
        }
        dl->AddCircleFilled(ui_ctx_.snap(ImVec2(tx + ui_ctx_.px(3.0f), mid_y)), ui_ctx_.px(3.0f), ui::to_imu32(st_col), 14);
        if (sh) {
            std::string tip = top_bar_status_text(ssrc, st_lbl, {}, false);
            if (!design.empty()) {
                tip = (!rtl_bindings_.top_module().empty() ? ("RTL top: " + design + " \xC2\xB7 " + std::to_string(rtl_bindings_.board_pin_count()) + " board pins bound \xC2\xB7 ")
                                                           : ("Session profile: " + design + " \xC2\xB7 ")) + tip;
            }
            ui::studio_tooltip(ui_ctx_, tip.c_str());
        }
        rx += sw + ui_ctx_.px(m.status_gap);
    }

    const char* kc_pal = shortcut_keycap(ShortcutAction::CommandPalette);
    const char* kc_insp = shortcut_keycap(ShortcutAction::ToggleInspector);
    const char* kc_help = shortcut_keycap(ShortcutAction::Help);
    if (plan.show_search && plan.search_field) {
        const float cmd_w = ui_ctx_.px(m.search_field);
        const ImVec2 f0(rx, cy), f1(rx + cmd_w, cy + ch);
        ImGui::SetCursorScreenPos(f0);
        const bool clk = ImGui::InvisibleButton("##TopCmdTrigger", ImVec2(cmd_w, ch), ImGuiButtonFlags_EnableNav);
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::crisp_frame(dl, ui_ctx_, f0, f1, ui::to_imu32(hov ? t.pressed : t.selected), 0u, ui_ctx_.px(6.0f));
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, f0, f1, ui_ctx_.px(6.0f));
        ui::draw_vector_icon(dl, ui::IconId::Search, ui_ctx_.snap(ImVec2(f0.x + ui_ctx_.px(17.0f), mid_y)), ui_ctx_.px(14.0f), ui::to_imu32(t.text_tertiary));
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(f0.x + ui_ctx_.px(32.0f), mid_y - ImGui::CalcTextSize("Search commands").y * 0.5f)), ui::to_imu32(t.text_tertiary), "Search commands"); }
        { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(12)); const ImVec2 ks = ImGui::CalcTextSize(kc_pal); dl->AddText(ui_ctx_.snap(ImVec2(f1.x - ui_ctx_.px(10.0f) - ks.x, mid_y - ks.y * 0.5f)), ui::to_imu32(t.text_tertiary), kc_pal); }
        if (hov) ui::studio_tooltip(ui_ctx_, "Command palette", kc_pal);
        ui::xray_last_item(ui_ctx_, kc_pal);
        if (clk) open_command_palette();
        rx += cmd_w + igap;
    } else if (plan.show_search) {
        ImGui::SetCursorScreenPos(ImVec2(rx, cy));
        if (ui::ghost_icon_button(ui_ctx_, "##TopCmdIcon", ui::IconId::Search, "Command palette", kc_pal, m.icon_btn, palette_open_)) execute_command(StudioCmd::TogglePalette);
        rx += ui_ctx_.px(m.icon_btn) + igap;
    }
    ImGui::SetCursorScreenPos(ImVec2(rx, cy));
    if (ui::ghost_icon_button(ui_ctx_, "##TopInspector", ui::IconId::PanelRight, "Hardware Inspector", kc_insp, m.icon_btn, layout_.right_open)) execute_command(StudioCmd::ToggleInspector);
    rx += ui_ctx_.px(m.icon_btn) + igap;
    const bool is_dark = active_theme_ == ThemeId::ObsidianStudio;
    ImGui::SetCursorScreenPos(ImVec2(rx, cy));
    if (ui::ghost_icon_button(ui_ctx_, "##TopTheme", is_dark ? ui::IconId::Sun : ui::IconId::Moon, is_dark ? "Switch to the light theme" : "Switch to the dark theme", nullptr, m.icon_btn)) {
        set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
    }
    rx += ui_ctx_.px(m.icon_btn) + igap;
    ImGui::SetCursorScreenPos(ImVec2(rx, cy));
    if (ui::ghost_icon_button(ui_ctx_, "##TopOverflow", ui::IconId::OverflowDots, "More \xC2\xB7 view, panels, appearance, shortcuts", kc_help, m.icon_btn, ImGui::IsPopupOpen("##StudioOverflowMenu"))) {
        ImGui::OpenPopup("##StudioOverflowMenu");
    }

    // Center zone
    const float lo_cx = left_end + ui_ctx_.px(m.zone_gap), hi_cx = right_start - ui_ctx_.px(m.zone_gap) - cw;
    float cx = std::round(hi_cx >= lo_cx ? std::clamp(r.x + (r.w - cw) * 0.5f, lo_cx, hi_cx) : lo_cx);
    {
        const float rw = plan.run_label ? m.run : m.transport_btn;
        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopRunPause", {
                .label = plan.run_label ? (is_run ? "Pause" : "Run") : nullptr,
                .icon = is_run ? ui::IconId::Pause : ui::IconId::Play,
                .tooltip = !board_power_on_ ? board_power_run_blocked_tooltip() : (is_run ? "Pause simulation" : "Run simulation"),
                .shortcut = shortcut_keycap(ShortcutAction::RunPause),
                .tone = is_run ? ui::BtnTone::Selected : ui::BtnTone::Run, .height = 32.0f, .min_w = rw, .disabled = !can_run})) trigger_run_pause();
        cx += ui_ctx_.px(rw + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopStep", {
                .icon = ui::IconId::Step,
                .tooltip = !board_power_on_ ? board_power_run_blocked_tooltip() : (can_step ? "Step one cycle" : "Step is available in PL-only sessions"),
                .shortcut = shortcut_keycap(ShortcutAction::Step), .height = 32.0f, .min_w = m.transport_btn, .disabled = !can_step})) trigger_step();
        cx += ui_ctx_.px(m.transport_btn + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopReset", {
                .icon = ui::IconId::Reset, .tooltip = "Reset board", .shortcut = shortcut_keycap(ShortcutAction::Reset),
                .height = 32.0f, .min_w = m.transport_btn, .disabled = !can_rst})) trigger_reset();
        cx += ui_ctx_.px(m.transport_btn + m.readout_gap);

        const float clkw = ui_ctx_.px(m.clock);
        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        ImGui::Dummy(ImVec2(clkw + (plan.show_cycles ? ui_ctx_.px(m.readout_inner_gap + m.cycles) : 0.0f), ch));
        if (ImGui::IsItemHovered()) {
            ui::studio_tooltip(ui_ctx_, (plan.show_cycles ? "Simulated time \xC2\xB7 PL clock cycles (FCLK0, 100 MHz)" : ("Simulated time \xC2\xB7 " + cstr + " (FCLK0, 100 MHz)")).c_str());
        }
        if (is_run || (slow_act && slow_pulse_t_ > 0.0f)) {
            const float dr = ui_ctx_.px(3.0f); const ImVec2 dc = ui_ctx_.snap(ImVec2(cx + dr, mid_y));
            ColorRgba dcol = t.live; float beat = 0.0f;
            if (!opts_.deterministic) {
                if (slow_act) { beat = slow_pulse_t_; if (beat > 0.0f) dcol = ui::lerp_rgba(dcol, t.signal, std::min(1.0f, beat * 1.4f)); }
                else {
                    const double hz = opts_.demo_mode ? 1e5 : ((pacing_mode_ == SimPacingMode::RealTime1x || !(std::isfinite(throughput_) && throughput_ > 0.0)) ? 1e8 : throughput_);
                    heartbeat_phase_ = std::fmod(heartbeat_phase_ + std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f) * std::clamp(0.6f + 0.3f * static_cast<float>(std::log10(std::max(1.0, hz))), 0.6f, 3.5f), 1.0f);
                    const float sv = std::sin(heartbeat_phase_ * 6.2831853f); beat = 0.5f * sv * sv * sv * sv;
                }
            }
            dl->AddCircleFilled(dc, dr * (1.6f + beat), ui::to_imu32(dcol, 0.20f + 0.28f * beat), 16);
            dl->AddCircleFilled(dc, dr, ui::to_imu32(dcol), 14);
        }
        { ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(17)); dl->AddText(ui_ctx_.snap(ImVec2(cx + hb_slot, mid_y - tsz.y * 0.5f)), ui::to_imu32(t.text_primary), tstr.c_str()); }
        cx += clkw;
        if (plan.show_cycles) {
            cx += ui_ctx_.px(m.readout_inner_gap);
            { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(cx, mid_y - csz.y * 0.5f)), ui::to_imu32(t.text_secondary), cstr.c_str()); }
            cx += ui_ctx_.px(m.cycles);
        }
        cx += ui_ctx_.px(m.readout_inner_gap);

        const float pw = ui_ctx_.px(plan.speed_text ? m.speed : m.speed_glyph);
        const ImVec2 s0(cx, cy), s1(cx + pw, cy + ch);
        ImGui::SetCursorScreenPos(s0);
        const bool pop = ImGui::IsPopupOpen("##SpeedMenu");
        const bool clk = spd_en && ImGui::InvisibleButton("##TopSpeed", ImVec2(pw, ch), ImGuiButtonFlags_EnableNav);
        if (!spd_en) ImGui::Dummy(ImVec2(pw, ch));
        const bool hov = spd_en && ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hov || pop) ui::crisp_frame(dl, ui_ctx_, s0, s1, ui::to_imu32(pop ? t.selected : t.hover), 0u, ui_ctx_.px(6.0f));
        if (spd_en && ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, s0, s1, ui_ctx_.px(6.0f));
        const ColorRgba fg = !spd_en ? t.text_disabled : (slow_act ? t.signal : ((hov || pop) ? t.text_primary : t.text_secondary));
        const float chv = ui_ctx_.px(8.0f);
        if (plan.speed_text) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const char* sl = speed_mode_short_label(smode); const ImVec2 ss = ImGui::CalcTextSize(sl);
            dl->AddText(ui_ctx_.snap(ImVec2(s0.x + ui_ctx_.px(6.0f), mid_y - ss.y * 0.5f)), ui::to_imu32(fg), sl);
            if (spd_en) ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(s0.x + ui_ctx_.px(12.0f) + ss.x + chv * 0.5f, mid_y)), chv, ui::to_imu32(fg));
        } else {
            draw_speed_glyph(dl, ui_ctx_.snap(ImVec2(s0.x + ui_ctx_.px(10.5f), mid_y)), ui_ctx_.px(13.0f), ui::to_imu32(fg), slow_act);
            if (spd_en) ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(s1.x - ui_ctx_.px(4.0f) - chv * 0.5f, mid_y)), chv, ui::to_imu32(fg));
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !pop && !clk) {
            ui::studio_tooltip(ui_ctx_, spd_en ? "Simulation speed \xC2\xB7 slow motion 0.5\xE2\x80\x93" "100 Hz, 1\xC3\x97 real-time or Turbo" : "Speed mode available in Live PL or Demo");
        }
        if (clk) ImGui::OpenPopup("##SpeedMenu");
        ImGui::SetNextWindowPos(ImVec2(s0.x, bar_bot + ui_ctx_.px(6.0f)), ImGuiCond_Appearing);
        ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(244.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
        if (ImGui::BeginPopup("##SpeedMenu")) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            ui::section_label(ui_ctx_, "Simulation speed", false); draw_speed_menu_items(); ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Overflow popup menu
    ImGui::SetNextWindowPos(ImVec2(r.x + r.w - ui_ctx_.px(plan.edge_pad), bar_bot + ui_ctx_.px(6.0f)), ImGuiCond_Appearing, ImVec2(1, 0));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(260.0f), 0.0f), ImVec2(ui_ctx_.px(320.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    if (ImGui::BeginPopup("##StudioOverflowMenu")) {
        bool first = true;
        auto sec = [&](const char* s0) { ui::section_label(ui_ctx_, s0, !first); first = false; };
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
        sec("Project");
        if (ImGui::MenuItem("Open\xE2\x80\xA6", shortcut_keycap(ShortcutAction::OpenProject))) open_project_sheet();
        if (ImGui::MenuItem("Rebuild", shortcut_keycap(ShortcutAction::RebuildProject), false, !opts_.project_path.empty())) rebuild_project();
        if (!plan.speed_text) { sec("Simulation speed"); draw_speed_menu_items(); }
        sec("View");
        if (ImGui::MenuItem("Fit board in view", shortcut_keycap(ShortcutAction::FitBoard))) fit_board_to_view();
        bool ortho = scene_.camera().ortho_mode;
        if (ImGui::MenuItem("Flat (orthographic) view", shortcut_keycap(ShortcutAction::ToggleOrtho), &ortho)) execute_command(StudioCmd::ToggleOrtho);
        if (ImGui::BeginMenu("Pin labels")) {
            static constexpr std::array<const char*, 3> kAr{"Off", "Bound pins", "All pins"};
            for (int i = 0; i < 3; ++i) if (ImGui::MenuItem(kAr[static_cast<std::size_t>(i)], nullptr, static_cast<int>(ar_pin_mode_) == i)) { ar_pin_mode_ = static_cast<ArPinMode>(i); external_dirty_ = true; }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Lighting")) {
            for (int i = 0; i < 3; ++i) { const auto rg = static_cast<LightingRig>(i); if (ImGui::MenuItem(lighting_rig_ui_label(rg), nullptr, active_rig_ == rg)) set_lighting_rig(rg); }
            ImGui::EndMenu();
        }
        sec("Panels");
        if (ImGui::MenuItem("Inspector", kc_insp, layout_.right_open)) execute_command(StudioCmd::ToggleInspector);
        if (ImGui::MenuItem("Switch and LED panel", nullptr, layout_.deck_open)) { layout_.deck_open = !layout_.deck_open; external_dirty_ = true; }
        if (ImGui::MenuItem("Logic analyzer", shortcut_keycap(ShortcutAction::WorkspaceScope), layout_.bottom_open)) execute_command(StudioCmd::ToggleScope);
        if (ImGui::MenuItem("VGA monitor", shortcut_keycap(ShortcutAction::WorkspaceVideo), vga_.open)) toggle_vga_monitor();
        if (vga_.open && ImGui::MenuItem(layout_.vga_popped_out ? "Dock the VGA monitor" : "Pop out the VGA monitor")) execute_command(StudioCmd::ToggleVgaPopout);
        if (ImGui::MenuItem("Reset layout")) {
            const auto km = layout_.mode; const bool kv = vga_.open, kp = layout_.vga_popped_out;
            layout_ = {}; layout_.vga_popped_out = kp; set_workspace_mode(km);
            if (kv && !vga_.open) open_vga_monitor();
            request_board_fit(false); external_dirty_ = true;
        }
        sec("Appearance");
        if (ImGui::MenuItem("Dark theme", nullptr, is_dark) && !is_dark) set_theme(ThemeId::ObsidianStudio);
        if (ImGui::MenuItem("Light theme", nullptr, !is_dark) && is_dark) set_theme(ThemeId::PrecisionLab);
        if (ImGui::BeginMenu("Text size")) {
            for (int pct : {80, 90, 100, 110, 125, 150, 175}) {
                char l[24]; std::snprintf(l, sizeof(l), pct == 100 ? "%d%% (default)" : "%d%%", pct);
                const float z = static_cast<float>(pct) / 100.0f;
                if (ImGui::MenuItem(l, nullptr, std::abs(text_zoom_ - z) < 0.005f)) set_text_zoom(z);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Larger", shortcut_keycap(ShortcutAction::TextLarger))) execute_command(StudioCmd::TextLarger);
            if (ImGui::MenuItem("Smaller", shortcut_keycap(ShortcutAction::TextSmaller))) execute_command(StudioCmd::TextSmaller);
            ImGui::EndMenu();
        }
        sec("Help and diagnostics");
        if (ImGui::MenuItem("Keyboard shortcuts", kc_help) && !help_open_) toggle_help_overlay();
        if (ImGui::MenuItem("Search commands", kc_pal)) open_command_palette();
        if (ImGui::MenuItem("Quick start", nullptr, !quick_start_dismissed_, onboarding_interactive())) {
            quick_start_dismissed_ = !quick_start_dismissed_;
            if (!quick_start_dismissed_ && std::all_of(quick_start_done_.begin(), quick_start_done_.end(), [](bool d) { return d; })) {
                quick_start_done_.fill(false); has_last_seen_leds_ = false;
            }
            save_onboarding_state(); external_dirty_ = true;
        }
        if (ImGui::MenuItem("Frame rate and render details", shortcut_keycap(ShortcutAction::TelemetryHud), &show_telemetry_)) external_dirty_ = true;
        if (ImGui::BeginMenu("Graphics quality")) {
            static constexpr std::array<std::pair<const char*, std::optional<QualityTier>>, 3> kQ{{{"Automatic", std::nullopt}, {"GPU (4x MSAA)", QualityTier::Gpu}, {"Software (FXAA)", QualityTier::Software}}};
            for (int i = 0; i < 3; ++i) if (ImGui::MenuItem(kQ[static_cast<std::size_t>(i)].first, nullptr, tier_choice_ == i)) {
                tier_choice_ = i; renderer_.set_tier_override(kQ[static_cast<std::size_t>(i)].second); external_dirty_ = true;
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Save a picture of the board")) export_viewport_screenshot();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void Bench3dApp::draw_speed_menu_items() {
    const ThemeTokens& t = *ui_ctx_.theme;
    const SpeedMode cur = current_speed_mode();
    const bool sok = slow_motion_available(), pok = pacing_available();
    for (std::size_t i = 0; i < kSpeedMenuOrder.size(); ++i) {
        const SpeedMode m = kSpeedMenuOrder[i];
        if (i == 4u) ImGui::Separator();
        const bool en = is_slow_motion(m) ? sok : (m == SpeedMode::MaxSpeed ? (pok || (opts_.demo_mode && slow_clock_.active())) : pok);
        const bool sel = (m == cur) && (is_slow_motion(m) ? sok : (pok || opts_.demo_mode));
        if (ImGui::MenuItem(speed_mode_menu_label(m), nullptr, sel, en) && !sel) set_speed_mode(m);
    }
    ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(232.0f));
    ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s",
                       !sok ? "Speed control applies in Demo and live PL sessions"
                            : (!pok ? "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Turbo returns to normal Demo speed \xC2\xB7 1\xC3\x97 RT needs a live PL simulation"
                                    : "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Space pauses"));
    ImGui::PopTextWrapPos();
}

void Bench3dApp::draw_viewport(const Rect& r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io, float dt_s) {
    (void)frame;
    ui::ScopedWindow win("##Viewport3D", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    const ImVec2 avail = ImGui::GetContentRegionAvail(), origin = ImGui::GetCursorScreenPos();
    if (renderer_.color_texture_id() && avail.x > 1.0f && avail.y > 1.0f) {
        ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.color_texture_id())), avail, ImVec2(0, 1), ImVec2(1, 0));
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##ViewportInteract", ImVec2(std::max(1.0f, avail.x), std::max(1.0f, avail.y)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();

    std::optional<PickHit> cur_hov;
    if (!(modal_open() || ui::any_popup_open())) {
        if (hov && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) cur_hov = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r);
        else if (!hov && opts_.hover_part_id) if (const auto* f = find_part_by_id(*opts_.hover_part_id)) cur_hov = PickHit{PickHit::Kind::Part, f->id, 0.0f, f->center_mm};
    }
    scene_.set_hovered(cur_hov);
    if (hov && is_actionable_hover(cur_hov)) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        note_viewport_interaction();
        pressed_hit_ = cur_hov; left_dragging_ = pressed_interactive_part_ = false;
        if (cur_hov && cur_hov->kind == PickHit::Kind::PmodCard && cur_hov->card_part_id == kPmodCardPartIdAcl) {
            dragging_acl_card_ = pressed_interactive_part_ = true; scene_.set_selected(cur_hov);
        } else if (cur_hov && cur_hov->kind == PickHit::Kind::Part) {
            if (const auto* p = find_part_by_id(cur_hov->id)) {
                if (p->kind == PartKind::TactButton && p->bit_index >= 0) {
                    pressed_interactive_part_ = true; held_3d_button_ = static_cast<unsigned>(p->bit_index);
                    press_button(*held_3d_button_, true, ButtonSource::Pointer3d);
                    if (!opts_.deterministic) { click_pulse_ = highlight_from_part(p->id); click_pulse_t_ = 0.18f; }
                } else if (p->id == kPartIdPowerSwitch || (p->kind == PartKind::SlideSwitch && p->interactive)) {
                    pressed_interactive_part_ = true;
                }
            }
        }
    }

    if (dragging_acl_card_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (std::abs(io.MouseDelta.x) > 1e-4f || std::abs(io.MouseDelta.y) > 1e-4f) {
            left_dragging_ = external_dirty_ = true;
            apply_acl_drag_delta(io.MouseDelta.x, io.MouseDelta.y, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg);
            mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); sync_demo_acl_from_state();
            if (!opts_.demo_mode) {
                if (const uint64_t now = monotonic_ns(); now - last_acl_drag_send_ns_ >= 50'000'000ULL) { send_pmod_cards_command(); last_acl_drag_send_ns_ = now; }
            }
        }
    } else if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && !pressed_interactive_part_) {
        left_dragging_ = external_dirty_ = true; auto_frame_ = false;
        if (io.KeyShift) scene_.camera().pan_screen(io.MouseDelta.x, io.MouseDelta.y, r.h);
        else { scene_.camera().orbit(-io.MouseDelta.x * 0.34f, io.MouseDelta.y * 0.34f, std::max(dt_s, 1e-3f)); orbit_drag_active_ = true; note_hint_orbit(); }
    }
    if (dragging_acl_card_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { dragging_acl_card_ = false; send_pmod_cards_command(); last_acl_drag_send_ns_ = monotonic_ns(); }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (held_3d_button_) { press_button(*held_3d_button_, false, ButtonSource::Pointer3d); held_3d_button_.reset(); }
        if (!left_dragging_ && pressed_hit_ && is_card_hit_valid(*pressed_hit_)) {
            scene_.set_selected(pressed_hit_);
            if (pressed_hit_->kind == PickHit::Kind::PmodPin) toggle_probe_net(pressed_hit_->id);
            else if (pressed_hit_->kind == PickHit::Kind::PmodCard) {
                if (pressed_hit_->card_part_id != kPmodCardPartIdAcl) { active_right_tab_ = 1; layout_.right_open = external_dirty_ = true; }
            } else if (const auto* p = find_part_by_id(pressed_hit_->id)) {
                if (p->kind != PartKind::PcbSlab) note_hint_part_click();
                if (p->id == kPartIdPowerSwitch) { toggle_board_power(); if (!opts_.deterministic) { click_pulse_ = highlight_from_part(p->id); click_pulse_t_ = 0.18f; } }
                else if (p->kind == PartKind::SlideSwitch && p->interactive && p->bit_index >= 0) { toggle_switch(static_cast<unsigned>(p->bit_index)); if (!opts_.deterministic) { click_pulse_ = highlight_from_part(p->id); click_pulse_t_ = 0.18f; } }
                else if (p->kind == PartKind::OledModule) { active_right_tab_ = 1; layout_.right_open = external_dirty_ = true; }
                else if (p->kind == PartKind::VgaPort) { open_vga_monitor(); external_dirty_ = true; }
                else if (p->kind != PartKind::TactButton && p->kind != PartKind::PcbSlab) open_inspector_for_part(p->id);
            }
        }
        pressed_hit_.reset(); left_dragging_ = pressed_interactive_part_ = false;
    }

    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        note_viewport_interaction(); rmb_press_pos_ = io.MousePos; rmb_press_hit_ = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r); rmb_tracking_ = true; rmb_dragged_ = false;
    }
    if (rmb_tracking_ && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x, dy = io.MousePos.y - rmb_press_pos_.y;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || dx * dx + dy * dy >= 9.0f) rmb_dragged_ = true;
    }
    if ((hov || act) && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f))) {
        if (rmb_tracking_ && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f)) rmb_dragged_ = true;
        auto_frame_ = false; external_dirty_ = true;
        if (io.KeyShift || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f)) scene_.camera().pan_screen(io.MouseDelta.x, io.MouseDelta.y, r.h);
        else { scene_.camera().orbit(-io.MouseDelta.x * 0.34f, io.MouseDelta.y * 0.34f, std::max(dt_s, 1e-3f)); orbit_drag_active_ = true; note_hint_orbit(); }
    }
    if (rmb_tracking_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x, dy = io.MousePos.y - rmb_press_pos_.y;
        if (!rmb_dragged_ && dx * dx + dy * dy < 25.0f && rmb_press_hit_ && rmb_press_hit_->kind == PickHit::Kind::PmodPin) {
            context_menu_pin_net_ = rmb_press_hit_->id; scene_.set_selected(rmb_press_hit_); ImGui::OpenPopup("##PinContextMenu"); external_dirty_ = true;
        }
        rmb_tracking_ = rmb_dragged_ = false; rmb_press_hit_.reset();
    }
    if (hov && std::abs(io.MouseWheel) > 1e-4f) {
        if (auto_frame_) note_viewport_interaction();
        auto_frame_ = false;
        const auto piv = scene_.cursor_pivot(io.MousePos.x, io.MousePos.y, r, safe_r);
        scene_.camera().zoom(io.MouseWheel, piv ? &*piv : nullptr, opts_.deterministic);
        external_dirty_ = true;
    }
    if (orbit_drag_active_ && !ImGui::IsMouseDown(0) && !ImGui::IsMouseDown(1) && !ImGui::IsMouseDown(2)) {
        orbit_drag_active_ = false;
        if (!opts_.deterministic && scene_.camera().release_orbit()) external_dirty_ = true;
    }

    // Per-pin right-click context menu
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(10.0f), ui_ctx_.px(8.0f)));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface1, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
    if (ImGui::BeginPopup("##PinContextMenu")) {
        if (context_menu_pin_net_) {
            const uint32_t nid = *context_menu_pin_net_;
            const auto* meta = find_pmod_pin_meta(nid);
            const bool pv_ok = has_valid_pmod_visual();
            const PmodPinVisual pv = pv_ok ? current_pmod_pin_visual(nid) : PmodPinVisual{};
            const uint8_t aflt = pv_ok ? pv.fault : (live() && (analyzer_status_.active_fault_mask & (1ULL << nid)) ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[nid])) : static_cast<uint8_t>(PmodPinFault::kNone));
            const bool can = opts_.demo_mode || live();
            if (meta) {
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_primary), "%s \xC2\xB7 Pin %u \xC2\xB7 Net %u (%s)", meta->name, meta->pin_number, nid, meta->ball); }
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                if (!pv_ok) ImGui::TextColored(ui::to_imvec4(aflt ? t.accent_danger : t.text_secondary), "%s \xC2\xB7 %s%s", pmod_unavailable_label(), aflt ? "Fault: " : "", aflt ? pmod_fault_label(aflt) : meta->role);
                else ImGui::TextColored(ui::to_imvec4(aflt ? t.accent_danger : t.text_secondary), "%s \xC2\xB7 %s \xC2\xB7 %s%s", pmod_level_label(pv.level), pmod_dir_label(pv.direction), aflt ? "Fault: " : "", aflt ? pmod_fault_label(aflt) : meta->role);
            }
            ImGui::Separator();
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            if (ImGui::MenuItem(is_pmod_net_probed(nid) ? "Remove from the Scope" : "Show in the Scope")) toggle_probe_net(nid);
            if (ImGui::MenuItem("Trigger the Scope on this pin")) {
                selected_net_ = static_cast<int>(nid); if (!layout_.bottom_open) set_workspace_mode(WorkspaceMode::Scope);
                show_toast("The Scope now triggers on " + (meta ? std::string(meta->name) : ("Net " + std::to_string(nid)))); external_dirty_ = true;
            }
            ImGui::Separator();
            static constexpr std::array<std::tuple<const char*, uint8_t, FaultKind>, 5> kF{{
                {"Break: stuck at 0", PmodPinFault::kStuck0, FaultKind::stuck_0}, {"Break: stuck at 1", PmodPinFault::kStuck1, FaultKind::stuck_1},
                {"Break: not connected", PmodPinFault::kOpen, FaultKind::open_z}, {"Break: unknown (X)", PmodPinFault::kStuckX, FaultKind::force_x},
                {"Break: inverted", PmodPinFault::kInvert, FaultKind::invert},
            }};
            for (const auto& [l, pf, fk] : kF) if (ImGui::MenuItem(l, nullptr, aflt == pf, can)) inject_pin_fault(nid, fk);
            ImGui::Separator();
            if (ImGui::MenuItem("Repair", nullptr, false, can && aflt != PmodPinFault::kNone)) clear_pin_fault(nid);
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2); ImGui::PopStyleVar(2);
}

void Bench3dApp::open_inspector_for_part(uint32_t part_id) noexcept {
    const PartSpec* p = find_part_by_id(part_id);
    layout_.right_open = external_dirty_ = true;
    active_right_tab_ = (p && p->kind == PartKind::PmodHeader2x6 && part_id >= 28u && part_id <= 31u) ? 1 : 0;
}

void Bench3dApp::show_toast(std::string message, bool is_error, float duration_s) {
    toast_msg_ = std::move(message); toast_is_error_ = is_error;
    toast_remaining_s_ = is_error ? std::max(duration_s, 4.5f) : duration_s; external_dirty_ = true;
}

void Bench3dApp::export_viewport_screenshot() {
    uint32_t w = 0, h = 0; std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || !w || !h) { show_toast("Screenshot export failed (viewport unavailable)", true); return; }
    const auto dir = ensure_private_screenshot_dir();
    if (!dir) { show_toast("Screenshot export failed (private cache directory unavailable)", true); return; }
    const std::time_t nt = std::time(nullptr); std::tm tm{}; localtime_r(&nt, &tm);
    char stamp[32]; std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
    std::filesystem::path saved; std::string err;
    if (write_png_rgba_unique(*dir, std::string("zedboard_") + stamp, w, h, rgba.data(), saved, err, false, 100)) show_toast("Saved " + saved.filename().string());
    else show_toast("Failed to save screenshot PNG: " + err, true);
}

std::optional<Bench3dApp::CalloutDetails> Bench3dApp::describe_hover_callout(const PickHit& hit) const {
    CalloutDetails d{};
    if (hit.kind == PickHit::Kind::PmodCard) {
        const char* pn = pmod_port_name(hit.card_port);
        if (hit.card_part_id == kPmodCardPartIdOled) {
            const bool on = opts_.demo_mode ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on) : (has_live_pmod_oled_ && live_pmod_oled_.display_on);
            const unsigned con = opts_.demo_mode ? pmod_oled_demo_.contrast : (has_live_pmod_oled_ ? live_pmod_oled_.contrast : 0u);
            d.badge = std::string("Pmod OLED \xC2\xB7 Port ") + pn; d.title = "128x32 SSD1306 Snap-On Display";
            d.status_line = std::string(on ? "ON" : "OFF") + " \xC2\xB7 Contrast " + std::to_string(con); d.hint = "Click to select Pmod OLED";
            const auto tf = pmod_oled_card_transform(hit.card_port); d.world_anchor = tf ? (tf->obb.center + Vec3{0, 3, 0}) : hit.hit_mm;
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdAcl) {
            char tb[64], sb[72];
            std::snprintf(tb, sizeof(tb), "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0", static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg));
            d.badge = std::string("Pmod ACL (ADXL345) \xC2\xB7 Port ") + pn; d.title = tb; d.hint = "Drag LMB to tilt";
            if (opts_.demo_mode || has_matching_live_pmod_acl(hit.card_port)) {
                const auto g = opts_.demo_mode ? pmod_acl_demo_.gravity_vector() : bench::Vec3{live_pmod_acl_.raw_x / 256.0f, live_pmod_acl_.raw_y / 256.0f, live_pmod_acl_.raw_z / 256.0f};
                std::snprintf(sb, sizeof(sb), "X %+.2fg  Y %+.2fg  Z %+.2fg", static_cast<double>(g.x), static_cast<double>(g.y), static_cast<double>(g.z));
                d.status_line = sb;
            } else d.status_line = "Waiting for worker";
            const auto tf = pmod_acl_card_transform(hit.card_port, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg);
            d.world_anchor = tf ? (tf->obb.center + Vec3{0, 3, 0}) : hit.hit_mm;
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdSsd) {
            const bool lssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ && live_pmod_ssd_.port == static_cast<uint8_t>(hit.card_port);
            const uint8_t m0 = opts_.demo_mode ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu) : (lssd ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
            const uint8_t m1 = opts_.demo_mode ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu) : (lssd ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
            char tb[48], sb[48];
            std::snprintf(tb, sizeof(tb), "Dual 7-Segment [%c%c]", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0));
            d.badge = "Pmod SSD \xC2\xB7 Port " + (pmod_cards_.ssd_dual_port >= 0 ? (std::string(pn) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port)) : std::string(pn));
            d.title = tb; d.hint = "Click to select Pmod SSD";
            if (opts_.demo_mode) { std::snprintf(sb, sizeof(sb), "Demo 0x%02X \xC2\xB7 7-Seg POV", demo_ssd_value_); d.status_line = sb; }
            else if (lssd) { std::snprintf(sb, sizeof(sb), "%s \xC2\xB7 D1:0x%02X D0:0x%02X", (live_pmod_ssd_.flags & kPmodSsdVisualMuxActive) ? "POV Mux" : "Static", m1, m0); d.status_line = sb; }
            else d.status_line = "Waiting for worker";
            const auto tf = pmod_ssd_card_transform(hit.card_port); d.world_anchor = tf ? (tf->obb.center + Vec3{0, 3, 0}) : hit.hit_mm;
            return d;
        }
        return std::nullopt;
    }
    if (hit.kind == PickHit::Kind::PmodPin) {
        for (const auto& pin : pmod_pin_specs()) {
            if (pin.net_id != hit.id) continue;
            const auto* meta = find_pmod_pin_meta(pin.net_id);
            const bool pv_ok = has_valid_pmod_visual();
            const PmodPinVisual pv = pv_ok ? current_pmod_pin_visual(pin.net_id) : PmodPinVisual{};
            const uint8_t aflt = pv_ok ? pv.fault : (live() && (analyzer_status_.active_fault_mask & (1ULL << pin.net_id)) ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[pin.net_id])) : static_cast<uint8_t>(PmodPinFault::kNone));
            d.badge = meta ? (std::string(meta->name) + " \xC2\xB7 Pin " + std::to_string(meta->pin_number) + " (" + meta->ball + ")")
                           : (std::string(pin.port_name) + " \xC2\xB7 Pin " + std::to_string(pin.pin_number));
            d.title = meta ? ("Net " + std::to_string(pin.net_id) + " \xC2\xB7 " + meta->role) : ("Pmod Signal \xC2\xB7 Net " + std::to_string(pin.net_id));
            if (pv_ok) { d.status_line = std::string(pmod_level_label(pv.level)) + " \xC2\xB7 " + pmod_dir_label(pv.direction); d.logic_level = pv.level; d.has_logic_level = true; }
            else d.status_line = pmod_unavailable_label();
            if (aflt) d.fault_badge = std::string("Fault: ") + pmod_fault_label(aflt);
            d.probed_badge = is_pmod_net_probed(pin.net_id); d.hint = "Click: Probe \xC2\xB7 Right-click: Fault";
            d.world_anchor = {pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.6f, pin.pin_tip_mm.z};
            return d;
        }
        return std::nullopt;
    }
    const PartSpec* part = find_part_by_id(hit.id);
    if (!part || !part->id) return std::nullopt;
    d.badge = std::string(part->name);
    d.world_anchor = {part->center_mm.x, part->center_mm.y + part->size_mm.y * 0.5f + 0.6f, part->center_mm.z};
    bool pin_in_badge = false;
    if (!rtl_bindings_.empty()) {
        const RtlPinBinding* rb = (part->id >= 1u && part->id <= 8u) ? rtl_bindings_.switch_bit(static_cast<int>(8u - part->id))
                                : (part->id >= 9u && part->id <= 16u) ? rtl_bindings_.led_bit(static_cast<int>(16u - part->id))
                                : (part->id >= 18u && part->id <= 22u) ? rtl_bindings_.button_bit(static_cast<int>(part->id - 18u))
                                : (part->id == 50u ? rtl_bindings_.clock() : nullptr);
        if (rb) { d.badge += " \xC2\xB7 " + rb->ball + " \xC2\xB7 " + rtl_bindings_.bit_label(*rb); pin_in_badge = true; }
        else if (part->id >= 28u && part->id <= 31u) {
            if (const std::size_t n = rtl_bindings_.pmod_bay_count(static_cast<int>(part->id - 28u)))
                d.status_line = std::to_string(n) + (n == 1u ? " RTL pin bound" : " RTL pins bound");
        }
    }
    auto ap = [&](std::string& dst) { if (!part->pin_label.empty() && !pin_in_badge) { dst += " \xC2\xB7 "; dst.append(part->pin_label); } };
    switch (part->kind) {
    case PartKind::SlideSwitch:
        if (part->interactive && part->bit_index >= 0) {
            d.title = "Slide Switch"; ap(d.title);
            d.title += (format_net_bit(16u, static_cast<uint32_t>(part->bit_index)) == "1") ? " \xC2\xB7 ON" : " \xC2\xB7 OFF";
            d.hint = "Click to toggle";
        } else if (part->id == kPartIdPowerSwitch) {
            d.title = std::string("Power Switch \xC2\xB7 SW8 \xC2\xB7 ") + (board_power_on_ ? "ON" : "OFF");
            d.hint = board_power_on_ ? "Click to power off \xC2\xB7 Power-on resets board" : "Click to power on \xC2\xB7 Power-on resets board";
        } else { d.title = "Power Switch"; ap(d.title); d.hint = "Click to inspect"; }
        break;
    case PartKind::TactButton:
        d.title = "Pushbutton"; ap(d.title);
        d.hint = (part->id == 25u) ? "Click to reconfigure PL" : (part->id == 26u) ? "Click to reset board"
               : ((part->id == 23u || part->id == 24u) ? (opts_.demo_mode ? "Hold to press \xC2\xB7 PS MIO (not wired to PL)" : "PS MIO ARM/PS mode only (not wired to PL)") : "Hold to press");
        break;
    case PartKind::OledModule: d.title = "128x32 OLED \xC2\xB7 SPI Display"; d.hint = "Click to open Pmod OLED"; break;
    case PartKind::VgaPort:
        d.title = "DE-15 VGA \xC2\xB7 12-bit 4:4:4"; d.hint = "Click to open VGA Monitor";
        if (!board_power_on_) d.status_line = "NO SIGNAL";
        else if (opts_.demo_mode) d.status_line = "DEMO \xC2\xB7 640x480";
        else if (client_ && client_->vga_attached() && vga_.source == static_cast<uint32_t>(VgaSource::Live))
            d.status_line = (vga_.has_frame && vga_.info.width && vga_.info.height) ? (std::to_string(vga_.info.width) + "x" + std::to_string(vga_.info.height)) : "LIVE";
        else d.status_line = "NO SIGNAL";
        break;
    case PartKind::LedSmd:
        d.title = "SMD LED"; ap(d.title);
        if (part->signal_net_id >= 0 && part->bit_index >= 0) d.title += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
        d.hint = "Click to inspect"; break;
    case PartKind::Heatsink: d.title = "Zynq-7000 XC7Z020"; ap(d.title); d.hint = "Click to inspect SoC"; break;
    case PartKind::PmodHeader2x6:
        d.badge = std::string(part->silkscreen.empty() ? part->name : part->silkscreen);
        d.title = "2x6 Pmod Header"; ap(d.title);
        d.hint = (part->id >= 28u && part->id <= 31u) ? "Click for Pmod tab \xC2\xB7 hover pins" : "Hover individual pins"; break;
    case PartKind::Rj45Jack:     d.title = "Gigabit Ethernet RJ-45"; ap(d.title); d.hint = "Click to inspect"; break;
    case PartKind::FmcConnector: d.title = "FMC-LPC Expansion"; ap(d.title); d.hint = "Click to inspect"; break;
    default: d.title = std::string(part->silkscreen.empty() ? part->name : part->silkscreen); ap(d.title); d.hint = "Click to inspect"; break;
    }
    return d;
}

void Bench3dApp::draw_hover_leader_callout(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const HudRegionAllocator& alloc, const ImVec2& cursor_px, std::optional<ArRect>* bounds_out) {
    if (!frame.hovered || !hud_dl_) return;
    const auto d = describe_hover_callout(*frame.hovered);
    if (!d) return;
    ImVec2 anc{};
    if (!project_pt(frame, vp_r, d->world_anchor, anc, 1.05f)) return;
    if (anc.x < safe_r.x + ui_ctx_.px(8.0f) || anc.x > safe_r.x + safe_r.w - ui_ctx_.px(8.0f) ||
        anc.y < safe_r.y + ui_ctx_.px(8.0f) || anc.y > safe_r.y + safe_r.h - ui_ctx_.px(8.0f)) return;

    const ThemeTokens& t = *ui_ctx_.theme;
    ImVec2 tsz, hsz;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); tsz = ImGui::CalcTextSize(d->title.c_str()); }
    { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); hsz = ImGui::CalcTextSize(d->hint.c_str()); }

    struct Span { std::string txt; ColorRgba col; };
    std::vector<Span> meta;
    if (!d->badge.empty() && !contains_token_ci(d->title, d->badge)) meta.push_back({d->badge, t.text_secondary});
    if (!d->status_line.empty()) {
        ColorRgba sc = t.text_primary;
        if (d->has_logic_level) sc = d->logic_level == PmodPinLevel::kHigh ? t.live : (d->logic_level == PmodPinLevel::kX ? t.warn : t.text_secondary);
        meta.push_back({d->status_line, sc});
    }
    if (d->probed_badge) meta.push_back({"PROBED", t.signal});
    if (!d->fault_badge.empty()) meta.push_back({d->fault_badge, t.fault});

    const char* kSep = " \xC2\xB7 ";
    float mw = 0.0f, mh = 0.0f, sepw = 0.0f;
    {
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        sepw = ImGui::CalcTextSize(kSep).x;
        for (std::size_t i = 0; i < meta.size(); ++i) {
            const ImVec2 s = ImGui::CalcTextSize(meta[i].txt.c_str());
            mw += s.x + (i ? sepw : 0.0f); mh = std::max(mh, s.y);
        }
    }
    const float px = ui_ctx_.px(12.0f), py = ui_ctx_.px(10.0f), rg = ui_ctx_.px(4.0f);
    const float cw = std::round(std::max({tsz.x, mw, hsz.x}) + px * 2.0f);
    const float ch = std::round(tsz.y + (!meta.empty() ? rg + mh : 0.0f) + (!d->hint.empty() ? rg + hsz.y : 0.0f) + py * 2.0f);
    const auto placed = alloc.place_card(cw, ch, {anc.x, anc.y}, {cursor_px.x, cursor_px.y}, ui_ctx_.px(44.0f));
    if (!placed) return;

    const ImVec2 c0(std::round(placed->x0), std::round(placed->y0)), c1(std::round(placed->x0 + cw), std::round(placed->y0 + ch));
    if (bounds_out) *bounds_out = ArRect{c0.x, c0.y, c1.x, c1.y};
    const bool right = (c0.x + c1.x) * 0.5f >= anc.x;
    const ImVec2 att(right ? c0.x : c1.x, std::clamp(anc.y + (((c0.y + c1.y) * 0.5f < anc.y) ? -1.0f : 1.0f) * ui_ctx_.px(24.0f), c0.y + ui_ctx_.px(10.0f), c1.y - ui_ctx_.px(10.0f)));
    const ImVec2 elb(anc.x + (right ? 1.0f : -1.0f) * std::min(ui_ctx_.px(24.0f), std::abs(att.x - anc.x)), att.y);
    hover_card_visible_ = true;

    const float hair = ui_ctx_.stroke(1.0f);
    const ImU32 halo = ui::to_imu32(t.canvas_edge, t.is_dark ? 0.55f : 0.35f);
    const ImVec2 pts[3]{anc, elb, att};
    hud_dl_->AddPolyline(pts, 3, halo, ImDrawFlags_None, hair + ui_ctx_.px(2.0f));
    hud_dl_->AddPolyline(pts, 3, ui::to_imu32(t.text_secondary, 0.70f), ImDrawFlags_None, hair);
    hud_dl_->AddCircleFilled(anc, ui_ctx_.px(2.5f), halo, 14);
    hud_dl_->AddCircleFilled(anc, ui_ctx_.px(1.5f), ui::to_imu32(t.text_primary), 12);

    const float rnd = ui_ctx_.px(10.0f);
    ui::draw_soft_shadow(hud_dl_, c0, c1, rnd, t.shadow_float, ui_ctx_.px(t.shadow_float_blur * 0.5f), ui_ctx_.px(t.shadow_float_y * 0.5f));
    ui::crisp_frame(hud_dl_, ui_ctx_, c0, c1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), rnd);

    float ry = c0.y + py;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); hud_dl_->AddText(ui_ctx_.snap(ImVec2(c0.x + px, ry)), ui::to_imu32(t.text_primary), d->title.c_str()); }
    ry += tsz.y;
    if (!meta.empty()) {
        ry += rg; float mx = c0.x + px;
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        for (std::size_t i = 0; i < meta.size(); ++i) {
            if (i) { hud_dl_->AddText(ui_ctx_.snap(ImVec2(mx, ry)), ui::to_imu32(t.text_secondary), kSep); mx += sepw; }
            hud_dl_->AddText(ui_ctx_.snap(ImVec2(mx, ry)), ui::to_imu32(meta[i].col), meta[i].txt.c_str());
            mx += ImGui::CalcTextSize(meta[i].txt.c_str()).x;
        }
        ry += mh;
    }
    if (!d->hint.empty()) {
        ry += rg; ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
        hud_dl_->AddText(ui_ctx_.snap(ImVec2(c0.x + px, ry)), ui::to_imu32(t.text_secondary), d->hint.c_str());
    }
}

float Bench3dApp::measure_camera_strip(const Rect& safe_r, float& strip_right_x) const {
    static constexpr std::array<const char*, 5> kL{"Angle", "Top", "I/O", "Pmod", "Ports"};
    const float edge = ui_ctx_.px(16.0f), pad = ui_ctx_.px(8.0f);
    float pw = 0.0f;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); for (const char* l : kL) pw += std::round(ImGui::CalcTextSize(l).x + pad * 2.0f); }
    const float w = pw + ui_ctx_.px(12.0f + 28.0f * 2.0f + 4.0f);
    strip_right_x = std::round(safe_r.x + edge - pad) + w;
    return w;
}

void Bench3dApp::draw_camera_strip(const Rect& safe_r, float strip_w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    static constexpr std::array<const char*, 5> kL{"Angle", "Top", "I/O", "Pmod", "Ports"};
    static constexpr std::array<const char*, 5> kT{"Three-quarter view", "Straight from above", "Close-up of switches, LEDs and display", "Close-up of the Pmod ports", "Close-up of the rear connectors"};
    static constexpr std::array<ShortcutAction, 5> kK{ShortcutAction::CameraHero, ShortcutAction::CameraTop, ShortcutAction::CameraIo, ShortcutAction::CameraPmod, ShortcutAction::CameraPorts};
    static constexpr std::array<int, 5> kM{0, 1, 2, 3, 4};
    const float edge = ui_ctx_.px(16.0f), rh = ui_ctx_.px(28.0f), pad = ui_ctx_.px(8.0f);
    const float x0 = std::round(safe_r.x + edge - pad), ry = std::round(safe_r.y + safe_r.h - edge - rh);

    ui::ScopedWindow win("##CameraStrip", ImVec2(x0, ry), ImVec2(strip_w, rh),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cx = x0;
    for (std::size_t i = 0; i < 5u; ++i) {
        float lw = 0.0f;
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); lw = std::round(ImGui::CalcTextSize(kL[i]).x + pad * 2.0f); }
        const bool active = kM[i] == active_preset_;
        ImGui::SetCursorScreenPos(ImVec2(cx, ry));
        ImGui::PushID(static_cast<int>(i));
        const bool clk = ImGui::InvisibleButton("##CamPreset", ImVec2(lw, rh), ImGuiButtonFlags_EnableNav);
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered(), foc = ui::show_keyboard_focus_ring();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float ht = ui_ctx_.animate_id(id, hov || foc, 0.12f);
        {
            ui::ScopedFont sf(active ? ui_ctx_.semi() : fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 ts = ImGui::CalcTextSize(kL[i]);
            const float ty = ry + (rh - ts.y) * 0.5f - ui_ctx_.px(2.0f);
            dl->AddText(ui_ctx_.snap(ImVec2(cx + (lw - ts.x) * 0.5f, ty)), ui::to_imu32(active ? t.text_primary : ui::lerp_rgba(t.text_secondary, t.text_primary, ht)), kL[i]);
            if (active) dl->AddCircleFilled(ui_ctx_.snap(ImVec2(cx + lw * 0.5f, ty + ts.y + ui_ctx_.px(4.0f))), ui_ctx_.px(2.0f), ui::to_imu32(t.text_primary), 12);
        }
        if (foc) ui::draw_focus_ring(ui_ctx_, dl, ImVec2(cx, ry), ImVec2(cx + lw, ry + rh), ui_ctx_.px(6.0f));
        const char* key = shortcut_keycap(kK[i]);
        if (hov) ui::studio_tooltip(ui_ctx_, kT[i], key);
        ui::xray_last_item(ui_ctx_, key);
        if (clk) { select_preset(kM[i]); note_viewport_interaction(); }
        cx += lw;
    }
    cx += ui_ctx_.px(12.0f);
    ImGui::SetCursorScreenPos(ImVec2(cx, ry));
    if (ui::ghost_icon_button(ui_ctx_, "##StripFit", ui::IconId::Fit, "Fit the whole board in view", shortcut_keycap(ShortcutAction::FitBoard), 28.0f)) { fit_board_to_view(); note_viewport_interaction(); }
    cx += ui_ctx_.px(32.0f);
    const bool ortho = scene_.camera().ortho_mode;
    ImGui::SetCursorScreenPos(ImVec2(cx, ry));
    if (ui::ghost_icon_button(ui_ctx_, "##StripOrtho", ui::IconId::Ortho, ortho ? "Orthographic projection (on)" : "Orthographic projection", shortcut_keycap(ShortcutAction::ToggleOrtho), 28.0f, ortho)) {
        execute_command(StudioCmd::ToggleOrtho); note_viewport_interaction();
    }
}

HudRect Bench3dApp::compute_orientation_puck_rect(const Rect& safe_r) const noexcept {
    const float sz = ui_ctx_.px(56.0f), cap = ui_ctx_.px(16.0f), ins = ui_ctx_.px(16.0f);
    if (safe_r.w < sz + ins * 2.0f || safe_r.h < sz + cap + ins * 2.0f) return {};
    const float x0 = std::round(safe_r.x + safe_r.w - ins - sz), y0 = std::round(safe_r.y + ins);
    return {x0, y0, x0 + sz, y0 + sz + cap};
}

void Bench3dApp::draw_orientation_puck(const HudRect& pr, const ImGuiIO& io) {
    if (pr.empty()) return;
    const ThemeTokens& t = *ui_ctx_.theme;
    const float sz = pr.width(), cap_h = pr.height() - sz;
    const ImVec2 p0(pr.x0, pr.y0), p1(pr.x1, pr.y0 + sz), pc1(pr.x1, pr.y1);
    ui::ScopedWindow win("##OrientationPuck", p0, ImVec2(sz, pr.height()),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("##PuckHit", ImVec2(sz, pr.height()), ImGuiButtonFlags_MouseButtonLeft);
    const bool hov = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) puck_dragged_ = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
        if (std::abs(io.MouseDelta.x) > 1e-4f || std::abs(io.MouseDelta.y) > 1e-4f) {
            puck_dragged_ = true; auto_frame_ = false;
            scene_.camera().orbit(-io.MouseDelta.x * 0.6f, io.MouseDelta.y * 0.6f, std::max(ui_ctx_.dt_s, 1e-3f));
            note_viewport_interaction(); note_hint_orbit(); external_dirty_ = true;
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemDeactivated() && !puck_dragged_ && hov) {
        const int top = static_cast<int>(CameraPreset::TopDown);
        select_preset(active_preset_ == top ? static_cast<int>(CameraPreset::IsometricDesk) : top);
        note_viewport_interaction();
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##PuckHover"), hov || ImGui::IsItemActive(), 0.12f);
    if (ht > 0.01f) ui::crisp_frame(dl, ui_ctx_, p0, pc1, ui::to_imu32(t.hover, ht), 0u, ui_ctx_.px(10.0f));

    Vec3 right{}, up{}, fwd{};
    OrbitCamera::view_basis(scene_.camera().yaw_deg, scene_.camera().pitch_deg, right, up, fwd);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float hw = kBoardWidthMm * 0.5f, hd = kBoardDepthMm * 0.5f, k = (sz * 0.5f - ui_ctx_.px(6.0f)) / std::hypot(hw, hd);
    auto proj = [&](float x, float z) { const Vec3 p{x, 0, z}; return ImVec2(c.x + dot(p, right) * k, c.y - dot(p, up) * k); };
    std::array<ImVec2, 4> q{proj(-hw, -hd), proj(hw, -hd), proj(hw, hd), proj(-hw, hd)};
    const float area = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[2].x - q[0].x) * (q[1].y - q[0].y);
    if (std::abs(area) > 1.0f) {
        auto poly = q; if (area < 0.0f) std::reverse(poly.begin(), poly.end());
        dl->AddConvexPolyFilled(poly.data(), 4, ui::to_imu32(t.text_secondary, 0.16f + 0.08f * ht));
    }
    dl->AddPolyline(q.data(), 4, ui::to_imu32(t.text_secondary, 0.75f + 0.25f * ht), ImDrawFlags_Closed, ui_ctx_.stroke(1.0f));
    dl->AddLine(proj(-hw * 0.70f, -hd), proj(hw * 0.70f, -hd), ui::to_imu32(t.signal), ui_ctx_.px(2.5f));
    if (const auto* pwr = find_part_by_id(kPartIdPowerSwitch)) dl->AddCircleFilled(ui_ctx_.snap(proj(pwr->center_mm.x, pwr->center_mm.z)), ui_ctx_.px(2.5f), ui::to_imu32(t.fault, 0.90f), 12);
    {
        const char* cap = (active_preset_ == static_cast<int>(CameraPreset::TopDown)) ? "Angle" : "Top";
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(11));
        const ImVec2 cs = ImGui::CalcTextSize(cap);
        dl->AddText(ui_ctx_.snap(ImVec2((p0.x + p1.x - cs.x) * 0.5f, p1.y + (cap_h - cs.y) * 0.5f)), ui::to_imu32(ht > 0.5f ? t.text_secondary : t.text_tertiary), cap);
    }
    if (hov && !ImGui::IsItemActive()) ui::studio_tooltip(ui_ctx_, "Click to switch between top and angled view, drag to turn the board");
}

void Bench3dApp::draw_launch_visibility_chip(const Rect& safe_r) {
    if (opts_.launch_report.empty() || opts_.display_probe || visibility_confirmed_) return;
    const ui::BtnSpec bs{.label = "Verify window visibility: F2", .icon = ui::IconId::Check,
                         .tooltip = "Press F2 (or click) once you can actually see this window and its controls",
                         .tone = ui::BtnTone::Selected, .height = 30.0f};
    const float w = ui::studio_button_width(ui_ctx_, bs), h = ui_ctx_.px(30.0f), sp = ui_ctx_.px(1.0f);
    const ImVec2 pos(std::round(safe_r.x + ui_ctx_.px(12.0f)), std::round(safe_r.y + ui_ctx_.px(12.0f)));
    ui::ScopedWindow win("##LaunchVisibilityChip", ImVec2(pos.x - sp, pos.y - sp), ImVec2(w + sp * 2.0f, h + sp * 2.0f),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetCursorScreenPos(pos);
    if (ui::studio_button(ui_ctx_, "##LaunchVisChip", bs)) set_visibility_confirmed(true);
}

void Bench3dApp::draw_viewport_overlays(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const SceneInput& sin, const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (safe_r.w < ui_ctx_.px(120.0f) || safe_r.h < ui_ctx_.px(80.0f)) return;

    hover_card_visible_ = false;
    float strip_right_x = safe_r.x;
    const float strip_w = measure_camera_strip(safe_r, strip_right_x);
    const float strip_row_y = safe_r.y + safe_r.h - ui_ctx_.px(44.0f);
    const HudRect puck = compute_orientation_puck_rect(safe_r);
    const bool qs_vis = !quick_start_dismissed_ && onboarding_interactive() && !modal_open();
    const bool toast_vis = !palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty();

    std::vector<ArRect> ar_hud;
    ar_hud.push_back({safe_r.x, strip_row_y - ui_ctx_.px(6.0f), strip_right_x + ui_ctx_.px(6.0f), safe_r.y + safe_r.h});
    if (!puck.empty()) ar_hud.push_back({puck.x0, puck.y0, puck.x1, puck.y1});

    // Bug #8 fix (part 2): keep ##ViewportHUD open for ALL hud_dl_ draw calls (never draw into a closed window's draw list).
    {
        ui::ScopedWindow hud("##ViewportHUD", ImVec2(vp_r.x, vp_r.y), ImVec2(vp_r.w, vp_r.h),
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings,
            ImVec2(0, 0), 0.0f, 0.0f);
        hud_dl_ = ImGui::GetWindowDrawList();

        // Bottom scrim
        const float scrim_h = std::min(ui_ctx_.px(72.0f), safe_r.h * 0.5f), y1 = safe_r.y + safe_r.h;
        hud_dl_->AddRectFilledMultiColor(ImVec2(safe_r.x, y1 - scrim_h), ImVec2(safe_r.x + safe_r.w, y1),
                                         ui::to_imu32(t.canvas_edge, 0.0f), ui::to_imu32(t.canvas_edge, 0.0f),
                                         ui::to_imu32(t.canvas_edge, 0.70f), ui::to_imu32(t.canvas_edge, 0.70f));

        if (!modal_open()) draw_launch_rim_pulse(vp_r, safe_r, frame);

        // Selection micro-badge
        if (!frame.hovered && frame.selected) {
            const std::string badge = format_pick_badge(frame.selected);
            ImVec2 bsz; { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(12)); bsz = ImGui::CalcTextSize(badge.c_str()); }
            const float bw = std::min(safe_r.w - ui_ctx_.px(32.0f), bsz.x + ui_ctx_.px(30.0f)), bh = bsz.y + ui_ctx_.px(12.0f);
            const ImVec2 b0(std::round(safe_r.x + ui_ctx_.px(16.0f)), std::round(strip_row_y - bh - ui_ctx_.px(10.0f))), b1(b0.x + bw, b0.y + bh);
            if (b0.y > safe_r.y + ui_ctx_.px(8.0f)) {
                ar_hud.push_back({b0.x, b0.y, b1.x, b1.y});
                ui::draw_soft_shadow(hud_dl_, b0, b1, ui_ctx_.px(10.0f), t.shadow_float, ui_ctx_.px(10.0f), ui_ctx_.px(3.0f));
                ui::crisp_frame(hud_dl_, ui_ctx_, b0, b1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), ui_ctx_.px(10.0f));
                hud_dl_->AddCircleFilled(ImVec2(b0.x + ui_ctx_.px(11.0f), b0.y + bh * 0.5f), ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 12);
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(12));
                hud_dl_->PushClipRect(b0, ImVec2(b1.x - ui_ctx_.px(6.0f), b1.y), true);
                hud_dl_->AddText(ImVec2(std::round(b0.x + ui_ctx_.px(20.0f)), std::round(b0.y + (bh - bsz.y) * 0.5f)), ui::to_imu32(t.text_primary), badge.c_str());
                hud_dl_->PopClipRect();
            }
        }

        // First-run hint
        if (viewport_hint_dismissed() && hint_alpha_ > 0.0f) hint_alpha_ = opts_.deterministic ? 0.0f : std::max(0.0f, hint_alpha_ - ui_ctx_.dt_s / 0.40f);
        if (hint_alpha_ > 0.0f && !toast_vis && !modal_open() && !qs_vis) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
            const char* hint = "Drag to orbit \xC2\xB7 Scroll to zoom \xC2\xB7 F1";
            const ImVec2 hs = ImGui::CalcTextSize(hint);
            const ImVec2 h1(std::round(safe_r.x + safe_r.w - ui_ctx_.px(16.0f)), std::round(strip_row_y + ui_ctx_.px(14.0f) + hs.y * 0.5f)), h0(h1.x - hs.x, h1.y - hs.y);
            if (h0.x >= strip_right_x + ui_ctx_.px(24.0f)) { ar_hud.push_back({h0.x, h0.y, h1.x, h1.y}); hud_dl_->AddText(ui_ctx_.snap(h0), ui::to_imu32(t.text_tertiary, hint_alpha_), hint); }
        }

        // Dev telemetry HUD (F3)
        if (!palette_open_ && show_telemetry_) {
            const auto& st = renderer_.stats();
            char sb[256], aa[32], rl[24];
            if (st.msaa_samples > 1u) std::snprintf(aa, sizeof(aa), "GPU %uxMSAA", st.msaa_samples);
            else std::snprintf(aa, sizeof(aa), st.tier == QualityTier::Gpu ? "GPU FXAA" : "SW FXAA");
            std::snprintf(sb, sizeof(sb), "%ux%u \xC2\xB7 %u tris \xC2\xB7 PCB %upx%s \xC2\xB7 Sh %u \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s",
                          st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res, st.pcb_baked ? "" : " (bake)", st.shadow_map_res, aa,
                          fonts_.backend ? fonts_.backend : "builtin", format_render_rate(rl, sizeof(rl)));
            ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(12));
            const ImVec2 ssz = ImGui::CalcTextSize(sb);
            const float ty = puck.empty() ? safe_r.y + ui_ctx_.px(16.0f) : puck.y1 + ui_ctx_.px(10.0f);
            const ImVec2 t1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), ty + ssz.y + ui_ctx_.px(12.0f)), t0(t1.x - ssz.x - ui_ctx_.px(20.0f), ty);
            if (t0.x > safe_r.x + ui_ctx_.px(10.0f)) {
                ar_hud.push_back({t0.x, t0.y, t1.x, t1.y});
                ui::draw_soft_shadow(hud_dl_, t0, t1, ui_ctx_.px(10.0f), t.shadow_float, ui_ctx_.px(10.0f), ui_ctx_.px(3.0f));
                ui::crisp_frame(hud_dl_, ui_ctx_, t0, t1, ui::to_imu32(t.raised), ui::to_imu32(composite_over(t.hairline_float, t.raised)), ui_ctx_.px(10.0f));
                hud_dl_->AddText(ImVec2(std::round(t0.x + ui_ctx_.px(10.0f)), std::round(t0.y + ui_ctx_.px(6.0f))), ui::to_imu32(t.text_secondary), sb);
            }
        }

        // Toast
        if (toast_vis) {
            const float alpha = opts_.deterministic ? 1.0f : std::clamp(toast_remaining_s_ / 0.35f, 0.0f, 1.0f);
            ImVec2 msz; { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); msz = ImGui::CalcTextSize(toast_msg_.c_str()); }
            const float px = ui_ctx_.px(12.0f), isz = ui_ctx_.px(14.0f), gap = ui_ctx_.px(8.0f);
            const float tw = std::min(std::max(ui_ctx_.px(120.0f), safe_r.w - ui_ctx_.px(32.0f)), px * 2.0f + isz + gap + msz.x), th = msz.y + ui_ctx_.px(16.0f);
            const ImVec2 t1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(16.0f)), t0(t1.x - tw, t1.y - th);
            ar_hud.push_back({t0.x, t0.y, t1.x, t1.y});
            ui::draw_soft_shadow(hud_dl_, t0, t1, ui_ctx_.px(10.0f), t.shadow_float.with_alpha(t.shadow_float.a * alpha), ui_ctx_.px(12.0f), ui_ctx_.px(4.0f));
            ui::crisp_frame(hud_dl_, ui_ctx_, t0, t1, ui::to_imu32(t.raised, alpha), ui::to_imu32(composite_over(t.hairline_float, t.raised), alpha), ui_ctx_.px(10.0f));
            const ImVec2 ic(t0.x + px + isz * 0.5f, t0.y + th * 0.5f);
            if (toast_is_error_) {
                hud_dl_->AddCircleFilled(ic, isz * 0.52f, ui::to_imu32(t.fault, alpha), 16);
                const float r = isz * 0.28f, st = std::max(1.5f, ui_ctx_.px(1.6f)); const ImU32 bc = ui::to_imu32(t.text_on_danger, alpha);
                hud_dl_->AddLine(ImVec2(ic.x, ic.y - r), ImVec2(ic.x, ic.y + r * 0.25f), bc, st);
                hud_dl_->AddCircleFilled(ImVec2(ic.x, ic.y + r * 0.85f), std::max(1.0f, st * 0.62f), bc, 10);
            } else ui::draw_vector_icon(hud_dl_, ui::IconId::Check, ic, isz, ui::to_imu32(t.live, alpha));
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const float tx = std::round(t0.x + px + isz + gap);
            hud_dl_->PushClipRect(ImVec2(tx, t0.y), ImVec2(t1.x - px, t1.y), true);
            hud_dl_->AddText(ImVec2(tx, std::round(t0.y + (th - msz.y) * 0.5f)), ui::to_imu32(t.text_primary, alpha), toast_msg_.c_str());
            hud_dl_->PopClipRect();
        }

        // Hover leader callout
        {
            const bool blocked = modal_open() || ui::any_popup_open();
            HudRegionAllocator alloc(HudRect::from_size(safe_r.x, safe_r.y, safe_r.w, safe_r.h), ui_ctx_.px(10.0f));
            for (const auto& h : ar_hud) alloc.reserve(HudRect{h.x0 - ui_ctx_.px(6.0f), h.y0 - ui_ctx_.px(6.0f), h.x1 + ui_ctx_.px(6.0f), h.y1 + ui_ctx_.px(6.0f)});
            for (const char* nm : {"##QuickStartStrip", "##LaunchVisibilityChip"}) {
                if (const auto* w = ImGui::FindWindowByName(nm); w && w->Active && !w->Hidden) alloc.reserve(HudRect::from_size(w->Pos.x, w->Pos.y, w->Size.x, w->Size.y));
            }
            const bool same = frame.hovered && hover_card_hit_ && frame.hovered->kind == hover_card_hit_->kind &&
                              frame.hovered->id == hover_card_hit_->id && frame.hovered->card_part_id == hover_card_hit_->card_part_id;
            hover_card_dwell_s_ = same ? (hover_card_dwell_s_ + std::max(0.0f, ui_ctx_.dt_s)) : 0.0f;
            hover_card_hit_ = frame.hovered;
            const bool dwell_ok = opts_.deterministic || opts_.hover_part_id.has_value() || hover_card_dwell_s_ >= 0.25f;
            hover_card_pending_ = frame.hovered.has_value() && !dwell_ok && !blocked;
            std::optional<ArRect> cb;
            if (!blocked && dwell_ok) draw_hover_leader_callout(vp_r, safe_r, frame, alloc, io.MousePos, &cb);
            if (cb) ar_hud.push_back(*cb);
        }
        hud_dl_ = nullptr;
    }

    // Interactive viewport HUD sibling windows (above ##ViewportHUD, below popups/menus/tooltips)
    draw_camera_strip(safe_r, strip_w);
    draw_orientation_puck(puck, io);
    draw_launch_visibility_chip(safe_r);
    if (qs_vis) draw_quick_start_strip(safe_r);

    // AR pin labels (drawn into ##Viewport3D beneath HUD)
    if (ar_pin_mode_ != ArPinMode::Off && !modal_open()) {
        const ArRect safe_ar{safe_r.x, safe_r.y, safe_r.x + safe_r.w, safe_r.y + safe_r.h};
        for (ImGuiWindow* w : GImGui->Windows) {
            if (!w || !(w->Active || w->WasActive) || w->Hidden || (w->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip))) continue;
            const std::string_view nm(w->Name ? w->Name : "");
            if (nm == "##Viewport3D" || nm == "##ViewportHUD" || nm.starts_with("Debug##") || (!help_open_ && nm == "##HelpOverlay")) continue;
            const ArRect wr{w->Pos.x, w->Pos.y, w->Pos.x + w->Size.x, w->Pos.y + w->Size.y};
            if (wr.overlaps(safe_ar)) ar_hud.push_back(wr);
        }
        draw_ar_pin_layer(vp_r, safe_r, frame, sin, ar_hud);
    }
}

void Bench3dApp::draw_ar_pin_layer(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const SceneInput& sin, const std::vector<ArRect>& hud) {
    ImGuiWindow* vw = ImGui::FindWindowByName("##Viewport3D");
    if (!vw || !vw->DrawList) return;
    ImDrawList* dl = vw->DrawList;
    const ThemeTokens& t = *ui_ctx_.theme;

    // Cache infer_ar_bus_runs on (ar_pin_mode_, rtl_bindings_rev_).
    if (ar_cache_.mode != ar_pin_mode_ || ar_cache_.bindings_rev != rtl_bindings_rev_) {
        ar_cache_.mode = ar_pin_mode_; ar_cache_.bindings_rev = rtl_bindings_rev_;
        ar_cache_.runs = infer_ar_bus_runs(rtl_bindings_.pin_bits(ar_pin_mode_ == ArPinMode::All));
        ar_cache_.layout_hash = 0u;
    }
    if (ar_cache_.runs.empty()) return;

    const HighlightTarget focus = active_highlight();
    static constexpr std::array<const char*, 5> kBtnN{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
    static constexpr std::array<const char*, 4> kBayN{"JA", "JB", "JC", "JD"};
    static constexpr const char* kDot = " \xC2\xB7 ";

    struct Item { ArBusRun run; std::string net, pins, val; ImVec2 alo{}, ahi{}; bool hi{false}, ix{false}, iz{false}; HighlightTarget tgt{}; };
    std::vector<Item> items; std::vector<ArMarginRequest> reqs;
    items.reserve(ar_cache_.runs.size()); reqs.reserve(ar_cache_.runs.size());
    const float net_px = ui_ctx_.font_px(12), mono_px = ui_ctx_.font_mono_px(12), fgap = ui_ctx_.px(8.0f);

    auto merge = [](HighlightTarget a, const HighlightTarget& b) {
        if (!a.valid()) return b;
        a.part_min = std::min(a.part_min, b.part_min); a.part_max = std::max(a.part_max, b.part_max);
        a.net_min = std::min(a.net_min, b.net_min); a.net_max = std::max(a.net_max, b.net_max);
        a.sw_mask |= b.sw_mask; a.led_mask |= b.led_mask; a.btn_mask |= b.btn_mask; a.pmod_mask |= b.pmod_mask;
        return a;
    };

    for (const auto& run : ar_cache_.runs) {
        if (items.size() >= 32u) break;
        const uint32_t plo = ar_part_for(run.group, run.pos_lo), phi = ar_part_for(run.group, run.pos_hi);
        const auto alo = project_part_top(frame, vp_r, plo), ahi = project_part_top(frame, vp_r, phi);
        if (!alo || !ahi) continue;
        Item it{run, run.label, {}, {}, alo->pos, ahi->pos, false, false, false, {}};
        const bool bound = !run.port.empty();
        switch (run.group) {
        case ArPinGroup::Switch:
        case ArPinGroup::Led: {
            const bool sw = run.group == ArPinGroup::Switch;
            const uint8_t vs = sw ? sin.switches_val : sin.leds_val, xm = sw ? sin.switches_x : sin.leds_x, zm = sw ? sin.switches_z : sin.leds_z;
            for (int p = run.pos_lo; p <= run.pos_hi; ++p) {
                const bool bx = (xm >> p) & 1u, bz = (zm >> p) & 1u;
                it.ix |= bx; it.iz |= bz; it.hi |= (!bx && !bz && ((vs >> p) & 1u));
                it.tgt = merge(it.tgt, sw ? highlight_from_deck_sw(p, HighlightSource::ArLabel) : highlight_from_deck_led(p, HighlightSource::ArLabel));
            }
            const char* pfx = sw ? "SW" : "LD";
            if (bound && run.count == 1) {
                const int p = run.pos_lo;
                it.pins = std::string(pfx) + std::to_string(p) + kDot + zedboard_ball_for(run.group, p);
                it.val = ((xm >> p) & 1u) ? "X" : (((zm >> p) & 1u) ? "Z" : (((vs >> p) & 1u) ? "1" : "0"));
            } else if (bound) {
                uint32_t v = 0, vx = 0, vz = 0;
                for (int p = run.pos_lo; p <= run.pos_hi; ++p) {
                    const auto* b = sw ? rtl_bindings_.switch_bit(p) : rtl_bindings_.led_bit(p);
                    if (b && b->port_bit >= run.bit_lo && b->port_bit - run.bit_lo < 31) {
                        const uint32_t bm = 1u << static_cast<unsigned>(b->port_bit - run.bit_lo);
                        if ((xm >> p) & 1u) vx |= bm; else if ((zm >> p) & 1u) vz |= bm; else if ((vs >> p) & 1u) v |= bm;
                    }
                }
                if (run.count <= 4) {
                    it.val = "0b";
                    for (int bit = run.count - 1; bit >= 0; --bit) { const uint32_t bm = 1u << static_cast<unsigned>(bit); it.val.push_back((vx & bm) ? 'X' : ((vz & bm) ? 'Z' : ((v & bm) ? '1' : '0'))); }
                } else {
                    static constexpr char kH[] = "0123456789ABCDEF";
                    it.val = "0x";
                    for (int nib = std::clamp((run.count + 3) / 4, 1, 2) - 1; nib >= 0; --nib) {
                        const unsigned sh = static_cast<unsigned>(nib) * 4u; const uint32_t nm = 0xFu << sh;
                        it.val.push_back((vx & nm) ? 'X' : ((vz & nm) ? 'Z' : kH[(v >> sh) & 0xFu]));
                    }
                }
                it.pins = std::string(pfx) + std::to_string(run.pos_hi) + "\xE2\x80\x93" + pfx + std::to_string(run.pos_lo);
            }
            break;
        }
        case ArPinGroup::Button:
            it.hi = ((sin.buttons_val >> run.pos_lo) & 1u) != 0u;
            it.tgt = highlight_from_deck_btn(run.pos_lo, HighlightSource::ArLabel);
            if (bound && run.pos_lo >= 0 && run.pos_lo < 5) { it.pins = std::string(kBtnN[static_cast<std::size_t>(run.pos_lo)]) + kDot + zedboard_ball_for(run.group, run.pos_lo); it.val = it.hi ? "1" : "0"; }
            break;
        case ArPinGroup::Pmod:
            it.tgt = highlight_from_deck_pmod(run.pos_lo, HighlightSource::ArLabel);
            if (run.pos_lo >= 0 && run.pos_lo < 4) it.pins = bound ? kBayN[static_cast<std::size_t>(run.pos_lo)] : "Pmod";
            break;
        case ArPinGroup::Vga: it.tgt = highlight_from_part(kHlPartVga, HighlightSource::ArLabel); if (bound) it.pins = "J10"; break;
        case ArPinGroup::Clock: it.hi = true; it.tgt = highlight_from_part(kHlPartZynq, HighlightSource::ArLabel); it.pins = std::string("Y9") + kDot + "100 MHz"; break;
        }
        if (equals_ci(it.pins, it.net)) it.pins.clear();
        else if (it.pins.size() > it.net.size() + std::strlen(kDot) && equals_ci(std::string_view(it.pins).substr(0, it.net.size()), it.net) && it.pins.compare(it.net.size(), std::strlen(kDot), kDot) == 0) {
            it.pins.erase(0, it.net.size() + std::strlen(kDot));
        }

        ImVec2 nsz; { ui::ScopedFont sf(ui_ctx_.semi(), net_px); nsz = ImGui::CalcTextSize(it.net.c_str()); }
        float w = nsz.x, h = nsz.y, fw = 0.0f, fh = 0.0f;
        {
            ui::ScopedFont sf(ui_ctx_.mono(), mono_px);
            const float dw = ImGui::CalcTextSize(kDot).x; bool first = true;
            for (const std::string* f : {&it.pins, &it.val}) if (!f->empty()) {
                const ImVec2 fs = ImGui::CalcTextSize(f->c_str());
                w += (first ? fgap : dw) + fs.x; h = std::max(h, fs.y);
                fw += (first ? 0.0f : dw) + fs.x; fh = std::max(fh, fs.y); first = false;
            }
        }
        ArMarginRequest q{}; q.id = static_cast<uint32_t>(items.size());
        q.w = std::ceil(w + ui_ctx_.px(2.0f)); q.h = std::ceil(h + ui_ctx_.px(2.0f));
        if (fw > 0.0f) { q.w2 = std::ceil(std::max(nsz.x, fw) + ui_ctx_.px(2.0f)); q.h2 = std::ceil(nsz.y + fh + ui_ctx_.px(4.0f)); }
        q.priority = bound ? 0 : 1;
        if (run.is_bus()) {
            q.is_bus = true;
            q.span_x0 = std::min(it.alo.x, it.ahi.x); q.span_x1 = std::max(it.alo.x, it.ahi.x);
            q.span_y0 = std::min(it.alo.y, it.ahi.y); q.span_y1 = std::max(it.alo.y, it.ahi.y);
            q.ax = (it.alo.x + it.ahi.x) * 0.5f; q.ay = (it.alo.y + it.ahi.y) * 0.5f;
        } else { q.ax = q.span_x0 = q.span_x1 = it.alo.x; q.ay = it.alo.y; }
        if (const auto bl = project_part_bbox(frame, vp_r, plo), bh = project_part_bbox(frame, vp_r, phi); bl && bh) {
            q.part = {std::min(bl->x0, bh->x0), std::min(bl->y0, bh->y0), std::max(bl->x1, bh->x1), std::max(bl->y1, bh->y1)};
        }
        static constexpr std::array<ArSide, 5> kDpad{ArSide::Left, ArSide::Below, ArSide::Left, ArSide::Right, ArSide::Above};
        q.prefer = run.group == ArPinGroup::Switch ? ArSide::Below : run.group == ArPinGroup::Pmod ? ArSide::Right
                 : (run.group == ArPinGroup::Button && run.pos_lo >= 0 && run.pos_lo < 5 ? kDpad[static_cast<std::size_t>(run.pos_lo)] : ArSide::Above);
        reqs.push_back(q); items.push_back(std::move(it));
    }
    if (reqs.empty()) return;

    // Cache solve_ar_margin_labels across frames when camera/viewport/HUD/sizes are unchanged.
    uint64_t lhash = fnv1a64_bytes(frame.view_proj.m.data(), sizeof(frame.view_proj.m));
    lhash = fnv1a64_val(vp_r, lhash); lhash = fnv1a64_val(safe_r, lhash);
    lhash = fnv1a64_float(ui_ctx_.dpi_scale, lhash);
    for (const auto& r : reqs) { lhash = fnv1a64_float(r.w, lhash); lhash = fnv1a64_float(r.h, lhash); }
    for (const auto& h : hud) lhash = fnv1a64_val(h, lhash);

    if (lhash != ar_cache_.layout_hash || ar_cache_.placed.size() != reqs.size()) {
        ArRect board{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX}; bool bok = true;
        for (int c = 0; c < 8 && bok; ++c) {
            ImVec2 sp{};
            if (!project_pt(frame, vp_r, {(c & 1) ? kBoardWidthMm * 0.5f : -kBoardWidthMm * 0.5f, (c & 2) ? 16.0f : 0.0f, (c & 4) ? kBoardDepthMm * 0.5f : -kBoardDepthMm * 0.5f}, sp, 1e6f)) { bok = false; break; }
            board.x0 = std::min(board.x0, sp.x); board.y0 = std::min(board.y0, sp.y); board.x1 = std::max(board.x1, sp.x); board.y1 = std::max(board.y1, sp.y);
        }
        const ArRect safe{safe_r.x + ui_ctx_.px(16.0f), safe_r.y + ui_ctx_.px(12.0f), safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(12.0f)};
        if (!bok) board = safe;
        ArMarginParams prm{};
        prm.gap = ui_ctx_.px(20.0f); prm.spacing = ui_ctx_.px(4.0f); prm.min_gutter = ui_ctx_.px(120.0f); prm.lead_pad = ui_ctx_.px(6.0f);
        prm.fallback.gap = ui_ctx_.px(12.0f); prm.fallback.step = ui_ctx_.px(5.0f); prm.fallback.margin = ui_ctx_.px(4.0f); prm.fallback.anchor_r = ui_ctx_.px(4.0f); prm.fallback.bracket_h = ui_ctx_.px(10.0f);
        for (const auto& p : kBoardParts) if (p.interactive) if (const auto bb = project_part_bbox(frame, vp_r, p.id)) prm.interactive.push_back(*bb);
        ar_cache_.placed = solve_ar_margin_labels(reqs, safe, board, hud, prm);
        ar_cache_.layout_hash = lhash;
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool vp_hov = GImGui->HoveredWindow == vw;
    const float hair = ui_ctx_.stroke(1.0f);
    const ImU32 halo = ui::to_imu32(t.is_dark ? t.canvas_edge : t.canvas_center, t.is_dark ? 0.85f : 0.90f);
    auto halo_txt = [&](ImVec2 p, ImU32 col, const char* s) {
        dl->AddText(ImVec2(p.x - hair, p.y), halo, s); dl->AddText(ImVec2(p.x + hair, p.y), halo, s);
        dl->AddText(ImVec2(p.x, p.y - hair), halo, s); dl->AddText(ImVec2(p.x, p.y + hair), halo, s);
        dl->AddText(p, col, s);
    };
    for (std::size_t i = 0; i < ar_cache_.placed.size(); ++i) {
        const auto& pl = ar_cache_.placed[i];
        if (!pl.visible) continue;
        const auto& it = items[i]; const auto& q = reqs[i];
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(pl.rect.x0, pl.rect.y0)), p1 = ui_ctx_.snap(ImVec2(pl.rect.x1, pl.rect.y1));
        const bool hov = vp_hov && mouse.x >= p0.x && mouse.x <= p1.x && mouse.y >= p0.y && mouse.y <= p1.y;
        if (hov) ar_hover_next_ = it.tgt;
        const bool lit = hov || (focus.valid() && focus.source != HighlightSource::ArLabel && focus.has_parts() && it.tgt.has_parts() && focus.part_min <= it.tgt.part_max && it.tgt.part_min <= focus.part_max);
        const ImU32 lc = ui::to_imu32(lit ? t.signal : t.text_secondary, lit ? 0.95f : 0.70f);
        auto stroke = [&](ImVec2 a, ImVec2 b) { dl->AddLine(a, b, halo, hair + ui_ctx_.px(2.0f)); dl->AddLine(a, b, lc, hair); };

        ImVec2 tgt(q.ax, q.ay);
        if (q.is_bus) {
            const float off = ui_ctx_.px(7.0f) * ((pl.rect.y0 + pl.rect.y1) * 0.5f <= q.ay ? -1.0f : 1.0f);
            const ImVec2 b0(it.alo.x, it.alo.y + off), b1(it.ahi.x, it.ahi.y + off);
            tgt = ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f);
            stroke(b0, b1); stroke(b0, it.alo); stroke(b1, it.ahi);
        }
        if (pl.margin) {
            const ImVec2 att(pl.attach_x, pl.attach_y);
            const float dy = std::abs(tgt.y - att.y);
            const bool left = pl.side == ArSide::Left;
            const float ex = left ? std::max(tgt.x - dy, att.x) : std::min(tgt.x + dy, att.x);
            stroke(att, ImVec2(ex, att.y)); stroke(ImVec2(ex, att.y), tgt);
        } else stroke(ImVec2(pl.attach_x, pl.attach_y), tgt);

        const ColorRgba dot = it.ix ? t.warn : (it.iz ? t.text_tertiary : (it.hi ? t.live : t.text_secondary));
        const ImVec2 ancs[2]{it.alo, it.ahi};
        for (int ai = 0, an = q.is_bus ? 2 : 1; ai < an; ++ai) {
            dl->AddCircleFilled(ancs[ai], ui_ctx_.px(2.5f), halo, 12);
            dl->AddCircleFilled(ancs[ai], ui_ctx_.px(1.5f), ui::to_imu32(dot), 10);
        }
        if (!pl.margin) {
            const float pd = ui_ctx_.px(3.0f);
            const ImVec2 b0(p0.x - pd, p0.y - ui_ctx_.px(1.0f)), b1(p1.x + pd, p1.y + ui_ctx_.px(1.0f));
            dl->AddRectFilled(b0, b1, ui::to_imu32(t.raised, 0.90f), ui_ctx_.px(4.0f));
            dl->AddRect(b0, b1, ui::to_imu32(t.hairline_float), ui_ctx_.px(4.0f), 0, hair);
        }

        const bool ralign = pl.margin && pl.side == ArSide::Left;
        float tx = ralign ? p1.x - ((pl.wrapped ? q.w2 : q.w) - ui_ctx_.px(2.0f)) : p0.x + ui_ctx_.px(1.0f);
        float mid = (p0.y + p1.y) * 0.5f;
        ImVec2 nsz;
        {
            ui::ScopedFont sf(ui_ctx_.semi(), net_px); nsz = ImGui::CalcTextSize(it.net.c_str());
            const ImU32 nc = ui::to_imu32(it.run.port.empty() ? t.text_secondary : t.signal);
            if (pl.wrapped) {
                halo_txt(ui_ctx_.snap(ImVec2(ralign ? p1.x - nsz.x - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f), p0.y + ui_ctx_.px(1.0f))), nc, it.net.c_str());
                mid = p1.y - (p1.y - p0.y - nsz.y - ui_ctx_.px(2.0f)) * 0.5f;
            } else { halo_txt(ui_ctx_.snap(ImVec2(tx, mid - nsz.y * 0.5f)), nc, it.net.c_str()); tx += nsz.x; }
        }
        ui::ScopedFont sf(ui_ctx_.mono(), mono_px);
        if (pl.wrapped) {
            float lw = 0.0f; bool f0 = true;
            for (const std::string* f : {&it.pins, &it.val}) if (!f->empty()) { lw += (f0 ? 0.0f : ImGui::CalcTextSize(kDot).x) + ImGui::CalcTextSize(f->c_str()).x; f0 = false; }
            tx = ralign ? p1.x - lw - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f);
        }
        bool first = true;
        for (const std::string* f : {&it.pins, &it.val}) {
            if (f->empty()) continue;
            if (first) { if (!pl.wrapped) tx += fgap; }
            else { const ImVec2 ds = ImGui::CalcTextSize(kDot); halo_txt(ui_ctx_.snap(ImVec2(tx, mid - ds.y * 0.5f)), ui::to_imu32(t.text_tertiary), kDot); tx += ds.x; }
            first = false;
            const ImVec2 fs = ImGui::CalcTextSize(f->c_str());
            const ColorRgba fc = (f == &it.val) ? (it.ix ? t.warn : (lit ? t.text_primary : t.text_secondary)) : t.text_tertiary;
            halo_txt(ui_ctx_.snap(ImVec2(tx, mid - fs.y * 0.5f)), ui::to_imu32(fc), f->c_str());
            tx += fs.x;
        }
    }
}

std::string Bench3dApp::format_pick_badge(const std::optional<PickHit>& hit) const {
    if (!hit) return {};
    if (hit->kind == PickHit::Kind::PmodCard) {
        const char* pn = pmod_port_name(hit->card_port);
        if (hit->card_part_id == kPmodCardPartIdOled) return std::string("Pmod OLED \xC2\xB7 Port ") + pn;
        if (hit->card_part_id == kPmodCardPartIdAcl) {
            char b[96]; std::snprintf(b, sizeof(b), "Pmod ACL \xC2\xB7 Port %s \xC2\xB7 P %+.1f\xC2\xB0 R %+.1f\xC2\xB0", pn, static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg));
            return b;
        }
        if (hit->card_part_id == kPmodCardPartIdSsd) return "Pmod SSD \xC2\xB7 Port " + (pmod_cards_.ssd_dual_port >= 0 ? (std::string(pn) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port)) : std::string(pn));
        return std::string("Pmod Card \xC2\xB7 Port ") + pn;
    }
    if (hit->kind == PickHit::Kind::PmodPin) {
        if (const auto* m = find_pmod_pin_meta(hit->id)) {
            char b[96]; std::snprintf(b, sizeof(b), "%s Pin %u \xC2\xB7 Net %u \xC2\xB7 %s", m->header, m->pin_number, hit->id, format_net_bit(hit->id, 0u).c_str());
            return b;
        }
        return "Pmod Pin \xC2\xB7 Net " + std::to_string(hit->id);
    }
    const PartSpec* p = find_part_by_id(hit->id);
    if (!p) return "Part #" + std::to_string(hit->id);
    std::string out(p->name);
    if (!p->pin_label.empty()) { out += " \xC2\xB7 "; out.append(p->pin_label); }
    if (p->signal_net_id >= 0) {
        out += " \xC2\xB7 Net " + std::to_string(p->signal_net_id);
        if (p->bit_index >= 0) out += " = " + format_net_bit(static_cast<uint32_t>(p->signal_net_id), static_cast<uint32_t>(p->bit_index));
    }
    return out;
}

std::string Bench3dApp::format_net_bit(uint32_t nid, uint32_t bit) const {
    if (bit >= 64u) return "?";
    if (nid == 16u && (opts_.demo_mode || has_snapshot_ || !board_power_on_)) return (bit < 8u && ((physical_switches() >> bit) & 1u)) ? "1" : "0";
    if (opts_.demo_mode) {
        if (nid == 17u) return (bit < 16u && ((demo_buttons_ >> bit) & 1u)) ? "1" : "0";
        if (nid == 18u) return (bit < 8u && (((demo_switches_ ^ demo_press_count_) >> bit) & 1u)) ? "1" : "0";
        if (nid >= kPmodBaseNetId && nid < kPmodBaseNetId + kPmodPinCount && bit == 0u) return pmod_level_short(current_pmod_pin_visual(nid).level);
        return "0";
    }
    if (nid >= kPmodBaseNetId && nid < kPmodBaseNetId + kPmodPinCount) return (bit == 0u && has_valid_pmod_visual()) ? pmod_level_short(current_pmod_pin_visual(nid).level) : "?";
    if (has_snapshot_ && nid < signal_count) {
        const Value& v = snapshot_.signals[nid];
        if (!v.width) return "?";
        if ((v.x >> bit) & 1ULL) return "X";
        if ((v.z >> bit) & 1ULL) return "Z";
        return ((v.bits >> bit) & 1ULL) ? "1" : "0";
    }
    return "?";
}

void Bench3dApp::draw_splitter(bool horiz, const Rect& r, float cur_px, float win_dim, float dpi) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ui::ScopedWindow win(horiz ? "##BottomSplit" : "##RightSplit", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton(horiz ? "##BottomSplitBtn" : "##RightSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) ImGui::SetMouseCursor(horiz ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        if (horiz) {
            layout_.bottom_px = std::clamp(cur_px - ImGui::GetIO().MouseDelta.y / dpi, 100.0f, std::max(120.0f, win_dim / dpi - 280.0f));
            scope_drawer_user_sized_ = scope_content_h_pt_ > 0.0f && layout_.bottom_px > scope_content_h_pt_ + 0.5f;
        } else {
            layout_.right_px = std::clamp(cur_px - ImGui::GetIO().MouseDelta.x / dpi, 300.0f, std::max(320.0f, win_dim / dpi - 360.0f));
        }
        external_dirty_ = true;
    }
    if (const float ht = ui_ctx_.animate_id(ImGui::GetID(horiz ? "##BottomSplitHover" : "##RightSplitHover"), hot, 0.14f); ht > 0.01f) {
        const ImU32 col = ui::to_imu32(t.accent_primary, ht * 0.85f);
        if (horiz) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.x, r.y + r.h * 0.5f - ui_ctx_.px(1.0f)), ImVec2(r.x + r.w, r.y + r.h * 0.5f + ui_ctx_.px(1.0f)), col);
        else ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.x + r.w * 0.5f - ui_ctx_.px(1.0f), r.y), ImVec2(r.x + r.w * 0.5f + ui_ctx_.px(1.0f), r.y + r.h), col);
    }
}

void Bench3dApp::draw_help_overlay(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    struct Row { std::array<const char*, 2> caps{}; const char* label{nullptr}; };
    struct Sec { const char* title{nullptr}; std::vector<Row> rows; };
    std::vector<Sec> secs; secs.reserve(kStudioKeymapCategories.size() + 1u);
    for (const char* cat : kStudioKeymapCategories) {
        Sec sec{cat, {}}; const char* lg = nullptr; const KeymapEntry* prev = nullptr;
        for (const auto& e : kStudioKeymap) {
            if (std::strcmp(e.category, cat) != 0) continue;
            if (e.group) {
                if (!lg || std::strcmp(lg, e.group) != 0) { sec.rows.push_back({{e.group_keycap, nullptr}, e.group}); lg = e.group; }
                prev = &e; continue;
            }
            lg = nullptr;
            if (prev && !prev->group && prev->action == e.action && !sec.rows.empty() && !sec.rows.back().caps[1]) sec.rows.back().caps[1] = e.keycap;
            else sec.rows.push_back({{e.keycap, nullptr}, e.label});
            prev = &e;
        }
        secs.push_back(std::move(sec));
    }
    secs.push_back({"Mouse", {
        {{"Click", nullptr}, "Flip switches \xC2\xB7 hold buttons"}, {{"Shift+Click", nullptr}, "Latch a Deck / Inspector button"},
        {{"Drag", nullptr}, "Orbit camera"}, {{"Shift+Drag", nullptr}, "Pan camera"}, {{"Middle-drag", nullptr}, "Pan camera"},
        {{"Right-drag", nullptr}, "Orbit camera"}, {{"Scroll", nullptr}, "Zoom toward the cursor"}, {{"Right-click", nullptr}, "Pmod pin menu (probe, faults)"}}});

    const float margin = ui_ctx_.px(32.0f), card_w = std::max(ui_ctx_.px(300.0f), std::min(ui_ctx_.px(1040.0f), win_w - margin * 2.0f));
    const int ncols = card_w >= ui_ctx_.px(820.0f) ? 3 : (card_w >= ui_ctx_.px(540.0f) ? 2 : 1);
    const float rh = ui_ctx_.px(28.0f), th = ui_ctx_.px(26.0f), sgap = ui_ctx_.px(14.0f), pad = ui_ctx_.px(22.0f), hdr_h = ui_ctx_.px(58.0f);
    const float cap_h = ui_ctx_.px(20.0f), cgap = ui_ctx_.px(4.0f);

    // Bug #6 fix: dynamic greedy column assignment from secs.size() — no hardcoded index tables.
    std::vector<std::vector<std::size_t>> cols(static_cast<std::size_t>(ncols));
    std::vector<float> col_h(static_cast<std::size_t>(ncols), 0.0f);
    for (std::size_t i = 0; i < secs.size(); ++i) {
        const float sh = th + rh * static_cast<float>(secs[i].rows.size());
        const auto c = static_cast<std::size_t>(std::min_element(col_h.begin(), col_h.end()) - col_h.begin());
        cols[c].push_back(i);
        col_h[c] += sh + sgap;
    }
    float body_h = 0.0f;
    for (float h : col_h) body_h = std::max(body_h, std::max(0.0f, h - sgap));

    struct SKey { const char* cap; const char* lbl; const char* sh; uint32_t pid; };
    static constexpr std::array<SKey, 13> kSK{{
        {"1", "SW7", "7", 1}, {"2", "SW6", "6", 2}, {"3", "SW5", "5", 3}, {"4", "SW4", "4", 4},
        {"5", "SW3", "3", 5}, {"6", "SW2", "2", 6}, {"7", "SW1", "1", 7}, {"8", "SW0", "0", 8},
        {"\xE2\x86\x91", "BTNU", "U", 0}, {"\xE2\x86\x90", "BTNL", "L", 0}, {"\xE2\x86\xB5", "BTNC", "C", 18},
        {"\xE2\x86\x92", "BTNR", "R", 0}, {"\xE2\x86\x93", "BTND", "D", 0},
    }};
    float strip_h = ui_ctx_.px(14.0f + 20.0f + 22.0f + 3.0f + 15.0f);
    float card_h = std::min(win_h - margin * 2.0f, hdr_h + body_h + strip_h + pad * 2.0f);
    float card_y = std::max(margin, (win_h - card_h) * 0.42f);

    std::array<std::optional<PartAnchor>, 13> ancs{}; float min_ay = FLT_MAX;
    for (std::size_t k = 0; k < 13u; ++k) {
        if (!kSK[k].pid) continue;
        const auto a = project_part_top(frame, vp_r, kSK[k].pid);
        if (a && a->pos.x >= safe_r.x + ui_ctx_.px(4.0f) && a->pos.x <= safe_r.x + safe_r.w - ui_ctx_.px(4.0f) &&
            a->pos.y >= safe_r.y + ui_ctx_.px(4.0f) && a->pos.y <= safe_r.y + safe_r.h - ui_ctx_.px(4.0f)) {
            ancs[k] = a; min_ay = std::min(min_ay, a->pos.y);
        }
    }
    bool show_strip = min_ay < FLT_MAX;
    if (show_strip && card_y + card_h > min_ay - ui_ctx_.px(40.0f)) {
        if (min_ay - ui_ctx_.px(40.0f) - card_h >= margin) card_y = min_ay - ui_ctx_.px(40.0f) - card_h;
        else show_strip = false;
    }
    if (!show_strip) { strip_h = 0.0f; card_h = std::min(win_h - margin * 2.0f, hdr_h + body_h + pad * 2.0f); card_y = std::max(margin, (win_h - card_h) * 0.42f); }
    const ImVec2 cpos(std::round((win_w - card_w) * 0.5f), std::round(card_y)), cmax(cpos.x + card_w, cpos.y + card_h);

    ImGui::SetNextWindowFocus();
    ui::ScopedWindow win("##HelpOverlay", ImVec2(0, 0), ImVec2(win_w, win_h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav,
        ImVec2(0, 0), 0.0f, 0.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.50f : 0.30f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cr = ui_ctx_.px(14.0f);
    ui::draw_soft_shadow(dl, cpos, cmax, cr, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
    dl->AddRectFilled(cpos, cmax, ui::to_imu32(t.surface1, 0.99f), cr);
    dl->AddRect(cpos, cmax, ui::to_imu32(t.border), cr, 0, 1.0f);

    const ImVec2 org(cpos.x + pad, cpos.y + pad); const float iw = card_w - pad * 2.0f;
    float tl = 0.0f;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(20)); dl->AddText(ui_ctx_.snap(org), ui::to_imu32(t.text_primary), "Keyboard & mouse"); tl = ImGui::GetTextLineHeight(); }
    { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); dl->AddText(ui_ctx_.snap(ImVec2(org.x, org.y + tl + ui_ctx_.px(4.0f))), ui::to_imu32(t.text_secondary), "Press Ctrl+K to search every command."); }
    const ui::BtnSpec bcls{.label = "Close", .tooltip = "Close help (Esc, F1 or ?)", .keycap = "Esc", .tone = ui::BtnTone::Raised, .height = 30.0f};
    ImGui::SetCursorScreenPos(ImVec2(org.x + iw - ui::studio_button_width(ui_ctx_, bcls), org.y - ui_ctx_.px(2.0f)));
    if (ui::studio_button(ui_ctx_, "##HelpClose", bcls)) { help_open_ = false; external_dirty_ = true; }
    ui::crisp_hline(dl, ui_ctx_, org.x, org.x + iw, org.y + hdr_h - ui_ctx_.px(12.0f), ui::to_imu32(t.border));

    const float cgap_x = ui_ctx_.px(28.0f), cw = (iw - cgap_x * static_cast<float>(ncols - 1)) / static_cast<float>(ncols);
    ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + hdr_h));
    if (ImGui::BeginChild("##HelpBody", ImVec2(iw, std::max(ui_ctx_.px(60.0f), card_h - pad * 2.0f - hdr_h - strip_h)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        ImDrawList* bdl = ImGui::GetWindowDrawList();
        const ImVec2 borg = ImGui::GetCursorScreenPos(); float max_y = borg.y;
        auto caps_w = [&](const Row& r) { float w = 0.0f; for (const char* c : r.caps) if (c) w += ui::keycap_width(ui_ctx_, c) + (w > 0.0f ? cgap : 0.0f); return w; };
        for (int c = 0; c < ncols; ++c) {
            const float x0 = borg.x + static_cast<float>(c) * (cw + cgap_x); float y = borg.y, kcw = 0.0f;
            for (std::size_t id : cols[static_cast<std::size_t>(c)]) for (const auto& r : secs[id].rows) kcw = std::max(kcw, caps_w(r));
            kcw = std::min(kcw + ui_ctx_.px(12.0f), cw * 0.5f);
            for (std::size_t id : cols[static_cast<std::size_t>(c)]) {
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); bdl->AddText(ui_ctx_.snap(ImVec2(x0, y)), ui::to_imu32(t.accent_primary), secs[id].title); }
                y += th;
                for (const auto& row : secs[id].rows) {
                    float kx = x0;
                    for (const char* cap : row.caps) if (cap) {
                        ui::draw_keycap(bdl, ui_ctx_, ImVec2(kx, y + (rh - cap_h) * 0.5f), cap, cap_h, ui::to_imu32(t.surface_well), ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary));
                        kx += ui::keycap_width(ui_ctx_, cap) + cgap;
                    }
                    ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
                    const float lx = x0 + std::max(kcw, kx - x0 + ui_ctx_.px(8.0f));
                    bdl->PushClipRect(ImVec2(lx, y), ImVec2(x0 + cw, y + rh), true);
                    bdl->AddText(ui_ctx_.snap(ImVec2(lx, y + (rh - ImGui::GetTextLineHeight()) * 0.5f)), ui::to_imu32(t.text_primary), row.label);
                    bdl->PopClipRect();
                    y += rh;
                }
                y += sgap;
            }
            max_y = std::max(max_y, y - sgap);
        }
        ImGui::SetCursorScreenPos(borg); ImGui::Dummy(ImVec2(iw, std::max(1.0f, max_y - borg.y)));
        if (ImGui::GetScrollMaxY() > 0.5f && ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 0.5f) {
            const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            const float fw = std::max(0.0f, ws.x - ImGui::GetStyle().ScrollbarSize);
            bdl->AddRectFilledMultiColor(ImVec2(wp.x, wp.y + ws.y - ui_ctx_.px(32.0f)), ImVec2(wp.x + fw, wp.y + ws.y),
                                         ui::to_imu32(t.surface1, 0.0f), ui::to_imu32(t.surface1, 0.0f), ui::to_imu32(t.surface1, 0.99f), ui::to_imu32(t.surface1, 0.99f));
        }
    }
    ImGui::EndChild();

    if (show_strip) {
        const float stop = cmax.y - pad - strip_h, ty = stop + ui_ctx_.px(14.0f);
        ui::crisp_hline(dl, ui_ctx_, org.x, org.x + iw, stop + ui_ctx_.px(4.0f), ui::to_imu32(t.border));
        float tw = 0.0f;
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(org.x, ty)), ui::to_imu32(t.accent_primary), "Board keys"); tw = ImGui::CalcTextSize("Board keys").x; }
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
            const char* sub = "Lines point at the matching switch or button on the board";
            if (ImGui::CalcTextSize(sub).x + tw + ui_ctx_.px(14.0f) <= iw) dl->AddText(ui_ctx_.snap(ImVec2(org.x + tw + ui_ctx_.px(14.0f), ty - ui_ctx_.px(1.0f))), ui::to_imu32(t.text_secondary), sub);
        }
        const float ggap = ui_ctx_.px(22.0f), sw = std::clamp((iw - ggap) / 13.0f, ui_ctx_.px(18.0f), ui_ctx_.px(40.0f));
        const float cy = ty + ui_ctx_.px(20.0f), ly = cy + ui_ctx_.px(25.0f), lw = ui_ctx_.stroke(ui_ctx_.px(1.25f));
        const ImU32 amb = ui::to_imu32(t.accent_primary), ambs = ui::to_imu32(t.accent_primary, 0.85f);
        for (std::size_t k = 0; k < 13u; ++k) {
            const float cx = org.x + static_cast<float>(k) * sw + (k >= 8u ? ggap : 0.0f) + sw * 0.5f;
            const bool hl = ancs[k] && ancs[k]->pos.y > cmax.y + ui_ctx_.px(6.0f);
            ui::draw_keycap(dl, ui_ctx_, ImVec2(cx - ui::keycap_width(ui_ctx_, kSK[k].cap) * 0.5f, cy), kSK[k].cap, ui_ctx_.px(22.0f),
                            ui::to_imu32(t.surface_well), hl ? amb : ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary));
            { ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(11)); const char* l = sw >= ui_ctx_.px(30.0f) ? kSK[k].lbl : kSK[k].sh; dl->AddText(ui_ctx_.snap(ImVec2(cx - ImGui::CalcTextSize(l).x * 0.5f, ly)), ui::to_imu32(t.text_secondary), l); }
            if (!hl) continue;
            const ImVec2 a = ui_ctx_.snap(ImVec2(cx, ly + ui_ctx_.px(16.0f))), b = ancs[k]->pos;
            const float rr = std::clamp(ancs[k]->radius * 1.15f, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f)), len = std::hypot(b.x - a.x, b.y - a.y);
            if (len <= rr + ui_ctx_.px(2.0f)) continue;
            dl->AddLine(a, ImVec2(b.x - (b.x - a.x) / len * rr, b.y - (b.y - a.y) / len * rr), ambs, lw);
            dl->AddCircleFilled(a, ui_ctx_.px(2.0f), amb, 10);
            dl->AddCircle(b, rr, amb, 24, ui_ctx_.stroke(ui_ctx_.px(1.5f)));
            dl->AddCircleFilled(b, ui_ctx_.px(2.0f), amb, 10);
        }
    }
    const ImVec2 m = ImGui::GetIO().MousePos;
    if (!(m.x >= cpos.x && m.y >= cpos.y && m.x < cmax.x && m.y < cmax.y) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        help_open_ = false; external_dirty_ = true;
    }
}

void Bench3dApp::draw_quick_start_strip(const Rect& safe_r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    struct Step { const char* num; const char* full; const char* cmp; const char* tip; };
    static constexpr std::array<Step, 3> kSt{{
        {"\xE2\x91\xA0", "Flip a switch (click 3D or 1\xE2\x80\x93" "8)", "Flip a switch", "Click a slide switch on the 3D board or the Hardware Deck, or press 1\xE2\x80\x93" "8"},
        {"\xE2\x91\xA1", "Press a button or watch LEDs", "Press a button", "Hold a D-pad button (arrow keys / Enter), or watch LD7..LD0 react"},
        {"\xE2\x91\xA2", "Run/Pause (Space) & Step (S)", "Run & Step", "Space runs or pauses the simulation; S advances a single step"},
    }};
    const float h = ui_ctx_.px(32.0f), px = ui_ctx_.px(12.0f), ng = ui_ctx_.px(6.0f), sg = ui_ctx_.px(22.0f), csz = ui_ctx_.px(22.0f);
    float tw = 0.0f; { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12)); tw = ImGui::CalcTextSize("Quick start").x; }
    auto meas = [&](bool cmp, bool wt, int only) {
        float w = px * 2.0f + csz + ui_ctx_.px(10.0f) + (wt ? tw + sg : 0.0f); int n = 0;
        for (int i = 0; i < 3; ++i) {
            if (only >= 0 && i != only) continue;
            float nw = 0, lw = 0;
            { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); nw = ImGui::CalcTextSize(kSt[static_cast<std::size_t>(i)].num).x; }
            { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); lw = ImGui::CalcTextSize(cmp ? kSt[static_cast<std::size_t>(i)].cmp : kSt[static_cast<std::size_t>(i)].full).x; }
            w += std::max(nw, ui_ctx_.px(14.0f)) + ng + lw + (n++ ? sg : 0.0f);
        }
        return w;
    };
    float lb = safe_r.x + ui_ctx_.px(12.0f);
    if (!opts_.launch_report.empty() && !opts_.display_probe && !visibility_confirmed_)
        lb += ui::studio_button_width(ui_ctx_, {.label = "Verify window visibility: F2", .icon = ui::IconId::Check}) + ui_ctx_.px(12.0f);
    const float avail = safe_r.x + safe_r.w - ui_ctx_.px(84.0f) - lb;
    int next = 0; for (int i = 0; i < 3; ++i) if (!quick_start_done_[static_cast<std::size_t>(i)]) { next = i; break; }
    bool cmp = false, wt = true; int only = -1; float w = meas(false, true, -1);
    if (w > avail) { cmp = true; w = meas(true, true, -1); }
    if (w > avail) { wt = false; w = meas(true, false, -1); }
    if (w > avail) { only = next; w = meas(true, false, only); }
    if (w > avail) return;

    const ImVec2 p0(std::round(std::max(lb, std::round(safe_r.x + (safe_r.w - w) * 0.5f))), std::round(safe_r.y + ui_ctx_.px(12.0f))), p1(p0.x + w, p0.y + h);
    const float sp = ui_ctx_.px(1.0f);
    ui::ScopedWindow win("##QuickStartStrip", ImVec2(p0.x - sp, p0.y - sp), ImVec2(w + sp * 2.0f, h + sp * 2.0f),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass.with_alpha(0.96f)), ui::to_imu32(t.border), h * 0.5f);

    float cx = p0.x + px, my = p0.y + h * 0.5f;
    if (wt) {
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12)); dl->AddText(ui_ctx_.snap(ImVec2(cx, my - ImGui::CalcTextSize("Quick start").y * 0.5f)), ui::to_imu32(t.accent_primary), "Quick start"); }
        cx += tw + sg * 0.5f; ui::crisp_vline(dl, ui_ctx_, cx, p0.y + ui_ctx_.px(8.0f), p1.y - ui_ctx_.px(8.0f), ui::to_imu32(t.border)); cx += sg * 0.5f;
    }
    int drawn = 0;
    for (int i = 0; i < 3; ++i) {
        if (only >= 0 && i != only) continue;
        const auto& st = kSt[static_cast<std::size_t>(i)]; const bool done = quick_start_done_[static_cast<std::size_t>(i)];
        if (drawn++) cx += sg;
        const float sx0 = cx;
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 ns = ImGui::CalcTextSize(st.num); const float nw = std::max(ns.x, ui_ctx_.px(14.0f));
            if (done) ui::draw_vector_icon(dl, ui::IconId::Check, ui_ctx_.snap(ImVec2(cx + nw * 0.5f, my)), ui_ctx_.px(14.0f), ui::to_imu32(t.accent_live));
            else dl->AddText(ui_ctx_.snap(ImVec2(cx + (nw - ns.x) * 0.5f, my - ns.y * 0.5f)), ui::to_imu32(t.accent_primary), st.num);
            cx += nw + ng;
        }
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
            const char* l = cmp ? st.cmp : st.full; const ImVec2 ls = ImGui::CalcTextSize(l);
            dl->AddText(ui_ctx_.snap(ImVec2(cx, my - ls.y * 0.5f)), ui::to_imu32(done ? t.text_secondary : t.text_primary), l);
            cx += ls.x;
        }
        ImGui::SetCursorScreenPos(ImVec2(sx0, p0.y));
        char sid[24]; std::snprintf(sid, sizeof(sid), "##QsStep%d", i);
        ImGui::InvisibleButton(sid, ImVec2(std::max(1.0f, cx - sx0), h));
        if (ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, st.tip);
    }
    const ImVec2 c0(p1.x - px * 0.5f - csz, my - csz * 0.5f);
    ImGui::SetCursorScreenPos(c0);
    const bool clk = ImGui::InvisibleButton("##QsClose", ImVec2(csz, csz)), ch = ImGui::IsItemHovered();
    if (ch) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddCircleFilled(ImVec2(c0.x + csz * 0.5f, my), csz * 0.5f, ui::to_imu32(t.surface_hover), 20);
        ui::studio_tooltip(ui_ctx_, "Hide the Quick-Start guide (\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2 menu \xE2\x86\x92 Quick-Start Guide brings it back)");
    }
    ui::draw_vector_icon(dl, ui::IconId::Close, ui_ctx_.snap(ImVec2(c0.x + csz * 0.5f, my)), ui_ctx_.px(11.0f), ui::to_imu32(ch ? t.text_primary : t.text_secondary));
    if (clk) { quick_start_dismissed_ = external_dirty_ = true; save_onboarding_state(); }
}

void Bench3dApp::draw_launch_rim_pulse(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame) {
    if (launch_pulse_t_ <= 0.0f || ui_ctx_.deterministic || !onboarding_interactive() || !hud_dl_) return;
    const ThemeTokens& t = *ui_ctx_.theme;
    const float p = 1.0f - std::clamp(launch_pulse_t_ / 1.2f, 0.0f, 1.0f);
    const float ph = std::fmod(p * 2.0f, 1.0f), alpha = (1.0f - ph) * std::clamp((1.0f - p) * 3.0f, 0.0f, 1.0f);
    if (alpha <= 0.01f) return;
    static constexpr std::array<uint32_t, 13> kP{1, 2, 3, 4, 5, 6, 7, 8, 18, 19, 20, 21, 22};
    hud_dl_->PushClipRect(ImVec2(safe_r.x, safe_r.y), ImVec2(safe_r.x + safe_r.w, safe_r.y + safe_r.h), true);
    for (uint32_t id : kP) {
        const auto a = project_part_top(frame, vp_r, id);
        if (!a) continue;
        const ColorRgba col = id >= 18u ? t.accent_live : t.accent_primary;
        const float rr = std::clamp(a->radius, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f)) + ui_ctx_.px(2.0f) + ph * ui_ctx_.px(7.0f);
        hud_dl_->AddCircle(a->pos, rr + ui_ctx_.px(2.5f), ui::to_imu32(col, 0.28f * alpha), 32, ui_ctx_.px(4.0f));
        hud_dl_->AddCircle(a->pos, rr, ui::to_imu32(col, 0.92f * alpha), 32, ui_ctx_.stroke(ui_ctx_.px(2.0f)));
    }
    hud_dl_->PopClipRect();
}

} // namespace vzlab::bench3d_app
