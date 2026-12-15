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
#include <set>
#include <sstream>
#include <system_error>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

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
    scene_.camera().apply_preset(opts_.initial_preset, true);
    scene_.camera().ortho_mode = opts_.initial_ortho;
    active_preset_ = static_cast<int>(opts_.initial_preset);

    oled_.load_demo_pattern();
    pmod_oled_demo_.load_demo_pattern();
    vga_.rgb444.assign(ipc::kVgaMaxPixels, 0u);
    vga_.rgba.assign(std::size_t{ipc::kVgaMaxPixels} * 4u, 0u);
    vga_.open = opts_.vga_monitor;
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

    seed_demo_waveform();
    for (const uint32_t nid : opts_.initial_probe_nets) {
        toggle_probe_net(nid, true, true);
    }
    if (opts_.hover_part_id.has_value()) {
        if (const PartSpec* p = find_part_by_id(*opts_.hover_part_id)) {
            scene_.set_hovered(PickHit{PickHit::Kind::Part, p->id, 0.0f, p->center_mm});
        }
    }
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

bool Bench3dApp::wants_redraw() const noexcept {
    return last_scene_wants_redraw_ ||
           ui_ctx_.any_animating ||
           external_dirty_ ||
           scroll_to_probed_net_.has_value() ||
           (!palette_open_ && toast_remaining_s_ > 0.0f) ||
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
        release_ui_held_buttons();
        keyboard_mask_ = 0u;
        mouse_mask_ = 0u;
        accepted_key_buttons_.fill(false);
        controls_.release();
        rmb_tracking_ = false;
        rmb_dragged_ = false;
        rmb_press_hit_.reset();
        if (dragging_acl_card_) {
            dragging_acl_card_ = false;
            send_pmod_cards_command();
        }
        if (held_3d_button_.has_value()) {
            press_button(*held_3d_button_, false, false);
            held_3d_button_.reset();
        }
        if (opts_.demo_mode && demo_buttons_ != 0u) {
            const uint16_t prev_buttons = demo_buttons_;
            demo_buttons_ = 0u;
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
        } else {
            demo_buttons_ = 0u;
        }
        return;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
        release_ui_held_buttons();
        return;
    }
    if (ev.type != SDL_EVENT_KEY_DOWN && ev.type != SDL_EVENT_KEY_UP) {
        return;
    }
    if (ev.key.repeat) {
        return;
    }

    const SDL_Keycode key = ev.key.key;
    const bool down = (ev.type == SDL_EVENT_KEY_DOWN);
    const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;

    if (down && key == SDLK_F2 && !opts_.launch_report.empty() && !opts_.display_probe) {
        set_visibility_confirmed(true);
    }

    if (down && ctrl && key == SDLK_K) {
        palette_open_ = !palette_open_;
        palette_focus_input_ = palette_open_;
        palette_query_[0] = '\0';
        palette_sel_ = 0;
        external_dirty_ = true;
        return;
    }
    if (down && key == SDLK_ESCAPE && palette_open_) {
        palette_open_ = false;
        return;
    }

    constexpr std::array<SDL_Keycode, 5> kBtnKeys{SDLK_Q, SDLK_W, SDLK_E, SDLK_R, SDLK_T};

    const ImGuiIO& io = ImGui::GetIO();
    const bool popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    const bool item_owns_kb = io.WantTextInput || palette_open_ || popup_open;
    if (item_owns_kb) {
        if (!down) {
            for (unsigned n = 0u; n < 5u; ++n) {
                if (key == kBtnKeys[n] && accepted_key_buttons_[n]) {
                    accepted_key_buttons_[n] = false;
                    press_button(n, false, true);
                    return;
                }
            }
        }
        return;
    }

    const bool nav_focused_item = io.NavVisible || ImGui::IsAnyItemActive() || ImGui::IsAnyItemFocused();

    if (down && key == SDLK_F3) {
        show_telemetry_ = !show_telemetry_;
        return;
    }
    if (down && ctrl && key >= SDLK_1 && key <= SDLK_5) {
        select_preset(static_cast<int>(key - SDLK_1));
        return;
    }
    if (down && key == SDLK_F1) {
        select_preset(0);
        return;
    }
    if (down && key == SDLK_F2) {
        select_preset(1);
        return;
    }
    if (down && key == SDLK_F4) {
        select_preset(3);
        return;
    }
    if (down && key == SDLK_F5) {
        select_preset(4);
        return;
    }
    if (down && key == SDLK_O) {
        scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
        external_dirty_ = true;
        return;
    }
    if (down && key == SDLK_SPACE) {
        if (!nav_focused_item) {
            set_analyzer_paused(!analyzer_paused_);
        }
        return;
    }
    if (down && ctrl && key == SDLK_R) {
        trigger_reset();
        return;
    }
    if (down && !ctrl && key == SDLK_F) {
        fit_waveform_requested_ = true;
        external_dirty_ = true;
        return;
    }
    if (down && !ctrl && key == SDLK_A) {
        trigger_arm_or_disarm();
        return;
    }

    if (!ctrl && key >= SDLK_1 && key <= SDLK_8 && down) {
        toggle_switch(static_cast<unsigned>(key - SDLK_1));
        return;
    }

    for (unsigned n = 0u; n < 5u; ++n) {
        if (key == kBtnKeys[n]) {
            if (down) {
                if (!ctrl) {
                    accepted_key_buttons_[n] = true;
                    press_button(n, true, true);
                    return;
                }
            } else if (accepted_key_buttons_[n]) {
                accepted_key_buttons_[n] = false;
                press_button(n, false, true);
                return;
            }
        }
    }

    if (!down) {
        return;
    }
    if (key == SDLK_F10) {
        trigger_step();
        return;
    }
    if (live()) {
        if (key == SDLK_F6 && !snapshot_.mode) {
            controls_.command(Op::advance, 6);
        } else if (key == SDLK_F7 && !snapshot_.mode) {
            controls_.command(Op::step);
        } else if (key == SDLK_F8) {
            controls_.command(Op::pause);
        }
    }
    if (client_) {
        if (key == SDLK_F9) {
            controls_.command(Op::restart);
        }
    }
}

void Bench3dApp::render_frame(SDL_Window* window, float dt_s, bool force_sync_bake) {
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
        1.0f,
        opts_.deterministic);
    const float dpi_scale = dm.ui_scale;
    if (std::abs(dpi_scale - last_dpi_scale_) > 1e-3f) {
        theme_dirty_ = true;
        last_dpi_scale_ = dpi_scale;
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
    ui_ctx_.font_sans = fonts_.sans;
    ui_ctx_.font_semibold = fonts_.semibold;
    ui_ctx_.font_mono = fonts_.mono;
    ui_ctx_.font_mono_bold = fonts_.mono_bold;

    const WorkbenchRects rects = compute_workbench_rects(layout_, logical_w, logical_h, dpi_scale);
    if (!same_rect(rects.safe_viewport, last_safe_viewport_)) {
        last_safe_viewport_ = rects.safe_viewport;
        external_dirty_ = true;
    }

    const bool inspector_visible = layout_.right_open && (rects.right_drawer.w > 0.0f) && (active_right_tab_ == 0);
    if (!inspector_visible || !ImGui::IsAnyItemActive()) {
        release_ui_held_buttons();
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
    draw_viewport_overlays(rects.viewport, rects.safe_viewport, frame, io);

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

    // 3b. Floating Live VGA Monitor (J10)
    if (vga_.open) {
        draw_vga_monitor(rects.safe_viewport, logical_w, logical_h);
    }

    // 4. Floating Studio Top Bar
    draw_top_bar(rects.top_bar);

    // 5. Command Palette modal (Ctrl+K)
    if (palette_open_) {
        draw_command_palette(logical_w, logical_h);
    }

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

SceneInput Bench3dApp::build_scene_input() const noexcept {
    SceneInput in{};
    in.show_pin_overlays = show_pin_overlays_;
    in.probed_pmod_mask = compute_probed_pmod_mask();
    in.cross_highlight_net = hovered_analyzer_net_;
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
        return in;
    }
    in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
    if (!has_snapshot_) {
        return in;
    }
    in.switches_val = static_cast<uint8_t>(snapshot_.signals[16].bits & 0xFFu);
    in.switches_x = static_cast<uint8_t>(snapshot_.signals[16].x & 0xFFu);
    in.switches_z = static_cast<uint8_t>(snapshot_.signals[16].z & 0xFFu);
    in.buttons_val = static_cast<uint16_t>(controls_.buttons & 0x1Fu);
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
    return in;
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
