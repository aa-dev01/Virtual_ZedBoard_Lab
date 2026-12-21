#include "app.hpp"
#include "artifacts.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/display_metrics.hpp"
#include "bench/3d/png_writer.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <system_error>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

// keymap.hpp mirrors SDL3 key codes so it stays SDL-free; keep the two in lock-step.
static_assert(keycode::kReturn == static_cast<int>(SDLK_RETURN));
static_assert(keycode::kSpace == static_cast<int>(SDLK_SPACE));
static_assert(keycode::kSlash == static_cast<int>(SDLK_SLASH));
static_assert(keycode::k1 == static_cast<int>(SDLK_1) && keycode::k8 == static_cast<int>(SDLK_8));
static_assert(keycode::kA == static_cast<int>(SDLK_A) && keycode::kF == static_cast<int>(SDLK_F));
static_assert(keycode::kI == static_cast<int>(SDLK_I) && keycode::kK == static_cast<int>(SDLK_K));
static_assert(keycode::kO == static_cast<int>(SDLK_O) && keycode::kR == static_cast<int>(SDLK_R));
static_assert(keycode::kS == static_cast<int>(SDLK_S));
static_assert(keycode::kEquals == static_cast<int>(SDLK_EQUALS) && keycode::kMinus == static_cast<int>(SDLK_MINUS));
static_assert(keycode::kKpPlus == static_cast<int>(SDLK_KP_PLUS) && keycode::kKpMinus == static_cast<int>(SDLK_KP_MINUS));
static_assert(keycode::kP == static_cast<int>(SDLK_P));
static_assert(keycode::kF1 == static_cast<int>(SDLK_F1) && keycode::kF2 == static_cast<int>(SDLK_F2));
static_assert(keycode::kF3 == static_cast<int>(SDLK_F3) && keycode::kF9 == static_cast<int>(SDLK_F9));
static_assert(keycode::kHome == static_cast<int>(SDLK_HOME));
static_assert(keycode::kUp == static_cast<int>(SDLK_UP) && keycode::kDown == static_cast<int>(SDLK_DOWN));
static_assert(keycode::kLeft == static_cast<int>(SDLK_LEFT) && keycode::kRight == static_cast<int>(SDLK_RIGHT));

namespace {

constexpr const char* kViewportWindowName = "##Viewport3D";

bool is_viewport_window(const ImGuiWindow* w) noexcept {
    return w != nullptr && std::strcmp(w->Name, kViewportWindowName) == 0;
}

// True when a UI widget (not the 3D viewport) visibly owns keyboard navigation, so Space /
// Enter / arrows must activate or move between widgets instead of driving the board.
bool ui_item_owns_nav_keys() noexcept {
    const ImGuiContext* g = ImGui::GetCurrentContext();
    if (g == nullptr) {
        return false;
    }
    if (g->ActiveId != 0 && !is_viewport_window(g->ActiveIdWindow)) {
        return true;
    }
    return g->NavId != 0 && g->NavCursorVisible && !is_viewport_window(g->NavWindow);
}

bool is_whole_board_preset(int preset) noexcept {
    return preset == static_cast<int>(CameraPreset::IsometricDesk) ||
           preset == static_cast<int>(CameraPreset::TopDown);
}

} // namespace

Bench3dApp::Bench3dApp(Options opts)
    : opts_(std::move(opts))
    , renderer_(opts_.force_software)
    , active_theme_(opts_.initial_theme)
    , active_rig_(opts_.initial_rig) {
    if (opts_.smoke_out.empty() && opts_.window_out.empty() && opts_.screenshot_out.empty() &&
        !opts_.socket_explicit && !opts_.demo_mode) {
        std::string reason;
        if (!verify_trusted_socket_path(opts_.socket_path, reason)) {
            opts_.demo_mode = true;
        }
    }
    load_studio_settings();
    scene_.camera().apply_preset(opts_.initial_preset, true);
    scene_.camera().ortho_mode = opts_.initial_ortho;
    active_preset_ = static_cast<int>(opts_.initial_preset);

    oled_.load_demo_pattern();
    pmod_oled_demo_.load_demo_pattern();
    vga_.rgb444.assign(ipc::kVgaMaxPixels, 0u);
    vga_.rgba.assign(std::size_t{ipc::kVgaMaxPixels} * 4u, 0u);
    vga_.open = false;
    {
        // --vga-monitor docks into the Video split unless a workspace was chosen explicitly,
        // in which case the monitor floats (popped out) over the requested workspace.
        WorkspaceMode initial_mode = opts_.initial_workspace;
        if (opts_.vga_monitor && !opts_.workspace_explicit) {
            initial_mode = WorkspaceMode::Video;
        }
        if (opts_.vga_monitor && initial_mode != WorkspaceMode::Video) {
            layout_.vga_popped_out = true;
        }
        set_workspace_mode(initial_mode);
        if (opts_.vga_monitor) {
            vga_.open = true;
        }
    }
    pmod_cards_.oled_port = opts_.initial_pmod_oled_port;
    pmod_cards_.acl_port = opts_.initial_pmod_acl_port;
    pmod_cards_.ssd_port = opts_.initial_pmod_ssd_port;
    pmod_cards_.ssd_dual_port = opts_.initial_pmod_ssd_dual_port;
    pmod_cards_.acl_pitch_deg = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
    pmod_cards_.acl_roll_deg = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
    sync_demo_acl_from_state();
    pmod_card_tracker_.reset();
    if (pmod_cards_.ssd_port >= 0) {
        ssd_explicit_detach_history_ = false;
    }
    if (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0) {
        acl_oled_explicit_detach_history_ = false;
    }
    cli_requested_pmod_cards_ =
        (opts_.initial_pmod_oled_port >= 0) ||
        (opts_.initial_pmod_acl_port >= 0) ||
        (opts_.initial_pmod_ssd_port >= 0);
    const PmodCardSyncPlan sync_plan =
        plan_pmod_card_reconnect_sync(
            current_tracked_pmod_state(),
            ssd_explicit_detach_intent_,
            acl_oled_explicit_detach_intent_);
    pending_pmod_cards_sync_ = sync_plan.pending_acl_oled;
    pending_pmod_ssd_sync_ = sync_plan.pending_ssd;
    pending_pmod_ssd_pre_detach_ = sync_plan.pending_ssd_pre_detach;
    pmod_oled_tex_dirty_ = true;

    if (!opts_.smoke_out.empty() || !opts_.window_out.empty() || !opts_.screenshot_out.empty()) {
        demo_switches_ = 0xA5u;
        demo_press_count_ = 0u;
        demo_eth_link_ = true;
        demo_eth_act_ = true;
        demo_done_led_ = true;
        oled_.step_phosphor(0.05f);
    } else if (opts_.demo_mode) {
        demo_switches_ = 0x05u;
        demo_eth_link_ = true;
        demo_done_led_ = true;
        oled_.step_phosphor(0.05f);
    }

    if (!opts_.rtl_bindings_path.empty()) {
        std::string err;
        if (load_rtl_bindings(opts_.rtl_bindings_path, rtl_bindings_, err)) {
            if (rtl_bindings_.skipped_rows() > 0u) {
                std::fprintf(stderr, "vzlab-bench-3d: --rtl-bindings: skipped %zu malformed row(s)\n",
                             rtl_bindings_.skipped_rows());
            }
            if (!rtl_bindings_.dead_clock().empty()) {
                show_toast("The clock \"" + rtl_bindings_.dead_clock() +
                               "\" has no board pin, so the design stands still. Add an .xdc file.",
                           true, 15.0f);
            }
        } else {
            std::fprintf(stderr, "vzlab-bench-3d: --rtl-bindings %s: %s\n",
                         opts_.rtl_bindings_path.string().c_str(), err.c_str());
            show_toast("Pin labels unavailable: " + err, true, 4.0f);
        }
    }
    ar_pin_mode_ = rtl_bindings_.empty() ? ArPinMode::Off : ArPinMode::Bound;

    seed_demo_waveform();
    for (const uint32_t nid : opts_.initial_probe_nets) {
        toggle_probe_net(nid, true, true);
    }
    if (opts_.hover_part_id.has_value()) {
        if (const PartSpec* p = find_part_by_id(*opts_.hover_part_id)) {
            scene_.set_hovered(PickHit{PickHit::Kind::Part, p->id, 0.0f, p->center_mm});
        }
    }
    // Board-first frame 1: whole-board presets are fitted (with any --pmod-* cards) to the
    // first safe viewport; close-up presets keep their authored framing.
    fit_requested_ = is_whole_board_preset(active_preset_);
    fit_instant_ = true;
    auto_frame_ = fit_requested_;

    // Onboarding is interactive-only: deterministic / capture runs never read or write the
    // state file and never show the Quick-Start strip or the launch rim pulse.
    if (onboarding_interactive()) {
        load_onboarding_state();
        launch_pulse_t_ = 1.2f;
    } else {
        quick_start_dismissed_ = true;
        launch_pulse_t_ = 0.0f;
    }
    open_requested_panel();
}

void Bench3dApp::load_studio_settings() {
    // Captures never depend on the preferences of whoever runs them.
    if (onboarding_interactive()) {
        if (const auto text = read_private_state_file(studio_settings_path())) {
            settings_ = bench::d3d::parse_studio_settings(*text);
        }
        if (!opts_.project_path.empty()) {
            settings_.note_project(opts_.project_path.string());
            save_studio_settings();
        }
        if (!opts_.theme_explicit) {
            active_theme_ = settings_.theme;
        }
        if (!opts_.rig_explicit) {
            active_rig_ = settings_.rig;
        }
    }
    text_zoom_ = opts_.text_zoom > 0.0f ? opts_.text_zoom : settings_.text_zoom;
}

void Bench3dApp::save_studio_settings() {
    if (!onboarding_interactive()) {
        return;
    }
    const std::filesystem::path path = studio_settings_path();
    if (path.empty()) {
        return;
    }
    // Another window may have added a recent project meanwhile: merge instead of overwriting it.
    if (const auto text = read_private_state_file(path)) {
        for (const std::string& p : bench::d3d::parse_studio_settings(*text).recent_projects) {
            if (settings_.recent_projects.size() < bench::d3d::kMaxRecentProjects &&
                std::find(settings_.recent_projects.begin(), settings_.recent_projects.end(), p) ==
                    settings_.recent_projects.end()) {
                settings_.recent_projects.push_back(p);
            }
        }
    }
    (void)write_private_state_file(path, bench::d3d::serialize_studio_settings(settings_));
}

void Bench3dApp::set_text_zoom(float zoom) {
    const float next = std::clamp(zoom, bench::d3d::kMinUserZoom, bench::d3d::kMaxUserZoom);
    if (std::abs(next - text_zoom_) > 1e-3f) {
        text_zoom_ = next;
        settings_.text_zoom = next;
        save_studio_settings();
    }
    show_toast("Text size " + std::to_string(static_cast<int>(std::lround(text_zoom_ * 100.0f))) + "%");
    external_dirty_ = true;
}

void Bench3dApp::open_requested_panel() {
    static constexpr std::array<std::string_view, 4> kTabs{"board", "pmod", "protocols", "faults"};
    const auto tab = std::find(kTabs.begin(), kTabs.end(), std::string_view(opts_.open_panel));
    if (tab != kTabs.end()) {
        layout_.right_open = true;
        active_right_tab_ = static_cast<int>(tab - kTabs.begin());
    } else if (opts_.open_panel == "palette") {
        open_command_palette();
    } else if (opts_.open_panel == "help") {
        toggle_help_overlay();
    } else if (opts_.open_panel == "project") {
        open_project_sheet();
    }
    if (!opts_.open_project.empty()) {
        open_project(opts_.open_project);
    }
}

bool Bench3dApp::onboarding_interactive() const noexcept {
    return !opts_.deterministic && !opts_.display_probe && opts_.screenshot_out.empty() &&
           opts_.window_out.empty() && opts_.smoke_out.empty();
}

void Bench3dApp::load_onboarding_state() {
    onboarding_loaded_ = true;
    quick_start_dismissed_ = false;
    quick_start_done_.fill(false);
    if (!onboarding_interactive()) {
        quick_start_dismissed_ = true;
        return;
    }
    const std::filesystem::path path = onboarding_state_path();
    if (path.empty()) {
        return; // no private state location: show the strip, never persist
    }
    const std::optional<std::string> text = read_private_state_file(path);
    if (!text.has_value()) {
        return;
    }
    const bench::d3d::OnboardingState st = bench::d3d::parse_onboarding_state(*text);
    quick_start_dismissed_ = st.quick_start_dismissed;
    quick_start_done_ = st.quick_start_done;
    hint_orbited_ = st.orbited;
    hint_part_clicked_ = st.part_clicked;
    hint_alpha_ = st.viewport_hint_dismissed() ? 0.0f : 1.0f;
}

void Bench3dApp::save_onboarding_state() {
    if (!onboarding_interactive() || !onboarding_loaded_) {
        return;
    }
    const std::filesystem::path path = onboarding_state_path();
    if (path.empty()) {
        return;
    }
    bench::d3d::OnboardingState st{};
    st.quick_start_dismissed = quick_start_dismissed_;
    st.quick_start_done = quick_start_done_;
    st.orbited = hint_orbited_;
    st.part_clicked = hint_part_clicked_;
    (void)write_private_state_file(path, bench::d3d::serialize_onboarding_state(st));
}

bool Bench3dApp::viewport_hint_dismissed() const noexcept {
    return hint_orbited_ && hint_part_clicked_;
}

void Bench3dApp::note_hint_orbit() {
    if (hint_orbited_) {
        return;
    }
    hint_orbited_ = true;
    external_dirty_ = true;
    save_onboarding_state();
}

void Bench3dApp::note_hint_part_click() {
    if (hint_part_clicked_) {
        return;
    }
    hint_part_clicked_ = true;
    external_dirty_ = true;
    save_onboarding_state();
}

bool Bench3dApp::shortcut_xray_active() const noexcept {
    if (!alt_xray_armed_) {
        return false;
    }
    if (opts_.deterministic) {
        return true; // timers are bypassed in deterministic runs
    }
    constexpr uint64_t kHoldNs = 400'000'000ULL;
    const uint64_t now = monotonic_ns();
    const uint64_t since = std::max(alt_down_ns_, alt_chord_ns_);
    return now >= since && (now - since) >= kHoldNs;
}

bool Bench3dApp::shortcut_xray_pending() const noexcept {
    return alt_xray_armed_ && !shortcut_xray_active();
}

void Bench3dApp::note_onboarding_step(int step) {
    if (quick_start_dismissed_ || step < 0 || step >= static_cast<int>(quick_start_done_.size())) {
        return;
    }
    bool& done = quick_start_done_[static_cast<std::size_t>(step)];
    if (done) {
        return;
    }
    done = true;
    external_dirty_ = true;
    save_onboarding_state();
}

void Bench3dApp::set_workspace_mode(WorkspaceMode m) noexcept {
    const WorkspaceMode prev = layout_.mode;
    layout_.mode = m;
    switch (m) {
    case WorkspaceMode::Bench:
        layout_.bottom_open = false;
        layout_.deck_open = true;
        if (!layout_.vga_popped_out) {
            vga_.open = false;
        }
        break;
    case WorkspaceMode::Scope:
        // Scope trades the Hardware Deck for viewport + analyzer balance.
        layout_.bottom_open = true;
        layout_.deck_open = false;
        if (!layout_.vga_popped_out) {
            vga_.open = false;
        }
        break;
    case WorkspaceMode::Video:
        layout_.bottom_open = false;
        layout_.deck_open = true;
        layout_.vga_popped_out = false; // Video always docks the monitor in the side stage
        vga_.open = true;
        break;
    }
    if (prev != m) {
        external_dirty_ = true;
    }
    // Reframe the whole board for the new safe viewport; authored close-ups keep their shot.
    if (auto_frame_ || is_whole_board_preset(active_preset_)) {
        request_board_fit(false);
    }
}

void Bench3dApp::sync_workspace_mode_from_layout() noexcept {
    // Keep the Bench|Scope|Video switcher truthful when drawers / the monitor are toggled
    // from elsewhere (palette, context menu, 3D VGA port, window close buttons).
    if (layout_.mode == WorkspaceMode::Video && !vga_.open) {
        layout_.mode = layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench;
        layout_.vga_popped_out = false;
        external_dirty_ = true;
    } else if (layout_.mode == WorkspaceMode::Bench && layout_.bottom_open) {
        layout_.mode = WorkspaceMode::Scope;
        external_dirty_ = true;
    } else if (layout_.mode == WorkspaceMode::Scope && !layout_.bottom_open) {
        layout_.mode = WorkspaceMode::Bench;
        external_dirty_ = true;
    }
}

void Bench3dApp::fit_board_to_view() noexcept {
    if (is_whole_board_preset(active_preset_)) {
        request_board_fit(false);
    } else {
        select_preset(static_cast<int>(CameraPreset::IsometricDesk));
    }
}

void Bench3dApp::request_board_fit(bool instant) noexcept {
    fit_requested_ = true;
    fit_instant_ = fit_instant_ || instant || opts_.deterministic;
    external_dirty_ = true;
}

FramingInsets Bench3dApp::board_fit_insets() const noexcept {
    // Keep the bottom-left Camera Dock (40 pt tall, 12 pt off the edge) clear of the board.
    FramingInsets in{};
    in.bottom = ui_ctx_.px(40.0f + 12.0f + 8.0f);
    return in;
}

void Bench3dApp::apply_pending_board_fit(const WorkbenchRects& rects, float win_w, float win_h) noexcept {
    const bool win_changed = std::abs(win_w - last_layout_win_w_) > 0.5f || std::abs(win_h - last_layout_win_h_) > 0.5f;
    const bool safe_changed = !same_rect(rects.safe_viewport, last_framed_safe_vp_);
    const bool cards_changed = pmod_cards_.oled_port != last_framed_oled_port_ ||
                               pmod_cards_.acl_port != last_framed_acl_port_ ||
                               pmod_cards_.ssd_port != last_framed_ssd_port_;
    last_layout_win_w_ = win_w;
    last_layout_win_h_ = win_h;

    bool do_fit = fit_requested_;
    bool instant = fit_instant_ || !first_frame_framed_ || opts_.deterministic;
    if (!do_fit && auto_frame_ && (safe_changed || cards_changed)) {
        do_fit = true;
        instant = instant || win_changed;
    }
    if (!do_fit) {
        last_framed_safe_vp_ = rects.safe_viewport;
        return;
    }
    if (rects.safe_viewport.w < 64.0f || rects.safe_viewport.h < 64.0f) {
        return; // keep the request pending until the layout has a usable viewport
    }
    PmodCardsRenderState cards{};
    cards.oled_port = pmod_cards_.oled_port;
    cards.acl_port = pmod_cards_.acl_port;
    cards.acl_pitch_deg = pmod_cards_.acl_pitch_deg;
    cards.acl_roll_deg = pmod_cards_.acl_roll_deg;
    cards.ssd_port = pmod_cards_.ssd_port;
    cards.ssd_dual_port = pmod_cards_.ssd_dual_port;
    FramingInsets insets = board_fit_insets();
    // The solver already keeps a 6 % margin; only reserve what the dock needs beyond it.
    insets.bottom = std::max(0.0f, insets.bottom - 0.06f * rects.safe_viewport.h);
    if (scene_.frame_board_to_viewport(rects.safe_viewport, rects.viewport, cards, instant, insets)) {
        first_frame_framed_ = true;
        auto_frame_ = true;
        external_dirty_ = true;
    }
    fit_requested_ = false;
    fit_instant_ = false;
    last_framed_safe_vp_ = rects.safe_viewport;
    last_framed_oled_port_ = pmod_cards_.oled_port;
    last_framed_acl_port_ = pmod_cards_.acl_port;
    last_framed_ssd_port_ = pmod_cards_.ssd_port;
}

void Bench3dApp::note_viewport_interaction() noexcept {
    if (viewport_interactions_ < 1000u) {
        ++viewport_interactions_;
    }
}

void Bench3dApp::open_vga_monitor() noexcept {
    if (vga_.open) {
        return;
    }
    if (layout_.vga_popped_out) {
        vga_.open = true;
        external_dirty_ = true;
        return;
    }
    set_workspace_mode(WorkspaceMode::Video);
}

void Bench3dApp::close_vga_monitor() noexcept {
    vga_.open = false;
    if (layout_.mode == WorkspaceMode::Video) {
        layout_.mode = layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench;
    }
    layout_.vga_popped_out = false;
    external_dirty_ = true;
}

void Bench3dApp::toggle_vga_monitor() noexcept {
    if (vga_.open) {
        close_vga_monitor();
    } else {
        open_vga_monitor();
    }
}

void Bench3dApp::toggle_help_overlay() noexcept {
    help_open_ = !help_open_;
    if (help_open_) {
        palette_open_ = false;
        close_project_sheet();
    }
    external_dirty_ = true;
}

void Bench3dApp::open_command_palette() noexcept {
    palette_open_ = true;
    palette_focus_input_ = true;
    palette_query_[0] = '\0';
    palette_sel_ = 0;
    help_open_ = false;
    close_project_sheet();
    external_dirty_ = true;
}

bool Bench3dApp::pacing_available() const noexcept {
    return !opts_.demo_mode && live() && has_snapshot_ && snapshot_.mode == 0u;
}

bool Bench3dApp::dispatch_shortcut(const KeymapEntry& entry, bool nav_keys_owned_by_ui) {
    const ShortcutAction a = entry.action;
    if (const int sw = switch_bit_for_action(a); sw >= 0) {
        toggle_switch(static_cast<unsigned>(sw));
        return true;
    }
    if (const int bit = dpad_bit_for_action(a); bit >= 0) {
        if (nav_keys_owned_by_ui) {
            return false;
        }
        accepted_key_buttons_[static_cast<std::size_t>(bit)] = true;
        press_button(static_cast<unsigned>(bit), true, ButtonSource::Keyboard);
        return true;
    }
    switch (a) {
    case ShortcutAction::Help:
        toggle_help_overlay();
        break;
    case ShortcutAction::RunPause:
        if (nav_keys_owned_by_ui) {
            return false;
        }
        trigger_run_pause();
        break;
    case ShortcutAction::FreezeAnalyzer:
        set_analyzer_paused(!analyzer_paused_);
        break;
    case ShortcutAction::Step:
        trigger_step();
        break;
    case ShortcutAction::Reset:
        trigger_reset();
        break;
    case ShortcutAction::RestartSession:
        (void)request_board_restart(false);
        break;
    case ShortcutAction::WorkspaceBench:
        set_workspace_mode(WorkspaceMode::Bench);
        break;
    case ShortcutAction::WorkspaceScope:
        set_workspace_mode(WorkspaceMode::Scope);
        break;
    case ShortcutAction::WorkspaceVideo:
        set_workspace_mode(WorkspaceMode::Video);
        break;
    case ShortcutAction::CameraHero:
        select_preset(static_cast<int>(CameraPreset::IsometricDesk));
        break;
    case ShortcutAction::CameraTop:
        select_preset(static_cast<int>(CameraPreset::TopDown));
        break;
    case ShortcutAction::CameraIo:
        select_preset(static_cast<int>(CameraPreset::OledIoCloseUp));
        break;
    case ShortcutAction::CameraPmod:
        select_preset(static_cast<int>(CameraPreset::PmodEdge));
        break;
    case ShortcutAction::CameraPorts:
        select_preset(static_cast<int>(CameraPreset::EthernetPorts));
        break;
    case ShortcutAction::FitBoard:
        fit_board_to_view();
        break;
    case ShortcutAction::ToggleOrtho:
        scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
        if (auto_frame_) {
            request_board_fit(false);
        }
        break;
    case ShortcutAction::ToggleInspector:
        layout_.right_open = !layout_.right_open;
        break;
    case ShortcutAction::CommandPalette:
        if (palette_open_) {
            palette_open_ = false;
        } else {
            open_command_palette();
        }
        break;
    case ShortcutAction::TelemetryHud:
        show_telemetry_ = !show_telemetry_;
        external_dirty_ = true;
        break;
    case ShortcutAction::ZoomIn:
    case ShortcutAction::ZoomOut: {
        // Two notches about the viewport centre (no cursor pivot: keyboard has no cursor anchor).
        auto_frame_ = false;
        const float steps = (entry.action == ShortcutAction::ZoomIn) ? 2.0f : -2.0f;
        scene_.camera().zoom(steps, nullptr, opts_.deterministic);
        external_dirty_ = true;
        break;
    }
    case ShortcutAction::OpenProject:
        toggle_project_sheet();
        break;
    case ShortcutAction::RebuildProject:
        rebuild_project();
        break;
    case ShortcutAction::TextLarger:
        set_text_zoom(bench::d3d::step_user_zoom(text_zoom_, 1));
        break;
    case ShortcutAction::TextSmaller:
        set_text_zoom(bench::d3d::step_user_zoom(text_zoom_, -1));
        break;
    case ShortcutAction::TextReset:
        set_text_zoom(1.0f);
        break;
    case ShortcutAction::ArmTrigger:
        trigger_arm_or_disarm();
        break;
    case ShortcutAction::FitWaveform:
        fit_waveform_requested_ = true;
        break;
    case ShortcutAction::ArPinLabels:
        cycle_ar_pin_mode();
        break;
    default:
        return false;
    }
    external_dirty_ = true;
    return true;
}

void Bench3dApp::init_gl() {
    renderer_.init();
    renderer_.set_backdrop_theme(active_theme_, active_rig_);
}

void Bench3dApp::shutdown_gl() {
    renderer_.destroy();
}

bool Bench3dApp::live_cli_cards_satisfied(std::string* missing_reason) const {
    if (!cli_requested_pmod_cards_) {
        return true;
    }
    if (!client_ || !client_->visual_attached()) {
        if (missing_reason != nullptr) {
            *missing_reason = "board visual channel not attached";
        }
        return false;
    }
    if (visual_expired_) {
        if (missing_reason != nullptr) {
            *missing_reason = "board visual channel expired";
        }
        return false;
    }
    if (!has_visual_state_) {
        if (missing_reason != nullptr) {
            *missing_reason = "no board visual snapshot received yet";
        }
        return false;
    }
    if (pending_pmod_cards_sync_ ||
        pending_pmod_ssd_sync_ ||
        pending_pmod_ssd_pre_detach_ ||
        has_pending_pmod_cards_command()) {
        if (missing_reason != nullptr) {
            *missing_reason = "Pmod card sync command still pending";
        }
        return false;
    }
    if (opts_.initial_pmod_oled_port >= 0) {
        const uint8_t want_oled = static_cast<uint8_t>(opts_.initial_pmod_oled_port);
        if (!has_live_pmod_oled_ || live_pmod_oled_port_ != want_oled) {
            if (missing_reason != nullptr) {
                const int got_port = (live_pmod_oled_port_ <= 3u)
                    ? static_cast<int>(live_pmod_oled_port_)
                    : -1;
                *missing_reason = "requested Pmod OLED on " +
                    std::string(pmod_port_name(opts_.initial_pmod_oled_port)) +
                    " not settled (has_live=" + (has_live_pmod_oled_ ? "true" : "false") +
                    ", live_port=" + std::string(pmod_port_name(got_port)) + ")";
            }
            return false;
        }
    }
    if (opts_.initial_pmod_acl_port >= 0) {
        const uint8_t want_acl = static_cast<uint8_t>(opts_.initial_pmod_acl_port);
        if (!has_live_pmod_acl_ ||
            live_pmod_acl_port_ != want_acl ||
            live_pmod_acl_.acl_port != want_acl) {
            if (missing_reason != nullptr) {
                const int got_port = (live_pmod_acl_port_ <= 3u)
                    ? static_cast<int>(live_pmod_acl_port_)
                    : -1;
                *missing_reason = "requested Pmod ACL on " +
                    std::string(pmod_port_name(opts_.initial_pmod_acl_port)) +
                    " not settled (has_live=" + (has_live_pmod_acl_ ? "true" : "false") +
                    ", live_port=" + std::string(pmod_port_name(got_port)) + ")";
            }
            return false;
        }
        const float expected_pitch = opts_.initial_acl_tilt_explicit
            ? opts_.initial_acl_pitch_deg
            : pmod_cards_.acl_pitch_deg;
        const float expected_roll = opts_.initial_acl_tilt_explicit
            ? opts_.initial_acl_roll_deg
            : pmod_cards_.acl_roll_deg;
        const float clamped_pitch = std::clamp(expected_pitch, -85.0f, 85.0f);
        const float clamped_roll = std::clamp(expected_roll, -85.0f, 85.0f);
        const int want_pitch_cdeg = static_cast<int>(std::clamp(
            std::llround(static_cast<double>(clamped_pitch) * 100.0),
            -9000LL, 9000LL));
        const int want_roll_cdeg = static_cast<int>(std::clamp(
            std::llround(static_cast<double>(clamped_roll) * 100.0),
            -9000LL, 9000LL));
        if (std::abs(static_cast<int>(live_pmod_acl_.pitch_cdeg) - want_pitch_cdeg) > 2 ||
            std::abs(static_cast<int>(live_pmod_acl_.roll_cdeg) - want_roll_cdeg) > 2) {
            if (missing_reason != nullptr) {
                *missing_reason = "requested Pmod ACL tilt not settled (actual pitch=" +
                    std::to_string(live_pmod_acl_.pitch_cdeg) + " cdeg, roll=" +
                    std::to_string(live_pmod_acl_.roll_cdeg) + " cdeg; expected pitch=" +
                    std::to_string(want_pitch_cdeg) + " cdeg, roll=" +
                    std::to_string(want_roll_cdeg) + " cdeg)";
            }
            return false;
        }
    }
    if (opts_.initial_pmod_ssd_port >= 0) {
        const uint8_t want_ssd = static_cast<uint8_t>(opts_.initial_pmod_ssd_port);
        const uint8_t want_dual = (opts_.initial_pmod_ssd_dual_port >= 0)
            ? static_cast<uint8_t>(opts_.initial_pmod_ssd_dual_port)
            : ipc::kPmodPortDetached;
        if (!has_live_pmod_ssd_ ||
            live_pmod_ssd_.port != want_ssd ||
            live_pmod_ssd_.dual_port != want_dual) {
            if (missing_reason != nullptr) {
                const int got_port = (live_pmod_ssd_.port <= 3u)
                    ? static_cast<int>(live_pmod_ssd_.port)
                    : -1;
                *missing_reason = "requested Pmod SSD on " +
                    std::string(pmod_port_name(opts_.initial_pmod_ssd_port)) +
                    " not settled (has_live=" + (has_live_pmod_ssd_ ? "true" : "false") +
                    ", live_port=" + std::string(pmod_port_name(got_port)) + ")";
            }
            return false;
        }
    }
    return true;
}

bool Bench3dApp::has_pending_workspace_restore() const noexcept {
    if (opts_.workspace_preload.empty()) {
        return false;
    }
    return !controls_.queue.empty() ||
           pending_arm_deferred_ ||
           pending_arm_req_id_.has_value() ||
           pending_arm_retrying_ ||
           pending_pmod_cards_sync_ ||
           pending_pmod_ssd_sync_ ||
           pending_pmod_ssd_pre_detach_ ||
           has_pending_pmod_cards_command();
}

std::string Bench3dApp::describe_live_not_ready_reason() const {
    if (!client_) {
        return "not connected to worker (" + status_message_ + ")";
    }
    if (!live()) {
        return "worker session not live (" + status_message_ + ")";
    }
    if (!opts_.workspace_preload.empty()) {
        if (workspace_preload_failed_) {
            return "workspace preload failed (" + workspace_status_ + ")";
        }
        if (!workspace_preloaded_) {
            return "workspace preload pending";
        }
        if (has_pending_workspace_restore()) {
            return "workspace preload restore commands pending (queued=" +
                std::to_string(controls_.queue.size()) + ")";
        }
    }
    if (cli_requested_pmod_cards_) {
        std::string missing;
        if (!live_cli_cards_satisfied(&missing)) {
            return missing;
        }
    }
    if (client_->visual_attached() && !visual_expired_ && !has_visual_state_) {
        return "board visual snapshot not received yet";
    }
    return "worker state not settled (" + status_message_ + ")";
}

bool Bench3dApp::is_live_ready() const {
    if (!live()) {
        return false;
    }
    if (!opts_.workspace_preload.empty() &&
        (!workspace_preloaded_ || workspace_preload_failed_ || has_pending_workspace_restore())) {
        return false;
    }
    if (cli_requested_pmod_cards_) {
        return live_cli_cards_satisfied(nullptr);
    }
    if (client_ && client_->visual_attached() && !visual_expired_) {
        if (!has_visual_state_) {
            if (!visual_attach_wait_since_.has_value()) {
                return false;
            }
            if ((SteadyClock::now() - *visual_attach_wait_since_) < kVisualAttachWarmupTimeout) {
                return false;
            }
        }
    }
    return true;
}

void Bench3dApp::set_fonts(const StudioFonts& f) noexcept {
    fonts_ = f;
}

void Bench3dApp::set_visibility_confirmed(bool v) noexcept {
    if (visibility_confirmed_ != v) {
        visibility_confirmed_ = v;
        external_dirty_ = true;
    }
}

void Bench3dApp::cycle_ar_pin_mode() {
    switch (ar_pin_mode_) {
    case ArPinMode::Off:
        // Without RTL bindings "Bound" would show nothing: go straight to the board names.
        ar_pin_mode_ = rtl_bindings_.empty() ? ArPinMode::All : ArPinMode::Bound;
        break;
    case ArPinMode::Bound:
        ar_pin_mode_ = ArPinMode::All;
        break;
    case ArPinMode::All:
        ar_pin_mode_ = ArPinMode::Off;
        break;
    }
    ar_hover_ = HighlightTarget{};
    static constexpr std::array<const char*, 3> kNames{
        "Pin labels: Off", "Pin labels: Bound (your RTL ports)", "Pin labels: All board pins"};
    show_toast(kNames[static_cast<std::size_t>(ar_pin_mode_)], false, 1.6f);
    external_dirty_ = true;
}

std::string Bench3dApp::design_chip_text() const {
    if (!rtl_bindings_.top_module().empty()) {
        return rtl_bindings_.top_module();
    }
    return opts_.profile_label;
}

HighlightTarget Bench3dApp::active_highlight() const noexcept {
    if (deck_hover_.valid()) {
        return deck_hover_;
    }
    if (ar_hover_.valid()) {
        return ar_hover_;
    }
    if (click_pulse_t_ > 0.0f && click_pulse_.valid()) {
        return click_pulse_;
    }
    if (const auto& h = scene_.hovered(); h.has_value() && h->kind == PickHit::Kind::Part) {
        return highlight_from_part(h->id);
    }
    if (hovered_analyzer_net_.has_value()) {
        return highlight_from_net(*hovered_analyzer_net_);
    }
    return {};
}

HighlightTarget Bench3dApp::deck_ring_target() const noexcept {
    if (ar_hover_.valid()) {
        return ar_hover_;
    }
    if (click_pulse_t_ > 0.0f && click_pulse_.valid()) {
        return click_pulse_;
    }
    if (const auto& h = scene_.hovered(); h.has_value() && h->kind == PickHit::Kind::Part) {
        return highlight_from_part(h->id);
    }
    if (hovered_analyzer_net_.has_value()) {
        return highlight_from_net(*hovered_analyzer_net_);
    }
    return {};
}

bool Bench3dApp::wants_redraw() const noexcept {
    return last_scene_wants_redraw_ ||
           scene_.wants_redraw() ||
           boot_.active() ||
           ui_ctx_.any_animating ||
           ui_ctx_.tooltip_pending ||
           shortcut_xray_pending() ||
           hover_card_pending_ ||
           (viewport_hint_dismissed() && hint_alpha_ > 0.0f) ||
           external_dirty_ ||
           (project_open_ && launcher_.phase() == ProjectLauncher::Phase::Working && !opts_.deterministic) ||
           scroll_to_probed_net_.has_value() ||
           (!palette_open_ && toast_remaining_s_ > 0.0f) ||
           launch_pulse_t_ > 0.0f ||
           slow_pulse_t_ > 0.0f ||
           click_pulse_t_ > 0.0f ||
           (slow_running_ && slow_clock_.active() && !opts_.deterministic) ||
           !renderer_.stats().pcb_bake_done ||
           (fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) ||
           (opts_.demo_mode && demo_running_ && !opts_.deterministic);
}

bool Bench3dApp::needs_active_poll() const noexcept {
    return wants_redraw() || !opts_.demo_mode;
}

void Bench3dApp::handle_sdl_event(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
        ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        // Monitor / scale change: re-derive DisplayMetrics + style next frame. Fonts are
        // NOT reloaded: ImGui 1.92 (RendererHasTextures) re-rasterises glyphs at the new
        // FontRasterizerDensity (== framebuffer scale) on demand; just drop stale bakes.
        theme_dirty_ = true;
        external_dirty_ = true;
        if (ImGui::GetCurrentContext() != nullptr) {
            ImGui::GetIO().Fonts->CompactCache();
        }
        return;
    }
    if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        // Momentary holds end with focus; Shift+Click latches are hands-free and survive.
        release_ui_held_buttons();
        if (alt_xray_armed_) {
            alt_xray_armed_ = false;
            external_dirty_ = true;
        }
        keyboard_mask_ = 0u;
        mouse_mask_ = 0u;
        accepted_key_buttons_.fill(false);
        for (unsigned n = 0u; n < 5u; ++n) {
            if (((panel_mask_ >> n) & 1u) == 0u) {
                controls_.button(n, false);
            }
        }
        rmb_tracking_ = false;
        rmb_dragged_ = false;
        rmb_press_hit_.reset();
        if (dragging_acl_card_) {
            dragging_acl_card_ = false;
            send_pmod_cards_command();
        }
        held_3d_button_.reset();
        const uint16_t kept_buttons = static_cast<uint16_t>(panel_mask_ & 0x7Fu);
        if (opts_.demo_mode && demo_buttons_ != kept_buttons) {
            const uint16_t prev_buttons = static_cast<uint16_t>(demo_buttons_ & ~kept_buttons);
            demo_buttons_ = kept_buttons;
            if (!analyzer_paused_) {
                const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                demo_time_ps_ += 500'000ULL;
                const uint64_t t_ps = demo_time_ps_;
                append_demo_event_at(t_ps, 17u, demo_buttons_);
                for (std::size_t bit = 0u; bit < 4u; ++bit) {
                    if ((prev_buttons & (1u << bit)) != 0u) {
                        emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                    }
                }
                if ((t_ps / 1'000'000ULL) != prev_step) {
                    emit_demo_spi_pmod_events();
                }
            }
            external_dirty_ = true;
        } else if (opts_.demo_mode) {
            demo_buttons_ = kept_buttons;
        }
        return;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
        release_ui_held_buttons();
        return;
    }
    if (ev.type >= SDL_EVENT_DROP_FILE && ev.type <= SDL_EVENT_DROP_POSITION) {
        const bool hovering = ev.type == SDL_EVENT_DROP_BEGIN || ev.type == SDL_EVENT_DROP_POSITION;
        if (hovering != drop_hover_) {
            drop_hover_ = hovering;
            external_dirty_ = true;
        }
        if ((ev.type == SDL_EVENT_DROP_FILE || ev.type == SDL_EVENT_DROP_TEXT) && ev.drop.data != nullptr) {
            open_project(normalize_typed_path(ev.drop.data));
        }
        return;
    }
    if (ev.type != SDL_EVENT_KEY_DOWN && ev.type != SDL_EVENT_KEY_UP) {
        return;
    }
    // Alt-hold Shortcut X-ray: Alt alone arms it (badges after 400 ms); releasing Alt or pressing
    // any other key hides it at once, and a chord (Alt+1..5 camera preset) blocks it for 400 ms.
    {
        const bool is_alt_key = (ev.key.key == SDLK_LALT || ev.key.key == SDLK_RALT);
        if (is_alt_key) {
            if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && !alt_xray_armed_) {
                const bool other_mods = (ev.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_GUI)) != 0;
                if (!other_mods) {
                    alt_xray_armed_ = true;
                    alt_down_ns_ = monotonic_ns();
                    external_dirty_ = true;
                }
            } else if (ev.type == SDL_EVENT_KEY_UP) {
                alt_xray_armed_ = false;
                external_dirty_ = true;
            }
            return;
        }
        if (ev.type == SDL_EVENT_KEY_DOWN && (alt_xray_armed_ || (ev.key.mod & SDL_KMOD_ALT) != 0)) {
            alt_xray_armed_ = false;
            alt_chord_ns_ = monotonic_ns();
            external_dirty_ = true;
        }
    }
    if (ev.key.repeat) {
        return;
    }

    const SDL_Keycode key = ev.key.key;
    const bool down = (ev.type == SDL_EVENT_KEY_DOWN);
    const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;
    const bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
    const bool alt = (ev.key.mod & SDL_KMOD_ALT) != 0;
    const uint8_t mods = normalize_key_mods(ctrl, shift, alt);

    // F2 is the launch-report visibility confirmation and nothing else (never a camera hijack).
    if (key == SDLK_F2) {
        if (down && !opts_.launch_report.empty() && !opts_.display_probe && !visibility_confirmed_) {
            set_visibility_confirmed(true);
            show_toast("Window visibility confirmed");
        }
        return;
    }

    // Momentary D-pad: always honour the release, whatever owns the keyboard now.
    if (!down) {
        const int bit = dpad_bit_for_key(static_cast<int>(key));
        if (bit >= 0 && accepted_key_buttons_[static_cast<std::size_t>(bit)]) {
            accepted_key_buttons_[static_cast<std::size_t>(bit)] = false;
            press_button(static_cast<unsigned>(bit), false, ButtonSource::Keyboard);
        }
        return;
    }

    const KeymapEntry* entry = find_shortcut(static_cast<int>(key), mods);
    const bool is_help_key = (entry != nullptr && entry->action == ShortcutAction::Help) ||
                             key == SDLK_QUESTION;
    if (help_open_) {
        if (is_help_key || key == SDLK_ESCAPE) {
            help_open_ = false;
            external_dirty_ = true;
        }
        return;
    }
    if (entry != nullptr && entry->action == ShortcutAction::CommandPalette) {
        dispatch_shortcut(*entry, false);
        return;
    }
    if (entry != nullptr && (entry->action == ShortcutAction::TextLarger ||
                             entry->action == ShortcutAction::TextSmaller ||
                             entry->action == ShortcutAction::TextReset)) {
        dispatch_shortcut(*entry, false); // works over menus and text fields too
        return;
    }
    if (key == SDLK_ESCAPE && palette_open_) {
        palette_open_ = false;
        return;
    }
    if (project_open_) {
        if (key == SDLK_ESCAPE || (entry != nullptr && entry->action == ShortcutAction::OpenProject)) {
            close_project_sheet();
        }
        return;
    }
    if (entry != nullptr && entry->action == ShortcutAction::OpenProject && !ImGui::GetIO().WantTextInput) {
        dispatch_shortcut(*entry, false);
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const bool popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    if (io.WantTextInput || palette_open_ || popup_open) {
        return;
    }

    if (is_help_key) {
        toggle_help_overlay();
        return;
    }
    if (entry != nullptr) {
        dispatch_shortcut(*entry, ui_item_owns_nav_keys());
        return;
    }

    // Legacy aliases kept outside the canonical keymap.
    if (mods != ModNone) {
        return;
    }
    if (key == SDLK_F10) {
        trigger_step();
        return;
    }
    if (live()) {
        if ((key == SDLK_F6 || key == SDLK_F7) && !snapshot_.mode && !board_power_on_) {
            show_toast(bench::d3d::board_power_run_blocked_tooltip(), true, 2.0f);
        } else if (key == SDLK_F6 && !snapshot_.mode) {
            controls_.command(Op::advance, 6);
        } else if (key == SDLK_F7 && !snapshot_.mode) {
            controls_.command(Op::step);
        } else if (key == SDLK_F8) {
            controls_.command(Op::pause);
        }
    }
}

void Bench3dApp::render_frame(SDL_Window* window, float dt_s, bool force_sync_bake) {
    window_ = window;
    int win_w_px = 0;
    int win_h_px = 0;
    SDL_GetWindowSizeInPixels(window, &win_w_px, &win_h_px);
    if (win_w_px <= 0 || win_h_px <= 0) {
        win_w_px = 1440;
        win_h_px = 900;
    }

    const ImGuiIO& io = ImGui::GetIO();
    update_render_rate(io.DeltaTime, monotonic_ns());
    render_rate_shows_fps_ = !opts_.deterministic && render_continuous_;
    const float logical_w = (io.DisplaySize.x > 1.0f) ? io.DisplaySize.x : static_cast<float>(win_w_px);
    const float logical_h = (io.DisplaySize.y > 1.0f) ? io.DisplaySize.y : static_cast<float>(win_h_px);
    auto sanitize_px_scale = [](float v) noexcept {
        return (std::isfinite(v) && v > 0.0f) ? v : 1.0f;
    };
    const float px_scale_x = sanitize_px_scale(static_cast<float>(win_w_px) / logical_w);
    const float px_scale_y = sanitize_px_scale(static_cast<float>(win_h_px) / logical_h);
    const DisplayMetrics dm = derive_display_metrics(
        SDL_GetWindowDisplayScale(window),
        SDL_GetWindowPixelDensity(window),
        text_zoom_,
        opts_.deterministic);
    const float dpi_scale = dm.ui_scale;
    if (std::abs(dpi_scale - last_dpi_scale_) > 1e-3f) {
        theme_dirty_ = true;
        last_dpi_scale_ = dpi_scale;
    }
    // Keep interactive windows large enough at this UI scale for every Tier 0 top-bar control
    // and for the Scope analyzer drawer (e.g. X11 at 200-300 % reports ui_scale > 1.55, where
    // 960x620 units would overlap the bar and collapse the analyzer).
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_RESIZABLE) != 0 && top_bar_min_pt_ > 0.0f) {
        const float want_w = std::max(960.0f, std::ceil(top_bar_min_pt_ * dpi_scale));
        const float want_h = std::max(620.0f, std::ceil(workbench_min_scope_height_pt() * dpi_scale));
        if (std::abs(want_w - min_window_w_units_) >= 1.0f || std::abs(want_h - min_window_h_units_) >= 1.0f) {
            // Recorded only once SDL accepts it, so a transient failure is retried next frame.
            if (SDL_SetWindowMinimumSize(window, static_cast<int>(want_w), static_cast<int>(want_h))) {
                min_window_w_units_ = want_w;
                min_window_h_units_ = want_h;
            }
        }
    }
    const float fb_scale = opts_.deterministic ? 1.0f : std::max(1.0f, px_scale_x);
    // Keep anti-aliased fringes at one *physical* pixel on HiDPI framebuffers
    // (ImGui defaults to one logical pixel, i.e. a 2-px smear at 200 %).
    ImGui::GetDrawListSharedData()->InitialFringeScale = 1.0f / fb_scale;

    if (theme_dirty_) {
        ui::apply_studio_theme(theme_tokens(active_theme_), dpi_scale);
        renderer_.set_backdrop_theme(active_theme_, active_rig_);
        theme_dirty_ = false;
        external_dirty_ = true;
    }

    ui_ctx_.theme = &theme_tokens(active_theme_);
    ui_ctx_.dpi_scale = dpi_scale;
    ui_ctx_.fb_scale = fb_scale;
    ui_ctx_.dt_s = dt_s;
    ui_ctx_.deterministic = opts_.deterministic;
    ui_ctx_.any_animating = false;
    ui_ctx_.shortcut_xray = shortcut_xray_active();
    ui_ctx_.tooltip_pending = false;
    ui_ctx_.font_sans = fonts_.sans;
    ui_ctx_.font_semibold = fonts_.semibold;
    ui_ctx_.font_mono = fonts_.mono;
    ui_ctx_.font_mono_bold = fonts_.mono_bold;

    sync_workspace_mode_from_layout();
    if (opts_.demo_mode) {
        demo_poll_clock_trigger();
    }
    // Scope drawer auto-size: never taller than its lanes need (no dead canvas) unless the user
    // dragged it taller; the user's height still caps it.
    WorkbenchLayoutState eff_layout = layout_;
    if (!scope_drawer_user_sized_ && scope_content_h_pt_ > 0.0f) {
        eff_layout.bottom_px = std::min(layout_.bottom_px, std::max(160.0f, scope_content_h_pt_));
    }
    const WorkbenchRects rects = compute_workbench_rects(eff_layout, logical_w, logical_h, dpi_scale);
    if (!same_rect(rects.safe_viewport, last_safe_viewport_)) {
        last_safe_viewport_ = rects.safe_viewport;
        external_dirty_ = true;
    }
    apply_pending_board_fit(rects, logical_w, logical_h);

    // While no widget visibly owns keyboard navigation, the board owns Space / Enter / arrows
    // (Run/Pause and the momentary D-pad) so ImGui nav never double-handles them.
    if (!modal_open() && !io.WantTextInput && !ui_item_owns_nav_keys()) {
        const ImGuiID board_keys = ImGui::GetID("##BoardKeys");
        for (const ImGuiKey k : {ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_KeypadEnter,
                                 ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow}) {
            ImGui::SetKeyOwner(k, board_keys);
        }
    }

    // Momentary panel holds stay alive while the Hardware Deck or the Inspector Board tab is
    // on screen (latched buttons are never released here).
    const bool inspector_visible = layout_.right_open && (rects.right_drawer.w > 0.0f) && (active_right_tab_ == 0);
    const bool deck_visible = layout_.deck_open && (rects.deck.h > 0.0f);
    last_deck_h_ = deck_visible ? rects.deck.h : 0.0f;
    if ((!inspector_visible && !deck_visible) || !ImGui::IsAnyItemActive()) {
        release_ui_held_buttons();
    }

    // Onboarding: the 1.2 s launch rim pulse and the "watch the LEDs" Quick-Start step.
    if (launch_pulse_t_ > 0.0f) {
        launch_pulse_t_ = std::max(0.0f, launch_pulse_t_ - std::max(0.0f, dt_s));
        external_dirty_ = true;
    }
    if (!quick_start_dismissed_ && !quick_start_done_[1]) {
        const uint8_t leds_now = static_cast<uint8_t>(build_scene_input().leds_val & 0xFFu);
        if (has_last_seen_leds_ && leds_now != last_seen_leds_) {
            note_onboarding_step(1);
        }
        last_seen_leds_ = leds_now;
        has_last_seen_leds_ = true;
    }

    // Native-resolution 3D FBO on GPU (sharp board at HiDPI); the software rasterizer
    // stays at 1 sample per logical pixel so llvmpipe remains interactive.
    const bool software_fbo = opts_.force_software || renderer_.stats().tier == QualityTier::Software;
    const float fbo_scale_x = software_fbo ? std::min(1.0f, px_scale_x) : px_scale_x;
    const float fbo_scale_y = software_fbo ? std::min(1.0f, px_scale_y) : px_scale_y;
    const uint32_t target_fbo_w = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.w * fbo_scale_x)));
    const uint32_t target_fbo_h = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.h * fbo_scale_y)));
    update_debounced_fbo_size(target_fbo_w, target_fbo_h);

    if (force_sync_bake) {
        renderer_.finish_pending_bake();
        fbo_w_ = target_fbo_w;
        fbo_h_ = target_fbo_h;
        external_dirty_ = true;
    }

    boot_.step(dt_s);
    ui_ctx_.suppress_tooltips = hover_card_visible_ || modal_open();
    const SceneInput scene_in = build_scene_input();
    const SceneFrame frame = scene_.step(scene_in, rects.viewport, dt_s, external_dirty_, rects.safe_viewport);
    last_scene_wants_redraw_ = frame.needs_redraw;
    external_dirty_ = false;

    if (oled_dirty_) {
        renderer_.upload_oled_gddram(
            oled_.gddram,
            oled_.phosphor,
            oled_.display_on && oled_.vdd_on && oled_.vbat_on,
            oled_.inverted,
            oled_.entire_on,
            static_cast<float>(oled_.contrast) / 255.0f);
        oled_dirty_ = false;
    }
    if (pmod_oled_tex_dirty_) {
        if (opts_.demo_mode) {
            renderer_.upload_pmod_oled_gddram(pmod_oled_demo_.gddram.data());
        } else if (has_live_pmod_oled_) {
            renderer_.upload_pmod_oled_gddram(live_pmod_oled_.gddram.data());
        } else {
            renderer_.upload_pmod_oled_gddram(nullptr);
        }
        pmod_oled_tex_dirty_ = false;
    }
    if (vga_.tex_dirty && vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
        renderer_.upload_vga_rgba(vga_.rgba.data(), vga_.info.width, vga_.info.height, vga_.linear);
        vga_.tex_dirty = false;
    }
    renderer_.render(frame, fbo_w_, fbo_h_);

    // 1. Full-bleed 3D Viewport FIRST (always behind floating chrome)
    draw_viewport(rects.viewport, rects.safe_viewport, frame, io, dt_s);

    // 2. Floating HUD overlays inside safe_viewport (incl. 3D leader-line hardware callout & toast)
    draw_viewport_overlays(rects.viewport, rects.safe_viewport, frame, scene_in, io);

    // 3. Floating borderless drawers + splitters
    if (rects.bottom_drawer.h > 0.0f) {
        draw_bottom_splitter(rects.bottom_splitter, rects.bottom_drawer.h / dpi_scale, logical_h, dpi_scale);
        draw_bottom_drawer(rects.bottom_drawer);
    } else if (hovered_analyzer_net_.has_value()) {
        hovered_analyzer_net_.reset();
        external_dirty_ = true;
    }
    if (rects.right_drawer.w > 0.0f) {
        draw_right_splitter(rects.right_splitter, rects.right_drawer.w / dpi_scale, logical_w, dpi_scale);
        draw_right_drawer(rects.right_drawer);
    }

    // 3a. Tactile Hardware Deck directly beneath the board
    if (deck_visible) {
        draw_hardware_deck(rects.deck);
    } else {
        deck_bay_popup_ = -1;
    }

    // 3b. Live VGA Monitor (J10): docked side stage in Video, floating when popped out
    if (vga_.open) {
        draw_vga_monitor(rects, logical_w, logical_h);
    }

    // 4. Floating Studio Top Bar
    draw_top_bar(rects.top_bar);

    // 5. Command Palette modal (Ctrl+K)
    if (palette_open_) {
        draw_command_palette(logical_w, logical_h);
    }

    // 6. Help & keyboard shortcuts overlay (F1 / ?)
    if (help_open_) {
        draw_help_overlay(rects.viewport, rects.safe_viewport, frame, logical_w, logical_h);
    }

    // 7. Open Project sheet and the "drop it here" target
    if (project_open_) {
        draw_project_sheet(logical_w, logical_h);
    }
    if (drop_hover_) {
        draw_drop_target(logical_w, logical_h);
    }

    // Commit this frame's momentary panel holds (OR of Deck + Inspector) in one place so two
    // panels showing the same button never fight over it.
    apply_panel_button_holds();

    // HighlightBus: commit this frame's Deck / AR-label hover claims.
    if (!(deck_hover_next_ == deck_hover_)) {
        deck_hover_ = deck_hover_next_;
        external_dirty_ = true;
    }
    if (!(ar_hover_next_ == ar_hover_)) {
        ar_hover_ = ar_hover_next_;
        external_dirty_ = true;
    }
    deck_hover_next_ = HighlightTarget{};
    ar_hover_next_ = HighlightTarget{};

    // Same predicate the main loop uses to schedule the next frame back-to-back.
    prev_frame_requested_redraw_ = wants_redraw();
}

bool Bench3dApp::write_smoke_artifacts(const std::filesystem::path& out_dir) const {
    uint32_t w = 0u;
    uint32_t h = 0u;
    std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || w == 0u || h == 0u || rgba.size() != static_cast<std::size_t>(w) * h * 4u) {
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        return false;
    }

    if (!write_bytes_nofollow(out_dir / "frame.rgba", rgba.data(), rgba.size())) {
        return false;
    }

    if (!write_ppm_from_rgba(out_dir / "frame.ppm", w, h, rgba)) {
        return false;
    }

    uint64_t emerald_px = 0u;
    uint64_t dark_desk_px = 0u;
    uint64_t bright_led_px = 0u;
    std::set<uint32_t> quantized_palette;
    double sum_luma = 0.0;
    double sum_luma2 = 0.0;

    const std::size_t pixel_count = static_cast<std::size_t>(w) * h;
    for (std::size_t i = 0; i < pixel_count; ++i) {
        const uint8_t r = rgba[i * 4u + 0u];
        const uint8_t g = rgba[i * 4u + 1u];
        const uint8_t b = rgba[i * 4u + 2u];
        const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        sum_luma += luma;
        sum_luma2 += luma * luma;

        const uint32_t q = (static_cast<uint32_t>(r >> 4u) << 8u) |
                           (static_cast<uint32_t>(g >> 4u) << 4u) |
                           static_cast<uint32_t>(b >> 4u);
        quantized_palette.insert(q);

        if (g > static_cast<uint16_t>(r) + 18u && g > b && g > 40u) {
            ++emerald_px;
        }
        if (r < 60u && g < 65u && b < 75u) {
            ++dark_desk_px;
        }
        if ((g >= 180u && r < 220u) || (r >= 190u && g >= 150u) || (b >= 190u && g >= 130u)) {
            ++bright_led_px;
        }
    }
    const double mean_luma = sum_luma / static_cast<double>(pixel_count);
    const double luma_stddev = std::sqrt(std::max(0.0, sum_luma2 / static_cast<double>(pixel_count) - mean_luma * mean_luma));

    const auto& st = renderer_.stats();
    std::ostringstream json_out;
    json_out << "{\n"
             << "  \"fbo_w\": " << w << ",\n"
             << "  \"fbo_h\": " << h << ",\n"
             << "  \"triangles\": " << st.triangles << ",\n"
             << "  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n"
             << "  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false") << ",\n"
             << "  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software") << "\",\n"
             << "  \"gl_renderer\": \"" << json_escape(renderer_.gl_renderer_name()) << "\",\n"
             << "  \"msaa_samples\": " << st.msaa_samples << ",\n"
             << "  \"msaa_fallback\": " << (st.msaa_fallback ? "true" : "false") << ",\n"
             << "  \"id_mrt_active\": " << (st.id_mrt_active ? "true" : "false") << ",\n"
             << "  \"shadow_map_res\": " << st.shadow_map_res << ",\n"
             << "  \"shadow_renders\": " << st.shadow_renders << ",\n"
             << "  \"max_anisotropy\": " << st.max_anisotropy << ",\n"
             << "  \"redraws\": " << st.redraws << ",\n"
             << "  \"pixel_count\": " << pixel_count << ",\n"
             << "  \"luma_stddev\": " << luma_stddev << ",\n"
             << "  \"emerald_pixels\": " << emerald_px << ",\n"
             << "  \"dark_desk_pixels\": " << dark_desk_px << ",\n"
             << "  \"bright_led_pixels\": " << bright_led_px << ",\n"
             << "  \"unique_quantized_colors\": " << quantized_palette.size() << "\n"
             << "}\n";
    const std::string json_str = json_out.str();
    return write_bytes_nofollow(out_dir / "summary.json", json_str.data(), json_str.size());
}

bool Bench3dApp::write_window_artifacts(const std::filesystem::path& out_dir, uint32_t win_w, uint32_t win_h) const {
    std::vector<uint8_t> rgba;
    if (!GlRenderer::read_default_framebuffer_rgba(win_w, win_h, rgba) ||
        rgba.size() != static_cast<std::size_t>(win_w) * win_h * 4u) {
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        return false;
    }

    if (!write_ppm_from_rgba(out_dir / "window.ppm", win_w, win_h, rgba)) {
        return false;
    }

    std::set<uint32_t> quantized_palette;
    double sum_luma = 0.0;
    double sum_luma2 = 0.0;
    const std::size_t pixel_count = static_cast<std::size_t>(win_w) * win_h;
    for (std::size_t i = 0; i < pixel_count; ++i) {
        const uint8_t r = rgba[i * 4u + 0u];
        const uint8_t g = rgba[i * 4u + 1u];
        const uint8_t b = rgba[i * 4u + 2u];
        const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        sum_luma += luma;
        sum_luma2 += luma * luma;
        const uint32_t q = (static_cast<uint32_t>(r >> 4u) << 8u) |
                           (static_cast<uint32_t>(g >> 4u) << 4u) |
                           static_cast<uint32_t>(b >> 4u);
        quantized_palette.insert(q);
    }
    const double mean_luma = sum_luma / static_cast<double>(pixel_count);
    const double luma_stddev = std::sqrt(std::max(0.0, sum_luma2 / static_cast<double>(pixel_count) - mean_luma * mean_luma));

    const auto& st = renderer_.stats();
    const ThemeTokens& tok = theme_tokens(active_theme_);
    std::ostringstream json_out;
    json_out << "{\n"
             << "  \"width\": " << win_w << ",\n"
             << "  \"height\": " << win_h << ",\n"
             << "  \"theme\": \"" << tok.name << "\",\n"
             << "  \"lighting_rig\": \"" << lighting_rig_name(active_rig_) << "\",\n"
             << "  \"font_backend\": \"" << json_escape(fonts_.backend ? fonts_.backend : "builtin") << "\",\n"
             << "  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software") << "\",\n"
             << "  \"gl_renderer\": \"" << json_escape(renderer_.gl_renderer_name()) << "\",\n"
             << "  \"msaa_samples\": " << st.msaa_samples << ",\n"
             << "  \"msaa_fallback\": " << (st.msaa_fallback ? "true" : "false") << ",\n"
             << "  \"id_mrt_active\": " << (st.id_mrt_active ? "true" : "false") << ",\n"
             << "  \"shadow_map_res\": " << st.shadow_map_res << ",\n"
             << "  \"shadow_renders\": " << st.shadow_renders << ",\n"
             << "  \"max_anisotropy\": " << st.max_anisotropy << ",\n"
             << "  \"triangles\": " << st.triangles << ",\n"
             << "  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n"
             << "  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false") << ",\n"
             << "  \"full_bleed\": " << (layout_.full_bleed ? "true" : "false") << ",\n"
             << "  \"mean_luma\": " << mean_luma << ",\n"
             << "  \"luma_stddev\": " << luma_stddev << ",\n"
             << "  \"unique_quantized_colors\": " << quantized_palette.size() << "\n"
             << "}\n";
    const std::string json_str = json_out.str();
    return write_bytes_nofollow(out_dir / "window_summary.json", json_str.data(), json_str.size());
}

bool Bench3dApp::write_screenshot_png(
    const std::filesystem::path& png_path,
    uint32_t win_w,
    uint32_t win_h,
    std::string& err) const {
    err.clear();
    std::vector<uint8_t> rgba;
    if (!GlRenderer::read_default_framebuffer_rgba(win_w, win_h, rgba) ||
        rgba.size() != static_cast<std::size_t>(win_w) * win_h * 4u) {
        err = "failed to read default framebuffer RGBA pixels";
        return false;
    }
    // read_default_framebuffer_rgba already converts GL bottom-up rows to top-down scanlines.
    return write_png_rgba(png_path, win_w, win_h, rgba.data(), err, false);
}

bool Bench3dApp::same_rect(const Rect& a, const Rect& b) noexcept {
    return std::abs(a.x - b.x) < 0.5f &&
           std::abs(a.y - b.y) < 0.5f &&
           std::abs(a.w - b.w) < 0.5f &&
           std::abs(a.h - b.h) < 0.5f;
}

uint8_t Bench3dApp::physical_switches() const noexcept {
    if (opts_.demo_mode) {
        return demo_switches_;
    }
    if (!board_power_on_) {
        // SW8 off: the slide switches still move, but the frozen worker never sees them.
        return off_switches_;
    }
    return has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[16].bits & 0xFFu) : 0u;
}

SceneInput Bench3dApp::build_scene_input() const noexcept {
    SceneInput in{};
    const auto finish = [this](SceneInput& si) -> SceneInput {
        bench::d3d::apply_board_power(si, board_power_on_, boot_.done_ready());
        return si;
    };
    in.show_pin_overlays = show_pin_overlays_;
    in.probed_pmod_mask = compute_probed_pmod_mask();
    in.cross_highlight_net = hovered_analyzer_net_;
    // HighlightBus: a Hardware Deck / AR label hover (or a 3D click pulse) names an exact part
    // range on the board, which wins over the analyzer-lane mapping.
    {
        HighlightTarget hl{};
        if (deck_hover_.valid()) {
            hl = deck_hover_;
        } else if (ar_hover_.valid()) {
            hl = ar_hover_;
        } else if (click_pulse_t_ > 0.0f) {
            hl = click_pulse_;
        }
        if (hl.has_parts()) {
            in.cross_highlight_part_min = hl.part_min;
            in.cross_highlight_part_max = hl.part_max;
        }
    }
    in.pmod_cards.oled_port = pmod_cards_.oled_port;
    in.pmod_cards.acl_port = pmod_cards_.acl_port;
    in.pmod_cards.acl_pitch_deg = pmod_cards_.acl_pitch_deg;
    in.pmod_cards.acl_roll_deg = pmod_cards_.acl_roll_deg;
    in.pmod_cards.ssd_port = pmod_cards_.ssd_port;
    in.pmod_cards.ssd_dual_port = pmod_cards_.ssd_dual_port;
    if (opts_.demo_mode) {
        if (pmod_cards_.ssd_port >= 0) {
            const uint8_t m0 = ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu);
            const uint8_t m1 = ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu);
            for (std::size_t seg = 0u; seg < 7u; ++seg) {
                in.pmod_cards.ssd_seg_glow[seg] = (((m0 >> seg) & 1u) != 0u) ? 1.0f : 0.0f;
                in.pmod_cards.ssd_seg_glow[7u + seg] = (((m1 >> seg) & 1u) != 0u) ? 1.0f : 0.0f;
            }
        }
    } else if (has_live_pmod_ssd_ &&
               pmod_cards_.ssd_port >= 0 &&
               live_pmod_ssd_.port == static_cast<uint8_t>(pmod_cards_.ssd_port)) {
        for (std::size_t i = 0u; i < 14u; ++i) {
            in.pmod_cards.ssd_seg_glow[i] =
                static_cast<float>(live_pmod_ssd_.seg_glow_q8[i]) / 255.0f;
        }
    }
    if (opts_.demo_mode) {
        in.pmod_cards.oled_valid = (pmod_cards_.oled_port >= 0);
        in.pmod_cards.oled_display_on = pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on;
        in.pmod_cards.oled_inverted = pmod_oled_demo_.inverted;
        in.pmod_cards.oled_entire_on = pmod_oled_demo_.entire_on;
        in.pmod_cards.oled_contrast = pmod_oled_demo_.contrast;
        in.pmod_cards.oled_frame_seq = static_cast<uint32_t>(pmod_oled_demo_.frame_seq);
    } else if (has_live_pmod_oled_) {
        in.pmod_cards.oled_valid = true;
        in.pmod_cards.oled_display_on = (live_pmod_oled_.display_on != 0u);
        in.pmod_cards.oled_inverted = (live_pmod_oled_.inverted != 0u);
        in.pmod_cards.oled_entire_on = (live_pmod_oled_.entire_on != 0u);
        in.pmod_cards.oled_contrast = live_pmod_oled_.contrast;
        in.pmod_cards.oled_frame_seq = live_pmod_oled_.frame_seq;
    }
    if (opts_.demo_mode) {
        in.switches_val = demo_switches_;
        in.buttons_val = demo_buttons_;
        in.leds_val = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
        in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
        in.eth_link = demo_eth_link_;
        in.eth_act = demo_eth_act_;
        in.power_good = true;
        in.done_led = demo_done_led_;
        in.has_pmod_visual = true;
        in.pmod_pins = synthesize_demo_pmod_pins();
        return finish(in);
    }
    in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
    if (!has_snapshot_) {
        return finish(in);
    }
    in.switches_val = physical_switches();
    in.switches_x = static_cast<uint8_t>(snapshot_.signals[16].x & 0xFFu);
    in.switches_z = static_cast<uint8_t>(snapshot_.signals[16].z & 0xFFu);
    const uint32_t live_buttons = board_power_on_
        ? controls_.buttons
        : (keyboard_mask_ | mouse_mask_ | panel_mask_); // unpowered: nothing reaches the worker
    in.buttons_val = static_cast<uint16_t>((live_buttons & 0x1Fu) | (aux_buttons_vis_ & 0x1E0u));
    in.leds_val = static_cast<uint8_t>(snapshot_.signals[18].bits & 0xFFu);
    in.leds_x = static_cast<uint8_t>(snapshot_.signals[18].x & 0xFFu);
    in.leds_z = static_cast<uint8_t>(snapshot_.signals[18].z & 0xFFu);
    in.fault_mask_64 = analyzer_status_.active_fault_mask;
    if (has_visual_state_ && live()) {
        in.has_visual_state = true;
        const bool phy_valid = (visual_state_.flags & ipc::kVisualFlagPhyValid) != 0u;
        for (std::size_t i = 0u; i < ipc::kBoardLedCount; ++i) {
            in.led_duty[i] = static_cast<float>(visual_state_.led_duty_q16[i]) / 65535.0f;
        }
        if (!phy_valid) {
            in.led_duty[ipc::kBoardLedEthLink] = 0.0f;
            in.led_duty[ipc::kBoardLedEthAct] = 0.0f;
        }
        in.led_x_mask = visual_state_.led_x_mask;
        in.led_z_mask = visual_state_.led_z_mask;
        in.led_fault_mask = visual_state_.led_fault_mask;
        in.power_good = in.led_duty[ipc::kBoardLedPower] > 0.01f;
        in.done_led = in.led_duty[ipc::kBoardLedDone] > 0.01f;
        in.eth_link = phy_valid && (in.led_duty[ipc::kBoardLedEthLink] > 0.01f);
        in.eth_act = phy_valid && (in.led_duty[ipc::kBoardLedEthAct] > 0.01f);
        if ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u) {
            in.has_pmod_visual = true;
            in.pmod_pins = visual_state_.pmod_pins;
        }
    } else {
        in.power_good = snapshot_.state != State::exited;
        in.done_led = snapshot_.boundary > 0u;
        in.eth_link = (snapshot_.mode >= 2u);
        in.eth_act = (snapshot_.mode >= 2u) && ((snapshot_.cycles & 0x10u) != 0u);
    }
    return finish(in);
}

void Bench3dApp::update_render_rate(float frame_dt_s, uint64_t now_ns) noexcept {
    last_render_ns_ = now_ns;
    // Explicit idle transition: a frame is part of a continuous run only when the previous
    // frame asked for an immediate redraw (animation, demo clock, live polling). A frame woken
    // from render-on-demand idle (input event / wait timeout) breaks the chain -> "on demand".
    // Slow continuous rendering (<= 10 fps) is still measured truthfully.
    if (!prev_frame_requested_redraw_ || !(std::isfinite(frame_dt_s) && frame_dt_s > 0.0f)) {
        render_continuous_ = false;
        return;
    }
    const float inst_fps = 1.0f / frame_dt_s;
    render_fps_ema_ = (!render_continuous_ || render_fps_ema_ <= 0.0f)
        ? inst_fps
        : render_fps_ema_ + (inst_fps - render_fps_ema_) * 0.1f;
    render_continuous_ = true;
}

const char* Bench3dApp::format_render_rate(char* buf, std::size_t len) const noexcept {
    if (buf == nullptr || len == 0u) {
        return "";
    }
    if (opts_.deterministic) {
        std::snprintf(buf, len, "fixed step");
    } else if (render_continuous_) {
        std::snprintf(buf, len, "%.0f fps", static_cast<double>(render_fps_ema_));
    } else {
        std::snprintf(buf, len, "on demand");
    }
    return buf;
}

void Bench3dApp::update_debounced_fbo_size(uint32_t target_w, uint32_t target_h) noexcept {
    const uint64_t now = monotonic_ns();
    if (fbo_w_ == 0u || fbo_h_ == 0u) {
        fbo_w_ = target_w;
        fbo_h_ = target_h;
        pending_fbo_w_ = target_w;
        pending_fbo_h_ = target_h;
        last_fbo_apply_ns_ = now;
        return;
    }
    if (target_w != pending_fbo_w_ || target_h != pending_fbo_h_) {
        pending_fbo_w_ = target_w;
        pending_fbo_h_ = target_h;
        pending_fbo_since_ns_ = now;
    }
    if (fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) {
        const bool settled = (now - pending_fbo_since_ns_) >= 80'000'000ULL;
        const bool drag_cadence = (now - last_fbo_apply_ns_) >= 100'000'000ULL;
        if (settled || drag_cadence) {
            fbo_w_ = pending_fbo_w_;
            fbo_h_ = pending_fbo_h_;
            last_fbo_apply_ns_ = now;
            external_dirty_ = true;
        }
    }
}

bool Bench3dApp::step_oled_phosphor_and_mark_dirty(float dt_s) noexcept {
    const auto prev = oled_.phosphor;
    oled_.step_phosphor(dt_s);
    for (std::size_t i = 0u; i < prev.size(); ++i) {
        if (std::abs(prev[i] - oled_.phosphor[i]) > 1e-4f) {
            oled_dirty_ = true;
            return true;
        }
    }
    return false;
}

} // namespace vzlab::bench3d_app
