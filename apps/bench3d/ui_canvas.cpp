#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/deck_layout.hpp"
#include "bench/3d/scope_truth.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;
using ui::FontRole;

namespace {

constexpr uint64_t kPlClockPeriodPs = 10'000ULL;
constexpr const char* kDot = " \xC2\xB7 ";
constexpr const char* kDeckBayMenu = "##DeckBayMenu";

const char* lighting_rig_ui_label(LightingRig r) noexcept { return r == LightingRig::KeyShot ? "Bright" : (r == LightingRig::DarkLab ? "Dramatic" : "Studio"); }
bool equals_ci(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}
bool contains_token_ci(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    auto alnum = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        if (equals_ci(hay.substr(i, needle.size()), needle) &&
            (i == 0u || !alnum(hay[i - 1u]) || !alnum(needle.front())) &&
            (i + needle.size() == hay.size() || !alnum(hay[i + needle.size()]) || !alnum(needle.back()))) return true;
    }
    return false;
}

void draw_speed_glyph(ImDrawList* dl, ImVec2 c, float sz, ImU32 col, bool slow) {
    if (!dl) return;
    const float h = sz * 0.5f, st = std::max(1.0f, sz * 0.11f);
    if (slow) {
        const float r = h * 0.92f;
        dl->AddCircle(c, r, col, 20, st); dl->AddLine(c, ImVec2(c.x, c.y - r * 0.62f), col, st); dl->AddLine(c, ImVec2(c.x + r * 0.48f, c.y + r * 0.10f), col, st);
        return;
    }
    const ImVec2 bolt[6]{{c.x + h * 0.22f, c.y - h}, {c.x + h * 0.02f, c.y - h * 0.14f}, {c.x + h * 0.52f, c.y - h * 0.14f},
                         {c.x - h * 0.22f, c.y + h}, {c.x - h * 0.02f, c.y + h * 0.14f}, {c.x - h * 0.52f, c.y + h * 0.14f}};
    dl->AddConcavePolyFilled(bolt, 6, col);
}

struct PartAnchor { ImVec2 pos{}; float radius{0.0f}; };

bool project_pt(const SceneFrame& frame, const Rect& vp, const Vec3& p, ImVec2& out, float lim = 1.0f) noexcept {
    const Vec4 c = frame.view_proj.transform_vec4({p.x, p.y, p.z, 1.0f});
    if (!(c.w > 1e-4f)) return false;
    const float nx = c.x / c.w, ny = c.y / c.w;
    if (!std::isfinite(nx) || !std::isfinite(ny) || nx < -lim || nx > lim || ny < -lim || ny > lim) return false;
    out = ImVec2(vp.x + (nx * 0.5f + 0.5f) * vp.w, vp.y + (0.5f - ny * 0.5f) * vp.h);
    return true;
}

std::optional<PartAnchor> project_part_top(const SceneFrame& frame, const Rect& vp, uint32_t pid) noexcept {
    const PartSpec* p = find_part_by_id(pid);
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
std::optional<ArRect> project_part_bbox(const SceneFrame& frame, const Rect& vp, uint32_t pid) noexcept {
    const PartSpec* part = find_part_by_id(pid);
    if (!part) return std::nullopt;
    const OBB obb = OBB::from_center_size_yaw(part->center_mm, part->size_mm, part->yaw_deg);
    ArRect bb{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (int c = 0; c < 8; ++c) {
        const Vec3 p = obb.center + obb.axis_x * (((c & 1) ? 1.0f : -1.0f) * obb.half_extents.x)
            + obb.axis_y * (((c & 2) ? 1.0f : -1.0f) * obb.half_extents.y) + obb.axis_z * (((c & 4) ? 1.0f : -1.0f) * obb.half_extents.z);
        ImVec2 s{}; if (!project_pt(frame, vp, p, s, 1e6f)) return std::nullopt;
        bb.x0 = std::min(bb.x0, s.x); bb.y0 = std::min(bb.y0, s.y); bb.x1 = std::max(bb.x1, s.x); bb.y1 = std::max(bb.y1, s.y);
    }
    return bb;
}

void draw_hl_ring(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r, ColorRgba col) {
    const float w = std::max(2.0f, ctx.stroke(2.0f)), o = w * 0.5f + ctx.px(1.0f);
    dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), ui::to_imu32(col), r + o, 0, w);
}

void draw_faceplate_lamp(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 c, float r, bool ix, bool iz, bool flt, float duty) {
    const ThemeTokens& t = *ctx.theme;
    const ColorRgba col = ix ? t.warn : (iz ? t.signal : t.live);
    const float glow = (ix || iz) ? 1.0f : std::clamp(duty, 0.0f, 1.0f);
    if (glow > 0.01f) {
        dl->AddCircleFilled(c, r * 1.75f, ui::to_imu32(col, 0.09f * glow), 32);
        dl->AddCircleFilled(c, r * 1.35f, ui::to_imu32(col, 0.22f * glow), 32);
        dl->AddCircleFilled(c, r, ui::to_imu32(ui::lerp_rgba(t.led_off_fill, col, std::pow(glow, 0.65f))), 28);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.30f, c.y - r * 0.32f), r * 0.28f, ui::to_imu32(ColorRgba(1, 1, 1, 0.60f * glow)), 12);
    } else {
        dl->AddCircleFilled(c, r, ui::to_imu32(t.led_off_fill), 28);
        dl->AddCircle(c, r - ctx.stroke() * 0.5f, ui::to_imu32(t.led_off_ring, 0.55f), 28, ctx.stroke());
    }
    if (flt) dl->AddCircle(c, r + ctx.px(3.0f), ui::to_imu32(t.fault), 28, ctx.stroke(1.5f));
}

std::string fit_text_end(std::string s, float max_w) {
    if (ImGui::CalcTextSize(s.c_str()).x <= max_w) return s;
    while (s.size() > 1u) { s.pop_back(); if (const std::string p = s + "\xE2\x80\xA6"; ImGui::CalcTextSize(p.c_str()).x <= max_w) return p; }
    return s;
}

std::string fit_middle(const std::string& text, float max_w) {
    if (ImGui::CalcTextSize(text.c_str()).x <= max_w) return text;
    auto bnd = [&](std::size_t i, bool fwd) {
        while (i > 0u && i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0u) == 0x80u) i = fwd ? i + 1u : i - 1u;
        return i;
    };
    std::size_t lo = 0u, hi = text.size(); std::string best = "\xE2\x80\xA6";
    while (lo < hi) {
        const std::size_t k = (lo + hi + 1u) / 2u;
        const std::string s = text.substr(0u, bnd(k / 3u, false)) + "\xE2\x80\xA6" + text.substr(bnd(text.size() - (k - k / 3u), true));
        if (ImGui::CalcTextSize(s.c_str()).x <= max_w) { best = s; lo = k; } else hi = k - 1u;
    }
    return best;
}

std::string friendly_path(const std::string& p) {
    if (const char* h = std::getenv("HOME"); h && h[0] == '/' && h[1]) {
        const std::string pfx = std::string(h) + "/";
        if (p.starts_with(pfx)) return "~/" + p.substr(pfx.size());
    }
    return p;
}

void dashed_line(ImDrawList* dl, ImVec2 a, ImVec2 b, float dash, float gap, ImU32 col, float w) {
    const float len = std::hypot(b.x - a.x, b.y - a.y);
    if (len < 1.0f) return;
    const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
    for (float t = 0.0f; t < len; t += dash + gap) {
        const float e = std::min(len, t + dash);
        dl->AddLine(ImVec2(a.x + d.x * t, a.y + d.y * t), ImVec2(a.x + d.x * e, a.y + d.y * e), col, w);
    }
}

} // namespace

// ============================================================================
// Top Bar & Speed Menu
// ============================================================================
void Bench3dApp::draw_top_bar(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float s = (std::isfinite(ui_ctx_.dpi_scale) && ui_ctx_.dpi_scale > 0.0f) ? ui_ctx_.dpi_scale : 1.0f;
    ui::ScopedWindow win("##TopBar", ImVec2(r.x, r.y), ImVec2(r.w, r.h), ui::kChromeFlags, ImVec2(0, 0), 0.0f, -1.0f, t.chrome);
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

    const SessionSource ssrc = opts_.demo_mode ? SessionSource::Demo : (!client_ ? SessionSource::Offline : ((has_snapshot_ && snapshot_.mode) ? SessionSource::Arm : SessionSource::Pl));
    const bool is_run = board_power_on_ && (opts_.demo_mode ? (demo_running_ || slow_run) : (live() && (snapshot_.state == State::running || (slow_run && slow_motion_available()))));
    const bool can_run = board_power_on_ && (opts_.demo_mode || live()), can_step = board_power_on_ && (opts_.demo_mode || (live() && has_snapshot_ && !snapshot_.mode));
    const bool can_rst = opts_.demo_mode || static_cast<bool>(client_), spd_en = pacing_available() || slow_motion_available();

    const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
    const std::string tstr = format_clock_ps(clk_ps), cstr = group_thousands(clk_ps / kPlClockPeriodPs) + " cycles", design = design_chip_text(), plbl = project_button_label();
    const ImVec2 tsz = ui::text_size(ui_ctx_, FontRole::MonoBold, 17, tstr.c_str());
    const ImVec2 csz = ui::text_size(ui_ctx_, FontRole::Mono, 13, cstr.c_str());
    const ImVec2 wmsz = ui::text_size(ui_ctx_, FontRole::Semi, 15, "Virtual ZedBoard");
    const float hb_slot = ui_ctx_.px(14.0f);

    static constexpr std::array<const char*, 3> kWsL{"Bench", "Scope", "Video"};
    static constexpr std::array<const char*, 3> kWsT{"Bench \xC2\xB7 board only", "Scope \xC2\xB7 board + logic analyzer", "Video \xC2\xB7 board + VGA monitor"};
    const std::array<const char*, 3> kWsK{shortcut_keycap(ShortcutAction::WorkspaceBench), shortcut_keycap(ShortcutAction::WorkspaceScope), shortcut_keycap(ShortcutAction::WorkspaceVideo)};

    TopBarMetrics m{};
    m.wordmark = wmsz.x / s; m.tabs = ui::studio_segments_width(ui_ctx_, kWsL.data(), 3, 12.0f) / s; m.tabs_compact = ui::studio_segments_width(ui_ctx_, kWsL.data(), 3, 6.0f) / s;
    m.run = std::max(ui::studio_button_width(ui_ctx_, {.label = "Pause", .icon = ui::IconId::Pause, .min_w = 76.0f}),
                     ui::studio_button_width(ui_ctx_, {.label = "Run", .icon = ui::IconId::Play, .min_w = 76.0f})) / s;
    m.clock = std::max(84.0f, (hb_slot + tsz.x) / s); m.cycles = std::max(64.0f, csz.x / s);
    {
        ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
        float lw = 0, sw = 0, srcw = 0;
        for (const SpeedMode sm : kSpeedMenuOrder) lw = std::max(lw, ImGui::CalcTextSize(speed_mode_short_label(sm)).x);
        for (const char* l : {"Running", "Paused", "Powered off", "Offline", "Syncing", "Faulted", "Exited"}) sw = std::max(sw, ImGui::CalcTextSize(l).x);
        for (const SessionSource sc : {SessionSource::Demo, SessionSource::Pl, SessionSource::Arm, SessionSource::Offline}) {
            const auto sv = session_source_label(sc); srcw = std::max(srcw, ImGui::CalcTextSize(sv.data(), sv.data() + sv.size()).x);
        }
        const float dw = ui_ctx_.px(13.0f);
        m.speed = std::max(70.0f, (lw + ui_ctx_.px(22.0f)) / s); m.status_source = (srcw + dw) / s;
        m.status_short = (srcw + ImGui::CalcTextSize(kDot).x + sw + dw) / s;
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
    if (plan.show_wordmark) { lx += ui_ctx_.px(m.wordmark_gap); ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 15, lx, mid_y, t.text_primary, "Virtual ZedBoard"); lx += wmsz.x; }
    lx += ui_ctx_.px(m.mark_gap);
    ImGui::SetCursorScreenPos(ImVec2(lx, r.y));
    if (const int wc = ui::studio_segments(ui_ctx_, "##TopWorkspace", kWsL.data(), 3, static_cast<int>(layout_.mode),
                                           ui::SegStyle::Underline, r.y, bar_bot, hl, plan.tabs_full ? 12.0f : 6.0f, kWsT.data(), kWsK.data());
        wc >= 0 && wc != static_cast<int>(layout_.mode)) set_workspace_mode(workspace_mode_from_int(wc));
    const float left_end = lx + ui_ctx_.px(plan.tabs_full ? m.tabs : m.tabs_compact);

    // Right zone
    const float cw = plan.center_w * s, right_start = std::max(r.x + r.w - plan.right_w * s, left_end + ui_ctx_.px(m.zone_gap) * 2.0f + cw);
    float rx = right_start;
    {
        const float pw = plan.show_design_name ? m.project : m.icon_btn;
        const std::string ptip = opts_.project_path.empty() ? "Open a Vivado project or HDL files" : ("Open or rebuild a project" + std::string(kDot) + opts_.project_path.string());
        ImGui::SetCursorScreenPos(ImVec2(rx, cy));
        if (ui::studio_button(ui_ctx_, "##TopProject", {.label = plan.show_design_name ? plbl.c_str() : nullptr, .icon = ui::IconId::Folder, .tooltip = ptip.c_str(),
                .shortcut = shortcut_keycap(ShortcutAction::OpenProject), .tone = project_open_ ? ui::BtnTone::Selected : ui::BtnTone::Ghost, .height = 32.0f, .min_w = pw})) toggle_project_sheet();
        rx += ui_ctx_.px(pw + m.project_gap);

        const float sw = ui_ctx_.px(plan.status_text ? m.status_short : (plan.show_source ? m.status_source : m.status_dot));
        ImGui::SetCursorScreenPos(ImVec2(rx, cy)); ImGui::Dummy(ImVec2(sw, ch));
        const bool sh = ImGui::IsItemHovered();
        float tx = rx;
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
            const float ty = ui_ctx_.snap(mid_y - ImGui::GetTextLineHeight() * 0.5f);
            auto put = [&](std::string_view sv, ColorRgba col) { dl->AddText(ImVec2(ui_ctx_.snap(tx), ty), ui::to_imu32(col), sv.data(), sv.data() + sv.size()); tx += ImGui::CalcTextSize(sv.data(), sv.data() + sv.size()).x; };
            const bool off = ssrc == SessionSource::Offline;
            if (plan.status_text || plan.show_source) {
                put(session_source_label(ssrc), off ? (st_sem ? st_col : t.text_secondary) : t.text_secondary);
                if (plan.status_text && !off) { put(kDot, t.text_tertiary); put(st_lbl, st_sem ? st_col : t.text_secondary); }
                tx += ui_ctx_.px(7.0f);
            } else tx += ui_ctx_.px(3.0f);
        }
        dl->AddCircleFilled(ui_ctx_.snap(ImVec2(tx + ui_ctx_.px(3.0f), mid_y)), ui_ctx_.px(3.0f), ui::to_imu32(st_col), 14);
        if (sh) {
            std::string tip = top_bar_status_text(ssrc, st_lbl, {}, false);
            if (!design.empty()) tip = (!rtl_bindings_.top_module().empty() ? ("RTL top: " + design + kDot + std::to_string(rtl_bindings_.board_pin_count()) + " board pins bound" + kDot) : ("Session profile: " + design + kDot)) + tip;
            ui::studio_tooltip(ui_ctx_, tip.c_str());
        }
        rx += sw + ui_ctx_.px(m.status_gap);
    }

    const char *kc_pal = shortcut_keycap(ShortcutAction::CommandPalette), *kc_insp = shortcut_keycap(ShortcutAction::ToggleInspector), *kc_help = shortcut_keycap(ShortcutAction::Help);
    if (plan.show_search && plan.search_field) {
        const float cmd_w = ui_ctx_.px(m.search_field); const ImVec2 f0(rx, cy), f1(rx + cmd_w, cy + ch);
        ImGui::SetCursorScreenPos(f0);
        const bool clk = ImGui::InvisibleButton("##TopCmdTrigger", ImVec2(cmd_w, ch), ImGuiButtonFlags_EnableNav), hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::crisp_frame(dl, ui_ctx_, f0, f1, ui::to_imu32(hov ? t.pressed : t.selected), 0u, ui_ctx_.px(6.0f));
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, f0, f1, ui_ctx_.px(6.0f));
        ui::draw_vector_icon(dl, ui::IconId::Search, ui_ctx_.snap(ImVec2(f0.x + ui_ctx_.px(17.0f), mid_y)), ui_ctx_.px(14.0f), ui::to_imu32(t.text_tertiary));
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, f0.x + ui_ctx_.px(32.0f), mid_y, t.text_tertiary, "Search commands");
        const float kw = ui::text_size(ui_ctx_, FontRole::Mono, 12, kc_pal).x;
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 12, f1.x - ui_ctx_.px(10.0f) - kw, mid_y, t.text_tertiary, kc_pal);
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
    if (ui::ghost_icon_button(ui_ctx_, "##TopTheme", is_dark ? ui::IconId::Sun : ui::IconId::Moon, is_dark ? "Switch to the light theme" : "Switch to the dark theme", nullptr, m.icon_btn))
        set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
    rx += ui_ctx_.px(m.icon_btn) + igap;
    ImGui::SetCursorScreenPos(ImVec2(rx, cy));
    if (ui::ghost_icon_button(ui_ctx_, "##TopOverflow", ui::IconId::OverflowDots, "More \xC2\xB7 view, panels, appearance, shortcuts", kc_help, m.icon_btn, ImGui::IsPopupOpen("##StudioOverflowMenu")))
        ImGui::OpenPopup("##StudioOverflowMenu");

    // Center zone
    const float lo_cx = left_end + ui_ctx_.px(m.zone_gap), hi_cx = right_start - ui_ctx_.px(m.zone_gap) - cw;
    float cx = std::round(hi_cx >= lo_cx ? std::clamp(r.x + (r.w - cw) * 0.5f, lo_cx, hi_cx) : lo_cx);
    {
        const float rw = plan.run_label ? m.run : m.transport_btn;
        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopRunPause", {.label = plan.run_label ? (is_run ? "Pause" : "Run") : nullptr, .icon = is_run ? ui::IconId::Pause : ui::IconId::Play,
                .tooltip = !board_power_on_ ? board_power_run_blocked_tooltip() : (is_run ? "Pause simulation" : "Run simulation"), .shortcut = shortcut_keycap(ShortcutAction::RunPause),
                .tone = is_run ? ui::BtnTone::Selected : ui::BtnTone::Run, .height = 32.0f, .min_w = rw, .disabled = !can_run})) trigger_run_pause();
        cx += ui_ctx_.px(rw + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopStep", {.icon = ui::IconId::Step,
                .tooltip = !board_power_on_ ? board_power_run_blocked_tooltip() : (can_step ? "Step one cycle" : "Step is available in PL-only sessions"),
                .shortcut = shortcut_keycap(ShortcutAction::Step), .height = 32.0f, .min_w = m.transport_btn, .disabled = !can_step})) trigger_step();
        cx += ui_ctx_.px(m.transport_btn + m.transport_gap);

        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (ui::studio_button(ui_ctx_, "##TopReset", {.icon = ui::IconId::Reset, .tooltip = "Reset board", .shortcut = shortcut_keycap(ShortcutAction::Reset),
                .height = 32.0f, .min_w = m.transport_btn, .disabled = !can_rst})) trigger_reset();
        cx += ui_ctx_.px(m.transport_btn + m.readout_gap);

        const float clkw = ui_ctx_.px(m.clock);
        ImGui::SetCursorScreenPos(ImVec2(cx, cy)); ImGui::Dummy(ImVec2(clkw + (plan.show_cycles ? ui_ctx_.px(m.readout_inner_gap + m.cycles) : 0.0f), ch));
        if (ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, (plan.show_cycles ? "Simulated time \xC2\xB7 PL clock cycles (FCLK0, 100 MHz)" : ("Simulated time" + std::string(kDot) + cstr + " (FCLK0, 100 MHz)")).c_str());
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
        ui::draw_text_mid(dl, ui_ctx_, FontRole::MonoBold, 17, cx + hb_slot, mid_y, t.text_primary, tstr.c_str());
        cx += clkw;
        if (plan.show_cycles) { cx += ui_ctx_.px(m.readout_inner_gap); ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 13, cx, mid_y, t.text_secondary, cstr.c_str()); cx += ui_ctx_.px(m.cycles); }
        cx += ui_ctx_.px(m.readout_inner_gap);

        const float pw = ui_ctx_.px(plan.speed_text ? m.speed : m.speed_glyph); const ImVec2 s0(cx, cy), s1(cx + pw, cy + ch);
        ImGui::SetCursorScreenPos(s0);
        const bool pop = ImGui::IsPopupOpen("##SpeedMenu"), clk = spd_en && ImGui::InvisibleButton("##TopSpeed", ImVec2(pw, ch), ImGuiButtonFlags_EnableNav);
        if (!spd_en) ImGui::Dummy(ImVec2(pw, ch));
        const bool hov = spd_en && ImGui::IsItemHovered(); if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hov || pop) ui::crisp_frame(dl, ui_ctx_, s0, s1, ui::to_imu32(pop ? t.selected : t.hover), 0u, ui_ctx_.px(6.0f));
        if (spd_en && ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, s0, s1, ui_ctx_.px(6.0f));
        const ColorRgba fg = !spd_en ? t.text_disabled : (slow_act ? t.signal : ((hov || pop) ? t.text_primary : t.text_secondary));
        const float chv = ui_ctx_.px(8.0f);
        if (plan.speed_text) {
            const ImVec2 ss = ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, s0.x + ui_ctx_.px(6.0f), mid_y, fg, speed_mode_short_label(current_speed_mode()));
            if (spd_en) ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(s0.x + ui_ctx_.px(12.0f) + ss.x + chv * 0.5f, mid_y)), chv, ui::to_imu32(fg));
        } else {
            draw_speed_glyph(dl, ui_ctx_.snap(ImVec2(s0.x + ui_ctx_.px(10.5f), mid_y)), ui_ctx_.px(13.0f), ui::to_imu32(fg), slow_act);
            if (spd_en) ui::draw_chevron_down(dl, ui_ctx_.snap(ImVec2(s1.x - ui_ctx_.px(4.0f) - chv * 0.5f, mid_y)), chv, ui::to_imu32(fg));
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !pop && !clk)
            ui::studio_tooltip(ui_ctx_, spd_en ? "Simulation speed \xC2\xB7 slow motion 0.5\xE2\x80\x93" "100 Hz, 1\xC3\x97 real-time or Turbo" : "Speed mode available in Live PL or Demo");
        if (clk) ImGui::OpenPopup("##SpeedMenu");
        ImGui::SetNextWindowPos(ImVec2(s0.x, bar_bot + ui_ctx_.px(6.0f)), ImGuiCond_Appearing);
        if (ui::ScopedPopup sp(ui_ctx_, "##SpeedMenu", {12, 10}, 10, 244, 320); sp) {
            ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13); ui::section_label(ui_ctx_, "Simulation speed", false); draw_speed_menu_items();
        }
    }

    // Overflow popup
    ImGui::SetNextWindowPos(ImVec2(r.x + r.w - ui_ctx_.px(plan.edge_pad), bar_bot + ui_ctx_.px(6.0f)), ImGuiCond_Appearing, ImVec2(1, 0));
    if (ui::ScopedPopup sp(ui_ctx_, "##StudioOverflowMenu", {12, 10}, 10, 260, 320); sp) {
        bool first = true; auto sec = [&](const char* s0) { ui::section_label(ui_ctx_, s0, !first); first = false; };
        ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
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
            layout_ = {}; layout_.vga_popped_out = kp; set_workspace_mode(km); if (kv && !vga_.open) open_vga_monitor(); request_board_fit(false); external_dirty_ = true;
        }
        sec("Appearance");
        if (ImGui::MenuItem("Dark theme", nullptr, is_dark) && !is_dark) set_theme(ThemeId::ObsidianStudio);
        if (ImGui::MenuItem("Light theme", nullptr, !is_dark) && is_dark) set_theme(ThemeId::PrecisionLab);
        if (ImGui::BeginMenu("Text size")) {
            for (int pct : {80, 90, 100, 110, 125, 150, 175}) {
                char l[24]; std::snprintf(l, sizeof(l), pct == 100 ? "%d%% (default)" : "%d%%", pct);
                if (ImGui::MenuItem(l, nullptr, std::abs(text_zoom_ - static_cast<float>(pct) / 100.0f) < 0.005f)) set_text_zoom(static_cast<float>(pct) / 100.0f);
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
            if (!quick_start_dismissed_ && std::all_of(quick_start_done_.begin(), quick_start_done_.end(), [](bool d) { return d; })) { quick_start_done_.fill(false); has_last_seen_leds_ = false; }
            save_onboarding_state(); external_dirty_ = true;
        }
        if (ImGui::MenuItem("Frame rate and render details", shortcut_keycap(ShortcutAction::TelemetryHud), &show_telemetry_)) external_dirty_ = true;
        if (ImGui::BeginMenu("Graphics quality")) {
            static constexpr std::array<std::pair<const char*, std::optional<QualityTier>>, 3> kQ{{{"Automatic", std::nullopt}, {"GPU (4x MSAA)", QualityTier::Gpu}, {"Software (FXAA)", QualityTier::Software}}};
            for (int i = 0; i < 3; ++i) if (ImGui::MenuItem(kQ[static_cast<std::size_t>(i)].first, nullptr, tier_choice_ == i)) { tier_choice_ = i; renderer_.set_tier_override(kQ[static_cast<std::size_t>(i)].second); external_dirty_ = true; }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Save a picture of the board")) export_viewport_screenshot();
    }
}

void Bench3dApp::draw_speed_menu_items() {
    const SpeedMode cur = current_speed_mode();
    const bool sok = slow_motion_available(), pok = pacing_available();
    for (std::size_t i = 0; i < kSpeedMenuOrder.size(); ++i) {
        const SpeedMode m = kSpeedMenuOrder[i]; if (i == 4u) ImGui::Separator();
        const bool en = is_slow_motion(m) ? sok : (m == SpeedMode::MaxSpeed ? (pok || (opts_.demo_mode && slow_clock_.active())) : pok);
        const bool sel = (m == cur) && (is_slow_motion(m) ? sok : (pok || opts_.demo_mode));
        if (ImGui::MenuItem(speed_mode_menu_label(m), nullptr, sel, en) && !sel) set_speed_mode(m);
    }
    ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 12);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(232.0f));
    ImGui::TextColored(ui::to_imvec4(ui_ctx_.theme->text_secondary), "%s",
        !sok ? "Speed control applies in Demo and live PL sessions"
             : (!pok ? "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Turbo returns to normal Demo speed \xC2\xB7 1\xC3\x97 RT needs a live PL simulation"
                     : "Slow motion advances whole 10 ns PL cycles \xC2\xB7 Space pauses"));
    ImGui::PopTextWrapPos();
}

// ============================================================================
// 3D Viewport, Picking, Callouts & Overlays
// ============================================================================
void Bench3dApp::draw_viewport(const Rect& r, const Rect& safe_r, const SceneFrame&, const ImGuiIO& io, float dt_s) {
    ui::ScopedWindow win("##Viewport3D", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ui::kChromeFlags | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    const ImVec2 avail = ImGui::GetContentRegionAvail(), origin = ImGui::GetCursorScreenPos();
    if (renderer_.color_texture_id() && avail.x > 1.0f && avail.y > 1.0f)
        ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.color_texture_id())), avail, ImVec2(0, 1), ImVec2(1, 0));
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
        note_viewport_interaction(); pressed_hit_ = cur_hov; left_dragging_ = pressed_interactive_part_ = false;
        if (cur_hov && cur_hov->kind == PickHit::Kind::PmodCard && cur_hov->card_part_id == kPmodCardPartIdAcl) {
            dragging_acl_card_ = pressed_interactive_part_ = true; scene_.set_selected(cur_hov);
        } else if (cur_hov && cur_hov->kind == PickHit::Kind::Part) if (const auto* p = find_part_by_id(cur_hov->id)) {
            if (p->kind == PartKind::TactButton && p->bit_index >= 0) {
                pressed_interactive_part_ = true; held_3d_button_ = static_cast<unsigned>(p->bit_index); press_button(*held_3d_button_, true, ButtonSource::Pointer3d);
                if (!opts_.deterministic) { click_pulse_ = highlight_from_part(p->id); click_pulse_t_ = 0.18f; }
            } else if (p->id == kPartIdPowerSwitch || (p->kind == PartKind::SlideSwitch && p->interactive)) pressed_interactive_part_ = true;
        }
    }
    if (dragging_acl_card_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (std::abs(io.MouseDelta.x) > 1e-4f || std::abs(io.MouseDelta.y) > 1e-4f) {
            left_dragging_ = external_dirty_ = true; apply_acl_drag_delta(io.MouseDelta.x, io.MouseDelta.y, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg);
            mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); sync_demo_acl_from_state();
            if (!opts_.demo_mode) if (const uint64_t now = monotonic_ns(); now - last_acl_drag_send_ns_ >= 50'000'000ULL) { send_pmod_cards_command(); last_acl_drag_send_ns_ = now; }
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
            else if (pressed_hit_->kind == PickHit::Kind::PmodCard) { if (pressed_hit_->card_part_id != kPmodCardPartIdAcl) { active_right_tab_ = 1; layout_.right_open = external_dirty_ = true; } }
            else if (const auto* p = find_part_by_id(pressed_hit_->id)) {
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

    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { note_viewport_interaction(); rmb_press_pos_ = io.MousePos; rmb_press_hit_ = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r); rmb_tracking_ = true; rmb_dragged_ = false; }
    if (rmb_tracking_ && ImGui::IsMouseDown(ImGuiMouseButton_Right) && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || std::hypot(io.MousePos.x - rmb_press_pos_.x, io.MousePos.y - rmb_press_pos_.y) >= 3.0f)) rmb_dragged_ = true;
    if ((hov || act) && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f))) {
        if (rmb_tracking_ && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f)) rmb_dragged_ = true;
        auto_frame_ = false; external_dirty_ = true;
        if (io.KeyShift || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f)) scene_.camera().pan_screen(io.MouseDelta.x, io.MouseDelta.y, r.h);
        else { scene_.camera().orbit(-io.MouseDelta.x * 0.34f, io.MouseDelta.y * 0.34f, std::max(dt_s, 1e-3f)); orbit_drag_active_ = true; note_hint_orbit(); }
    }
    if (rmb_tracking_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        if (!rmb_dragged_ && std::hypot(io.MousePos.x - rmb_press_pos_.x, io.MousePos.y - rmb_press_pos_.y) < 5.0f && rmb_press_hit_ && rmb_press_hit_->kind == PickHit::Kind::PmodPin) {
            context_menu_pin_net_ = rmb_press_hit_->id; scene_.set_selected(rmb_press_hit_); ImGui::OpenPopup("##PinContextMenu"); external_dirty_ = true;
        }
        rmb_tracking_ = rmb_dragged_ = false; rmb_press_hit_.reset();
    }
    if (hov && std::abs(io.MouseWheel) > 1e-4f) {
        if (auto_frame_) note_viewport_interaction();
        auto_frame_ = false; const auto piv = scene_.cursor_pivot(io.MousePos.x, io.MousePos.y, r, safe_r);
        scene_.camera().zoom(io.MouseWheel, piv ? &*piv : nullptr, opts_.deterministic); external_dirty_ = true;
    }
    if (orbit_drag_active_ && !ImGui::IsMouseDown(0) && !ImGui::IsMouseDown(1) && !ImGui::IsMouseDown(2)) {
        orbit_drag_active_ = false; if (!opts_.deterministic && scene_.camera().release_orbit()) external_dirty_ = true;
    }

    if (ui::ScopedPopup sp(ui_ctx_, "##PinContextMenu", {10, 8}, 8); sp && context_menu_pin_net_) {
        const ThemeTokens& t = *ui_ctx_.theme;
        const uint32_t nid = *context_menu_pin_net_; const auto* meta = find_pmod_pin_meta(nid);
        const bool pv_ok = has_valid_pmod_visual(), can = opts_.demo_mode || live();
        const PmodPinVisual pv = pv_ok ? current_pmod_pin_visual(nid) : PmodPinVisual{};
        const uint8_t aflt = pmod_pin_active_fault(nid, pv_ok, pv);
        if (meta) {
            char b1[96], b2[128];
            std::snprintf(b1, sizeof(b1), "%s \xC2\xB7 Pin %u \xC2\xB7 Net %u (%s)", meta->name, meta->pin_number, nid, meta->ball);
            if (!pv_ok) std::snprintf(b2, sizeof(b2), "%s \xC2\xB7 %s%s", pmod_unavailable_label(), aflt ? "Fault: " : "", aflt ? pmod_fault_label(aflt) : meta->role);
            else std::snprintf(b2, sizeof(b2), "%s \xC2\xB7 %s \xC2\xB7 %s%s", pmod_level_label(pv.level), pmod_dir_label(pv.direction), aflt ? "Fault: " : "", aflt ? pmod_fault_label(aflt) : meta->role);
            ui::text_colored(ui_ctx_, FontRole::Semi, 13, t.text_primary, b1);
            ui::text_colored(ui_ctx_, FontRole::Mono, 12, aflt ? t.accent_danger : t.text_secondary, b2);
        }
        ImGui::Separator();
        ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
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
}

void Bench3dApp::open_inspector_for_part(uint32_t pid) noexcept {
    const PartSpec* p = find_part_by_id(pid);
    layout_.right_open = external_dirty_ = true;
    active_right_tab_ = (p && p->kind == PartKind::PmodHeader2x6 && pid >= 28u && pid <= 31u) ? 1 : 0;
}

void Bench3dApp::show_toast(std::string message, bool is_error, float duration_s) {
    toast_msg_ = std::move(message); toast_is_error_ = is_error;
    toast_remaining_s_ = is_error ? std::max(duration_s, 4.5f) : duration_s; external_dirty_ = true;
}

void Bench3dApp::export_viewport_screenshot() {
    uint32_t w = 0, h = 0; std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || !w || !h) { show_toast("Screenshot export failed (viewport unavailable)", true); return; }
    save_timestamped_png("zedboard_", w, h, rgba.data(), "screenshot PNG");
}

std::optional<Bench3dApp::CalloutDetails> Bench3dApp::describe_hover_callout(const PickHit& hit) const {
    CalloutDetails d{};
    if (hit.kind == PickHit::Kind::PmodCard) {
        const char* pn = pmod_port_name(hit.card_port);
        if (hit.card_part_id == kPmodCardPartIdOled) {
            const auto [on, con] = pmod_oled_state();
            d.badge = std::string("Pmod OLED") + kDot + "Port " + pn; d.title = "128x32 SSD1306 Snap-On Display";
            d.status_line = std::string(on ? "ON" : "OFF") + kDot + "Contrast " + std::to_string(con); d.hint = "Click to select Pmod OLED";
            const auto tf = pmod_oled_card_transform(hit.card_port); d.world_anchor = tf ? (tf->obb.center + Vec3{0, 3, 0}) : hit.hit_mm;
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdAcl) {
            char tb[64], sb[72];
            std::snprintf(tb, sizeof(tb), "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0", static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg));
            d.badge = std::string("Pmod ACL (ADXL345)") + kDot + "Port " + pn; d.title = tb; d.hint = "Drag LMB to tilt";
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
            const auto [m0, m1] = pmod_ssd_masks(lssd);
            char tb[48], sb[48]; std::snprintf(tb, sizeof(tb), "Dual 7-Segment [%c%c]", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0));
            d.badge = std::string("Pmod SSD") + kDot + "Port " + (pmod_cards_.ssd_dual_port >= 0 ? (std::string(pn) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port)) : std::string(pn));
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
        for (const auto& pin : pmod_pin_specs()) if (pin.net_id == hit.id) {
            const auto* meta = find_pmod_pin_meta(pin.net_id);
            const bool pv_ok = has_valid_pmod_visual(); const PmodPinVisual pv = pv_ok ? current_pmod_pin_visual(pin.net_id) : PmodPinVisual{};
            const uint8_t aflt = pmod_pin_active_fault(pin.net_id, pv_ok, pv);
            d.badge = meta ? (std::string(meta->name) + kDot + "Pin " + std::to_string(meta->pin_number) + " (" + meta->ball + ")") : (std::string(pin.port_name) + kDot + "Pin " + std::to_string(pin.pin_number));
            d.title = meta ? ("Net " + std::to_string(pin.net_id) + kDot + meta->role) : ("Pmod Signal" + std::string(kDot) + "Net " + std::to_string(pin.net_id));
            if (pv_ok) { d.status_line = std::string(pmod_level_label(pv.level)) + kDot + pmod_dir_label(pv.direction); d.logic_level = pv.level; d.has_logic_level = true; }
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
    d.badge = std::string(part->name); d.world_anchor = {part->center_mm.x, part->center_mm.y + part->size_mm.y * 0.5f + 0.6f, part->center_mm.z};
    bool pin_in_badge = false;
    if (!rtl_bindings_.empty()) {
        const RtlPinBinding* rb = (part->id >= 1u && part->id <= 8u) ? rtl_bindings_.switch_bit(static_cast<int>(8u - part->id))
                                : (part->id >= 9u && part->id <= 16u) ? rtl_bindings_.led_bit(static_cast<int>(16u - part->id))
                                : (part->id >= 18u && part->id <= 22u) ? rtl_bindings_.button_bit(static_cast<int>(part->id - 18u))
                                : (part->id == 50u ? rtl_bindings_.clock() : nullptr);
        if (rb) { d.badge += kDot + rb->ball + kDot + rtl_bindings_.bit_label(*rb); pin_in_badge = true; }
        else if (part->id >= 28u && part->id <= 31u) if (const std::size_t n = rtl_bindings_.pmod_bay_count(static_cast<int>(part->id - 28u)))
            d.status_line = std::to_string(n) + (n == 1u ? " RTL pin bound" : " RTL pins bound");
    }
    auto ap = [&](std::string& dst) { if (!part->pin_label.empty() && !pin_in_badge) { dst += kDot; dst.append(part->pin_label); } };
    switch (part->kind) {
    case PartKind::SlideSwitch:
        if (part->interactive && part->bit_index >= 0) { d.title = "Slide Switch"; ap(d.title); d.title += (format_net_bit(16u, static_cast<uint32_t>(part->bit_index)) == "1") ? " \xC2\xB7 ON" : " \xC2\xB7 OFF"; d.hint = "Click to toggle"; }
        else if (part->id == kPartIdPowerSwitch) { d.title = std::string("Power Switch \xC2\xB7 SW8 \xC2\xB7 ") + (board_power_on_ ? "ON" : "OFF"); d.hint = board_power_on_ ? "Click to power off \xC2\xB7 Power-on resets board" : "Click to power on \xC2\xB7 Power-on resets board"; }
        else { d.title = "Power Switch"; ap(d.title); d.hint = "Click to inspect"; }
        break;
    case PartKind::TactButton:
        d.title = "Pushbutton"; ap(d.title);
        d.hint = (part->id == 25u) ? "Click to reconfigure PL" : (part->id == 26u) ? "Click to reset board" : ((part->id == 23u || part->id == 24u) ? (opts_.demo_mode ? "Hold to press \xC2\xB7 PS MIO (not wired to PL)" : "PS MIO ARM/PS mode only (not wired to PL)") : "Hold to press");
        break;
    case PartKind::OledModule:   d.title = "128x32 OLED \xC2\xB7 SPI Display"; d.hint = "Click to open Pmod OLED"; break;
    case PartKind::VgaPort:
        d.title = "DE-15 VGA \xC2\xB7 12-bit 4:4:4"; d.hint = "Click to open VGA Monitor";
        d.status_line = !board_power_on_ ? "NO SIGNAL" : opts_.demo_mode ? "DEMO \xC2\xB7 640x480"
            : (client_ && client_->vga_attached() && vga_.source == static_cast<uint32_t>(VgaSource::Live) ? ((vga_.has_frame && vga_.info.width && vga_.info.height) ? (std::to_string(vga_.info.width) + "x" + std::to_string(vga_.info.height)) : "LIVE") : "NO SIGNAL");
        break;
    case PartKind::LedSmd:       d.title = "SMD LED"; ap(d.title); if (part->signal_net_id >= 0 && part->bit_index >= 0) d.title += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)); d.hint = "Click to inspect"; break;
    case PartKind::Heatsink:     d.title = "Zynq-7000 XC7Z020"; ap(d.title); d.hint = "Click to inspect SoC"; break;
    case PartKind::PmodHeader2x6:d.badge = std::string(part->silkscreen.empty() ? part->name : part->silkscreen); d.title = "2x6 Pmod Header"; ap(d.title); d.hint = (part->id >= 28u && part->id <= 31u) ? "Click for Pmod tab \xC2\xB7 hover pins" : "Hover individual pins"; break;
    case PartKind::Rj45Jack:     d.title = "Gigabit Ethernet RJ-45"; ap(d.title); d.hint = "Click to inspect"; break;
    case PartKind::FmcConnector: d.title = "FMC-LPC Expansion"; ap(d.title); d.hint = "Click to inspect"; break;
    default:                     d.title = std::string(part->silkscreen.empty() ? part->name : part->silkscreen); ap(d.title); d.hint = "Click to inspect"; break;
    }
    return d;
}

void Bench3dApp::draw_hover_leader_callout(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const HudRegionAllocator& alloc, const ImVec2& cursor_px, std::optional<ArRect>* bounds_out) {
    if (!frame.hovered || !hud_dl_) return;
    const auto d = describe_hover_callout(*frame.hovered);
    if (!d) return;
    ImVec2 anc{};
    if (!project_pt(frame, vp_r, d->world_anchor, anc, 1.05f) || anc.x < safe_r.x + ui_ctx_.px(8.0f) || anc.x > safe_r.x + safe_r.w - ui_ctx_.px(8.0f) || anc.y < safe_r.y + ui_ctx_.px(8.0f) || anc.y > safe_r.y + safe_r.h - ui_ctx_.px(8.0f)) return;

    const ThemeTokens& t = *ui_ctx_.theme;
    const ImVec2 tsz = ui::text_size(ui_ctx_, FontRole::Semi, 13, d->title.c_str()), hsz = ui::text_size(ui_ctx_, FontRole::Sans, 12, d->hint.c_str());
    std::vector<std::pair<std::string, ColorRgba>> meta;
    if (!d->badge.empty() && !contains_token_ci(d->title, d->badge)) meta.emplace_back(d->badge, t.text_secondary);
    if (!d->status_line.empty()) meta.emplace_back(d->status_line, !d->has_logic_level ? t.text_primary : (d->logic_level == PmodPinLevel::kHigh ? t.live : (d->logic_level == PmodPinLevel::kX ? t.warn : t.text_secondary)));
    if (d->probed_badge) meta.emplace_back("PROBED", t.signal);
    if (!d->fault_badge.empty()) meta.emplace_back(d->fault_badge, t.fault);

    float mw = 0.0f, mh = 0.0f, sepw = 0.0f;
    { ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12); sepw = ImGui::CalcTextSize(kDot).x; for (std::size_t i = 0; i < meta.size(); ++i) { const ImVec2 s = ImGui::CalcTextSize(meta[i].first.c_str()); mw += s.x + (i ? sepw : 0.0f); mh = std::max(mh, s.y); } }
    const float px = ui_ctx_.px(12.0f), py = ui_ctx_.px(10.0f), rg = ui_ctx_.px(4.0f);
    const float cw = std::round(std::max({tsz.x, mw, hsz.x}) + px * 2.0f), ch = std::round(tsz.y + (!meta.empty() ? rg + mh : 0.0f) + (!d->hint.empty() ? rg + hsz.y : 0.0f) + py * 2.0f);
    const auto placed = alloc.place_card(cw, ch, {anc.x, anc.y}, {cursor_px.x, cursor_px.y}, ui_ctx_.px(44.0f));
    if (!placed) return;

    const ImVec2 c0(std::round(placed->x0), std::round(placed->y0)), c1(c0.x + cw, c0.y + ch);
    if (bounds_out) *bounds_out = ArRect{c0.x, c0.y, c1.x, c1.y};
    const bool right = (c0.x + c1.x) * 0.5f >= anc.x;
    const ImVec2 att(right ? c0.x : c1.x, std::clamp(anc.y + (((c0.y + c1.y) * 0.5f < anc.y) ? -1.0f : 1.0f) * ui_ctx_.px(24.0f), c0.y + ui_ctx_.px(10.0f), c1.y - ui_ctx_.px(10.0f)));
    const ImVec2 pts[3]{anc, ImVec2(anc.x + (right ? 1.0f : -1.0f) * std::min(ui_ctx_.px(24.0f), std::abs(att.x - anc.x)), att.y), att};
    hover_card_visible_ = true;

    const float hair = ui_ctx_.stroke(1.0f); const ImU32 halo = ui::to_imu32(t.canvas_edge, t.is_dark ? 0.55f : 0.35f);
    hud_dl_->AddPolyline(pts, 3, halo, ImDrawFlags_None, hair + ui_ctx_.px(2.0f));
    hud_dl_->AddPolyline(pts, 3, ui::to_imu32(t.text_secondary, 0.70f), ImDrawFlags_None, hair);
    hud_dl_->AddCircleFilled(anc, ui_ctx_.px(2.5f), halo, 14); hud_dl_->AddCircleFilled(anc, ui_ctx_.px(1.5f), ui::to_imu32(t.text_primary), 12);
    ui::floating_panel(hud_dl_, ui_ctx_, c0, c1, ui_ctx_.px(10.0f), 1.0f, t.shadow_float_blur * 0.5f, t.shadow_float_y * 0.5f);

    float ry = c0.y + py;
    ui::draw_text(hud_dl_, ui_ctx_, FontRole::Semi, 13, ImVec2(c0.x + px, ry), t.text_primary, d->title.c_str()); ry += tsz.y;
    if (!meta.empty()) {
        ry += rg; float mx = c0.x + px;
        for (std::size_t i = 0; i < meta.size(); ++i) {
            if (i) { ui::draw_text(hud_dl_, ui_ctx_, FontRole::Mono, 12, ImVec2(mx, ry), t.text_secondary, kDot); mx += sepw; }
            mx += ui::draw_text(hud_dl_, ui_ctx_, FontRole::Mono, 12, ImVec2(mx, ry), meta[i].second, meta[i].first.c_str()).x;
        }
        ry += mh;
    }
    if (!d->hint.empty()) ui::draw_text(hud_dl_, ui_ctx_, FontRole::Sans, 12, ImVec2(c0.x + px, ry + rg), t.text_secondary, d->hint.c_str());
}

float Bench3dApp::measure_camera_strip(const Rect& safe_r, float& strip_right_x) const {
    static constexpr std::array<const char*, 5> kL{"Angle", "Top", "I/O", "Pmod", "Ports"};
    const float edge = ui_ctx_.px(16.0f), pad = ui_ctx_.px(8.0f); float pw = 0.0f;
    { ui::ScopedFont sf(ui_ctx_, FontRole::Semi, 13); for (const char* l : kL) pw += std::round(ImGui::CalcTextSize(l).x + pad * 2.0f); }
    const float w = pw + ui_ctx_.px(12.0f + 28.0f * 2.0f + 4.0f);
    strip_right_x = std::round(safe_r.x + edge - pad) + w; return w;
}

void Bench3dApp::draw_camera_strip(const Rect& safe_r, float strip_w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    static constexpr std::array<const char*, 5> kL{"Angle", "Top", "I/O", "Pmod", "Ports"};
    static constexpr std::array<const char*, 5> kT{"Three-quarter view", "Straight from above", "Close-up of switches, LEDs and display", "Close-up of the Pmod ports", "Close-up of the rear connectors"};
    static constexpr std::array<ShortcutAction, 5> kK{ShortcutAction::CameraHero, ShortcutAction::CameraTop, ShortcutAction::CameraIo, ShortcutAction::CameraPmod, ShortcutAction::CameraPorts};
    const float edge = ui_ctx_.px(16.0f), rh = ui_ctx_.px(28.0f), pad = ui_ctx_.px(8.0f);
    const float x0 = std::round(safe_r.x + edge - pad), ry = std::round(safe_r.y + safe_r.h - edge - rh);
    ui::ScopedWindow win("##CameraStrip", ImVec2(x0, ry), ImVec2(strip_w, rh), ui::kHudFlags);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cx = x0;
    for (int i = 0; i < 5; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        const float lw = std::round(ui::text_size(ui_ctx_, FontRole::Semi, 13, kL[ii]).x + pad * 2.0f);
        const bool active = i == active_preset_;
        ImGui::SetCursorScreenPos(ImVec2(cx, ry)); ImGui::PushID(i);
        const bool clk = ImGui::InvisibleButton("##CamPreset", ImVec2(lw, rh), ImGuiButtonFlags_EnableNav);
        const ImGuiID id = ImGui::GetItemID(); ImGui::PopID();
        const bool hov = ImGui::IsItemHovered(), foc = ui::show_keyboard_focus_ring(); if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float ht = ui_ctx_.animate_id(id, hov || foc, 0.12f);
        const ImVec2 ts = ui::draw_text_center(dl, ui_ctx_, active ? FontRole::Semi : FontRole::Sans, 13, ImVec2(cx + lw * 0.5f, ry + rh * 0.5f - ui_ctx_.px(2.0f)),
                                               active ? t.text_primary : ui::lerp_rgba(t.text_secondary, t.text_primary, ht), kL[ii]);
        if (active) dl->AddCircleFilled(ui_ctx_.snap(ImVec2(cx + lw * 0.5f, ry + (rh + ts.y) * 0.5f + ui_ctx_.px(2.0f))), ui_ctx_.px(2.0f), ui::to_imu32(t.text_primary), 12);
        if (foc) ui::draw_focus_ring(ui_ctx_, dl, ImVec2(cx, ry), ImVec2(cx + lw, ry + rh), ui_ctx_.px(6.0f));
        const char* key = shortcut_keycap(kK[ii]); if (hov) ui::studio_tooltip(ui_ctx_, kT[ii], key); ui::xray_last_item(ui_ctx_, key);
        if (clk) { select_preset(i); note_viewport_interaction(); }
        cx += lw;
    }
    cx += ui_ctx_.px(12.0f); ImGui::SetCursorScreenPos(ImVec2(cx, ry));
    if (ui::ghost_icon_button(ui_ctx_, "##StripFit", ui::IconId::Fit, "Fit the whole board in view", shortcut_keycap(ShortcutAction::FitBoard), 28.0f)) { fit_board_to_view(); note_viewport_interaction(); }
    cx += ui_ctx_.px(32.0f); const bool ortho = scene_.camera().ortho_mode; ImGui::SetCursorScreenPos(ImVec2(cx, ry));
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
    const ThemeTokens& t = *ui_ctx_.theme; const float sz = pr.width(), cap_h = pr.height() - sz;
    const ImVec2 p0(pr.x0, pr.y0), p1(pr.x1, pr.y0 + sz), pc1(pr.x1, pr.y1);
    ui::ScopedWindow win("##OrientationPuck", p0, ImVec2(sz, pr.height()), ui::kHudFlags);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p0); ImGui::InvisibleButton("##PuckHit", ImVec2(sz, pr.height()), ImGuiButtonFlags_MouseButtonLeft);
    const bool hov = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated()) puck_dragged_ = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
        if (std::abs(io.MouseDelta.x) > 1e-4f || std::abs(io.MouseDelta.y) > 1e-4f) {
            puck_dragged_ = true; auto_frame_ = false; scene_.camera().orbit(-io.MouseDelta.x * 0.6f, io.MouseDelta.y * 0.6f, std::max(ui_ctx_.dt_s, 1e-3f));
            note_viewport_interaction(); note_hint_orbit(); external_dirty_ = true;
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemDeactivated() && !puck_dragged_ && hov) {
        const int top = static_cast<int>(CameraPreset::TopDown);
        select_preset(active_preset_ == top ? static_cast<int>(CameraPreset::IsometricDesk) : top); note_viewport_interaction();
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##PuckHover"), hov || ImGui::IsItemActive(), 0.12f);
    if (ht > 0.01f) ui::crisp_frame(dl, ui_ctx_, p0, pc1, ui::to_imu32(t.hover, ht), 0u, ui_ctx_.px(10.0f));

    Vec3 right{}, up{}, fwd{}; OrbitCamera::view_basis(scene_.camera().yaw_deg, scene_.camera().pitch_deg, right, up, fwd);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float hw = kBoardWidthMm * 0.5f, hd = kBoardDepthMm * 0.5f, k = (sz * 0.5f - ui_ctx_.px(6.0f)) / std::hypot(hw, hd);
    auto proj = [&](float x, float z) { const Vec3 p{x, 0, z}; return ImVec2(c.x + dot(p, right) * k, c.y - dot(p, up) * k); };
    std::array<ImVec2, 4> q{proj(-hw, -hd), proj(hw, -hd), proj(hw, hd), proj(-hw, hd)};
    if (const float area = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[2].x - q[0].x) * (q[1].y - q[0].y); std::abs(area) > 1.0f) {
        auto poly = q; if (area < 0.0f) std::reverse(poly.begin(), poly.end());
        dl->AddConvexPolyFilled(poly.data(), 4, ui::to_imu32(t.text_secondary, 0.16f + 0.08f * ht));
    }
    dl->AddPolyline(q.data(), 4, ui::to_imu32(t.text_secondary, 0.75f + 0.25f * ht), ImDrawFlags_Closed, ui_ctx_.stroke(1.0f));
    dl->AddLine(proj(-hw * 0.70f, -hd), proj(hw * 0.70f, -hd), ui::to_imu32(t.signal), ui_ctx_.px(2.5f));
    if (const auto* pwr = find_part_by_id(kPartIdPowerSwitch)) dl->AddCircleFilled(ui_ctx_.snap(proj(pwr->center_mm.x, pwr->center_mm.z)), ui_ctx_.px(2.5f), ui::to_imu32(t.fault, 0.90f), 12);
    ui::draw_text_center(dl, ui_ctx_, FontRole::Sans, 11, ImVec2((p0.x + p1.x) * 0.5f, p1.y + cap_h * 0.5f), ht > 0.5f ? t.text_secondary : t.text_tertiary,
                         (active_preset_ == static_cast<int>(CameraPreset::TopDown)) ? "Angle" : "Top");
    if (hov && !ImGui::IsItemActive()) ui::studio_tooltip(ui_ctx_, "Click to switch between top and angled view, drag to turn the board");
}

void Bench3dApp::draw_launch_visibility_chip(const Rect& safe_r) {
    if (opts_.launch_report.empty() || opts_.display_probe || visibility_confirmed_) return;
    const ui::BtnSpec bs{.label = "Verify window visibility: F2", .icon = ui::IconId::Check, .tooltip = "Press F2 (or click) once you can actually see this window and its controls", .tone = ui::BtnTone::Selected, .height = 30.0f};
    const float w = ui::studio_button_width(ui_ctx_, bs), h = ui_ctx_.px(30.0f), sp = ui_ctx_.px(1.0f);
    const ImVec2 pos(std::round(safe_r.x + ui_ctx_.px(12.0f)), std::round(safe_r.y + ui_ctx_.px(12.0f)));
    ui::ScopedWindow win("##LaunchVisibilityChip", ImVec2(pos.x - sp, pos.y - sp), ImVec2(w + sp * 2.0f, h + sp * 2.0f), ui::kHudFlags);
    ImGui::SetCursorScreenPos(pos); if (ui::studio_button(ui_ctx_, "##LaunchVisChip", bs)) set_visibility_confirmed(true);
}

void Bench3dApp::draw_viewport_overlays(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const SceneInput& sin, const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (safe_r.w < ui_ctx_.px(120.0f) || safe_r.h < ui_ctx_.px(80.0f)) return;
    hover_card_visible_ = false; float strip_right_x = safe_r.x;
    const float strip_w = measure_camera_strip(safe_r, strip_right_x), strip_row_y = safe_r.y + safe_r.h - ui_ctx_.px(44.0f);
    const HudRect puck = compute_orientation_puck_rect(safe_r);
    const bool qs_vis = !quick_start_dismissed_ && onboarding_interactive() && !modal_open();
    const bool toast_vis = !palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty();

    std::vector<ArRect> ar_hud{{safe_r.x, strip_row_y - ui_ctx_.px(6.0f), strip_right_x + ui_ctx_.px(6.0f), safe_r.y + safe_r.h}};
    if (!puck.empty()) ar_hud.push_back({puck.x0, puck.y0, puck.x1, puck.y1});

    // Bug #8 fix: keep ##ViewportHUD open for ALL hud_dl_ draw calls.
    {
        ui::ScopedWindow hud("##ViewportHUD", ImVec2(vp_r.x, vp_r.y), ImVec2(vp_r.w, vp_r.h), ui::kHudPassiveFlags, ImVec2(0, 0), 0.0f, 0.0f);
        hud_dl_ = ImGui::GetWindowDrawList();
        const float scrim_h = std::min(ui_ctx_.px(72.0f), safe_r.h * 0.5f), y1 = safe_r.y + safe_r.h;
        hud_dl_->AddRectFilledMultiColor(ImVec2(safe_r.x, y1 - scrim_h), ImVec2(safe_r.x + safe_r.w, y1),
            ui::to_imu32(t.canvas_edge, 0.0f), ui::to_imu32(t.canvas_edge, 0.0f), ui::to_imu32(t.canvas_edge, 0.70f), ui::to_imu32(t.canvas_edge, 0.70f));
        if (!modal_open()) draw_launch_rim_pulse(vp_r, safe_r, frame);

        if (!frame.hovered && frame.selected) {
            const std::string badge = format_pick_badge(frame.selected);
            const ImVec2 bsz = ui::text_size(ui_ctx_, FontRole::Mono, 12, badge.c_str());
            const float bw = std::min(safe_r.w - ui_ctx_.px(32.0f), bsz.x + ui_ctx_.px(30.0f)), bh = bsz.y + ui_ctx_.px(12.0f);
            const ImVec2 b0(std::round(safe_r.x + ui_ctx_.px(16.0f)), std::round(strip_row_y - bh - ui_ctx_.px(10.0f))), b1(b0.x + bw, b0.y + bh);
            if (b0.y > safe_r.y + ui_ctx_.px(8.0f)) {
                ar_hud.push_back({b0.x, b0.y, b1.x, b1.y}); ui::floating_panel(hud_dl_, ui_ctx_, b0, b1, ui_ctx_.px(10.0f));
                hud_dl_->AddCircleFilled(ImVec2(b0.x + ui_ctx_.px(11.0f), b0.y + bh * 0.5f), ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 12);
                hud_dl_->PushClipRect(b0, ImVec2(b1.x - ui_ctx_.px(6.0f), b1.y), true);
                ui::draw_text_mid(hud_dl_, ui_ctx_, FontRole::Mono, 12, b0.x + ui_ctx_.px(20.0f), b0.y + bh * 0.5f, t.text_primary, badge.c_str());
                hud_dl_->PopClipRect();
            }
        }
        if (viewport_hint_dismissed() && hint_alpha_ > 0.0f) hint_alpha_ = opts_.deterministic ? 0.0f : std::max(0.0f, hint_alpha_ - ui_ctx_.dt_s / 0.40f);
        if (hint_alpha_ > 0.0f && !toast_vis && !modal_open() && !qs_vis) {
            const char* hint = "Drag to orbit \xC2\xB7 Scroll to zoom \xC2\xB7 F1";
            const ImVec2 hs = ui::text_size(ui_ctx_, FontRole::Sans, 12, hint);
            const ImVec2 h1(std::round(safe_r.x + safe_r.w - ui_ctx_.px(16.0f)), std::round(strip_row_y + ui_ctx_.px(14.0f) + hs.y * 0.5f)), h0(h1.x - hs.x, h1.y - hs.y);
            if (h0.x >= strip_right_x + ui_ctx_.px(24.0f)) { ar_hud.push_back({h0.x, h0.y, h1.x, h1.y}); ui::draw_text(hud_dl_, ui_ctx_, FontRole::Sans, 12, h0, t.text_tertiary, hint, hint_alpha_); }
        }
        if (!palette_open_ && show_telemetry_) {
            const auto& st = renderer_.stats(); char sb[256], aa[32], rl[24];
            if (st.msaa_samples > 1u) std::snprintf(aa, sizeof(aa), "GPU %uxMSAA", st.msaa_samples); else std::snprintf(aa, sizeof(aa), st.tier == QualityTier::Gpu ? "GPU FXAA" : "SW FXAA");
            std::snprintf(sb, sizeof(sb), "%ux%u \xC2\xB7 %u tris \xC2\xB7 PCB %upx%s \xC2\xB7 Sh %u \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s",
                          st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res, st.pcb_baked ? "" : " (bake)", st.shadow_map_res, aa, fonts_.backend ? fonts_.backend : "builtin", format_render_rate(rl, sizeof(rl)));
            const ImVec2 ssz = ui::text_size(ui_ctx_, FontRole::Mono, 12, sb);
            const float ty = puck.empty() ? safe_r.y + ui_ctx_.px(16.0f) : puck.y1 + ui_ctx_.px(10.0f);
            const ImVec2 t1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), ty + ssz.y + ui_ctx_.px(12.0f)), t0(t1.x - ssz.x - ui_ctx_.px(20.0f), ty);
            if (t0.x > safe_r.x + ui_ctx_.px(10.0f)) { ar_hud.push_back({t0.x, t0.y, t1.x, t1.y}); ui::floating_panel(hud_dl_, ui_ctx_, t0, t1, ui_ctx_.px(10.0f)); ui::draw_text(hud_dl_, ui_ctx_, FontRole::Mono, 12, ImVec2(t0.x + ui_ctx_.px(10.0f), t0.y + ui_ctx_.px(6.0f)), t.text_secondary, sb); }
        }
        if (toast_vis) {
            const float alpha = opts_.deterministic ? 1.0f : std::clamp(toast_remaining_s_ / 0.35f, 0.0f, 1.0f);
            const ImVec2 msz = ui::text_size(ui_ctx_, FontRole::Sans, 13, toast_msg_.c_str());
            const float px = ui_ctx_.px(12.0f), isz = ui_ctx_.px(14.0f), gap = ui_ctx_.px(8.0f);
            const float tw = std::min(std::max(ui_ctx_.px(120.0f), safe_r.w - ui_ctx_.px(32.0f)), px * 2.0f + isz + gap + msz.x), th = msz.y + ui_ctx_.px(16.0f);
            const ImVec2 t1(safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(16.0f)), t0(t1.x - tw, t1.y - th);
            ar_hud.push_back({t0.x, t0.y, t1.x, t1.y}); ui::floating_panel(hud_dl_, ui_ctx_, t0, t1, ui_ctx_.px(10.0f), alpha, 12.0f, 4.0f);
            const ImVec2 ic(t0.x + px + isz * 0.5f, t0.y + th * 0.5f);
            if (toast_is_error_) {
                hud_dl_->AddCircleFilled(ic, isz * 0.52f, ui::to_imu32(t.fault, alpha), 16);
                const float r = isz * 0.28f, st = std::max(1.5f, ui_ctx_.px(1.6f)); const ImU32 bc = ui::to_imu32(t.text_on_danger, alpha);
                hud_dl_->AddLine(ImVec2(ic.x, ic.y - r), ImVec2(ic.x, ic.y + r * 0.25f), bc, st); hud_dl_->AddCircleFilled(ImVec2(ic.x, ic.y + r * 0.85f), std::max(1.0f, st * 0.62f), bc, 10);
            } else ui::draw_vector_icon(hud_dl_, ui::IconId::Check, ic, isz, ui::to_imu32(t.live, alpha));
            const float tx = std::round(t0.x + px + isz + gap);
            hud_dl_->PushClipRect(ImVec2(tx, t0.y), ImVec2(t1.x - px, t1.y), true);
            ui::draw_text_mid(hud_dl_, ui_ctx_, FontRole::Sans, 13, tx, t0.y + th * 0.5f, t.text_primary, toast_msg_.c_str(), alpha);
            hud_dl_->PopClipRect();
        }
        {
            const bool blocked = modal_open() || ui::any_popup_open();
            HudRegionAllocator alloc(HudRect::from_size(safe_r.x, safe_r.y, safe_r.w, safe_r.h), ui_ctx_.px(10.0f));
            for (const auto& h : ar_hud) alloc.reserve(HudRect{h.x0 - ui_ctx_.px(6.0f), h.y0 - ui_ctx_.px(6.0f), h.x1 + ui_ctx_.px(6.0f), h.y1 + ui_ctx_.px(6.0f)});
            for (const char* nm : {"##QuickStartStrip", "##LaunchVisibilityChip"}) if (const auto* w = ImGui::FindWindowByName(nm); w && w->Active && !w->Hidden) alloc.reserve(HudRect::from_size(w->Pos.x, w->Pos.y, w->Size.x, w->Size.y));
            const bool same = frame.hovered && hover_card_hit_ && frame.hovered->kind == hover_card_hit_->kind && frame.hovered->id == hover_card_hit_->id && frame.hovered->card_part_id == hover_card_hit_->card_part_id;
            hover_card_dwell_s_ = same ? (hover_card_dwell_s_ + std::max(0.0f, ui_ctx_.dt_s)) : 0.0f; hover_card_hit_ = frame.hovered;
            const bool dwell_ok = opts_.deterministic || opts_.hover_part_id.has_value() || hover_card_dwell_s_ >= 0.25f;
            hover_card_pending_ = frame.hovered.has_value() && !dwell_ok && !blocked;
            std::optional<ArRect> cb; if (!blocked && dwell_ok) draw_hover_leader_callout(vp_r, safe_r, frame, alloc, io.MousePos, &cb);
            if (cb) ar_hud.push_back(*cb);
        }
        hud_dl_ = nullptr;
    }

    draw_camera_strip(safe_r, strip_w); draw_orientation_puck(puck, io); draw_launch_visibility_chip(safe_r);
    if (qs_vis) draw_quick_start_strip(safe_r);
    if (ar_pin_mode_ != ArPinMode::Off && !modal_open()) {
        const ArRect safe_ar{safe_r.x, safe_r.y, safe_r.x + safe_r.w, safe_r.y + safe_r.h};
        for (ImGuiWindow* w : GImGui->Windows) {
            if (!w || !(w->Active || w->WasActive) || w->Hidden || (w->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip))) continue;
            const std::string_view nm(w->Name ? w->Name : "");
            if (nm == "##Viewport3D" || nm == "##ViewportHUD" || nm.starts_with("Debug##") || (!help_open_ && nm == "##HelpOverlay")) continue;
            if (const ArRect wr{w->Pos.x, w->Pos.y, w->Pos.x + w->Size.x, w->Pos.y + w->Size.y}; wr.overlaps(safe_ar)) ar_hud.push_back(wr);
        }
        draw_ar_pin_layer(vp_r, safe_r, frame, sin, ar_hud);
    }
}

void Bench3dApp::draw_ar_pin_layer(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const SceneInput& sin, const std::vector<ArRect>& hud) {
    ImGuiWindow* vw = ImGui::FindWindowByName("##Viewport3D"); if (!vw || !vw->DrawList) return;
    ImDrawList* dl = vw->DrawList; const ThemeTokens& t = *ui_ctx_.theme;
    if (ar_cache_.mode != ar_pin_mode_ || ar_cache_.bindings_rev != rtl_bindings_rev_) {
        ar_cache_.mode = ar_pin_mode_; ar_cache_.bindings_rev = rtl_bindings_rev_;
        ar_cache_.runs = infer_ar_bus_runs(rtl_bindings_.pin_bits(ar_pin_mode_ == ArPinMode::All)); ar_cache_.layout_hash = 0u;
    }
    if (ar_cache_.runs.empty()) return;

    const HighlightTarget focus = active_highlight();
    struct Item { ArBusRun run; std::string net, pins, val; ImVec2 alo{}, ahi{}; bool hi{false}, ix{false}, iz{false}; HighlightTarget tgt{}; };
    std::vector<Item> items; std::vector<ArMarginRequest> reqs; items.reserve(ar_cache_.runs.size()); reqs.reserve(ar_cache_.runs.size());
    const float fgap = ui_ctx_.px(8.0f);
    auto merge = [](HighlightTarget a, const HighlightTarget& b) {
        if (!a.valid()) return b;
        a.part_min = std::min(a.part_min, b.part_min); a.part_max = std::max(a.part_max, b.part_max);
        a.net_min = std::min(a.net_min, b.net_min); a.net_max = std::max(a.net_max, b.net_max);
        a.sw_mask |= b.sw_mask; a.led_mask |= b.led_mask; a.btn_mask |= b.btn_mask; a.pmod_mask |= b.pmod_mask; return a;
    };
    for (const auto& run : ar_cache_.runs) {
        if (items.size() >= 32u) break;
        const uint32_t plo = ar_part_for(run.group, run.pos_lo), phi = ar_part_for(run.group, run.pos_hi);
        const auto alo = project_part_top(frame, vp_r, plo), ahi = project_part_top(frame, vp_r, phi);
        if (!alo || !ahi) continue;
        Item it{run, run.label, {}, {}, alo->pos, ahi->pos, false, false, false, {}};
        const bool bound = !run.port.empty();
        if (run.group == ArPinGroup::Switch || run.group == ArPinGroup::Led) {
            const bool sw = run.group == ArPinGroup::Switch;
            const uint8_t vs = sw ? sin.switches_val : sin.leds_val, xm = sw ? sin.switches_x : sin.leds_x, zm = sw ? sin.switches_z : sin.leds_z;
            for (int p = run.pos_lo; p <= run.pos_hi; ++p) {
                const bool bx = (xm >> p) & 1u, bz = (zm >> p) & 1u; it.ix |= bx; it.iz |= bz; it.hi |= (!bx && !bz && ((vs >> p) & 1u));
                it.tgt = merge(it.tgt, sw ? highlight_from_deck_sw(p, HighlightSource::ArLabel) : highlight_from_deck_led(p, HighlightSource::ArLabel));
            }
            const char* pfx = sw ? "SW" : "LD";
            if (bound && run.count == 1) {
                const int p = run.pos_lo; it.pins = std::string(pfx) + std::to_string(p) + kDot + zedboard_ball_for(run.group, p);
                it.val = ((xm >> p) & 1u) ? "X" : (((zm >> p) & 1u) ? "Z" : (((vs >> p) & 1u) ? "1" : "0"));
            } else if (bound) {
                uint32_t v = 0, vx = 0, vz = 0;
                for (int p = run.pos_lo; p <= run.pos_hi; ++p) if (const auto* b = sw ? rtl_bindings_.switch_bit(p) : rtl_bindings_.led_bit(p); b && b->port_bit >= run.bit_lo && b->port_bit - run.bit_lo < 31) {
                    const uint32_t bm = 1u << static_cast<unsigned>(b->port_bit - run.bit_lo);
                    if ((xm >> p) & 1u) vx |= bm; else if ((zm >> p) & 1u) vz |= bm; else if ((vs >> p) & 1u) v |= bm;
                }
                if (run.count <= 4) { it.val = "0b"; for (int bit = run.count - 1; bit >= 0; --bit) { const uint32_t bm = 1u << static_cast<unsigned>(bit); it.val.push_back((vx & bm) ? 'X' : ((vz & bm) ? 'Z' : ((v & bm) ? '1' : '0'))); } }
                else { static constexpr char kH[] = "0123456789ABCDEF"; it.val = "0x"; for (int nib = std::clamp((run.count + 3) / 4, 1, 2) - 1; nib >= 0; --nib) { const unsigned sh = static_cast<unsigned>(nib) * 4u; const uint32_t nm = 0xFu << sh; it.val.push_back((vx & nm) ? 'X' : ((vz & nm) ? 'Z' : kH[(v >> sh) & 0xFu])); } }
                it.pins = std::string(pfx) + std::to_string(run.pos_hi) + "\xE2\x80\x93" + pfx + std::to_string(run.pos_lo);
            }
        } else if (run.group == ArPinGroup::Button) {
            it.hi = ((sin.buttons_val >> run.pos_lo) & 1u) != 0u; it.tgt = highlight_from_deck_btn(run.pos_lo, HighlightSource::ArLabel);
            if (bound && run.pos_lo >= 0 && run.pos_lo < 5) { it.pins = std::string(kDpadNames[static_cast<std::size_t>(run.pos_lo)]) + kDot + zedboard_ball_for(run.group, run.pos_lo); it.val = it.hi ? "1" : "0"; }
        } else if (run.group == ArPinGroup::Pmod) {
            it.tgt = highlight_from_deck_pmod(run.pos_lo, HighlightSource::ArLabel); if (run.pos_lo >= 0 && run.pos_lo < 4) it.pins = bound ? kBayNames[static_cast<std::size_t>(run.pos_lo)] : "Pmod";
        } else if (run.group == ArPinGroup::Vga) { it.tgt = highlight_from_part(kHlPartVga, HighlightSource::ArLabel); if (bound) it.pins = "J10"; }
        else { it.hi = true; it.tgt = highlight_from_part(kHlPartZynq, HighlightSource::ArLabel); it.pins = std::string("Y9") + kDot + "100 MHz"; }

        if (equals_ci(it.pins, it.net)) it.pins.clear();
        else if (it.pins.size() > it.net.size() + std::strlen(kDot) && equals_ci(std::string_view(it.pins).substr(0, it.net.size()), it.net) && it.pins.compare(it.net.size(), std::strlen(kDot), kDot) == 0)
            it.pins.erase(0, it.net.size() + std::strlen(kDot));

        const ImVec2 nsz = ui::text_size(ui_ctx_, FontRole::Semi, 12, it.net.c_str());
        float w = nsz.x, h = nsz.y, fw = 0.0f, fh = 0.0f;
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12); const float dw = ImGui::CalcTextSize(kDot).x; bool first = true;
            for (const std::string* f : {&it.pins, &it.val}) if (!f->empty()) { const ImVec2 fs = ImGui::CalcTextSize(f->c_str()); w += (first ? fgap : dw) + fs.x; h = std::max(h, fs.y); fw += (first ? 0.0f : dw) + fs.x; fh = std::max(fh, fs.y); first = false; }
        }
        ArMarginRequest q{}; q.id = static_cast<uint32_t>(items.size()); q.w = std::ceil(w + ui_ctx_.px(2.0f)); q.h = std::ceil(h + ui_ctx_.px(2.0f));
        if (fw > 0.0f) { q.w2 = std::ceil(std::max(nsz.x, fw) + ui_ctx_.px(2.0f)); q.h2 = std::ceil(nsz.y + fh + ui_ctx_.px(4.0f)); }
        q.priority = bound ? 0 : 1;
        if (run.is_bus()) { q.is_bus = true; q.span_x0 = std::min(it.alo.x, it.ahi.x); q.span_x1 = std::max(it.alo.x, it.ahi.x); q.span_y0 = std::min(it.alo.y, it.ahi.y); q.span_y1 = std::max(it.alo.y, it.ahi.y); q.ax = (it.alo.x + it.ahi.x) * 0.5f; q.ay = (it.alo.y + it.ahi.y) * 0.5f; }
        else { q.ax = q.span_x0 = q.span_x1 = it.alo.x; q.ay = it.alo.y; }
        if (const auto bl = project_part_bbox(frame, vp_r, plo), bh = project_part_bbox(frame, vp_r, phi); bl && bh) q.part = {std::min(bl->x0, bh->x0), std::min(bl->y0, bh->y0), std::max(bl->x1, bh->x1), std::max(bl->y1, bh->y1)};
        static constexpr std::array<ArSide, 5> kDpad{ArSide::Left, ArSide::Below, ArSide::Left, ArSide::Right, ArSide::Above};
        q.prefer = run.group == ArPinGroup::Switch ? ArSide::Below : run.group == ArPinGroup::Pmod ? ArSide::Right : (run.group == ArPinGroup::Button && run.pos_lo >= 0 && run.pos_lo < 5 ? kDpad[static_cast<std::size_t>(run.pos_lo)] : ArSide::Above);
        reqs.push_back(q); items.push_back(std::move(it));
    }
    if (reqs.empty()) return;

    uint64_t lhash = fnv1a64_float(ui_ctx_.dpi_scale, fnv1a64_val(safe_r, fnv1a64_val(vp_r, fnv1a64_bytes(frame.view_proj.m.data(), sizeof(frame.view_proj.m)))));
    for (const auto& r : reqs) { lhash = fnv1a64_float(r.w, lhash); lhash = fnv1a64_float(r.h, lhash); }
    for (const auto& h : hud) lhash = fnv1a64_val(h, lhash);
    if (lhash != ar_cache_.layout_hash || ar_cache_.placed.size() != reqs.size()) {
        ArRect board{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX}; bool bok = true;
        for (int c = 0; c < 8 && bok; ++c) {
            ImVec2 sp{}; if (!project_pt(frame, vp_r, {(c & 1) ? kBoardWidthMm * 0.5f : -kBoardWidthMm * 0.5f, (c & 2) ? 16.0f : 0.0f, (c & 4) ? kBoardDepthMm * 0.5f : -kBoardDepthMm * 0.5f}, sp, 1e6f)) { bok = false; break; }
            board = {std::min(board.x0, sp.x), std::min(board.y0, sp.y), std::max(board.x1, sp.x), std::max(board.y1, sp.y)};
        }
        const ArRect safe{safe_r.x + ui_ctx_.px(16.0f), safe_r.y + ui_ctx_.px(12.0f), safe_r.x + safe_r.w - ui_ctx_.px(16.0f), safe_r.y + safe_r.h - ui_ctx_.px(12.0f)};
        ArMarginParams prm{}; prm.gap = ui_ctx_.px(20.0f); prm.spacing = ui_ctx_.px(4.0f); prm.min_gutter = ui_ctx_.px(120.0f); prm.lead_pad = ui_ctx_.px(6.0f);
        prm.fallback.gap = ui_ctx_.px(12.0f); prm.fallback.step = ui_ctx_.px(5.0f); prm.fallback.margin = ui_ctx_.px(4.0f); prm.fallback.anchor_r = ui_ctx_.px(4.0f); prm.fallback.bracket_h = ui_ctx_.px(10.0f);
        for (const auto& p : kBoardParts) if (p.interactive) if (const auto bb = project_part_bbox(frame, vp_r, p.id)) prm.interactive.push_back(*bb);
        ar_cache_.placed = solve_ar_margin_labels(reqs, safe, bok ? board : safe, hud, prm); ar_cache_.layout_hash = lhash;
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos; const bool vp_hov = GImGui->HoveredWindow == vw;
    const float hair = ui_ctx_.stroke(1.0f); const ImU32 halo = ui::to_imu32(t.is_dark ? t.canvas_edge : t.canvas_center, t.is_dark ? 0.85f : 0.90f);
    auto halo_txt = [&](ImVec2 p, ImU32 col, const char* s) {
        dl->AddText(ImVec2(p.x - hair, p.y), halo, s); dl->AddText(ImVec2(p.x + hair, p.y), halo, s);
        dl->AddText(ImVec2(p.x, p.y - hair), halo, s); dl->AddText(ImVec2(p.x, p.y + hair), halo, s); dl->AddText(p, col, s);
    };
    for (std::size_t i = 0; i < ar_cache_.placed.size(); ++i) {
        const auto& pl = ar_cache_.placed[i]; if (!pl.visible) continue;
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
            const ImVec2 b0(it.alo.x, it.alo.y + off), b1(it.ahi.x, it.ahi.y + off); tgt = ImVec2((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f);
            stroke(b0, b1); stroke(b0, it.alo); stroke(b1, it.ahi);
        }
        if (pl.margin) {
            const ImVec2 att(pl.attach_x, pl.attach_y); const float dy = std::abs(tgt.y - att.y);
            const float ex = (pl.side == ArSide::Left) ? std::max(tgt.x - dy, att.x) : std::min(tgt.x + dy, att.x);
            stroke(att, ImVec2(ex, att.y)); stroke(ImVec2(ex, att.y), tgt);
        } else stroke(ImVec2(pl.attach_x, pl.attach_y), tgt);

        const ColorRgba dot = it.ix ? t.warn : (it.iz ? t.text_tertiary : (it.hi ? t.live : t.text_secondary));
        for (int ai = 0; ai < (q.is_bus ? 2 : 1); ++ai) { const ImVec2 a = ai ? it.ahi : it.alo; dl->AddCircleFilled(a, ui_ctx_.px(2.5f), halo, 12); dl->AddCircleFilled(a, ui_ctx_.px(1.5f), ui::to_imu32(dot), 10); }
        if (!pl.margin) { const ImVec2 b0(p0.x - ui_ctx_.px(3.0f), p0.y - ui_ctx_.px(1.0f)), b1(p1.x + ui_ctx_.px(3.0f), p1.y + ui_ctx_.px(1.0f)); dl->AddRectFilled(b0, b1, ui::to_imu32(t.raised, 0.90f), ui_ctx_.px(4.0f)); dl->AddRect(b0, b1, ui::to_imu32(t.hairline_float), ui_ctx_.px(4.0f), 0, hair); }

        const bool ralign = pl.margin && pl.side == ArSide::Left;
        float tx = ralign ? p1.x - ((pl.wrapped ? q.w2 : q.w) - ui_ctx_.px(2.0f)) : p0.x + ui_ctx_.px(1.0f), mid = (p0.y + p1.y) * 0.5f;
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::Semi, 12); const ImVec2 nsz = ImGui::CalcTextSize(it.net.c_str());
            const ImU32 nc = ui::to_imu32(it.run.port.empty() ? t.text_secondary : t.signal);
            if (pl.wrapped) { halo_txt(ui_ctx_.snap(ImVec2(ralign ? p1.x - nsz.x - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f), p0.y + ui_ctx_.px(1.0f))), nc, it.net.c_str()); mid = p1.y - (p1.y - p0.y - nsz.y - ui_ctx_.px(2.0f)) * 0.5f; }
            else { halo_txt(ui_ctx_.snap(ImVec2(tx, mid - nsz.y * 0.5f)), nc, it.net.c_str()); tx += nsz.x; }
        }
        ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12);
        if (pl.wrapped) {
            float lw = 0.0f; bool f0 = true; for (const std::string* f : {&it.pins, &it.val}) if (!f->empty()) { lw += (f0 ? 0.0f : ImGui::CalcTextSize(kDot).x) + ImGui::CalcTextSize(f->c_str()).x; f0 = false; }
            tx = ralign ? p1.x - lw - ui_ctx_.px(1.0f) : p0.x + ui_ctx_.px(1.0f);
        }
        bool first = true;
        for (const std::string* f : {&it.pins, &it.val}) if (!f->empty()) {
            if (first) { if (!pl.wrapped) tx += fgap; }
            else { const ImVec2 ds = ImGui::CalcTextSize(kDot); halo_txt(ui_ctx_.snap(ImVec2(tx, mid - ds.y * 0.5f)), ui::to_imu32(t.text_tertiary), kDot); tx += ds.x; }
            first = false; const ImVec2 fs = ImGui::CalcTextSize(f->c_str());
            halo_txt(ui_ctx_.snap(ImVec2(tx, mid - fs.y * 0.5f)), ui::to_imu32((f == &it.val) ? (it.ix ? t.warn : (lit ? t.text_primary : t.text_secondary)) : t.text_tertiary), f->c_str());
            tx += fs.x;
        }
    }
}

std::string Bench3dApp::format_pick_badge(const std::optional<PickHit>& hit) const {
    if (!hit) return {};
    if (hit->kind == PickHit::Kind::PmodCard) {
        const char* pn = pmod_port_name(hit->card_port);
        if (hit->card_part_id == kPmodCardPartIdOled) return std::string("Pmod OLED \xC2\xB7 Port ") + pn;
        if (hit->card_part_id == kPmodCardPartIdAcl) { char b[96]; std::snprintf(b, sizeof(b), "Pmod ACL \xC2\xB7 Port %s \xC2\xB7 P %+.1f\xC2\xB0 R %+.1f\xC2\xB0", pn, static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg)); return b; }
        if (hit->card_part_id == kPmodCardPartIdSsd) return "Pmod SSD \xC2\xB7 Port " + (pmod_cards_.ssd_dual_port >= 0 ? (std::string(pn) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port)) : std::string(pn));
        return std::string("Pmod Card \xC2\xB7 Port ") + pn;
    }
    if (hit->kind == PickHit::Kind::PmodPin) {
        if (const auto* m = find_pmod_pin_meta(hit->id)) { char b[96]; std::snprintf(b, sizeof(b), "%s Pin %u \xC2\xB7 Net %u \xC2\xB7 %s", m->header, m->pin_number, hit->id, format_net_bit(hit->id, 0u).c_str()); return b; }
        return "Pmod Pin \xC2\xB7 Net " + std::to_string(hit->id);
    }
    const PartSpec* p = find_part_by_id(hit->id); if (!p) return "Part #" + std::to_string(hit->id);
    std::string out(p->name);
    if (!p->pin_label.empty()) { out += kDot; out.append(p->pin_label); }
    if (p->signal_net_id >= 0) { out += " \xC2\xB7 Net " + std::to_string(p->signal_net_id); if (p->bit_index >= 0) out += " = " + format_net_bit(static_cast<uint32_t>(p->signal_net_id), static_cast<uint32_t>(p->bit_index)); }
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
        const Value& v = snapshot_.signals[nid]; if (!v.width) return "?";
        return ((v.x >> bit) & 1ULL) ? "X" : (((v.z >> bit) & 1ULL) ? "Z" : (((v.bits >> bit) & 1ULL) ? "1" : "0"));
    }
    return "?";
}

void Bench3dApp::draw_splitter(bool horiz, const Rect& r, float cur_px, float win_dim, float dpi) {
    ui::ScopedWindow win(horiz ? "##BottomSplit" : "##RightSplit", ImVec2(r.x, r.y), ImVec2(r.w, r.h), ui::kChromeFlags | ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton(horiz ? "##BottomSplitBtn" : "##RightSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) ImGui::SetMouseCursor(horiz ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        if (horiz) { layout_.bottom_px = std::clamp(cur_px - ImGui::GetIO().MouseDelta.y / dpi, 100.0f, std::max(120.0f, win_dim / dpi - 280.0f)); scope_drawer_user_sized_ = scope_content_h_pt_ > 0.0f && layout_.bottom_px > scope_content_h_pt_ + 0.5f; }
        else layout_.right_px = std::clamp(cur_px - ImGui::GetIO().MouseDelta.x / dpi, 300.0f, std::max(320.0f, win_dim / dpi - 360.0f));
        external_dirty_ = true;
    }
    if (const float ht = ui_ctx_.animate_id(ImGui::GetID(horiz ? "##BottomSplitHover" : "##RightSplitHover"), hot, 0.14f); ht > 0.01f) {
        const ImU32 col = ui::to_imu32(ui_ctx_.theme->accent_primary, ht * 0.85f);
        if (horiz) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.x, r.y + r.h * 0.5f - ui_ctx_.px(1.0f)), ImVec2(r.x + r.w, r.y + r.h * 0.5f + ui_ctx_.px(1.0f)), col);
        else ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(r.x + r.w * 0.5f - ui_ctx_.px(1.0f), r.y), ImVec2(r.x + r.w * 0.5f + ui_ctx_.px(1.0f), r.y + r.h), col);
    }
}

// ============================================================================
// Help Overlay, Command Palette, Onboarding & Rim Pulse
// ============================================================================
void Bench3dApp::draw_help_overlay(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    struct Row { std::array<const char*, 2> caps{}; const char* label{nullptr}; };
    struct Sec { const char* title{nullptr}; std::vector<Row> rows; };
    std::vector<Sec> secs; secs.reserve(kStudioKeymapCategories.size() + 1u);
    for (const char* cat : kStudioKeymapCategories) {
        Sec sec{cat, {}}; const char* lg = nullptr; const KeymapEntry* prev = nullptr;
        for (const auto& e : kStudioKeymap) {
            if (std::strcmp(e.category, cat) != 0) continue;
            if (e.group) { if (!lg || std::strcmp(lg, e.group) != 0) { sec.rows.push_back({{e.group_keycap, nullptr}, e.group}); lg = e.group; } prev = &e; continue; }
            lg = nullptr;
            if (prev && !prev->group && prev->action == e.action && !sec.rows.empty() && !sec.rows.back().caps[1]) sec.rows.back().caps[1] = e.keycap;
            else sec.rows.push_back({{e.keycap, nullptr}, e.label});
            prev = &e;
        }
        secs.push_back(std::move(sec));
    }
    secs.push_back({"Mouse", {{{"Click", nullptr}, "Flip switches \xC2\xB7 hold buttons"}, {{"Shift+Click", nullptr}, "Latch a Deck / Inspector button"},
        {{"Drag", nullptr}, "Orbit camera"}, {{"Shift+Drag", nullptr}, "Pan camera"}, {{"Middle-drag", nullptr}, "Pan camera"},
        {{"Right-drag", nullptr}, "Orbit camera"}, {{"Scroll", nullptr}, "Zoom toward the cursor"}, {{"Right-click", nullptr}, "Pmod pin menu (probe, faults)"}}});

    const float margin = ui_ctx_.px(32.0f), card_w = std::max(ui_ctx_.px(300.0f), std::min(ui_ctx_.px(1040.0f), win_w - margin * 2.0f));
    const int ncols = card_w >= ui_ctx_.px(820.0f) ? 3 : (card_w >= ui_ctx_.px(540.0f) ? 2 : 1);
    const float rh = ui_ctx_.px(28.0f), th = ui_ctx_.px(26.0f), sgap = ui_ctx_.px(14.0f), pad = ui_ctx_.px(22.0f), hdr_h = ui_ctx_.px(58.0f), cap_h = ui_ctx_.px(20.0f), cgap = ui_ctx_.px(4.0f);

    // Bug #6 fix: dynamic greedy column assignment from secs.size().
    std::vector<std::vector<std::size_t>> cols(static_cast<std::size_t>(ncols)); std::vector<float> col_h(static_cast<std::size_t>(ncols), 0.0f);
    for (std::size_t i = 0; i < secs.size(); ++i) {
        const auto c = static_cast<std::size_t>(std::min_element(col_h.begin(), col_h.end()) - col_h.begin());
        cols[c].push_back(i); col_h[c] += th + rh * static_cast<float>(secs[i].rows.size()) + sgap;
    }
    float body_h = 0.0f; for (float h : col_h) body_h = std::max(body_h, std::max(0.0f, h - sgap));

    struct SKey { const char *cap, *lbl, *sh; uint32_t pid; };
    static constexpr std::array<SKey, 13> kSK{{
        {"1", "SW7", "7", 1}, {"2", "SW6", "6", 2}, {"3", "SW5", "5", 3}, {"4", "SW4", "4", 4}, {"5", "SW3", "3", 5}, {"6", "SW2", "2", 6},
        {"7", "SW1", "1", 7}, {"8", "SW0", "0", 8}, {"\xE2\x86\x91", "BTNU", "U", 0}, {"\xE2\x86\x90", "BTNL", "L", 0},
        {"\xE2\x86\xB5", "BTNC", "C", 18}, {"\xE2\x86\x92", "BTNR", "R", 0}, {"\xE2\x86\x93", "BTND", "D", 0},
    }};
    float strip_h = ui_ctx_.px(74.0f), card_h = std::min(win_h - margin * 2.0f, hdr_h + body_h + strip_h + pad * 2.0f), card_y = std::max(margin, (win_h - card_h) * 0.42f);
    std::array<std::optional<PartAnchor>, 13> ancs{}; float min_ay = FLT_MAX;
    for (std::size_t k = 0; k < 13u; ++k) if (kSK[k].pid) {
        if (const auto a = project_part_top(frame, vp_r, kSK[k].pid); a && a->pos.x >= safe_r.x + ui_ctx_.px(4.0f) && a->pos.x <= safe_r.x + safe_r.w - ui_ctx_.px(4.0f) && a->pos.y >= safe_r.y + ui_ctx_.px(4.0f) && a->pos.y <= safe_r.y + safe_r.h - ui_ctx_.px(4.0f)) {
            ancs[k] = a; min_ay = std::min(min_ay, a->pos.y);
        }
    }
    bool show_strip = min_ay < FLT_MAX;
    if (show_strip && card_y + card_h > min_ay - ui_ctx_.px(40.0f)) { if (min_ay - ui_ctx_.px(40.0f) - card_h >= margin) card_y = min_ay - ui_ctx_.px(40.0f) - card_h; else show_strip = false; }
    if (!show_strip) { strip_h = 0.0f; card_h = std::min(win_h - margin * 2.0f, hdr_h + body_h + pad * 2.0f); card_y = std::max(margin, (win_h - card_h) * 0.42f); }
    const ImVec2 cpos(std::round((win_w - card_w) * 0.5f), std::round(card_y)), cmax(cpos.x + card_w, cpos.y + card_h);

    ImGui::SetNextWindowFocus();
    ui::ScopedWindow win("##HelpOverlay", ImVec2(0, 0), ImVec2(win_w, win_h), ui::kChromeFlags | ImGuiWindowFlags_NoNav, ImVec2(0, 0), 0.0f, 0.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.50f : 0.30f));
    ImDrawList* dl = ImGui::GetWindowDrawList(); const float cr = ui_ctx_.px(14.0f);
    ui::draw_soft_shadow(dl, cpos, cmax, cr, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
    dl->AddRectFilled(cpos, cmax, ui::to_imu32(t.surface1, 0.99f), cr); dl->AddRect(cpos, cmax, ui::to_imu32(t.border), cr, 0, 1.0f);

    const ImVec2 org(cpos.x + pad, cpos.y + pad); const float iw = card_w - pad * 2.0f;
    const float tl = ui::draw_text(dl, ui_ctx_, FontRole::Semi, 20, org, t.text_primary, "Keyboard & mouse").y;
    ui::draw_text(dl, ui_ctx_, FontRole::Sans, 12, ImVec2(org.x, org.y + tl + ui_ctx_.px(4.0f)), t.text_secondary, "Press Ctrl+K to search every command.");
    const ui::BtnSpec bcls{.label = "Close", .tooltip = "Close help (Esc, F1 or ?)", .keycap = "Esc", .tone = ui::BtnTone::Raised, .height = 30.0f};
    ImGui::SetCursorScreenPos(ImVec2(org.x + iw - ui::studio_button_width(ui_ctx_, bcls), org.y - ui_ctx_.px(2.0f)));
    if (ui::studio_button(ui_ctx_, "##HelpClose", bcls)) { help_open_ = false; external_dirty_ = true; }
    ui::crisp_hline(dl, ui_ctx_, org.x, org.x + iw, org.y + hdr_h - ui_ctx_.px(12.0f), ui::to_imu32(t.border));

    const float cgap_x = ui_ctx_.px(28.0f), cw = (iw - cgap_x * static_cast<float>(ncols - 1)) / static_cast<float>(ncols);
    ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + hdr_h));
    if (ImGui::BeginChild("##HelpBody", ImVec2(iw, std::max(ui_ctx_.px(60.0f), card_h - pad * 2.0f - hdr_h - strip_h)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        ImDrawList* bdl = ImGui::GetWindowDrawList(); const ImVec2 borg = ImGui::GetCursorScreenPos(); float max_y = borg.y;
        auto caps_w = [&](const Row& r) { float w = 0.0f; for (const char* c : r.caps) if (c) w += ui::keycap_width(ui_ctx_, c) + (w > 0.0f ? cgap : 0.0f); return w; };
        for (int c = 0; c < ncols; ++c) {
            const float x0 = borg.x + static_cast<float>(c) * (cw + cgap_x); float y = borg.y, kcw = 0.0f;
            for (std::size_t id : cols[static_cast<std::size_t>(c)]) for (const auto& r : secs[id].rows) kcw = std::max(kcw, caps_w(r));
            kcw = std::min(kcw + ui_ctx_.px(12.0f), cw * 0.5f);
            for (std::size_t id : cols[static_cast<std::size_t>(c)]) {
                ui::draw_text(bdl, ui_ctx_, FontRole::Semi, 14, ImVec2(x0, y), t.accent_primary, secs[id].title); y += th;
                for (const auto& row : secs[id].rows) {
                    float kx = x0;
                    for (const char* cap : row.caps) if (cap) { ui::draw_keycap(bdl, ui_ctx_, ImVec2(kx, y + (rh - cap_h) * 0.5f), cap, cap_h, ui::to_imu32(t.surface_well), ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary)); kx += ui::keycap_width(ui_ctx_, cap) + cgap; }
                    const float lx = x0 + std::max(kcw, kx - x0 + ui_ctx_.px(8.0f));
                    bdl->PushClipRect(ImVec2(lx, y), ImVec2(x0 + cw, y + rh), true);
                    ui::draw_text_mid(bdl, ui_ctx_, FontRole::Sans, 13, lx, y + rh * 0.5f, t.text_primary, row.label);
                    bdl->PopClipRect(); y += rh;
                }
                y += sgap;
            }
            max_y = std::max(max_y, y - sgap);
        }
        ImGui::SetCursorScreenPos(borg); ImGui::Dummy(ImVec2(iw, std::max(1.0f, max_y - borg.y)));
        if (ImGui::GetScrollMaxY() > 0.5f && ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 0.5f) {
            const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            bdl->AddRectFilledMultiColor(ImVec2(wp.x, wp.y + ws.y - ui_ctx_.px(32.0f)), ImVec2(wp.x + std::max(0.0f, ws.x - ImGui::GetStyle().ScrollbarSize), wp.y + ws.y),
                ui::to_imu32(t.surface1, 0.0f), ui::to_imu32(t.surface1, 0.0f), ui::to_imu32(t.surface1, 0.99f), ui::to_imu32(t.surface1, 0.99f));
        }
    }
    ImGui::EndChild();

    if (show_strip) {
        const float stop = cmax.y - pad - strip_h, ty = stop + ui_ctx_.px(14.0f);
        ui::crisp_hline(dl, ui_ctx_, org.x, org.x + iw, stop + ui_ctx_.px(4.0f), ui::to_imu32(t.border));
        const float tw = ui::draw_text(dl, ui_ctx_, FontRole::Semi, 13, ImVec2(org.x, ty), t.accent_primary, "Board keys").x;
        const char* sub = "Lines point at the matching switch or button on the board";
        if (ui::text_size(ui_ctx_, FontRole::Sans, 12, sub).x + tw + ui_ctx_.px(14.0f) <= iw) ui::draw_text(dl, ui_ctx_, FontRole::Sans, 12, ImVec2(org.x + tw + ui_ctx_.px(14.0f), ty - ui_ctx_.px(1.0f)), t.text_secondary, sub);
        const float ggap = ui_ctx_.px(22.0f), sw = std::clamp((iw - ggap) / 13.0f, ui_ctx_.px(18.0f), ui_ctx_.px(40.0f)), cy = ty + ui_ctx_.px(20.0f), ly = cy + ui_ctx_.px(25.0f), lw = ui_ctx_.stroke(ui_ctx_.px(1.25f));
        const ImU32 amb = ui::to_imu32(t.accent_primary), ambs = ui::to_imu32(t.accent_primary, 0.85f);
        for (std::size_t k = 0; k < 13u; ++k) {
            const float cx = org.x + static_cast<float>(k) * sw + (k >= 8u ? ggap : 0.0f) + sw * 0.5f;
            const bool hl = ancs[k] && ancs[k]->pos.y > cmax.y + ui_ctx_.px(6.0f);
            ui::draw_keycap(dl, ui_ctx_, ImVec2(cx - ui::keycap_width(ui_ctx_, kSK[k].cap) * 0.5f, cy), kSK[k].cap, ui_ctx_.px(22.0f), ui::to_imu32(t.surface_well), hl ? amb : ui::to_imu32(t.border_control), ui::to_imu32(t.text_primary));
            const char* l = sw >= ui_ctx_.px(30.0f) ? kSK[k].lbl : kSK[k].sh;
            ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, ImVec2(cx - ui::text_size(ui_ctx_, FontRole::Mono, 11, l).x * 0.5f, ly), t.text_secondary, l);
            if (!hl) continue;
            const ImVec2 a = ui_ctx_.snap(ImVec2(cx, ly + ui_ctx_.px(16.0f))), b = ancs[k]->pos;
            const float rr = std::clamp(ancs[k]->radius * 1.15f, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f)), len = std::hypot(b.x - a.x, b.y - a.y);
            if (len > rr + ui_ctx_.px(2.0f)) {
                dl->AddLine(a, ImVec2(b.x - (b.x - a.x) / len * rr, b.y - (b.y - a.y) / len * rr), ambs, lw);
                dl->AddCircleFilled(a, ui_ctx_.px(2.0f), amb, 10); dl->AddCircle(b, rr, amb, 24, ui_ctx_.stroke(ui_ctx_.px(1.5f))); dl->AddCircleFilled(b, ui_ctx_.px(2.0f), amb, 10);
            }
        }
    }
    const ImVec2 m = ImGui::GetIO().MousePos;
    if (!(m.x >= cpos.x && m.y >= cpos.y && m.x < cmax.x && m.y < cmax.y) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) { help_open_ = false; external_dirty_ = true; }
}

void Bench3dApp::draw_command_palette(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float mw = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(490.0f), win_w - ui_ctx_.px(40.0f)));
    const float mh = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(410.0f), win_h - ui_ctx_.px(80.0f)));
    const ImVec2 mpos(std::max(0.0f, (win_w - mw) * 0.5f), std::max(ui_ctx_.px(56.0f), (win_h - mh) * 0.24f));
    {
        ui::ScopedWindow scrim("##PaletteScrim", ImVec2(0, 0), ImVec2(win_w, win_h), ui::kChromeFlags | ImGuiWindowFlags_NoFocusOnAppearing, ImVec2(0, 0), 0.0f, -1.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.44f : 0.24f));
        ui::draw_soft_shadow(ImGui::GetWindowDrawList(), mpos, ImVec2(mpos.x + mw, mpos.y + mh), ui_ctx_.px(12.0f), t.shadow_color, ui_ctx_.px(22.0f), ui_ctx_.px(6.0f));
        if (ImGui::InvisibleButton("##ScrimDismiss", ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)))) palette_open_ = false;
    }
    if (!palette_open_) return;

    std::optional<StudioCmd> run_cmd;
    {
        ui::ScopedWindow pal("##CommandPalette", mpos, ImVec2(mw, mh), ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings,
            ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)), ui_ctx_.px(12.0f), 1.0f, t.surface1.with_alpha(0.99f), t.border);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) palette_open_ = false;
        ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 sp = ImGui::GetCursorScreenPos();
        ui::draw_vector_icon(dl, ui::IconId::Search, ImVec2(sp.x + ui_ctx_.px(10.0f), sp.y + ui_ctx_.px(15.0f)), ui_ctx_.px(15.0f), ui::to_imu32(t.accent_primary));
        ImGui::SetCursorScreenPos(ImVec2(sp.x + ui_ctx_.px(28.0f), sp.y));
        if (palette_focus_input_) { ImGui::SetKeyboardFocusHere(); palette_focus_input_ = false; }
        ImGui::SetNextItemWidth(mw - ui_ctx_.px(56.0f));
        { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 14); if (ImGui::InputTextWithHint("##PalQuery", "What do you want to do?", palette_query_, sizeof(palette_query_))) palette_sel_ = 0; }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); ui::crisp_hline(dl, ui_ctx_, mpos.x + ui_ctx_.px(12.0f), mpos.x + mw - ui_ctx_.px(12.0f), ImGui::GetCursorScreenPos().y, ui::to_imu32(t.hairline)); ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));

        const auto& cmds = palette_commands();
        struct Match { const PaletteCmdEntry* item; int score; std::size_t order; };
        std::vector<Match> matches; matches.reserve(cmds.size()); const std::string_view q(palette_query_);
        for (std::size_t i = 0; i < cmds.size(); ++i) if (const auto sc = fuzzy_match_score(std::string(cmds[i].category) + " " + cmds[i].label, q)) matches.push_back({&cmds[i], *sc, i});
        if (!q.empty()) std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.score != b.score ? a.score > b.score : a.order < b.order; });

        bool knav = false;
        if (!matches.empty()) {
            const int n = static_cast<int>(matches.size());
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) { palette_sel_ = (palette_sel_ + 1) % n; knav = true; }
            else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) { palette_sel_ = (palette_sel_ + n - 1) % n; knav = true; }
            palette_sel_ = std::clamp(palette_sel_, 0, n - 1);
            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) run_cmd = matches[static_cast<std::size_t>(palette_sel_)].item->cmd;
        } else palette_sel_ = 0;

        if (ImGui::BeginChild("##PalList", ImVec2(0, std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(24.0f))), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            const float rw = std::max(ui_ctx_.px(120.0f), ImGui::GetContentRegionAvail().x), rh = ui_ctx_.px(34.0f); std::string_view last_cat;
            if (matches.empty()) ui::text_colored(ui_ctx_, FontRole::Sans, 14, t.text_muted, "No command matches. Try a shorter word.");
            for (std::size_t idx = 0; idx < matches.size(); ++idx) {
                const auto& c = *matches[idx].item;
                if (q.empty() && last_cat != c.category) { last_cat = c.category; ui::section_label(ui_ctx_, c.category, idx > 0u); }
                const ImVec2 rp0 = ImGui::GetCursorScreenPos(), rp1(rp0.x + rw, rp0.y + rh);
                ImGui::PushID(static_cast<int>(c.cmd)); const bool clk = ImGui::InvisibleButton("##PalRow", ImVec2(rw, rh)), hov = ImGui::IsItemHovered(); ImGui::PopID();
                if (hov) { const ImVec2 md = ImGui::GetIO().MouseDelta; if (std::abs(md.x) > 0.5f || std::abs(md.y) > 0.5f || clk) palette_sel_ = static_cast<int>(idx); ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); }
                const bool sel = static_cast<int>(idx) == palette_sel_;
                if (sel && knav) ImGui::SetScrollHereY(0.5f);
                if (sel) { ldl->AddRectFilled(rp0, rp1, ui::to_imu32(t.surface3), ui_ctx_.px(6.5f)); ldl->AddRectFilled(ImVec2(rp0.x + ui_ctx_.px(2.0f), rp0.y + ui_ctx_.px(7.0f)), ImVec2(rp0.x + ui_ctx_.px(4.5f), rp1.y - ui_ctx_.px(7.0f)), ui::to_imu32(t.accent_primary), ui_ctx_.px(2.0f)); }
                float tx = rp0.x + ui_ctx_.px(12.0f); const float my = rp0.y + rh * 0.5f;
                if (!q.empty()) {
                    const ImVec2 cs = ui::text_size(ui_ctx_, FontRole::Semi, 12, c.category); const float cw = cs.x + ui_ctx_.px(10.0f), ch = cs.y + ui_ctx_.px(4.0f);
                    const ImVec2 cp(tx, my - ch * 0.5f); ldl->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + ch), ui::to_imu32(t.surface2), ui_ctx_.px(4.0f));
                    ui::draw_text_mid(ldl, ui_ctx_, FontRole::Semi, 12, cp.x + ui_ctx_.px(5.0f), my, t.text_secondary, c.category); tx += cw + ui_ctx_.px(8.0f);
                }
                ui::draw_text_mid(ldl, ui_ctx_, sel ? FontRole::Semi : FontRole::Sans, 14, tx, my, sel ? t.text_primary : t.text_secondary, c.label);
                if (c.shortcut[0]) {
                    const ImVec2 ks = ui::text_size(ui_ctx_, FontRole::Mono, 12, c.shortcut); const float kw = ks.x + ui_ctx_.px(10.0f), kh = ks.y + ui_ctx_.px(4.0f);
                    const ImVec2 kp(rp1.x - kw - ui_ctx_.px(8.0f), my - kh * 0.5f);
                    ui::crisp_frame(ldl, ui_ctx_, kp, ImVec2(kp.x + kw, kp.y + kh), ui::to_imu32(t.surface2), ui::to_imu32(t.border), ui_ctx_.px(4.0f));
                    ui::draw_text_mid(ldl, ui_ctx_, FontRole::Mono, 12, kp.x + ui_ctx_.px(5.0f), my, t.text_secondary, c.shortcut);
                }
                if (clk) run_cmd = c.cmd;
            }
        }
        ImGui::EndChild();
        ui::text_colored(ui_ctx_, FontRole::Sans, 12, t.text_secondary, "\xE2\x86\x91 \xE2\x86\x93 to move  \xC2\xB7  Enter to run  \xC2\xB7  Esc to close");
    }
    if (run_cmd) { palette_open_ = false; execute_command(*run_cmd); }
}

void Bench3dApp::draw_quick_start_strip(const Rect& safe_r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    struct Step { const char *num, *full, *cmp, *tip; };
    static constexpr std::array<Step, 3> kSt{{
        {"\xE2\x91\xA0", "Flip a switch (click 3D or 1\xE2\x80\x93" "8)", "Flip a switch", "Click a slide switch on the 3D board or the Hardware Deck, or press 1\xE2\x80\x93" "8"},
        {"\xE2\x91\xA1", "Press a button or watch LEDs", "Press a button", "Hold a D-pad button (arrow keys / Enter), or watch LD7..LD0 react"},
        {"\xE2\x91\xA2", "Run/Pause (Space) & Step (S)", "Run & Step", "Space runs or pauses the simulation; S advances a single step"},
    }};
    const float h = ui_ctx_.px(32.0f), px = ui_ctx_.px(12.0f), ng = ui_ctx_.px(6.0f), sg = ui_ctx_.px(22.0f), csz = ui_ctx_.px(22.0f);
    const float tw = ui::text_size(ui_ctx_, FontRole::Semi, 12, "Quick start").x;
    auto meas = [&](bool cmp, bool wt, int only) {
        float w = px * 2.0f + csz + ui_ctx_.px(10.0f) + (wt ? tw + sg : 0.0f); int n = 0;
        for (int i = 0; i < 3; ++i) if (only < 0 || i == only)
            w += std::max(ui::text_size(ui_ctx_, FontRole::Sans, 13, kSt[static_cast<std::size_t>(i)].num).x, ui_ctx_.px(14.0f)) + ng + ui::text_size(ui_ctx_, FontRole::Sans, 12, cmp ? kSt[static_cast<std::size_t>(i)].cmp : kSt[static_cast<std::size_t>(i)].full).x + (n++ ? sg : 0.0f);
        return w;
    };
    float lb = safe_r.x + ui_ctx_.px(12.0f);
    if (!opts_.launch_report.empty() && !opts_.display_probe && !visibility_confirmed_) lb += ui::studio_button_width(ui_ctx_, {.label = "Verify window visibility: F2", .icon = ui::IconId::Check}) + ui_ctx_.px(12.0f);
    const float avail = safe_r.x + safe_r.w - ui_ctx_.px(84.0f) - lb;
    int next = 0; for (int i = 0; i < 3; ++i) if (!quick_start_done_[static_cast<std::size_t>(i)]) { next = i; break; }
    bool cmp = false, wt = true; int only = -1; float w = meas(false, true, -1);
    if (w > avail) { cmp = true; w = meas(true, true, -1); }
    if (w > avail) { wt = false; w = meas(true, false, -1); }
    if (w > avail) { only = next; w = meas(true, false, only); }
    if (w > avail) return;

    const ImVec2 p0(std::round(std::max(lb, std::round(safe_r.x + (safe_r.w - w) * 0.5f))), std::round(safe_r.y + ui_ctx_.px(12.0f))), p1(p0.x + w, p0.y + h);
    const float sp = ui_ctx_.px(1.0f);
    ui::ScopedWindow win("##QuickStartStrip", ImVec2(p0.x - sp, p0.y - sp), ImVec2(w + sp * 2.0f, h + sp * 2.0f), ui::kHudFlags | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass.with_alpha(0.96f)), ui::to_imu32(t.border), h * 0.5f);
    float cx = p0.x + px, my = p0.y + h * 0.5f;
    if (wt) { ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 12, cx, my, t.accent_primary, "Quick start"); cx += tw + sg * 0.5f; ui::crisp_vline(dl, ui_ctx_, cx, p0.y + ui_ctx_.px(8.0f), p1.y - ui_ctx_.px(8.0f), ui::to_imu32(t.border)); cx += sg * 0.5f; }
    for (int i = 0, drawn = 0; i < 3; ++i) if (only < 0 || i == only) {
        const auto& st = kSt[static_cast<std::size_t>(i)]; const bool done = quick_start_done_[static_cast<std::size_t>(i)];
        if (drawn++) cx += sg;
        const float sx0 = cx, nw = std::max(ui::text_size(ui_ctx_, FontRole::Sans, 13, st.num).x, ui_ctx_.px(14.0f));
        if (done) ui::draw_vector_icon(dl, ui::IconId::Check, ui_ctx_.snap(ImVec2(cx + nw * 0.5f, my)), ui_ctx_.px(14.0f), ui::to_imu32(t.accent_live));
        else ui::draw_text_center(dl, ui_ctx_, FontRole::Sans, 13, ImVec2(cx + nw * 0.5f, my), t.accent_primary, st.num);
        cx += nw + ng + ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 12, cx + nw + ng, my, done ? t.text_secondary : t.text_primary, cmp ? st.cmp : st.full).x;
        ImGui::SetCursorScreenPos(ImVec2(sx0, p0.y)); char sid[24]; std::snprintf(sid, sizeof(sid), "##QsStep%d", i);
        ImGui::InvisibleButton(sid, ImVec2(std::max(1.0f, cx - sx0), h)); if (ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, st.tip);
    }
    const ImVec2 c0(p1.x - px * 0.5f - csz, my - csz * 0.5f); ImGui::SetCursorScreenPos(c0);
    const bool clk = ImGui::InvisibleButton("##QsClose", ImVec2(csz, csz)), ch = ImGui::IsItemHovered();
    if (ch) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); dl->AddCircleFilled(ImVec2(c0.x + csz * 0.5f, my), csz * 0.5f, ui::to_imu32(t.surface_hover), 20); ui::studio_tooltip(ui_ctx_, "Hide the Quick-Start guide (\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2 menu \xE2\x86\x92 Quick-Start Guide brings it back)"); }
    ui::draw_vector_icon(dl, ui::IconId::Close, ui_ctx_.snap(ImVec2(c0.x + csz * 0.5f, my)), ui_ctx_.px(11.0f), ui::to_imu32(ch ? t.text_primary : t.text_secondary));
    if (clk) { quick_start_dismissed_ = external_dirty_ = true; save_onboarding_state(); }
}

void Bench3dApp::draw_launch_rim_pulse(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame) {
    if (launch_pulse_t_ <= 0.0f || ui_ctx_.deterministic || !onboarding_interactive() || !hud_dl_) return;
    const ThemeTokens& t = *ui_ctx_.theme;
    const float p = 1.0f - std::clamp(launch_pulse_t_ / 1.2f, 0.0f, 1.0f), ph = std::fmod(p * 2.0f, 1.0f), alpha = (1.0f - ph) * std::clamp((1.0f - p) * 3.0f, 0.0f, 1.0f);
    if (alpha <= 0.01f) return;
    static constexpr std::array<uint32_t, 13> kP{1, 2, 3, 4, 5, 6, 7, 8, 18, 19, 20, 21, 22};
    hud_dl_->PushClipRect(ImVec2(safe_r.x, safe_r.y), ImVec2(safe_r.x + safe_r.w, safe_r.y + safe_r.h), true);
    for (uint32_t id : kP) if (const auto a = project_part_top(frame, vp_r, id)) {
        const ColorRgba col = id >= 18u ? t.accent_live : t.accent_primary;
        const float rr = std::clamp(a->radius, ui_ctx_.px(5.0f), ui_ctx_.px(14.0f)) + ui_ctx_.px(2.0f) + ph * ui_ctx_.px(7.0f);
        hud_dl_->AddCircle(a->pos, rr + ui_ctx_.px(2.5f), ui::to_imu32(col, 0.28f * alpha), 32, ui_ctx_.px(4.0f));
        hud_dl_->AddCircle(a->pos, rr, ui::to_imu32(col, 0.92f * alpha), 32, ui_ctx_.stroke(ui_ctx_.px(2.0f)));
    }
    hud_dl_->PopClipRect();
}

// ============================================================================
// Hardware Deck & Panel Buttons
// ============================================================================
bool Bench3dApp::handle_panel_button_input(unsigned bit, bool active) {
    const bool ok = bit < ui_btn_latched_.size(), lat = ok && ui_btn_latched_[bit]; const ImGuiID id = ImGui::GetItemID();
    if (ok && ImGui::IsItemActivated()) if (const bool sh = ImGui::GetIO().KeyShift; sh || lat) { set_ui_button_flag(ui_btn_latched_, bit, sh ? !lat : false, true); latch_consumed_item_ = id; }
    const bool mom = ok && active && id != latch_consumed_item_; if (mom) panel_hold_req_[bit] = true; return mom;
}

bool Bench3dApp::draw_panel_button(unsigned bit, const char* id, const char* label, const char* tip, const SceneInput& sin, float sz, float w_l, int lbl_px) {
    const ThemeTokens& t = *ui_ctx_.theme; const bool ok = bit < ui_btn_latched_.size(), lat = ok && ui_btn_latched_[bit];
    const bool down = bit < 16u && ((sin.buttons_val >> bit) & 1u);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(); const float w = ui_ctx_.px(w_l > 0.0f ? w_l : sz);
    const bool active = ui::studio_button(ui_ctx_, id, {.label = label, .tooltip = tip, .tone = ui::BtnTone::Hold, .height = sz, .min_w = w_l, .label_px = lbl_px, .active = down || lat, .active_col = t.live});
    const bool mom = handle_panel_button_input(bit, active);
    if (ok && ui_btn_latched_[bit]) { const float br = ui_ctx_.px(2.5f); ImGui::GetWindowDrawList()->AddCircleFilled(ui_ctx_.snap(ImVec2(p0.x + w - br - ui_ctx_.px(4.0f), p0.y + br + ui_ctx_.px(4.0f))), br, ui::to_imu32(t.signal), 12); }
    return mom;
}

void Bench3dApp::draw_hardware_deck(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme; const float s = ui_ctx_.dpi_scale;
    ui::ScopedWindow win("##HardwareDeck", ImVec2(r.x, r.y), ImVec2(r.w, r.h), ui::kChromeFlags, ImVec2(0, 0), 0.0f, 0.0f, t.chrome);
    ImDrawList* dl = ImGui::GetWindowDrawList(); ui::hairline(dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));
    const DeckZoneRects z = compute_deck_zones(r.w, r.h, s);
    if (!z.valid) { ui::draw_text_center(dl, ui_ctx_, FontRole::Sans, 12, ImVec2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), t.text_tertiary, "Enlarge the window to show the Hardware Deck"); deck_bay_popup_ = -1; return; }

    const bool pwr = board_power_on_; auto abs_r = [&](const Rect& lr) noexcept { return Rect{r.x + lr.x, r.y + lr.y, lr.w, lr.h}; };
    const Rect zb = abs_r(z.bits), row_ld = abs_r(z.row_ld), row_ruler = abs_r(z.row_ruler), row_sw = abs_r(z.row_sw), row_pin = abs_r(z.row_pin);
    bool any_sw = false; for (int b = 0; b < 8; ++b) any_sw |= (rtl_bindings_.switch_bit(b) != nullptr);

    if (z.legend_visible()) {
        const float hx = ui_ctx_.snap(zb.x);
        if (z.readout_visible()) {
            const auto ldx = static_cast<uint8_t>((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & 0xFFu);
            const auto ldz = static_cast<uint8_t>((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & 0xFFu);
            struct Hdr { const char *name, *bus; Rect area; DeckBusReadout val; };
            for (const auto& h : std::array<Hdr, 2>{{
                {"LEDs", "LD[7:0]", {zb.x, row_ld.y, z.bit_legend_w, row_ruler.y + row_ruler.h - row_ld.y}, format_deck_bus_readout(pwr ? sin.leds_val : uint8_t{0}, pwr ? ldx : uint8_t{0}, pwr ? ldz : uint8_t{0})},
                {"Switches", "SW[7:0]", {zb.x, row_sw.y, z.bit_legend_w, row_sw.h}, format_deck_bus_readout(sin.switches_val, sin.switches_x, sin.switches_z)},
            }}) {
                const float nh = ui::text_size(ui_ctx_, FontRole::Sans, 13, h.name).y;
                const ImVec2 hs = ui::text_size(ui_ctx_, FontRole::MonoBold, 20, h.val.hex);
                const float top = h.area.y + (h.area.h - nh - hs.y) * 0.5f, hy = ui_ctx_.snap(top + nh);
                ui::draw_text(dl, ui_ctx_, FontRole::Sans, 13, ImVec2(hx, top), t.text_secondary, h.name);
                ui::draw_text(dl, ui_ctx_, FontRole::MonoBold, 20, ImVec2(hx, hy), t.text_primary, h.val.hex);
                if (z.readout_decimal()) { const float dh = ui::text_size(ui_ctx_, FontRole::Mono, 13, h.val.dec).y; ui::draw_text(dl, ui_ctx_, FontRole::Mono, 13, ImVec2(hx + hs.x + ui_ctx_.px(8.0f), hy + (hs.y - dh) * 0.72f), t.text_tertiary, h.val.dec); }
                ImGui::SetCursorScreenPos(ImVec2(h.area.x, h.area.y)); ImGui::Dummy(ImVec2(h.area.w, h.area.h));
                if (ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, (std::string(h.bus) + " = " + h.val.hex + kDot + h.val.bin + kDot + h.val.dec).c_str());
            }
        } else { ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 12, hx, row_ld.y + row_ld.h * 0.5f, t.text_tertiary, "LEDs"); ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 12, hx, row_sw.y + row_sw.h * 0.5f, t.text_tertiary, "SW"); }
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 12, hx, row_pin.y + row_pin.h * 0.5f, t.text_tertiary, any_sw ? "Port" : "Pin");
    }

    const bool led_flt = (sin.fault_mask_64 & (1ULL << 18u)) != 0u, win_hov = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const HighlightTarget ring = deck_ring_target(); const ImVec2 mouse = ImGui::GetIO().MousePos;
    for (int i = 0; i < 8; ++i) {
        const int b = 7 - i; const auto bi = static_cast<std::size_t>(b); const Rect col = abs_r(z.bit_column(i)); const float cx = col.x + col.w * 0.5f;
        const bool ix = pwr && ((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & (1u << b)), iz = pwr && ((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & (1u << b));
        const bool is_f = sin.has_visual_state ? ((sin.led_fault_mask & (1u << b)) != 0u) : led_flt;
        const float duty = !pwr ? 0.0f : (sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f) : (((sin.leds_val >> b) & 1u) ? 1.0f : 0.0f));
        const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

        char lst[16], ltip[128], sid[16], stip[160], key[4], idx[4];
        format_led_status(lst, sizeof(lst), pwr, ix, iz, sin.has_visual_state, duty, duty > 0.5f);
        if (const auto* rb = rtl_bindings_.led_bit(b)) std::snprintf(ltip, sizeof(ltip), "LD%d%s%s%s%s%s%s", b, kDot, kLdPins[bi], kDot, rtl_bindings_.bit_label(*rb).c_str(), kDot, lst);
        else std::snprintf(ltip, sizeof(ltip), "LD%d%s%s%s%s", b, kDot, kLdPins[bi], kDot, lst);
        const ImVec2 lc = ui_ctx_.snap(ImVec2(cx, row_ld.y + row_ld.h * 0.5f));
        draw_faceplate_lamp(dl, ui_ctx_, lc, z.lamp_r, ix, iz, is_f, duty);
        if (ring.lights_led(b)) dl->AddCircle(lc, z.lamp_r + ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 20, std::max(2.0f, ui_ctx_.stroke(2.0f)));
        ImGui::SetCursorScreenPos(ImVec2(col.x, row_ld.y)); ImGui::Dummy(ImVec2(col.w, row_ld.h));
        if (ImGui::IsItemHovered()) { ui::studio_tooltip(ui_ctx_, ltip); deck_hover_next_ = highlight_from_deck_led(b); }

        std::snprintf(idx, sizeof(idx), "%d", b); ui::draw_text_center(dl, ui_ctx_, FontRole::MonoBold, 14, ImVec2(cx, row_ruler.y + row_ruler.h * 0.5f), t.text_secondary, idx, 0.90f);

        std::snprintf(sid, sizeof(sid), "##DeckSw%d", b); std::snprintf(key, sizeof(key), "%d", i + 1);
        if (const auto* rb = rtl_bindings_.switch_bit(b)) std::snprintf(stip, sizeof(stip), "SW%d%s%s%s%s%s%s%sclick or press %s", b, kDot, kSwPins[bi], kDot, rtl_bindings_.bit_label(*rb).c_str(), kDot, sw_on ? "ON (1)" : "OFF (0)", kDot, key);
        else std::snprintf(stip, sizeof(stip), "SW%d%s%s%s%s%sclick or press %s", b, kDot, kSwPins[bi], kDot, sw_on ? "ON (1)" : "OFF (0)", kDot, key);
        ImGui::SetCursorScreenPos(ImVec2(col.x, row_sw.y));
        if (ui::vertical_slide_switch(ui_ctx_, sid, sw_on, col.w, stip, z.switch_w / s, row_sw.h / s)) toggle_switch(static_cast<unsigned>(b));
        const float sw_w = ui_ctx_.snap(z.switch_w); const ImVec2 sa(ui_ctx_.snap(cx - sw_w * 0.5f), row_sw.y);
        if (ring.lights_sw(b)) draw_hl_ring(dl, ui_ctx_, sa, ImVec2(sa.x + sw_w, row_sw.y + row_sw.h), ui_ctx_.px(3.0f), t.signal);
        if (win_hov && mouse.x >= col.x && mouse.x <= col.x + col.w && mouse.y >= row_sw.y && mouse.y <= row_sw.y + row_sw.h) deck_hover_next_ = highlight_from_deck_sw(b);
        if (ui_ctx_.shortcut_xray) ui::draw_xray_badge(dl, ui_ctx_, ImVec2(cx, row_sw.y + row_sw.h * 0.5f), key);
    }

    // PIN / PORT row
    {
        std::array<ArPinBit, 8> cols{}; std::array<int, 8> totals{};
        for (int i = 0; i < 8; ++i) if (const auto* rb = rtl_bindings_.switch_bit(7 - i)) {
            cols[static_cast<std::size_t>(i)] = {ArPinGroup::Switch, 7 - i, rb->port, rb->port_bit, false, false, rb->range};
            for (const auto& o : rtl_bindings_.rows()) totals[static_cast<std::size_t>(i)] += (o.on_board && o.port == rb->port) ? 1 : 0;
        }
        ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12);
        auto measure = [](const std::string& txt) { return ImGui::CalcTextSize(txt.c_str()).x; };
        for (const auto& sp : deck_port_spans(cols, totals)) {
            const Rect c0 = abs_r(z.bit_column(sp.first_col)), c1 = abs_r(z.bit_column(sp.last_col));
            const float x0 = c0.x, x1 = c1.x + c1.w, cy = row_pin.y + row_pin.h * 0.5f;
            if (!sp.bound) {
                const std::string pin = any_sw ? "\xE2\x80\x94" : fit_label_keep_suffix(kSwPins[static_cast<std::size_t>(7 - sp.first_col)], {}, x1 - x0, measure);
                const ImVec2 ts = ImGui::CalcTextSize(pin.c_str()); dl->AddText(ui_ctx_.snap(ImVec2((x0 + x1 - ts.x) * 0.5f, cy - ts.y * 0.5f)), ui::to_imu32(t.text_tertiary, any_sw ? 0.70f : 1.0f), pin.c_str());
                continue;
            }
            const std::string lbl = fit_label_keep_suffix(sp.text, sp.suffix, x1 - x0, measure); const ImVec2 ts = ImGui::CalcTextSize(lbl.c_str());
            dl->AddText(ui_ctx_.snap(ImVec2((x0 + x1 - ts.x) * 0.5f, cy - ts.y * 0.5f)), ui::to_imu32(t.signal), lbl.c_str());
            const float by = ui_ctx_.snap(row_pin.y - std::max(ui_ctx_.hairline(), ui_ctx_.px(1.0f))), bx0 = ui_ctx_.snap(x0 + ui_ctx_.px(3.0f)), bx1 = ui_ctx_.snap(x1 - ui_ctx_.px(3.0f));
            const ImU32 bc = ui::to_imu32(t.signal, 0.55f);
            ui::crisp_hline(dl, ui_ctx_, bx0, bx1, by, bc); ui::crisp_vline(dl, ui_ctx_, bx0, by, by + ui_ctx_.px(3.0f), bc); ui::crisp_vline(dl, ui_ctx_, bx1 - ui_ctx_.hairline(), by, by + ui_ctx_.px(3.0f), bc);
        }
    }

    // D-pad plate
    {
        const Rect pl = abs_r(z.dpad); const float lb = z.dpad_lobe, rad = ui_ctx_.px(9.0f);
        const ColorRgba pc = composite_over(t.hover.with_alpha(std::min(1.0f, t.hover.a * 1.5f)), t.chrome);
        ui::crisp_frame(dl, ui_ctx_, ImVec2(pl.x, pl.y + lb), ImVec2(pl.x + pl.w, pl.y + lb * 2.0f), ui::to_imu32(pc), 0u, rad);
        ui::crisp_frame(dl, ui_ctx_, ImVec2(pl.x + lb, pl.y), ImVec2(pl.x + lb * 2.0f, pl.y + pl.h), ui::to_imu32(pc), 0u, rad);
        struct Key { unsigned bit; const char *id, *g, *nm, *pin, *key; };
        static constexpr std::array<Key, 5> kKeys{{
            {4u, "##DeckBtnU", "\xE2\x86\x91", "BTNU", "T18", "\xE2\x86\x91"}, {2u, "##DeckBtnL", "\xE2\x86\x90", "BTNL", "N15", "\xE2\x86\x90"},
            {3u, "##DeckBtnR", "\xE2\x86\x92", "BTNR", "R18", "\xE2\x86\x92"}, {1u, "##DeckBtnD", "\xE2\x86\x93", "BTND", "R16", "\xE2\x86\x93"}, {0u, "##DeckBtnC", "", "BTNC", "P16", "\xE2\x86\xB5"},
        }};
        for (const auto& k : kKeys) {
            const Rect kr = abs_r(z.dpad_hit(static_cast<int>(k.bit)));
            const ImVec2 k0 = ui_ctx_.snap(ImVec2(kr.x, kr.y)), k1 = ui_ctx_.snap(ImVec2(kr.x + kr.w, kr.y + kr.h)), kc((k0.x + k1.x) * 0.5f, (k0.y + k1.y) * 0.5f);
            ImGui::SetCursorScreenPos(k0); ImGui::InvisibleButton(k.id, ImVec2(k1.x - k0.x, k1.y - k0.y), ImGuiButtonFlags_EnableNav);
            const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive(), foc = ui::show_keyboard_focus_ring();
            if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); deck_hover_next_ = highlight_from_deck_btn(static_cast<int>(k.bit)); }
            const bool lat = ui_btn_latched_[k.bit], bdn = ((sin.buttons_val >> k.bit) & 1u) != 0u, dn = bdn || held || lat;
            if (hov) {
                std::string tip = std::string(k.nm) + kDot + k.pin + kDot + k.key;
                if (const auto* rb = rtl_bindings_.button_bit(static_cast<int>(k.bit))) tip += kDot + rtl_bindings_.bit_label(*rb);
                ui::studio_tooltip(ui_ctx_, (tip + "\nHold to press \xC2\xB7 Shift+Click latches").c_str());
            }
            (void)handle_panel_button_input(k.bit, held);
            if (k.bit == 0u) {
                const float cr = z.dpad_center_d * 0.5f;
                ColorRgba disc = dn ? composite_over(t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 2.0f)), pc) : (t.is_dark ? composite_over(ColorRgba(1, 1, 1, 0.15f), t.raised) : t.raised);
                if (!dn && hov) disc = ui::lerp_rgba(disc, t.text_secondary, 0.10f);
                if (!dn) dl->AddCircleFilled(ImVec2(kc.x, kc.y + ui_ctx_.hairline()), cr, IM_COL32(0, 0, 0, t.is_dark ? 140 : 50), 28);
                dl->AddCircleFilled(kc, cr, ui::to_imu32(disc), 28);
                if (bdn || held) dl->AddCircleFilled(kc, ui_ctx_.px(5.0f), ui::to_imu32(t.live), 20);
                if (lat) dl->AddCircle(kc, cr - ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 24, ui_ctx_.stroke(1.5f));
                if (foc) dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.focus), 28, std::max(2.0f, ui_ctx_.px(2.0f)));
                if (ring.lights_btn(0)) dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 28, std::max(2.0f, ui_ctx_.stroke(2.0f)));
            } else {
                if (dn || hov) ui::crisp_frame(dl, ui_ctx_, k0, k1, ui::to_imu32(dn ? t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 1.6f)) : t.hover), 0u, ui_ctx_.px(6.0f));
                ui::draw_text_center(dl, ui_ctx_, FontRole::MonoBold, 18, kc, (bdn || held) ? t.live : (hov ? t.text_primary : t.text_secondary), k.g);
                if (lat) { const float o = ui_ctx_.px(5.0f); dl->AddCircleFilled(ImVec2(k.bit == 2u ? k0.x + o : (k.bit == 3u ? k1.x - o : kc.x), k.bit == 4u ? k0.y + o : (k.bit == 1u ? k1.y - o : kc.y)), ui_ctx_.px(2.25f), ui::to_imu32(t.signal), 10); }
                if (foc) ui::draw_focus_ring(ui_ctx_, dl, k0, k1, ui_ctx_.px(6.0f));
                if (ring.lights_btn(static_cast<int>(k.bit))) draw_hl_ring(dl, ui_ctx_, k0, k1, ui_ctx_.px(6.0f), t.signal);
            }
            if (ui_ctx_.shortcut_xray) ui::draw_xray_badge(dl, ui_ctx_, kc, k.key);
        }
    }
    draw_deck_pmod_rack(z, r, sin);
}

void Bench3dApp::draw_deck_bay_menu_items(int b) {
    b = std::clamp(b, 0, 3); const auto& pc = pmod_cards_;
    auto blk = [&](int bay, bool ao, bool aa, bool as) -> const char* { return (!ao && pc.oled_port == bay) ? "OLED" : ((!aa && pc.acl_port == bay) ? "ACL" : ((!as && (pc.ssd_port == bay || pc.ssd_dual_port == bay)) ? "SSD" : nullptr)); };
    ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13); char wh[80]{}, wf[80]{};
    auto item = [&](const char* lbl, bool sel, const char* bby) {
        const bool en = !bby, hit = ImGui::MenuItem(lbl, nullptr, sel, en);
        if (!en) { if (!wf[0]) std::snprintf(wf, sizeof(wf), "Occupied by Pmod %s \xE2\x80\x94 detach it first", bby); if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) std::snprintf(wh, sizeof(wh), "Occupied by Pmod %s \xE2\x80\x94 detach it first", bby); }
        return hit && en;
    };
    if (item("Pmod OLED  \xC2\xB7  128\xC3\x97" "32 display", pc.oled_port == b, blk(b, true, false, false))) set_pmod_oled_port(b);
    if (item("Pmod ACL  \xC2\xB7  accelerometer", pc.acl_port == b, blk(b, false, true, false))) set_pmod_acl_port(b);
    if (item("Pmod SSD  \xC2\xB7  single header", pc.ssd_port == b && pc.ssd_dual_port < 0, blk(b, false, false, true))) set_pmod_ssd_port(b, -1);
    const int lo = (b < 2) ? 0 : 2, hi = lo + 1; char dlbl[48]; std::snprintf(dlbl, sizeof(dlbl), "Pmod SSD  \xC2\xB7  dual %s+%s", kBayNames[static_cast<std::size_t>(lo)], kBayNames[static_cast<std::size_t>(hi)]);
    const char* db = blk(lo, false, false, true); if (!db) db = blk(hi, false, false, true);
    if (item(dlbl, pc.ssd_port == lo && pc.ssd_dual_port == hi, db)) set_pmod_ssd_port(lo, hi);
    ImGui::Separator();
    if (ImGui::MenuItem("Detach", nullptr, false, pmod_bay_occupant(b) != nullptr)) detach_pmod_bay(b);
    if (wf[0]) { ui::ScopedFont sf2(ui_ctx_, FontRole::Sans, 12); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(212.0f)); ImGui::TextColored(ui::to_imvec4(ui_ctx_.theme->text_secondary), "%s", wh[0] ? wh : wf); ImGui::PopTextWrapPos(); }
}

void Bench3dApp::draw_deck_pmod_rack(const DeckZoneRects& z, const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme; ImDrawList* dl = ImGui::GetWindowDrawList();
    const float menu_w = ui_ctx_.px(236.0f), disp_w = ImGui::GetIO().DisplaySize.x;
    auto anchor = [&](float x, float top) { return ImVec2(std::clamp(x, ui_ctx_.px(8.0f), std::max(ui_ctx_.px(8.0f), disp_w - menu_w - ui_ctx_.px(8.0f))), top - ui_ctx_.px(6.0f)); };

    if (z.rack == DeckRack::Overflow) {
        const Rect& lr = z.pmod_rack; const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lr.x, r.y + lr.y)), p1 = ui_ctx_.snap(ImVec2(r.x + lr.x + lr.w, r.y + lr.y + lr.h));
        ImGui::SetCursorScreenPos(p0);
        const bool clk = ImGui::InvisibleButton("##DeckPmodOverflow", ImVec2(p1.x - p0.x, p1.y - p0.y), ImGuiButtonFlags_EnableNav), hov = ImGui::IsItemHovered(), open = ImGui::IsPopupOpen("##DeckBayOverflow");
        if (ImGui::IsItemActive() || open || hov) ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32((ImGui::IsItemActive() || open) ? t.pressed : t.hover), 0u, ui_ctx_.px(6.0f));
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, p0, p1, ui_ctx_.px(6.0f));
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float cx = (p0.x + p1.x) * 0.5f;
        ui::draw_text(dl, ui_ctx_, FontRole::Mono, 12, ImVec2(cx - ui::text_size(ui_ctx_, FontRole::Mono, 12, "PMOD").x * 0.5f, p0.y + ui_ctx_.px(8.0f)), t.text_tertiary, "PMOD");
        const float pw = ui_ctx_.px(10.0f), ph = ui_ctx_.px(7.0f), pg = ui_ctx_.px(3.0f), gy0 = (p0.y + p1.y) * 0.5f - ph - pg * 0.5f;
        std::string occs;
        for (int b = 0; b < 4; ++b) {
            const ImVec2 a = ui_ctx_.snap(ImVec2(cx + (b % 2 == 0 ? -pw - pg * 0.5f : pg * 0.5f), gy0 + static_cast<float>(b / 2) * (ph + pg))), c(a.x + ui_ctx_.px_snap(10.0f), a.y + ui_ctx_.px_snap(7.0f));
            const char* occ = pmod_bay_occupant(b);
            ui::crisp_frame(dl, ui_ctx_, a, c, ui::to_imu32(occ ? t.signal : t.well), 0u, ui_ctx_.px(2.0f));
            if (!occ) dl->AddRect(a, c, ui::to_imu32(t.text_tertiary, 0.6f), ui_ctx_.px(2.0f), 0, ui_ctx_.hairline());
            else { if (!occs.empty()) occs += ", "; occs += std::string(occ) + " on " + kBayNames[static_cast<std::size_t>(b)]; }
            if (deck_ring_target().lights_pmod_bay(b)) draw_hl_ring(dl, ui_ctx_, a, c, ui_ctx_.px(2.0f), t.signal);
        }
        ui::draw_chevron_down(dl, ImVec2(cx, p1.y - ui_ctx_.px(14.0f)), ui_ctx_.px(8.0f), ui::to_imu32(hov ? t.text_primary : t.text_secondary));
        if (hov && !open) { ui::studio_tooltip(ui_ctx_, ("Pmod headers JA\xE2\x80\x93JD" + std::string(kDot) + (occs.empty() ? "none attached" : occs) + kDot + "click to attach or detach").c_str()); deck_hover_next_ = highlight_from_deck_pmod(0); }
        if (clk) { ImGui::OpenPopup("##DeckBayOverflow"); ImGui::SetNextWindowPos(anchor(p0.x, p0.y), ImGuiCond_Always, ImVec2(0, 1)); }
        if (ui::ScopedPopup sp(ui_ctx_, "##DeckBayOverflow", {12, 10}, 10, 180, 300); sp) {
            ui::section_label(ui_ctx_, "Pmod headers", false); ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
            for (int b = 0; b < 4; ++b) { char lbl[48]; std::snprintf(lbl, sizeof(lbl), "%s%s%s###DeckOvBay%d", kBayNames[static_cast<std::size_t>(b)], kDot, pmod_bay_occupant(b) ? pmod_bay_occupant(b) : "empty", b); if (ImGui::BeginMenu(lbl)) { draw_deck_bay_menu_items(b); ImGui::EndMenu(); } }
        }
        deck_bay_popup_ = -1; return;
    }

    const bool grid = z.rack == DeckRack::Grid; bool open_now = false; ImVec2 menu_pos{};
    for (int b = 0; b < 4; ++b) {
        const Rect lb = z.rack_bay(b); const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lb.x, r.y + lb.y)), p1 = ui_ctx_.snap(ImVec2(r.x + lb.x + lb.w, r.y + lb.y + lb.h));
        const char *occ = pmod_bay_occupant(b), *bn = kBayNames[static_cast<std::size_t>(b)];
        const float hp = grid ? ui_ctx_.px(2.0f) : 0.0f, rad = ui_ctx_.px(grid ? 6.0f : 8.0f); const ImVec2 h0(p0.x - hp, p0.y - hp), h1(p1.x + hp, p1.y + hp);
        char id[20]; std::snprintf(id, sizeof(id), "##DeckBay%d", b); ImGui::SetCursorScreenPos(h0);
        const bool clk = ImGui::InvisibleButton(id, ImVec2(h1.x - h0.x, h1.y - h0.y), ImGuiButtonFlags_EnableNav), hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        const bool mhere = (deck_bay_popup_ == b && ImGui::IsPopupOpen(kDeckBayMenu));
        if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); deck_hover_next_ = highlight_from_deck_pmod(b); }
        if (!grid) ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32(occ ? t.raised : t.chrome), ui::to_imu32(composite_over(mhere ? t.accent.with_alpha(0.9f) : t.hairline_float, t.chrome)), rad);
        if (held || mhere || hov) ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32((held || mhere) ? t.pressed : t.hover), 0u, rad);
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, h0, h1, rad);

        const float pad = grid ? 0.0f : z.bay_pad, my = p0.y + pad + z.bay_label_h * 0.5f;
        const float nw = ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, grid ? 12 : 14, p0.x + pad, my, t.text_primary, bn).x;
        {
            ui::ScopedFont sf(ui_ctx_, occ ? FontRole::Semi : FontRole::Sans, 12); const bool lit = hov || mhere;
            const std::string ex = fit_text_end(occ ? occ : (grid && !lit ? "" : "Add"), (p1.x - p0.x) - pad * 2.0f - nw - ui_ctx_.px(6.0f));
            const ImVec2 es = ImGui::CalcTextSize(ex.c_str());
            dl->AddText(ui_ctx_.snap(ImVec2(p1.x - pad - es.x, my - es.y * 0.5f)), ui::to_imu32(occ ? t.signal : (lit ? t.text_primary : t.text_tertiary)), ex.c_str());
        }

        const Rect hr = z.bay_header(b); const ImVec2 hh0 = ui_ctx_.snap(ImVec2(r.x + hr.x, r.y + hr.y)), hh1 = ui_ctx_.snap(ImVec2(r.x + hr.x + hr.w, r.y + hr.y + hr.h));
        ui::crisp_frame(dl, ui_ctx_, hh0, hh1, ui::to_imu32(t.well), 0u, ui_ctx_.px(3.0f));
        const float half = std::max(ui_ctx_.px(1.5f), std::round(z.pin_pitch * 0.32f * ui_ctx_.safe_fb_scale()) / ui_ctx_.safe_fb_scale()), hl = ui_ctx_.hairline();
        for (int row = 0; row < 2; ++row) for (int c = 0; c < 6; ++c) {
            const ImVec2 pc = ui_ctx_.snap(ImVec2(hh0.x + z.housing_pad + z.pin_pitch * (static_cast<float>(c) + 0.5f), hh0.y + z.housing_pad + z.pin_pitch * (static_cast<float>(row) + 0.5f)));
            const ImVec2 q0(pc.x - half, pc.y - half), q1(pc.x + half, pc.y + half);
            if (c >= 4) { dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(!board_power_on_ ? 0.18f : (c == 4 ? 0.22f : 0.34f)))); continue; }
            const DeckPinStyle st = deck_pmod_pin_style(sin.pmod_pins[static_cast<std::size_t>(b * 8 + row * 4 + c)], sin.has_pmod_visual);
            if (st.body == DeckPinBody::High) dl->AddRectFilled(q0, q1, ui::to_imu32(t.signal));
            else if (st.body == DeckPinBody::Low) dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(0.55f)));
            else if (st.body == DeckPinBody::X) { dl->AddRectFilled(q0, q1, ui::to_imu32(t.warn)); dl->AddRectFilled(ImVec2(pc.x - half * 0.4f, pc.y - half * 0.4f), ImVec2(pc.x + half * 0.4f, pc.y + half * 0.4f), ui::to_imu32(t.well)); }
            else if (st.body == DeckPinBody::Z) dl->AddRect(q0, q1, ui::to_imu32(t.text_secondary), 0.0f, 0, std::max(hl, ui_ctx_.px(1.0f)));
            else dl->AddRectFilled(q0, q1, ui::to_imu32(occ ? t.signal.with_alpha(0.42f) : t.text_tertiary.with_alpha(0.55f)));
            if (st.rim > 0.0f) { const float o = std::max(hl, ui_ctx_.px(1.0f)) + hl; dl->AddRect(ImVec2(q0.x - o, q0.y - o), ImVec2(q1.x + o, q1.y + o), ui::to_imu32(t.text_primary, 0.30f + 0.70f * std::clamp(st.rim, 0.0f, 1.0f)), 0.0f, 0, hl); }
            if (st.fault) dl->AddLine(ImVec2(q0.x - hl, q1.y + hl), ImVec2(q1.x + hl, q0.y - hl), ui::to_imu32(t.fault), std::max(1.5f * hl, ui_ctx_.px(1.25f)));
        }
        if (deck_ring_target().lights_pmod_bay(b)) draw_hl_ring(dl, ui_ctx_, hh0, hh1, ui_ctx_.px(3.0f), t.signal);
        if (hov && !mhere && !clk) {
            char tip[160]; std::snprintf(tip, sizeof(tip), occ ? "%s \xC2\xB7 Pmod %s attached \xC2\xB7 click to change or detach\nPin: bright = high \xC2\xB7 dim = low \xC2\xB7 hollow = Z \xC2\xB7 rim = activity" : "%s \xC2\xB7 empty Pmod header \xC2\xB7 click to attach a module\nPin: bright = high \xC2\xB7 dim = low \xC2\xB7 hollow = Z \xC2\xB7 rim = activity", bn, occ ? occ : "");
            ui::studio_tooltip(ui_ctx_, tip);
        }
        if (clk) { deck_bay_popup_ = b; ImGui::OpenPopup(kDeckBayMenu); menu_pos = anchor(p0.x, h0.y); open_now = true; }
    }
    if (open_now) ImGui::SetNextWindowPos(menu_pos, ImGuiCond_Always, ImVec2(0, 1));
    if (ui::ScopedPopup sp(ui_ctx_, kDeckBayMenu, {12, 10}, 10, 236, 300); sp) {
        const int b = std::clamp(deck_bay_popup_, 0, 3); char title[48]; std::snprintf(title, sizeof(title), "Pmod header %s", kBayNames[static_cast<std::size_t>(b)]);
        ui::section_label(ui_ctx_, title, false); draw_deck_bay_menu_items(b);
    } else if (deck_bay_popup_ >= 0) deck_bay_popup_ = -1;
}

// ============================================================================
// Project Sheet & Drag-Drop Overlay
// ============================================================================
std::string Bench3dApp::project_button_label() const {
    if (launcher_.phase() == ProjectLauncher::Phase::Working) return "Building\xE2\x80\xA6";
    if (opts_.project_path.empty()) return "Open project";
    std::string name = project_display_name(opts_.project_path);
    if (name.size() > 24u) { std::size_t cut = 23u; while (cut > 0u && (static_cast<unsigned char>(name[cut]) & 0xC0u) == 0x80u) --cut; name = name.substr(0u, cut) + "\xE2\x80\xA6"; }
    return name;
}
void Bench3dApp::open_project_sheet() { project_open_ = external_dirty_ = true; project_focus_input_ = palette_open_ = help_open_ = false; }
void Bench3dApp::close_project_sheet() { if (!project_open_) return; project_open_ = false; project_problem_ = {}; if (launcher_.phase() == ProjectLauncher::Phase::Failed) launcher_.dismiss(); external_dirty_ = true; }
void Bench3dApp::toggle_project_sheet() { if (project_open_) close_project_sheet(); else open_project_sheet(); }
void Bench3dApp::open_project(const std::filesystem::path& path) {
    open_project_sheet(); launcher_.dismiss(); last_project_try_ = path; std::string why;
    if (const auto src = classify_project(path, why)) start_project(*src, machine_launch_args(opts_.project_args));
    else project_problem_ = {"This cannot be opened as a project", why, path.string()};
}
void Bench3dApp::rebuild_project() {
    if (opts_.project_path.empty()) { open_project_sheet(); return; }
    open_project_sheet(); launcher_.dismiss(); last_project_try_ = opts_.project_path; std::string why;
    if (const auto src = classify_project(opts_.project_path, why)) start_project(*src, opts_.project_args);
    else project_problem_ = {"The project is no longer there", why, opts_.project_path.string()};
}
void Bench3dApp::start_project(const ProjectSource& src, const std::vector<std::string>& extra) {
    project_problem_ = {}; const char* b = SDL_GetBasePath(); const auto dir = b ? std::filesystem::path(b).parent_path() : std::filesystem::path{};
    if (launcher_.start(src, find_lab_script(dir), dir, extra, static_cast<uint64_t>(SDL_GetTicksNS()))) save_studio_settings(src.path.string());
    external_dirty_ = true;
}
void Bench3dApp::show_project_dialog(bool folder) {
    static constexpr SDL_DialogFileFilter kF[] = {{"Hardware projects", "xpr;zip;v;sv;vhd;vhdl"}, {"All files", "*"}};
    auto* keep = new std::shared_ptr<DialogInbox>(dialog_inbox_);
    const auto done = [](void* u, const char* const* files, int) {
        const std::unique_ptr<std::shared_ptr<DialogInbox>> box(static_cast<std::shared_ptr<DialogInbox>*>(u));
        const std::scoped_lock lk((*box)->mutex); (*box)->paths.clear(); (*box)->error.clear();
        if (!files) (*box)->error = SDL_GetError(); else for (; *files; ++files) (*box)->paths.emplace_back(*files);
        (*box)->done = true;
    };
    if (folder) SDL_ShowOpenFolderDialog(done, keep, window_, nullptr, false); else SDL_ShowOpenFileDialog(done, keep, window_, kF, 2, nullptr, false);
}
bool Bench3dApp::tick_project() {
    bool ch = false; std::vector<std::string> picked; std::string err;
    { const std::scoped_lock lk(dialog_inbox_->mutex); if (dialog_inbox_->done) { dialog_inbox_->done = false; picked.swap(dialog_inbox_->paths); err.swap(dialog_inbox_->error); } }
    if (!picked.empty()) { open_project(picked.front()); ch = true; }
    else if (!err.empty()) { show_toast("No file dialog on this desktop. Drop the project here or paste its path.", true, 5.0f); std::fprintf(stderr, "vzlab-bench-3d: file dialog: %s\n", err.c_str()); project_focus_input_ = ch = true; }
    if (launcher_.poll()) {
        ch = true;
        if (launcher_.phase() == ProjectLauncher::Phase::Ready) quit_requested_ = true;
        else if (launcher_.phase() == ProjectLauncher::Phase::Failed && !project_open_) open_project_sheet();
    }
    if (ch) external_dirty_ = true;
    return ch;
}

void Bench3dApp::draw_project_sheet(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float margin = ui_ctx_.px(24.0f), card_w = std::min(ui_ctx_.px(640.0f), win_w - margin * 2.0f), pad = ui_ctx_.px(28.0f), max_h = win_h - margin * 2.0f;
    bool close = false, outside = false;
    {
        ui::ScopedWindow win("##ProjectSheet", ImVec2(0, 0), ImVec2(win_w, win_h), ui::kChromeFlags, ImVec2(0, 0), 0.0f, 0.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.50f : 0.30f));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float card_h = std::clamp(project_card_h_, ui_ctx_.px(160.0f), max_h), rnd = ui_ctx_.px(14.0f);
        const ImVec2 c0 = ui_ctx_.snap(ImVec2((win_w - card_w) * 0.5f, std::max(margin, (win_h - card_h) * 0.42f))), c1(c0.x + card_w, c0.y + card_h);
        ui::draw_soft_shadow(dl, c0, c1, rnd, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
        dl->AddRectFilled(c0, c1, ui::to_imu32(t.surface1), rnd); dl->AddRect(c0, c1, ui::to_imu32(t.border), rnd, 0, 1.0f);

        ImGui::SetCursorScreenPos(c0); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, ui_ctx_.px(24.0f)));
        ImGui::BeginChild("##ProjectCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground); ImGui::PopStyleVar();
        ImDrawList* cdl = ImGui::GetWindowDrawList();
        const float w = card_w - pad * 2.0f, csz = ui_ctx_.px(32.0f);
        const bool working = launcher_.phase() == ProjectLauncher::Phase::Working || launcher_.phase() == ProjectLauncher::Phase::Ready;
        const bool failed = launcher_.phase() == ProjectLauncher::Phase::Failed, problem = failed || !project_problem_.headline.empty();
        const std::string title = working ? ("Opening " + launcher_.source().name) : (problem ? (failed ? launcher_.problem().headline : project_problem_.headline) : std::string("Open a project"));
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        { ui::ScopedFont sf(ui_ctx_, FontRole::Semi, 20); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - csz - ui_ctx_.px(12.0f)); ImGui::TextColored(ui::to_imvec4(problem && !working ? t.fault : t.text_primary), "%s", title.c_str()); ImGui::PopTextWrapPos(); }
        const float after_y = ImGui::GetCursorPosY();
        ImGui::SetCursorScreenPos(ImVec2(tp.x + w - csz, tp.y - ui_ctx_.px(4.0f))); close = ui::ghost_icon_button(ui_ctx_, "##CloseProject", ui::IconId::Close, "Close", "Esc", 32.0f);
        ImGui::SetCursorPosY(after_y + ui_ctx_.px(10.0f));

        if (working) {
            const uint64_t now = static_cast<uint64_t>(SDL_GetTicksNS()), el = now - std::min(now, launcher_.started_ns()); const float rh = ui_ctx_.px(40.0f);
            for (int i = 0; i < kProjectSteps; ++i) {
                const ImVec2 p = ImGui::GetCursorScreenPos(), c = ui_ctx_.snap(ImVec2(p.x + ui_ctx_.px(12.0f), p.y + rh * 0.5f)); const float rad = ui_ctx_.px(9.0f);
                const bool done = i < launcher_.step(), cur = i == launcher_.step();
                if (done) { cdl->AddCircleFilled(c, rad, ui::to_imu32(t.live), 24); ui::draw_vector_icon(cdl, ui::IconId::Check, c, rad * 1.25f, ui::to_imu32(t.surface1)); }
                else { cdl->AddCircle(c, rad, ui::to_imu32(t.border_control), 24, ui_ctx_.stroke(ui_ctx_.px(1.5f))); if (cur) { const float a0 = opts_.deterministic ? -1.5708f : static_cast<float>(static_cast<double>(el % 1'000'000'000ULL) * 1e-9 * 6.2831853); cdl->PathArcTo(c, rad, a0, a0 + 1.9f, 16); cdl->PathStroke(ui::to_imu32(t.accent_primary), 0, ui_ctx_.px(2.5f)); } }
                ui::draw_text_mid(cdl, ui_ctx_, cur ? FontRole::Semi : FontRole::Sans, 15, p.x + ui_ctx_.px(34.0f), p.y + rh * 0.5f, cur ? t.text_primary : t.text_secondary, project_step_label(i));
                if (cur) { char sb[24]; std::snprintf(sb, sizeof(sb), "%llu s", opts_.deterministic ? 0ULL : static_cast<unsigned long long>(el / 1'000'000'000ULL)); ui::draw_text_mid(cdl, ui_ctx_, FontRole::Semi, 15, p.x + w - ui::text_size(ui_ctx_, FontRole::Semi, 15, sb).x, p.y + rh * 0.5f, t.text_secondary, sb); }
                ImGui::Dummy(ImVec2(w, rh));
            }
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
            ui::text_colored(ui_ctx_, FontRole::Sans, 14, t.text_secondary, "The first build of a design takes the longest. This board keeps working until the new one is ready, then its window takes over.", true);
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
            if (ui::studio_button(ui_ctx_, "##HideBuild", {.label = "Keep working", .keycap = "Esc", .tone = ui::BtnTone::Raised, .height = 36.0f})) close = true;
            ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
            if (ui::studio_button(ui_ctx_, "##StopBuild", {.label = "Stop", .tone = ui::BtnTone::Raised, .height = 36.0f, .min_w = 84.0f})) { launcher_.dismiss(); external_dirty_ = true; }
        } else if (problem) {
            const ProjectProblem& p = failed ? launcher_.problem() : project_problem_;
            ui::text_colored(ui_ctx_, FontRole::Sans, 15, t.text_secondary, p.hint.c_str(), true); ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(t.surface_well)); ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_ctx_.px(8.0f)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)));
            ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(w, std::max(ui_ctx_.px(120.0f), max_h - ui_ctx_.px(260.0f))));
            if (ImGui::BeginChild("##ProblemDetails", ImVec2(w, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY)) { ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 13); ImGui::PushTextWrapPos(0.0f); ImGui::TextUnformatted(p.details.c_str()); ImGui::PopTextWrapPos(); }
            ImGui::EndChild(); ImGui::PopStyleVar(2); ImGui::PopStyleColor(); ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
            const std::string details = p.details;
            if (failed) {
                if (ui::studio_button(ui_ctx_, "##BuildAgain", {.label = "Build again", .icon = ui::IconId::Reset, .tone = ui::BtnTone::Accent, .height = 38.0f})) {
                    if (last_project_try_ == opts_.project_path) rebuild_project(); else open_project(std::filesystem::path(last_project_try_));
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
                if (ui::studio_button(ui_ctx_, "##CopyProblem", {.label = "Copy details", .tone = ui::BtnTone::Raised, .height = 38.0f})) { ImGui::SetClipboardText(details.c_str()); show_toast("Details copied"); }
                ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
            }
            if (ui::studio_button(ui_ctx_, "##PickOther", {.label = "Choose another project", .tone = ui::BtnTone::Raised, .height = 38.0f})) { launcher_.dismiss(); project_problem_ = {}; external_dirty_ = true; }
        } else {
            bool started = false;
            if (!opts_.project_path.empty()) {
                const std::string lbl = "Rebuild " + project_display_name(opts_.project_path);
                if (ui::studio_button(ui_ctx_, "##RebuildCurrent", {.label = lbl.c_str(), .icon = ui::IconId::Reset, .tooltip = "Compile your latest changes and restart the board with them",
                        .keycap = shortcut_keycap(ShortcutAction::RebuildProject), .tone = ui::BtnTone::Accent, .height = 38.0f})) { rebuild_project(); started = true; }
                ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
            }
            if (!started) {
                const ImVec2 z0 = ImGui::GetCursorScreenPos(), z1(z0.x + w, z0.y + ui_ctx_.px(168.0f));
                const float r = ui_ctx_.px(10.0f), dash = ui_ctx_.px(6.0f), st = ui_ctx_.stroke(ui_ctx_.px(1.25f));
                cdl->AddRectFilled(z0, z1, ui::to_imu32(drop_hover_ ? t.selected : t.surface_well), r);
                const ImU32 dc = ui::to_imu32(drop_hover_ ? t.accent_primary : t.border_control);
                dashed_line(cdl, ImVec2(z0.x + r, z0.y), ImVec2(z1.x - r, z0.y), dash, dash, dc, st); dashed_line(cdl, ImVec2(z0.x + r, z1.y), ImVec2(z1.x - r, z1.y), dash, dash, dc, st);
                dashed_line(cdl, ImVec2(z0.x, z0.y + r), ImVec2(z0.x, z1.y - r), dash, dash, dc, st); dashed_line(cdl, ImVec2(z1.x, z0.y + r), ImVec2(z1.x, z1.y - r), dash, dash, dc, st);
                ui::draw_text(cdl, ui_ctx_, FontRole::Semi, 17, ImVec2(z0.x + (w - ui::text_size(ui_ctx_, FontRole::Semi, 17, "Drop your project here").x) * 0.5f, z0.y + ui_ctx_.px(26.0f)), t.text_primary, "Drop your project here");
                const char* sub = "A Vivado .xpr or .xpr.zip, a Verilog or VHDL file, or a folder of them";
                ui::draw_text(cdl, ui_ctx_, FontRole::Sans, 14, ImVec2(z0.x + (w - ui::text_size(ui_ctx_, FontRole::Sans, 14, sub).x) * 0.5f, z0.y + ui_ctx_.px(56.0f)), t.text_secondary, sub);
                const float gap = ui_ctx_.px(10.0f);
                const ui::BtnSpec bf{.label = "Choose a file", .tone = opts_.project_path.empty() ? ui::BtnTone::Accent : ui::BtnTone::Raised, .height = 38.0f, .min_w = 140.0f};
                const ui::BtnSpec bd{.label = "Choose a folder", .tone = ui::BtnTone::Raised, .height = 38.0f, .min_w = 140.0f};
                ImGui::SetCursorScreenPos(ImVec2(std::round(z0.x + (w - ui::studio_button_width(ui_ctx_, bf) - ui::studio_button_width(ui_ctx_, bd) - gap) * 0.5f), z0.y + ui_ctx_.px(98.0f)));
                if (ui::studio_button(ui_ctx_, "##PickFile", bf)) show_project_dialog(false);
                ImGui::SameLine(0.0f, gap); if (ui::studio_button(ui_ctx_, "##PickFolder", bd)) show_project_dialog(true);
                ImGui::SetCursorScreenPos(ImVec2(z0.x, z1.y + ui_ctx_.px(12.0f)));

                const float ow = ui::studio_button_width(ui_ctx_, {.label = "Open", .tone = ui::BtnTone::Raised, .min_w = 84.0f}); bool go = false; float fh = ui_ctx_.px(36.0f);
                {
                    ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 14);
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(9.0f))); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_ctx_.px(8.0f));
                    ImGui::PushStyleColor(ImGuiCol_FrameBg, ui::to_imvec4(t.surface_well)); ImGui::SetNextItemWidth(w - ow - gap);
                    if (project_focus_input_) { ImGui::SetKeyboardFocusHere(); project_focus_input_ = false; }
                    go = ImGui::InputTextWithHint("##ProjectPath", "Or paste a path, like ~/projects/counter", project_input_.data(), project_input_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                    fh = ImGui::GetItemRectSize().y; ImGui::PopStyleColor(); ImGui::PopStyleVar(2);
                }
                ImGui::SameLine(0.0f, gap); const bool has_in = project_input_[0] != '\0';
                go = ui::studio_button(ui_ctx_, "##OpenTyped", {.label = "Open", .tone = ui::BtnTone::Raised, .height = fh / ui_ctx_.px(1.0f), .min_w = 84.0f, .disabled = !has_in}) || go;
                if (go && has_in) { const auto typed = normalize_typed_path(project_input_.data()); project_input_.fill('\0'); open_project(typed); started = true; }
            }
            if (!started && !settings_.recent_projects.empty()) {
                ui::section_label(ui_ctx_, "Recent projects", true); const float rh = ui_ctx_.px(52.0f); std::string open_this;
                for (std::size_t i = 0; i < settings_.recent_projects.size(); ++i) {
                    const std::string& p = settings_.recent_projects[i]; ImGui::PushID(static_cast<int>(i));
                    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + rh);
                    const bool clk = ImGui::InvisibleButton("##Recent", ImVec2(w, rh), ImGuiButtonFlags_EnableNav), hot = ImGui::IsItemHovered();
                    if (hot || ui::show_keyboard_focus_ring()) cdl->AddRectFilled(p0, p1, ui::to_imu32(t.hover), ui_ctx_.px(8.0f));
                    if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ui::draw_vector_icon(cdl, ui::IconId::Folder, ui_ctx_.snap(ImVec2(p0.x + ui_ctx_.px(22.0f), p0.y + rh * 0.5f)), ui_ctx_.px(18.0f), ui::to_imu32(t.text_secondary));
                    const float tx = p0.x + ui_ctx_.px(46.0f);
                    ui::draw_text(cdl, ui_ctx_, FontRole::Semi, 15, ImVec2(tx, p0.y + ui_ctx_.px(7.0f)), t.text_primary, project_display_name(p).c_str());
                    { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13); cdl->AddText(ui_ctx_.snap(ImVec2(tx, p0.y + ui_ctx_.px(28.0f))), ui::to_imu32(t.text_secondary), fit_middle(friendly_path(p), w - ui_ctx_.px(58.0f)).c_str()); }
                    if (clk) open_this = p;
                    ImGui::PopID();
                }
                if (!open_this.empty()) open_project(open_this);
            }
        }
        const float ch = ImGui::GetCursorPosY() + ui_ctx_.px(18.0f);
        if (std::abs(ch - project_card_h_) > 0.5f) { project_card_h_ = ch; external_dirty_ = true; }
        ImGui::EndChild();
        const ImVec2 m = ImGui::GetIO().MousePos;
        outside = !(m.x >= c0.x && m.y >= c0.y && m.x < c1.x && m.y < c1.y) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    }
    if (close || outside) close_project_sheet();
}

void Bench3dApp::draw_drop_target(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme; ImGui::SetNextWindowFocus();
    ui::ScopedWindow win("##DropTarget", ImVec2(0, 0), ImVec2(win_w, win_h), ui::kChromeFlags | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav, ImVec2(0, 0), 0.0f, 0.0f, t.chrome.with_alpha(0.86f));
    const float m = ui_ctx_.px(20.0f);
    ImGui::GetWindowDrawList()->AddRect(ImVec2(m, m), ImVec2(win_w - m, win_h - m), ui::to_imu32(t.accent_primary), ui_ctx_.px(16.0f), 0, ui_ctx_.px(3.0f));
    ui::draw_text_center(ImGui::GetWindowDrawList(), ui_ctx_, FontRole::Semi, 26, ImVec2(win_w * 0.5f, win_h * 0.5f), t.text_primary, "Drop to open on the board");
}

} // namespace vzlab::bench3d_app
