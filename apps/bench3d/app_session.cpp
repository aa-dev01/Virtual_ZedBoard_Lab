#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/scope_truth.hpp"
#include "bench/3d/board_model.hpp"
#include "trace/analyzer.hpp"

#include "imgui_internal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

bool Bench3dApp::tick(float dt_s) {
    const auto now = monotonic_ns();
    bool changed = false;

    if (tick_project()) {
        changed = true;
    }

    // Once the loop has gone idle, repaint once so a numeric fps readout never lingers
    // stale on screen; that frame follows an idle gap and reads "on demand".
    if (render_rate_shows_fps_ && last_render_ns_ != 0u && now - last_render_ns_ >= 250'000'000ULL) {
        render_rate_shows_fps_ = false;
        external_dirty_ = true;
        changed = true;
    }

    // Momentary panel holds survive while the Hardware Deck or the Inspector Board tab is
    // visible; Shift+Click latches are never released here.
    const bool deck_visible = layout_.deck_open && last_deck_h_ > 0.0f;
    const bool inspector_board_visible = layout_.right_open && active_right_tab_ == 0;
    if (!deck_visible && !inspector_board_visible) {
        release_ui_held_buttons();
    }

    if (toast_remaining_s_ > 0.0f && !palette_open_) {
        toast_remaining_s_ = std::max(0.0f, toast_remaining_s_ - dt_s);
        changed = true;
    }
    // Clock heartbeat flash (slow motion) and the 180 ms 3D-click ring pulse.
    if (slow_pulse_t_ > 0.0f) {
        slow_pulse_t_ = std::max(0.0f, slow_pulse_t_ - dt_s / 0.14f);
        changed = true;
    }
    if (click_pulse_t_ > 0.0f) {
        click_pulse_t_ = std::max(0.0f, click_pulse_t_ - dt_s);
        if (click_pulse_t_ <= 0.0f) {
            click_pulse_ = HighlightTarget{};
        }
        changed = true;
    }

    if (!opts_.deterministic) {
        if (step_oled_phosphor_and_mark_dirty(dt_s)) {
            changed = true;
        }
    }

    if (opts_.demo_mode) {
        if (tick_slow_motion(dt_s)) {
            changed = true;
        }
        bool update_demo_vga = !vga_.has_frame ||
            (!opts_.deterministic && vga_.info.sim_time_ps != demo_time_ps_);
        if (demo_running_ && !opts_.deterministic) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            const uint64_t next_time_ps = demo_time_ps_ + static_cast<uint64_t>(std::max(1.0f, dt_s * 1e9f));
            const uint64_t next_step = next_time_ps / 1'000'000ULL;
            if (next_step > prev_step) {
                constexpr uint64_t kMaxStepsPerTick = 64ULL;
                const uint64_t first_step = (next_step - prev_step > kMaxStepsPerTick)
                    ? (next_step - kMaxStepsPerTick + 1ULL)
                    : (prev_step + 1ULL);
                for (uint64_t step = first_step; step <= next_step; ++step) {
                    demo_time_ps_ = step * 1'000'000ULL;
                    emit_demo_spi_pmod_events();
                }
            }
            demo_time_ps_ = next_time_ps;
            if (pmod_cards_.ssd_port >= 0) {
                demo_ssd_accum_s_ += dt_s;
                if (demo_ssd_accum_s_ >= 0.5f) {
                    const uint32_t inc = static_cast<uint32_t>(demo_ssd_accum_s_ / 0.5f);
                    demo_ssd_value_ = static_cast<uint8_t>(demo_ssd_value_ + inc);
                    demo_ssd_accum_s_ = std::fmod(demo_ssd_accum_s_, 0.5f);
                }
            }
            update_demo_vga = true;
            changed = true;
        }
        if (update_demo_vga) {
            fill_demo_vga_smpte(opts_.deterministic ? 0ULL : demo_time_ps_);
            changed = true;
        }
        if (!workspace_preloaded_ && !opts_.workspace_preload.empty()) {
            workspace_preloaded_ = true;
            if (!apply_workspace_file(opts_.workspace_preload, true)) {
                workspace_preload_failed_ = true;
            }
            changed = true;
        }
        return changed;
    }

    if (!client_ && !connecting_.valid() && now >= retry_connect_ns_) {
        const auto path = opts_.socket_path;
        connecting_ = std::async(std::launch::async, [path]() {
            std::string reason;
            if (!verify_trusted_socket_path(path, reason)) {
                throw ipc::Error("untrusted or missing socket: " + reason);
            }
            return std::make_unique<VerifiedControlClient>(path);
        });
    }
    if (connecting_.valid() && connecting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            client_ = connecting_.get();
            reset_session_state();
            status_message_ = "Connected; awaiting settled worker snapshot";
            status_is_error_ = false;
            changed = true;
        } catch (const std::exception& e) {
            user_restart_in_flight_ = false;
            slow_resume_after_restart_ = false;
            reset_session_state();
            status_message_ = e.what();
            status_is_error_ = true;
            retry_connect_ns_ = now + 500'000'000ULL;
            changed = true;
        }
    }

    if (client_) {
        try {
            Snapshot next{};
            if (client_->snapshot(next)) {
                if (next.state != State::running) {
                    throughput_ = 0.0;
                } else if (has_snapshot_ &&
                           snapshot_.state == State::running &&
                           next.generation == snapshot_.generation &&
                           next.wall_ns > snapshot_.wall_ns &&
                           next.cycles >= snapshot_.cycles) {
                    const double dt_wall_s = static_cast<double>(next.wall_ns - snapshot_.wall_ns) * 1e-9;
                    const double inst_hz = static_cast<double>(next.cycles - snapshot_.cycles) / dt_wall_s;
                    constexpr double kEmaTauS = 0.25;
                    const double alpha = 1.0 - std::exp(-dt_wall_s / kEmaTauS);
                    if (throughput_ <= 0.0) {
                        throughput_ = inst_hz;
                    } else {
                        throughput_ += alpha * (inst_hz - throughput_);
                    }
                } else if (has_snapshot_ &&
                           (next.generation != snapshot_.generation || next.cycles < snapshot_.cycles)) {
                    throughput_ = 0.0;
                }
                if (has_snapshot_ && next.generation != analyzer_events_generation_ &&
                    analyzer_events_generation_ != 0u) {
                    // A new worker generation restarts the event ring: neither the old history
                    // nor the old ordinal may be reused (its first events would be skipped).
                    analyzer_events_.clear();
                    analyzer_read_cursor_.reset();
                    frozen_trigger_ps_.reset();
                }
                analyzer_events_generation_ = next.generation;
                snapshot_ = next;
                has_snapshot_ = true;
                changed = true;
                if (user_restart_in_flight_ && live() &&
                    (!restart_had_snapshot_ || snapshot_.generation != restart_origin_generation_)) {
                    if (slow_resume_after_restart_ && snapshot_.mode == 0u && slow_clock_.active() &&
                        board_power_on_) {
                        slow_running_ = true;
                        slow_clock_.reset();
                    }
                    slow_resume_after_restart_ = false;
                    user_restart_in_flight_ = false;
                    restart_had_snapshot_ = false;
                    restart_origin_generation_ = 0ULL;
                }
                if (controls_.queue.empty()) {
                    controls_.switches = static_cast<uint32_t>(next.signals[16].bits);
                    controls_.buttons = static_cast<uint32_t>(next.signals[17].bits);
                    // Marker baseline: the inputs the worker has actually committed.
                    committed_switches_ = static_cast<uint8_t>(next.signals[16].bits & 0xFFu);
                    committed_buttons_ = static_cast<uint8_t>(next.signals[17].bits & 0x1Fu);
                }
                if (live() && !user_restart_in_flight_) {
                    // Power-on hand-off: re-apply the physical switches and the saved run intent
                    // once the restarted generation is ready. A full queue keeps the flags armed
                    // for the next poll.
                    if (power_on_pending_switches_.has_value()) {
                        if (!board_power_on_ ||
                            static_cast<uint32_t>(*power_on_pending_switches_) == controls_.switches ||
                            controls_.inputs(*power_on_pending_switches_, controls_.buttons)) {
                            power_on_pending_switches_.reset();
                        }
                    }
                    if (power_on_pending_resume_ && !power_on_pending_switches_.has_value()) {
                        if (!board_power_on_ || slow_clock_.active() || controls_.command(Op::resume)) {
                            power_on_pending_resume_ = false;
                        }
                    }
                }
                if (!opts_.workspace_preload.empty() && !workspace_preloaded_ && live()) {
                    workspace_preloaded_ = true;
                    if (!apply_workspace_file(opts_.workspace_preload, true)) {
                        workspace_preload_failed_ = true;
                    }
                    changed = true;
                }
            }
            for (const auto& reply : client_->receive()) {
                changed = true;
                if (reply.kind == Kind::session_lost) {
                    throw ipc::Error("worker session lost; pending actions discarded");
                }
                if (controls_.queue.empty() || reply.request_id != controls_.queue.front().message.request_id) {
                    continue;
                }
                auto& action = controls_.queue.front();
                if (reply.kind == Kind::completed) {
                    if (action.complete) {
                        continue;
                    }
                    if (reply.status == again) {
                        if (preload_req_ids_.erase(reply.request_id) > 0u) {
                            front_retry_from_preload_ = true;
                        }
                        if (action.message.op == ipc::kOpPmodAclSet || action.message.op == ipc::kOpPmodSsdSet) {
                            (void)pmod_card_tracker_.on_reply(
                                false,
                                true,
                                pending_pmod_cards_sync_,
                                pending_pmod_ssd_sync_ || pending_pmod_ssd_pre_detach_);
                        }
                        if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                            pending_arm_req_id_.reset();
                            pending_arm_retrying_ = true;
                        }
                        action.sent = false;
                        action.message.request_id = 0;
                        retry_send_ns_ = now + 10'000'000ULL;
                        status_message_ = "Worker queue full: pending command retained";
                        status_is_error_ = false;
                    } else if (reply.status) {
                        const bool is_preload_action = preload_req_ids_.contains(reply.request_id);
                        if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                            pending_arm_req_id_.reset();
                            pending_arm_retrying_ = false;
                            pending_arm_deferred_ = false;
                            pending_configure_only_ = false;
                        }
                        bool cancelled_deferred_shock = false;
                        if (action.message.op == ipc::kOpPmodAclSet || action.message.op == ipc::kOpPmodSsdSet) {
                            const PmodCardTrackedState vis_fallback =
                                pmod_card_visual_fallback(has_visual_state_, visual_state_);
                            const PmodCardRejectionResult decision = pmod_card_tracker_.on_reply(
                                false,
                                false,
                                pending_pmod_cards_sync_,
                                pending_pmod_ssd_sync_ || pending_pmod_ssd_pre_detach_,
                                vis_fallback);
                            if (decision.should_rollback) {
                                apply_pmod_rollback(
                                    decision.restore_state,
                                    decision.rollback_acl_oled,
                                    decision.rollback_ssd,
                                    cancelled_deferred_shock);
                            }
                            if (decision.resync_acl_oled) {
                                pending_pmod_cards_sync_ = true;
                            }
                            if (decision.resync_ssd) {
                                pending_pmod_ssd_sync_ = true;
                            }
                        }
                        ++controls_.rejected;
                        if (action.message.op == Op::restart) {
                            slow_resume_after_restart_ = false;
                            user_restart_in_flight_ = false;
                            restart_had_snapshot_ = false;
                            restart_origin_generation_ = 0ULL;
                        }
                        status_message_ = "Command rejected: " + std::to_string(reply.status) + " " + reply.diagnostic;
                        status_is_error_ = true;
                        if (is_preload_action) {
                            workspace_preload_failed_ = true;
                            workspace_status_ = "Preload error: " + status_message_;
                        }
                        show_toast(
                            cancelled_deferred_shock
                                ? (status_message_ + "; Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed")
                                : status_message_,
                            true);
                        pop_front_control_action();
                    } else {
                        if (action.message.op == ipc::kOpPmodAclSet || action.message.op == ipc::kOpPmodSsdSet) {
                            const PmodCardTrackedState vis_fallback =
                                pmod_card_visual_fallback(has_visual_state_, visual_state_);
                            const PmodCardRejectionResult decision = pmod_card_tracker_.on_reply(
                                true,
                                false,
                                pending_pmod_cards_sync_,
                                pending_pmod_ssd_sync_ || pending_pmod_ssd_pre_detach_,
                                vis_fallback);
                            if (decision.acked_acl_oled_detached &&
                                acl_oled_explicit_detach_intent_ &&
                                decision.acked_acl_oled_rev >= acl_oled_explicit_detach_rev_ &&
                                !pending_pmod_cards_sync_) {
                                acl_oled_explicit_detach_intent_ = false;
                                acl_oled_explicit_detach_rev_ = 0u;
                            }
                            if (decision.acked_ssd_detached &&
                                ssd_explicit_detach_intent_ &&
                                decision.acked_ssd_rev >= ssd_explicit_detach_rev_ &&
                                !pending_pmod_ssd_sync_ &&
                                !pending_pmod_ssd_pre_detach_) {
                                ssd_explicit_detach_intent_ = false;
                                ssd_explicit_detach_rev_ = 0u;
                            }
                            if (decision.acked_ssd &&
                                !decision.more_ssd_queued &&
                                !pending_pmod_ssd_sync_ &&
                                !pending_pmod_ssd_pre_detach_ &&
                                pmod_card_tracker_.last_accepted_state().has_value()) {
                                const PmodCardTrackedState& acc = *pmod_card_tracker_.last_accepted_state();
                                if (pmod_cards_.ssd_port != acc.ssd_port ||
                                    pmod_cards_.ssd_dual_port != acc.ssd_dual_port) {
                                    pmod_cards_.ssd_port = acc.ssd_port;
                                    pmod_cards_.ssd_dual_port = acc.ssd_dual_port;
                                    prune_stale_card_selection();
                                    external_dirty_ = true;
                                }
                            }
                            if (decision.should_rollback) {
                                bool cancelled_deferred_shock = false;
                                apply_pmod_rollback(
                                    decision.restore_state,
                                    decision.rollback_acl_oled,
                                    decision.rollback_ssd,
                                    cancelled_deferred_shock);
                                if (cancelled_deferred_shock) {
                                    show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
                                }
                            }
                        }
                        const bool configure_ack =
                            pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_;
                        // Configure is the single arming transaction: the worker arms any
                        // non-Off trigger itself, so no Arm follows the ack (an extra Arm would
                        // wipe a trigger hit that landed before the ack was processed).
                        if (configure_ack) {
                            pending_configure_only_ = false;
                            pending_arm_req_id_.reset();
                            pending_arm_retrying_ = false;
                        }
                        action.complete = true;
                        if (action.message.op == Op::advance) {
                            slow_pulse_t_ = 1.0f;
                        }
                        if (action.message.op == Op::analyzer_configure ||
                            action.message.op == Op::analyzer_control) {
                            // The worker published status while applying this
                            // command, before acknowledging it: distrust the
                            // cached status until the next poll completes.
                            analyzer_status_fence_.on_command_acked();
                        }
                        action.boundary = reply.boundary;
                        action.snapshot_serial = reply.value;
                        if (action.message.op == Op::inputs) {
                            // Cause-and-effect markers: stamp the committed input edges at the
                            // simulation time the worker applied them.
                            const auto sw = static_cast<uint8_t>(action.message.value & 0xFFu);
                            const auto bt = static_cast<uint8_t>(action.message.extra & 0x1Fu);
                            if (committed_switches_.has_value() && committed_buttons_.has_value()) {
                                stamp_input_markers(reply.time_ps, *committed_switches_, sw, *committed_buttons_, bt);
                            }
                            committed_switches_ = sw;
                            committed_buttons_ = bt;
                        }
                        status_message_ = "Confirmed cmd " + std::to_string(reply.command_id) +
                                          " @ " + std::to_string(reply.time_ps) + " ps";
                        status_is_error_ = false;
                        if (action.message.op == Op::fault_inject) {
                            const FaultConfig fcfg = unpack_fault_inject(action.message);
                            if (const PmodPinMeta* meta = find_pmod_pin_meta(fcfg.net_id)) {
                                show_toast(std::string("Injected ") + std::string(fault_kind_name(fcfg.kind)) + " on " + meta->name);
                            }
                        } else if (action.message.op == Op::fault_clear) {
                            const uint32_t fnid = unpack_fault_clear(action.message);
                            if (const PmodPinMeta* meta = find_pmod_pin_meta(fnid)) {
                                show_toast(std::string("Cleared fault on ") + meta->name);
                            }
                        }
                        if (has_snapshot_ &&
                            snapshot_.boundary >= action.boundary &&
                            snapshot_.serial >= action.snapshot_serial) {
                            pop_front_control_action();
                        }
                    }
                }
            }
            if (has_snapshot_) {
                AnalyzerStatus next_analyzer_status{};
                const bool polled_new_status = latest_analyzer_status(client_->region(), next_analyzer_status);
                if (polled_new_status) {
                    analyzer_status_ = next_analyzer_status;
                    const bool pause_trig = analyzer_status_.pause_triggered != 0u;
                    if (pause_trig && !prev_pause_triggered_ && slow_clock_.active() && slow_running_) {
                        slow_running_ = false;
                        slow_clock_.reset();
                        show_toast("Paused on analyzer trigger");
                    }
                    prev_pause_triggered_ = pause_trig;
                    changed = true;
                }
                analyzer_status_fence_.on_status_polled();
                if (pending_probe_mask_sync_ &&
                    probe_mask_sync_decision() == ProbeMaskSyncAction::clear) {
                    pending_probe_mask_sync_ = false;
                }
                if (!analyzer_paused_) {
                    const bool had_events = !analyzer_events_.empty();
                    // Incremental: only the newly published events are read each frame, and the
                    // history keeps the worker's full retained ring so a completed capture never
                    // drops its own triggering event.
                    read_analyzer_events_since(client_->region(), analyzer_read_cursor_, analyzer_events_);
                    if (!had_events && !analyzer_events_.empty() && !pending_view_range_.has_value()) {
                        fit_waveform_requested_ = true;
                        changed = true;
                    }
                    frozen_trigger_ps_ = analyzer_status_.trigger_hit
                        ? std::make_optional(analyzer_status_.trigger_time_ps)
                        : std::nullopt;
                }
            }
            if (tick_slow_motion(dt_s)) {
                changed = true;
            }
            if (!controls_.queue.empty()) {
                auto& action = controls_.queue.front();
                if (action.complete && has_snapshot_ &&
                    snapshot_.boundary >= action.boundary &&
                    snapshot_.serial >= action.snapshot_serial) {
                    pop_front_control_action();
                    changed = true;
                } else if (!action.sent && now >= retry_send_ns_) {
                    if (!action.message.request_id) {
                        action.message.request_id = next_req_id_++;
                    }
                    if (front_retry_from_preload_) {
                        preload_req_ids_.insert(action.message.request_id);
                        front_retry_from_preload_ = false;
                    }
                    if (pending_arm_retrying_ && action.message.op == Op::analyzer_configure) {
                        pending_arm_req_id_ = action.message.request_id;
                        pending_arm_retrying_ = false;
                    }
                    action.sent = client_->send(action.message);
                    if (!action.sent) {
                        retry_send_ns_ = now + 10'000'000ULL;
                    }
                    changed = true;
                }
            }
            if (trigger_reconfig_rearm_ && live() && !has_pending_analyzer_command()) {
                // The earlier Disarm -> Configure -> Arm settled: apply any edit made meanwhile.
                if (!trigger_reconfig_dirty_) {
                    trigger_reconfig_rearm_ = false;
                } else if (queue_trigger_reconfigure()) {
                    trigger_reconfig_dirty_ = false;
                    changed = true;
                }
            }
            if (!opts_.demo_mode && live() && pending_probe_mask_sync_ &&
                !pending_arm_req_id_.has_value() &&
                analyzer_status_.status_seq > 0u &&
                !analyzer_is_capturing_or_armed() &&
                !has_pending_analyzer_command() &&
                controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                if (send_probe_mask_configure()) {
                    changed = true;
                }
            }
            if (!opts_.demo_mode && live()) {
                for (int step_idx = 0; step_idx < 3; ++step_idx) {
                    if (controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) >
                        bench::Controls::capacity) {
                        break;
                    }
                    const PmodCardFlushStep step = next_pmod_card_flush_step(
                        pending_pmod_cards_sync_,
                        pending_pmod_ssd_sync_,
                        pending_pmod_ssd_pre_detach_,
                        pmod_cards_.ssd_port);
                    if (step == PmodCardFlushStep::none) {
                        break;
                    }
                    if (step == PmodCardFlushStep::ssd_pre_detach) {
                        if (!enqueue_pmod_ssd_detach()) {
                            break;
                        }
                        if (pending_pmod_ssd_pre_detach_from_preload_ && !controls_.queue.empty()) {
                            mark_action_from_preload(controls_.queue.back());
                        }
                        pending_pmod_ssd_pre_detach_ = false;
                        pending_pmod_ssd_pre_detach_from_preload_ = false;
                        changed = true;
                    } else if (step == PmodCardFlushStep::ssd_detach ||
                               step == PmodCardFlushStep::ssd_attach) {
                        if (!send_pmod_ssd_command()) {
                            break;
                        }
                        if (pending_pmod_ssd_from_preload_ && !controls_.queue.empty()) {
                            mark_action_from_preload(controls_.queue.back());
                        }
                        pending_pmod_ssd_from_preload_ = false;
                        changed = true;
                    } else if (step == PmodCardFlushStep::acl_oled) {
                        if (!send_pmod_cards_command()) {
                            break;
                        }
                        if (pending_pmod_cards_from_preload_ && !controls_.queue.empty()) {
                            mark_action_from_preload(controls_.queue.back());
                        }
                        pending_pmod_cards_from_preload_ = false;
                        changed = true;
                    }
                }
            }
            if (!opts_.demo_mode && live() && pending_pmod_acl_shock_ &&
                (pending_pmod_acl_shock_port_ < 0 ||
                 pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
                pending_pmod_acl_shock_ = false;
                pending_pmod_acl_shock_port_ = -1;
                show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
                changed = true;
            }
            if (!opts_.demo_mode && live() && pending_pmod_acl_shock_ && pmod_cards_.acl_free_fall) {
                pending_pmod_acl_shock_ = false;
                pending_pmod_acl_shock_port_ = -1;
                show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 Free-Fall is enabled", true);
                changed = true;
            }
            if (!opts_.demo_mode && live() && !pending_pmod_cards_sync_ &&
                pending_pmod_acl_shock_ && pmod_cards_.acl_port >= 0 &&
                pmod_cards_.acl_port == pending_pmod_acl_shock_port_ &&
                controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                if (enqueue_pmod_cards_command(true, pending_pmod_acl_shock_mg_, pending_pmod_acl_shock_dur_ms_)) {
                    pending_pmod_acl_shock_ = false;
                    pending_pmod_acl_shock_port_ = -1;
                    changed = true;
                }
            }
            if (!live()) {
                const bool had_visual = has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_ || has_live_pmod_ssd_;
                visual_state_ = ipc::BoardVisualState{};
                has_visual_state_ = false;
                last_visual_epoch_ = 0u;
                visual_expired_ = false;
                has_visual_v11_baseline_ = false;
                last_v11_time_ps_ = 0u;
                last_v11_cycles_ = 0u;
                last_v11_leds_ = 0u;
                v11_advance_without_visual_since_.reset();
                visual_attach_wait_since_.reset();
                clear_live_oled();
                clear_live_pmod_cards();
                pending_pmod_acl_shock_ = false;
                pending_pmod_acl_shock_port_ = -1;
                if (had_visual) {
                    changed = true;
                }
            } else if (client_->visual_attached()) {
                const auto steady_now = SteadyClock::now();
                if (!visual_attach_wait_since_.has_value()) {
                    visual_attach_wait_since_ = steady_now;
                }
                const uint64_t cur_v11_leds = snapshot_.signals[18].bits & 0xFFu;
                const bool v11_progressed = has_visual_v11_baseline_ &&
                    (snapshot_.time_ps != last_v11_time_ps_ ||
                     snapshot_.cycles != last_v11_cycles_ ||
                     cur_v11_leds != last_v11_leds_);

                const bool sim_paused = (snapshot_.state == static_cast<uint32_t>(ipc::State::paused));
                auto handle_stalled_visual = [&]() {
                    if (!has_visual_state_) {
                        return;
                    }
                    if (sim_paused) {
                        v11_advance_without_visual_since_.reset();
                        return;
                    }
                    if (v11_progressed) {
                        if (!v11_advance_without_visual_since_.has_value()) {
                            v11_advance_without_visual_since_ = steady_now;
                        } else if ((steady_now - *v11_advance_without_visual_since_) >= kVisualStaleTimeout) {
                            visual_state_ = ipc::BoardVisualState{};
                            has_visual_state_ = false;
                            visual_expired_ = true;
                            v11_advance_without_visual_since_.reset();
                            clear_live_oled();
                            clear_live_pmod_cards();
                            changed = true;
                        }
                    }
                };

                ipc::BoardVisualState next_vis{};
                if (client_->read_visual(next_vis)) {
                    const bool valid = (next_vis.flags & ipc::kVisualFlagValid) != 0u;
                    const bool fresh_epoch = (next_vis.epoch != last_visual_epoch_);
                    if (!valid) {
                        if (has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_ || has_live_pmod_ssd_ || fresh_epoch) {
                            visual_state_ = ipc::BoardVisualState{};
                            has_visual_state_ = false;
                            last_visual_epoch_ = next_vis.epoch;
                            v11_advance_without_visual_since_.reset();
                            clear_live_oled();
                            clear_live_pmod_cards();
                            changed = true;
                        }
                    } else if (fresh_epoch) {
                        visual_state_ = next_vis;
                        last_visual_epoch_ = next_vis.epoch;
                        has_visual_state_ = true;
                        visual_expired_ = false;
                        v11_advance_without_visual_since_.reset();
                        changed = true;
                        if ((next_vis.flags & ipc::kVisualFlagOled0Valid) != 0u) {
                            const auto& ov = next_vis.oled[0];
                            if (!oled_live_uploaded_ || ov.frame_seq != last_oled_frame_seq_) {
                                oled_.vdd_on = true;
                                oled_.vbat_on = true;
                                oled_.display_on = (ov.display_on != 0u);
                                oled_.inverted = (ov.inverted != 0u);
                                oled_.entire_on = (ov.entire_on != 0u);
                                oled_.contrast = ov.contrast;
                                oled_.start_line = 0u;
                                oled_.com_scan_desc = 0u;
                                oled_.display_offset = 0u;
                                oled_.seg_remap = 0u;
                                oled_.frame_seq = ov.frame_seq;
                                oled_.gddram = ov.gddram;
                                if (opts_.deterministic || !oled_live_uploaded_) {
                                    oled_.phosphor.fill(0.0f);
                                    oled_.step_phosphor(1.0f);
                                } else {
                                    oled_.step_phosphor(dt_s);
                                }
                                last_oled_frame_seq_ = ov.frame_seq;
                                oled_live_uploaded_ = true;
                                oled_dirty_ = true;
                                changed = true;
                            }
                        } else if (oled_live_uploaded_) {
                            clear_live_oled();
                            changed = true;
                        }

                        if ((next_vis.flags & ipc::kVisualFlagOled1Valid) != 0u) {
                            const auto& ov1 = next_vis.oled[1];
                            if (!has_live_pmod_oled_ ||
                                ov1.frame_seq != last_pmod_oled_frame_seq_ ||
                                ov1.display_on != live_pmod_oled_.display_on ||
                                ov1.inverted != live_pmod_oled_.inverted ||
                                ov1.entire_on != live_pmod_oled_.entire_on ||
                                ov1.contrast != live_pmod_oled_.contrast ||
                                ov1.gddram != live_pmod_oled_.gddram) {
                                live_pmod_oled_ = ov1;
                                last_pmod_oled_frame_seq_ = ov1.frame_seq;
                                has_live_pmod_oled_ = true;
                                renderer_.upload_pmod_oled_gddram(live_pmod_oled_.gddram.data());
                                pmod_oled_tex_dirty_ = false;
                                changed = true;
                            }
                        } else if (has_live_pmod_oled_) {
                            live_pmod_oled_ = ipc::OledVisualFrame{};
                            last_pmod_oled_frame_seq_ = 0u;
                            has_live_pmod_oled_ = false;
                            renderer_.upload_pmod_oled_gddram(nullptr);
                            pmod_oled_tex_dirty_ = false;
                            changed = true;
                        }

                        // Always mirror both card port assignments from valid IPC v12 visual packets
                        // regardless of kVisualFlagPmodAclValid (e.g., OLED-only attach).
                        live_pmod_acl_port_ = next_vis.pmod_acl.acl_port;
                        live_pmod_oled_port_ = next_vis.pmod_acl.oled_port;
                        if ((next_vis.flags & ipc::kVisualFlagPmodAclValid) != 0u) {
                            live_pmod_acl_ = next_vis.pmod_acl;
                            has_live_pmod_acl_ = true;
                            // Never overwrite pmod_cards_.acl_pitch_deg/roll_deg while dragging_acl_card_ is active!
                            changed = true;
                        } else {
                            const bool had_acl = has_live_pmod_acl_;
                            live_pmod_acl_ = ipc::PmodAclVisualState{};
                            live_pmod_acl_.acl_port = live_pmod_acl_port_;
                            live_pmod_acl_.oled_port = live_pmod_oled_port_;
                            has_live_pmod_acl_ = false;
                            if (had_acl) {
                                changed = true;
                            }
                        }

                        if ((next_vis.flags & ipc::kVisualFlagPmodSsdValid) != 0u) {
                            live_pmod_ssd_ = next_vis.pmod_ssd;
                            has_live_pmod_ssd_ = true;
                            changed = true;
                        } else if (has_live_pmod_ssd_) {
                            live_pmod_ssd_ = ipc::PmodSsdVisualState{};
                            has_live_pmod_ssd_ = false;
                            changed = true;
                        }
                    } else {
                        handle_stalled_visual();
                    }
                } else {
                    handle_stalled_visual();
                }

                has_visual_v11_baseline_ = true;
                last_v11_time_ps_ = snapshot_.time_ps;
                last_v11_cycles_ = snapshot_.cycles;
                last_v11_leds_ = cur_v11_leds;
            }
            {
                const uint64_t prev_vga_epoch = vga_.last_epoch;
                const uint32_t prev_vga_signal = vga_.signal;
                const uint32_t prev_vga_source = vga_.source;
                poll_vga(now);
                if (vga_.last_epoch != prev_vga_epoch ||
                    vga_.signal != prev_vga_signal ||
                    vga_.source != prev_vga_source) {
                    changed = true;
                }
            }
        } catch (const std::exception& e) {
            controls_.lost += controls_.queue.size();
            if (client_) {
                client_->close();
            }
            reset_session_state();
            status_message_ = std::string(e.what()) + "; pending actions discarded";
            status_is_error_ = true;
            client_.reset();
            retry_connect_ns_ = now + 100'000'000ULL;
            changed = true;
        }
    }
    return changed;
}

void Bench3dApp::set_theme(ThemeId next) {
    if (active_theme_ != next) {
        active_theme_ = next;
        theme_dirty_ = true;
        external_dirty_ = true;
        settings_.theme = next;
        save_studio_settings();
    }
}

void Bench3dApp::set_lighting_rig(LightingRig next) {
    if (active_rig_ != next) {
        active_rig_ = next;
        renderer_.set_backdrop_theme(active_theme_, active_rig_);
        external_dirty_ = true;
        settings_.rig = next;
        save_studio_settings();
    }
}

void Bench3dApp::release_ui_held_buttons() {
    for (unsigned bit = 0u; bit < ui_btn_held_.size(); ++bit) {
        set_ui_button_hold(bit, false);
    }
}

bool Bench3dApp::ui_button_engaged(unsigned bit) const noexcept {
    return bit < ui_btn_held_.size() && (ui_btn_held_[bit] || ui_btn_latched_[bit]);
}

void Bench3dApp::set_ui_button_hold(unsigned bit, bool held) {
    if (bit >= ui_btn_held_.size() || ui_btn_held_[bit] == held) {
        return;
    }
    const bool before = ui_button_engaged(bit);
    ui_btn_held_[bit] = held;
    const bool after = ui_button_engaged(bit);
    if (before != after) {
        press_button(bit, after, ButtonSource::Panel);
    }
}

void Bench3dApp::set_ui_button_latch(unsigned bit, bool latched) {
    if (bit >= ui_btn_latched_.size() || ui_btn_latched_[bit] == latched) {
        return;
    }
    const bool before = ui_button_engaged(bit);
    ui_btn_latched_[bit] = latched;
    const bool after = ui_button_engaged(bit);
    if (before != after) {
        press_button(bit, after, ButtonSource::Panel);
    }
    external_dirty_ = true;
}

void Bench3dApp::unlatch_all_buttons() {
    for (unsigned bit = 0u; bit < ui_btn_latched_.size(); ++bit) {
        set_ui_button_latch(bit, false);
    }
}

void Bench3dApp::apply_panel_button_holds() {
    for (unsigned bit = 0u; bit < panel_hold_req_.size(); ++bit) {
        set_ui_button_hold(bit, panel_hold_req_[bit]);
        panel_hold_req_[bit] = false;
    }
    if (latch_consumed_item_ != 0u && ImGui::GetActiveID() != latch_consumed_item_) {
        latch_consumed_item_ = 0u;
    }
}

void Bench3dApp::clear_live_oled() noexcept {
    if (oled_live_uploaded_) {
        oled_.clear();
        oled_.phosphor.fill(0.0f);
        oled_.display_on = false;
        oled_live_uploaded_ = false;
        oled_dirty_ = true;
    }
    last_oled_frame_seq_ = 0u;
}

void Bench3dApp::clear_live_pmod_cards() noexcept {
    live_pmod_acl_ = ipc::PmodAclVisualState{};
    live_pmod_acl_port_ = ipc::kPmodPortDetached;
    live_pmod_oled_port_ = ipc::kPmodPortDetached;
    has_live_pmod_acl_ = false;
    live_pmod_ssd_ = ipc::PmodSsdVisualState{};
    has_live_pmod_ssd_ = false;
    if (has_live_pmod_oled_) {
        live_pmod_oled_ = ipc::OledVisualFrame{};
        has_live_pmod_oled_ = false;
        pmod_oled_tex_dirty_ = true;
    }
    last_pmod_oled_frame_seq_ = 0u;
}

bool Bench3dApp::has_pending_pmod_cards_command() const noexcept {
    for (const auto& act : controls_.queue) {
        if (act.message.op == ipc::kOpPmodAclSet || act.message.op == ipc::kOpPmodSsdSet) {
            return true;
        }
    }
    return false;
}

void Bench3dApp::pop_front_control_action() noexcept {
    if (controls_.queue.empty()) {
        return;
    }
    const uint64_t req_id = controls_.queue.front().message.request_id;
    if (req_id != 0u) {
        preload_req_ids_.erase(req_id);
    }
    controls_.queue.pop_front();
}

void Bench3dApp::mark_action_from_preload(bench::Action& act) {
    if (!act.message.request_id) {
        act.message.request_id = next_req_id_++;
    }
    preload_req_ids_.insert(act.message.request_id);
}

void Bench3dApp::mark_pmod_cards_edited(PmodCardCmdScope scope) noexcept {
    (void)pmod_card_tracker_.mark_edited(scope);
}

bool Bench3dApp::is_card_hit_valid(const PickHit& hit) const noexcept {
    if (hit.kind != PickHit::Kind::PmodCard) {
        return true;
    }
    if (hit.card_part_id == kPmodCardPartIdOled) {
        return pmod_cards_.oled_port >= 0 &&
               hit.card_port == pmod_cards_.oled_port;
    }
    if (hit.card_part_id == kPmodCardPartIdAcl) {
        return pmod_cards_.acl_port >= 0 &&
               hit.card_port == pmod_cards_.acl_port;
    }
    if (hit.card_part_id == kPmodCardPartIdSsd) {
        return pmod_cards_.ssd_port >= 0 &&
               hit.card_port == pmod_cards_.ssd_port;
    }
    return false;
}

bool Bench3dApp::has_matching_live_pmod_acl(int expected_port) const noexcept {
    return !opts_.demo_mode &&
           live() &&
           expected_port >= 0 &&
           expected_port <= 3 &&
           has_live_pmod_acl_ &&
           live_pmod_acl_port_ == static_cast<uint8_t>(expected_port) &&
           live_pmod_acl_.acl_port == static_cast<uint8_t>(expected_port);
}

void Bench3dApp::prune_stale_card_selection() noexcept {
    if (const auto& sel = scene_.selected(); sel.has_value() && !is_card_hit_valid(*sel)) {
        scene_.set_selected(std::nullopt);
    }
    if (const auto& hov = scene_.hovered(); hov.has_value() && !is_card_hit_valid(*hov)) {
        scene_.set_hovered(std::nullopt);
    }
    if (pressed_hit_.has_value() && !is_card_hit_valid(*pressed_hit_)) {
        pressed_hit_.reset();
    }
}

PmodCardTrackedState Bench3dApp::current_tracked_pmod_state() const noexcept {
    return normalize_pmod_card_state(PmodCardTrackedState{
        pmod_cards_.oled_port,
        pmod_cards_.acl_port,
        pmod_cards_.acl_pitch_deg,
        pmod_cards_.acl_roll_deg,
        pmod_cards_.acl_yaw_deg,
        pmod_cards_.acl_free_fall,
        pmod_cards_.acl_vibration,
        pmod_cards_.acl_vib_amp_g,
        pmod_cards_.acl_vib_freq_hz,
        pmod_cards_.ssd_port,
        pmod_cards_.ssd_dual_port,
    });
}

void Bench3dApp::apply_tracked_pmod_state(const PmodCardTrackedState& st) noexcept {
    const PmodCardTrackedState norm = normalize_pmod_card_state(st);
    pmod_cards_.oled_port = norm.oled_port;
    pmod_cards_.acl_port = norm.acl_port;
    pmod_cards_.acl_pitch_deg = norm.acl_pitch_deg;
    pmod_cards_.acl_roll_deg = norm.acl_roll_deg;
    pmod_cards_.acl_yaw_deg = norm.acl_yaw_deg;
    pmod_cards_.acl_free_fall = norm.acl_free_fall;
    pmod_cards_.acl_vibration = norm.acl_vibration;
    pmod_cards_.acl_vib_amp_g = norm.acl_vib_amp_g;
    pmod_cards_.acl_vib_freq_hz = norm.acl_vib_freq_hz;
    pmod_cards_.ssd_port = norm.ssd_port;
    pmod_cards_.ssd_dual_port = norm.ssd_dual_port;
}

void Bench3dApp::sync_demo_acl_from_state() noexcept {
    pmod_acl_demo_.pitch_deg = std::clamp(pmod_cards_.acl_pitch_deg, -85.0f, 85.0f);
    pmod_acl_demo_.roll_deg = std::clamp(pmod_cards_.acl_roll_deg, -85.0f, 85.0f);
    pmod_acl_demo_.yaw_deg = std::clamp(pmod_cards_.acl_yaw_deg, -180.0f, 180.0f);
    pmod_acl_demo_.free_fall = pmod_cards_.acl_free_fall;
    pmod_acl_demo_.vibration_enabled = pmod_cards_.acl_vibration;
    pmod_acl_demo_.vib_amp_g = std::clamp(pmod_cards_.acl_vib_amp_g, 0.0f, 16.0f);
    pmod_acl_demo_.vib_freq_hz = std::clamp(pmod_cards_.acl_vib_freq_hz, 0.0f, 500.0f);
    pmod_acl_demo_.manual_xyz = false;
    acl_ = pmod_acl_demo_;
}

bool Bench3dApp::enqueue_pmod_cards_command(
    bool include_shock,
    uint16_t shock_mg,
    uint16_t shock_dur_ms) {
    const PmodCardTrackedState norm = normalize_pmod_card_state(current_tracked_pmod_state());
    apply_tracked_pmod_state(norm);
    if (pmod_cards_.acl_port < 0) {
        dragging_acl_card_ = false;
    }
    if (pending_pmod_acl_shock_ &&
        (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
        pending_pmod_acl_shock_ = false;
        pending_pmod_acl_shock_port_ = -1;
        if (!include_shock) {
            show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
        }
    }
    prune_stale_card_selection();

    sync_demo_acl_from_state();
    if (include_shock && opts_.demo_mode) {
        pmod_acl_demo_.trigger_shock(4u);
        acl_.trigger_shock(4u);
    }
    external_dirty_ = true;

    if (opts_.demo_mode) {
        if (pmod_cards_.oled_port >= 0) {
            pmod_oled_tex_dirty_ = true;
        }
        return true;
    }

    if (!live()) {
        return false;
    }
    if (include_shock && pmod_cards_.acl_free_fall) {
        return false;
    }

    ipc::PmodAclCommand cmd{};
    cmd.version = ipc::kPmodAclCmdVersion;
    cmd.flags = 0u;
    if (pmod_cards_.acl_free_fall) {
        cmd.flags |= ipc::kPmodAclCmdFreeFall;
    }
    if (pmod_cards_.acl_vibration) {
        cmd.flags |= ipc::kPmodAclCmdVibration;
    }
    if (include_shock) {
        cmd.flags |= ipc::kPmodAclCmdShock;
        cmd.shock_mg = static_cast<int32_t>(shock_mg);
        cmd.shock_dur_ms = shock_dur_ms;
    }
    cmd.acl_port = (pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3)
        ? static_cast<uint8_t>(pmod_cards_.acl_port)
        : ipc::kPmodPortDetached;
    cmd.oled_port = (pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3)
        ? static_cast<uint8_t>(pmod_cards_.oled_port)
        : ipc::kPmodPortDetached;
    cmd.pitch_mdeg = std::clamp(
        static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_pitch_deg) * 1000.0)),
        -90000, 90000);
    cmd.roll_mdeg = std::clamp(
        static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_roll_deg) * 1000.0)),
        -90000, 90000);
    cmd.yaw_mdeg = std::clamp(
        static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_yaw_deg) * 1000.0)),
        -180000, 180000);
    cmd.vib_amp_mg = std::clamp(
        static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_vib_amp_g) * 1000.0)),
        0, 16000);
    cmd.vib_freq_mhz = std::clamp(
        static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_vib_freq_hz) * 1000.0)),
        0, 500000);

    if (controls_.command(ipc::pack_pmod_acl_set(cmd))) {
        pmod_card_tracker_.record_enqueued(
            current_tracked_pmod_state(),
            bench::d3d::PmodCardCmdScope::acl_oled);
        return true;
    }
    return false;
}

void Bench3dApp::apply_pmod_rollback(
    const PmodCardTrackedState& restore_state,
    bool rollback_acl_oled,
    bool rollback_ssd,
    bool& cancelled_deferred_shock) noexcept {
    if (rollback_acl_oled) {
        pending_pmod_cards_sync_ = false;
        pending_pmod_cards_from_preload_ = false;
        acl_oled_explicit_detach_intent_ = false;
        acl_oled_explicit_detach_rev_ = 0u;
    }
    if (rollback_ssd) {
        pending_pmod_ssd_sync_ = false;
        pending_pmod_ssd_from_preload_ = false;
        pending_pmod_ssd_pre_detach_ = false;
        pending_pmod_ssd_pre_detach_from_preload_ = false;
        ssd_explicit_detach_intent_ = false;
        ssd_explicit_detach_rev_ = 0u;
    }
    const int rejected_acl_port = pmod_cards_.acl_port;
    if (rollback_acl_oled && rollback_ssd) {
        apply_tracked_pmod_state(restore_state);
    } else if (rollback_acl_oled) {
        const PmodCardTrackedState norm = normalize_pmod_card_state(restore_state);
        pmod_cards_.oled_port = norm.oled_port;
        pmod_cards_.acl_port = norm.acl_port;
        pmod_cards_.acl_pitch_deg = norm.acl_pitch_deg;
        pmod_cards_.acl_roll_deg = norm.acl_roll_deg;
        pmod_cards_.acl_yaw_deg = norm.acl_yaw_deg;
        pmod_cards_.acl_free_fall = norm.acl_free_fall;
        pmod_cards_.acl_vibration = norm.acl_vibration;
        pmod_cards_.acl_vib_amp_g = norm.acl_vib_amp_g;
        pmod_cards_.acl_vib_freq_hz = norm.acl_vib_freq_hz;
    } else if (rollback_ssd) {
        const PmodCardTrackedState norm = normalize_pmod_card_state(restore_state);
        const bool collides_with_pending_cards =
            pending_pmod_cards_sync_ && !rollback_acl_oled && norm.ssd_port >= 0 &&
            (norm.ssd_port == pmod_cards_.oled_port ||
             norm.ssd_port == pmod_cards_.acl_port ||
             (norm.ssd_dual_port >= 0 &&
              (norm.ssd_dual_port == pmod_cards_.oled_port ||
               norm.ssd_dual_port == pmod_cards_.acl_port)));
        if (collides_with_pending_cards) {
            pmod_cards_.ssd_port = -1;
            pmod_cards_.ssd_dual_port = -1;
            pending_pmod_ssd_pre_detach_ = true;
            pending_pmod_ssd_pre_detach_from_preload_ = pending_pmod_cards_from_preload_;
            ssd_explicit_detach_intent_ = true;
            ssd_explicit_detach_rev_ = pmod_card_tracker_.ssd_rev();
        } else {
            pmod_cards_.ssd_port = norm.ssd_port;
            pmod_cards_.ssd_dual_port = norm.ssd_dual_port;
        }
    }
    if (rollback_acl_oled) {
        if (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != rejected_acl_port) {
            dragging_acl_card_ = false;
        }
        if (pending_pmod_acl_shock_ &&
            (pmod_cards_.acl_port < 0 ||
             pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
            pending_pmod_acl_shock_ = false;
            pending_pmod_acl_shock_port_ = -1;
            cancelled_deferred_shock = true;
        }
        sync_demo_acl_from_state();
    }
    if (rollback_ssd && pmod_cards_.ssd_port >= 0) {
        ssd_explicit_detach_history_ = false;
    }
    if (rollback_acl_oled && (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0)) {
        acl_oled_explicit_detach_history_ = false;
    }
    prune_stale_card_selection();
    external_dirty_ = true;
}

bool Bench3dApp::send_pmod_cards_command() {
    if (enqueue_pmod_cards_command(false)) {
        pending_pmod_cards_sync_ = false;
        return true;
    }
    if (opts_.demo_mode) {
        pending_pmod_cards_sync_ = false;
        return true;
    }
    pending_pmod_cards_sync_ = !live()
        ? (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0 || acl_oled_explicit_detach_intent_)
        : true;
    return false;
}

bool Bench3dApp::enqueue_pmod_ssd_detach() {
    if (opts_.demo_mode) {
        return true;
    }
    if (!live()) {
        return false;
    }
    ipc::PmodSsdCommand detach{};
    detach.version = ipc::kPmodSsdCmdVersion;
    detach.flags = 0u;
    detach.port = ipc::kPmodPortDetached;
    detach.dual_port = ipc::kPmodPortDetached;
    if (controls_.command(ipc::pack_pmod_ssd_set(detach))) {
        PmodCardTrackedState detached_st = normalize_pmod_card_state(current_tracked_pmod_state());
        detached_st.ssd_port = -1;
        detached_st.ssd_dual_port = -1;
        pmod_card_tracker_.record_enqueued(detached_st, bench::d3d::PmodCardCmdScope::ssd);
        return true;
    }
    return false;
}

bool Bench3dApp::send_pmod_ssd_command() {
    if (pmod_cards_.ssd_port >= 0 &&
        (pmod_cards_.ssd_port == pmod_cards_.oled_port ||
         pmod_cards_.ssd_port == pmod_cards_.acl_port ||
         (pmod_cards_.ssd_dual_port >= 0 &&
          (pmod_cards_.ssd_dual_port == pmod_cards_.oled_port ||
           pmod_cards_.ssd_dual_port == pmod_cards_.acl_port)))) {
        const PmodCardTrackedState fallback = pmod_card_tracker_.last_accepted_state().value_or(
            pmod_card_visual_fallback(has_visual_state_, visual_state_));
        pmod_cards_.ssd_port = fallback.ssd_port;
        pmod_cards_.ssd_dual_port = fallback.ssd_dual_port;
        apply_tracked_pmod_state(current_tracked_pmod_state());
        if (pending_pmod_ssd_from_preload_) {
            workspace_preload_failed_ = true;
            workspace_status_ =
                "Preload error: pending Pmod SSD assignment cancelled (header occupied by ACL/OLED)";
        }
        pending_pmod_ssd_sync_ = false;
        pending_pmod_ssd_from_preload_ = false;
        ssd_explicit_detach_intent_ = false;
        ssd_explicit_detach_rev_ = 0u;
        if (pmod_cards_.ssd_port >= 0) {
            ssd_explicit_detach_history_ = false;
        }
        prune_stale_card_selection();
        external_dirty_ = true;
        show_toast("Pending Pmod SSD assignment cancelled \xE2\x80\x94 header occupied by ACL/OLED", true);
        return false;
    }
    const PmodCardTrackedState norm = normalize_pmod_card_state(current_tracked_pmod_state());
    apply_tracked_pmod_state(norm);
    prune_stale_card_selection();
    external_dirty_ = true;

    if (opts_.demo_mode) {
        pending_pmod_ssd_sync_ = false;
        return true;
    }
    if (!live()) {
        pending_pmod_ssd_sync_ = (pmod_cards_.ssd_port >= 0) || ssd_explicit_detach_intent_;
        return false;
    }
    ipc::PmodSsdCommand cmd{};
    cmd.version = ipc::kPmodSsdCmdVersion;
    cmd.flags = 0u;
    cmd.port = (pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_port <= 3)
        ? static_cast<uint8_t>(pmod_cards_.ssd_port)
        : ipc::kPmodPortDetached;
    cmd.dual_port = (pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_dual_port >= 0 && pmod_cards_.ssd_dual_port <= 3)
        ? static_cast<uint8_t>(pmod_cards_.ssd_dual_port)
        : ipc::kPmodPortDetached;
    if (controls_.command(ipc::pack_pmod_ssd_set(cmd))) {
        pmod_card_tracker_.record_enqueued(
            current_tracked_pmod_state(),
            bench::d3d::PmodCardCmdScope::ssd);
        pending_pmod_ssd_sync_ = false;
        return true;
    }
    pending_pmod_ssd_sync_ = true;
    return false;
}

bool Bench3dApp::send_pmod_restore_transition(
    bool from_preload,
    bool& out_acl_oled_pending,
    bool& out_ssd_pending,
    bool& out_ssd_detach_pending) {
    out_acl_oled_pending = false;
    out_ssd_pending = false;
    out_ssd_detach_pending = false;
    if (opts_.demo_mode || !live()) {
        const bool acl_oled_ok = send_pmod_cards_command();
        const bool ssd_ok = send_pmod_ssd_command();
        out_acl_oled_pending = !acl_oled_ok;
        out_ssd_pending = !ssd_ok;
        return acl_oled_ok && ssd_ok;
    }

    const PmodCardTrackedState target = normalize_pmod_card_state(current_tracked_pmod_state());
    apply_tracked_pmod_state(target);
    const PmodCardTrackedState cur = pmod_card_tracker_.last_accepted_state().value_or(
        pmod_card_visual_fallback(has_visual_state_, visual_state_));

    auto matches_ssd = [](int port, const PmodCardTrackedState& s) noexcept {
        return port >= 0 &&
               (port == s.ssd_port || (s.ssd_dual_port >= 0 && port == s.ssd_dual_port));
    };
    auto matches_cards = [](int port, const PmodCardTrackedState& s) noexcept {
        return port >= 0 && (port == s.acl_port || port == s.oled_port);
    };

    const bool acl_oled_hits_cur_ssd =
        matches_ssd(target.acl_port, cur) || matches_ssd(target.oled_port, cur);
    const bool ssd_hits_cur_cards =
        matches_cards(target.ssd_port, cur) ||
        (target.ssd_dual_port >= 0 && matches_cards(target.ssd_dual_port, cur));
    const bool uncertain_prev =
        !pmod_card_tracker_.empty() || pending_pmod_cards_sync_ || pending_pmod_ssd_sync_;

    if (uncertain_prev || (acl_oled_hits_cur_ssd && ssd_hits_cur_cards)) {
        const bool detach_ok = enqueue_pmod_ssd_detach();
        if (!detach_ok) {
            pending_pmod_ssd_pre_detach_ = true;
            pending_pmod_cards_sync_ = true;
            pending_pmod_ssd_sync_ = (target.ssd_port >= 0);
            out_ssd_detach_pending = from_preload;
            out_acl_oled_pending = from_preload;
            out_ssd_pending = from_preload && (target.ssd_port >= 0);
            return false;
        }
        const bool acl_oled_ok = send_pmod_cards_command();
        bool ssd_ok = true;
        if (target.ssd_port >= 0) {
            ssd_ok = send_pmod_ssd_command();
        } else {
            pending_pmod_ssd_sync_ = false;
        }
        out_acl_oled_pending = from_preload && !acl_oled_ok;
        out_ssd_pending = from_preload && !ssd_ok;
        return acl_oled_ok && ssd_ok;
    }

    if (acl_oled_hits_cur_ssd) {
        const bool ssd_ok = send_pmod_ssd_command();
        if (!ssd_ok) {
            pending_pmod_ssd_pre_detach_ = true;
            pending_pmod_cards_sync_ = true;
            pending_pmod_ssd_sync_ = (target.ssd_port >= 0);
            out_ssd_detach_pending = from_preload;
            out_acl_oled_pending = from_preload;
            out_ssd_pending = from_preload && (target.ssd_port >= 0);
            return false;
        }
        const bool acl_oled_ok = send_pmod_cards_command();
        out_acl_oled_pending = from_preload && !acl_oled_ok;
        return acl_oled_ok;
    }

    const bool acl_oled_ok = send_pmod_cards_command();
    const bool ssd_ok = send_pmod_ssd_command();
    out_acl_oled_pending = from_preload && !acl_oled_ok;
    out_ssd_pending = from_preload && !ssd_ok;
    return acl_oled_ok && ssd_ok;
}

void Bench3dApp::request_pmod_acl_shock(uint16_t amp_mg, uint16_t dur_ms) {
    if (opts_.demo_mode) {
        pmod_acl_demo_.trigger_shock(4u);
        acl_.trigger_shock(4u);
        external_dirty_ = true;
        return;
    }
    if (!live()) {
        show_toast("Connect to a live worker to inject Shock Impulse", true);
        return;
    }
    if (pmod_cards_.acl_port < 0) {
        show_toast("Attach Pmod ACL to a header before injecting Shock Impulse", true);
        return;
    }
    if (pmod_cards_.acl_free_fall) {
        pending_pmod_acl_shock_ = false;
        pending_pmod_acl_shock_port_ = -1;
        show_toast("Shock Impulse suppressed while Free-Fall is enabled \xE2\x80\x94 disable Free-Fall first", true);
        return;
    }
    if (!pending_pmod_cards_sync_ && enqueue_pmod_cards_command(true, amp_mg, dur_ms)) {
        pending_pmod_acl_shock_ = false;
        pending_pmod_acl_shock_port_ = -1;
        return;
    }
    pending_pmod_acl_shock_ = true;
    pending_pmod_acl_shock_port_ = pmod_cards_.acl_port;
    pending_pmod_acl_shock_mg_ = amp_mg;
    pending_pmod_acl_shock_dur_ms_ = dur_ms;
    show_toast("Command queue busy \xE2\x80\x94 Shock Impulse queued to send once", false);
}

bool Bench3dApp::set_pmod_oled_port(int port) {
    const int desired = (port >= 0 && port <= 3) ? port : -1;
    if (desired >= 0 && desired == pmod_cards_.acl_port) {
        show_toast(std::string("Port ") + pmod_port_name(desired) + " is occupied by Pmod ACL", true);
        return false;
    }
    if (desired >= 0 && (desired == pmod_cards_.ssd_port || desired == pmod_cards_.ssd_dual_port)) {
        show_toast(std::string("Port ") + pmod_port_name(desired) + " is occupied by Pmod SSD", true);
        return false;
    }
    if (desired == pmod_cards_.oled_port) {
        return true;
    }
    pmod_cards_.oled_port = desired;
    mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
    if (pmod_cards_.oled_port < 0 && pmod_cards_.acl_port < 0) {
        acl_oled_explicit_detach_intent_ = true;
        acl_oled_explicit_detach_rev_ = pmod_card_tracker_.acl_oled_rev();
        acl_oled_explicit_detach_history_ = true;
    } else {
        acl_oled_explicit_detach_intent_ = false;
        acl_oled_explicit_detach_rev_ = 0u;
        acl_oled_explicit_detach_history_ = false;
    }
    send_pmod_cards_command();
    external_dirty_ = true;
    return true;
}

bool Bench3dApp::set_pmod_acl_port(int port) {
    const int desired = (port >= 0 && port <= 3) ? port : -1;
    if (desired >= 0 && desired == pmod_cards_.oled_port) {
        show_toast(std::string("Port ") + pmod_port_name(desired) + " is occupied by Pmod OLED", true);
        return false;
    }
    if (desired >= 0 && (desired == pmod_cards_.ssd_port || desired == pmod_cards_.ssd_dual_port)) {
        show_toast(std::string("Port ") + pmod_port_name(desired) + " is occupied by Pmod SSD", true);
        return false;
    }
    if (desired == pmod_cards_.acl_port) {
        return true;
    }
    pmod_cards_.acl_port = desired;
    mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
    if (pmod_cards_.oled_port < 0 && pmod_cards_.acl_port < 0) {
        acl_oled_explicit_detach_intent_ = true;
        acl_oled_explicit_detach_rev_ = pmod_card_tracker_.acl_oled_rev();
        acl_oled_explicit_detach_history_ = true;
    } else {
        acl_oled_explicit_detach_intent_ = false;
        acl_oled_explicit_detach_rev_ = 0u;
        acl_oled_explicit_detach_history_ = false;
    }
    send_pmod_cards_command();
    external_dirty_ = true;
    return true;
}

bool Bench3dApp::set_pmod_ssd_port(int port, int dual_port) {
    int desired_port = (port >= 0 && port <= 3) ? port : -1;
    int desired_dual = (desired_port >= 0 && dual_port >= 0 && dual_port <= 3 && dual_port != desired_port) ? dual_port : -1;
    // Dual SSD only spans the JA+JB or JC+JD header pairs.
    if (desired_dual >= 0 && !((desired_port == 0 && desired_dual == 1) || (desired_port == 2 && desired_dual == 3))) {
        desired_dual = -1;
    }
    if (desired_port >= 0 &&
        (desired_port == pmod_cards_.oled_port || (desired_dual >= 0 && desired_dual == pmod_cards_.oled_port))) {
        show_toast("Header is occupied by Pmod OLED", true);
        return false;
    }
    if (desired_port >= 0 &&
        (desired_port == pmod_cards_.acl_port || (desired_dual >= 0 && desired_dual == pmod_cards_.acl_port))) {
        show_toast("Header is occupied by Pmod ACL", true);
        return false;
    }
    if (desired_port == pmod_cards_.ssd_port && desired_dual == pmod_cards_.ssd_dual_port) {
        return true;
    }
    pmod_cards_.ssd_port = desired_port;
    pmod_cards_.ssd_dual_port = desired_dual;
    mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::ssd);
    if (desired_port < 0) {
        ssd_explicit_detach_intent_ = true;
        ssd_explicit_detach_rev_ = pmod_card_tracker_.ssd_rev();
        ssd_explicit_detach_history_ = true;
    } else {
        ssd_explicit_detach_intent_ = false;
        ssd_explicit_detach_rev_ = 0u;
        ssd_explicit_detach_history_ = false;
    }
    send_pmod_ssd_command();
    external_dirty_ = true;
    return true;
}

void Bench3dApp::detach_pmod_bay(int bay) {
    if (bay < 0 || bay > 3) {
        return;
    }
    if (pmod_cards_.oled_port == bay) {
        set_pmod_oled_port(-1);
    } else if (pmod_cards_.acl_port == bay) {
        set_pmod_acl_port(-1);
    } else if (pmod_cards_.ssd_port == bay || pmod_cards_.ssd_dual_port == bay) {
        set_pmod_ssd_port(-1, -1);
    }
}

const char* Bench3dApp::pmod_bay_occupant(int bay) const noexcept {
    if (bay < 0 || bay > 3) {
        return nullptr;
    }
    if (pmod_cards_.oled_port == bay) {
        return "OLED";
    }
    if (pmod_cards_.acl_port == bay) {
        return "ACL";
    }
    if (pmod_cards_.ssd_port == bay || pmod_cards_.ssd_dual_port == bay) {
        return pmod_cards_.ssd_dual_port >= 0 ? "SSD 2\xC3\x97" : "SSD";
    }
    return nullptr;
}

void Bench3dApp::reset_session_state() noexcept {
    if (!opts_.workspace_preload.empty() &&
        workspace_preloaded_ &&
        !workspace_preload_failed_ &&
        (!preload_req_ids_.empty() ||
         front_retry_from_preload_ ||
         pending_arm_deferred_from_preload_ ||
         pending_pmod_cards_from_preload_ ||
         pending_pmod_ssd_from_preload_ ||
         pending_pmod_ssd_pre_detach_from_preload_)) {
        workspace_preload_failed_ = true;
        workspace_status_ = "Preload error: worker session interrupted during workspace restore";
    }
    controls_.reset();
    pmod_card_tracker_.reset();
    slow_running_ = false;
    if (!user_restart_in_flight_) {
        slow_resume_after_restart_ = false;
        restart_had_snapshot_ = false;
        restart_origin_generation_ = 0ULL;
    }
    prev_pause_triggered_ = false;
    slow_clock_.reset();
    committed_switches_.reset();
    committed_buttons_.reset();
    clear_input_markers();
    pending_pmod_acl_shock_ = false;
    pending_pmod_acl_shock_port_ = -1;
    has_snapshot_ = false;
    snapshot_ = Snapshot{};
    visual_state_ = ipc::BoardVisualState{};
    has_visual_state_ = false;
    last_visual_epoch_ = 0u;
    visual_expired_ = false;
    has_visual_v11_baseline_ = false;
    last_v11_time_ps_ = 0u;
    last_v11_cycles_ = 0u;
    last_v11_leds_ = 0u;
    v11_advance_without_visual_since_.reset();
    visual_attach_wait_since_.reset();
    clear_live_oled();
    clear_live_vga();
    renderer_.clear_vga();
    clear_live_pmod_cards();
    dragging_acl_card_ = false;
    const PmodCardSyncPlan sync_plan =
        plan_pmod_card_reconnect_sync(
            current_tracked_pmod_state(),
            ssd_explicit_detach_intent_,
            acl_oled_explicit_detach_intent_);
    pending_pmod_cards_sync_ = sync_plan.pending_acl_oled;
    pending_pmod_cards_from_preload_ = false;
    pending_pmod_ssd_sync_ = sync_plan.pending_ssd;
    pending_pmod_ssd_from_preload_ = false;
    pending_pmod_ssd_pre_detach_ = sync_plan.pending_ssd_pre_detach;
    pending_pmod_ssd_pre_detach_from_preload_ = false;
    analyzer_status_ = AnalyzerStatus{};
    analyzer_status_fence_.reset();
    analyzer_events_.clear();
    analyzer_read_cursor_.reset();
    analyzer_events_generation_ = 0u;
    frozen_trigger_ps_.reset();
    pending_view_range_.reset();
    throughput_ = 0.0;
    pacing_mode_ = opts_.pacing;
    pending_arm_req_id_.reset();
    pending_arm_retrying_ = false;
    pending_arm_deferred_ = false;
    pending_configure_only_ = false;
    trigger_reconfig_rearm_ = false;
    trigger_reconfig_dirty_ = false;
    pending_arm_deferred_from_preload_ = false;
    front_retry_from_preload_ = false;
    preload_req_ids_.clear();
    for (const uint32_t nid : probed_pmod_nets_) {
        if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
            analyzer_channel_mask_ |= (1ULL << nid);
        }
    }
    pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
    keyboard_mask_ = 0u;
    mouse_mask_ = 0u;
    panel_mask_ = 0u;
    accepted_key_buttons_.fill(false);
    ui_btn_held_.fill(false);
    ui_btn_latched_.fill(false);
    panel_hold_req_.fill(false);
    latch_consumed_item_ = 0u;
    external_dirty_ = true;
}

bool Bench3dApp::live() const noexcept {
    return !opts_.demo_mode &&
           client_ &&
           ipc::load(client_->region().alive) &&
           has_snapshot_ &&
           snapshot_.boundary &&
           snapshot_.state != State::faulted &&
           snapshot_.state != State::exited;
}

void Bench3dApp::select_preset(int idx) noexcept {
    const int clamped = std::clamp(idx, 0, 4);
    active_preset_ = clamped;
    scene_.camera().apply_preset(static_cast<CameraPreset>(clamped), opts_.deterministic);
    // Whole-board views (Hero / Top) are re-fitted to the live safe viewport so the board +
    // attached Pmods always fill the frame; close-ups keep their authored framing.
    const bool whole_board = clamped == static_cast<int>(CameraPreset::IsometricDesk) ||
                             clamped == static_cast<int>(CameraPreset::TopDown);
    if (whole_board) {
        request_board_fit(opts_.deterministic);
    } else {
        auto_frame_ = false;
        fit_requested_ = false;
    }
    external_dirty_ = true;
}

void Bench3dApp::toggle_switch(unsigned bit) {
    if (bit >= 8u) {
        return;
    }
    note_onboarding_step(0);
    if (opts_.demo_mode) {
        demo_switches_ ^= static_cast<uint8_t>(1u << bit);
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            const uint64_t t_ps = demo_time_ps_;
            const uint8_t next_leds = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
            push_input_marker(input_markers_,
                              {t_ps, input_marker_label(true, static_cast<int>(bit), ((demo_switches_ >> bit) & 1u) != 0u), 16u});
            append_demo_event_at(t_ps, 16u, demo_switches_);
            append_demo_event_at(t_ps, 18u, next_leds);
            emit_demo_pmod_pin_events_at(t_ps, 0u, 8u);
            if ((t_ps / 1'000'000ULL) != prev_step) {
                emit_demo_spi_pmod_events();
            }
        }
        external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) {
            // SW8 off: the physical switch still moves, but the frozen worker receives nothing
            // (Op::inputs would advance simulation time); the position is re-applied at power-on.
            off_switches_ = static_cast<uint8_t>(off_switches_ ^ (1u << bit));
            external_dirty_ = true;
            return;
        }
        controls_.toggle(bit);
    }
}

void Bench3dApp::press_button(unsigned bit, bool down, ButtonSource src) {
    uint32_t& src_mask = (src == ButtonSource::Keyboard)
        ? keyboard_mask_
        : (src == ButtonSource::Pointer3d ? mouse_mask_ : panel_mask_);
    if (down && bit < 5u) {
        note_onboarding_step(1);
    }
    if (opts_.demo_mode) {
        if (bit < 7u) {
            // Keyboard, 3D pointer and panel hold/latch are OR-ed: one source releasing never
            // drops a button another source still holds.
            src_mask = down ? (src_mask | (1u << bit)) : (src_mask & ~(1u << bit));
            down = (((keyboard_mask_ | mouse_mask_ | panel_mask_) >> bit) & 1u) != 0u;
        }
        if (bit < 5u) {
            const uint16_t mask = static_cast<uint16_t>(1u << bit);
            const bool was_down = (demo_buttons_ & mask) != 0u;
            if (down && !was_down) {
                demo_buttons_ |= mask;
                ++demo_press_count_;
                if (!analyzer_paused_ && board_power_on_) {
                    const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                    demo_time_ps_ += 500'000ULL;
                    const uint64_t t_ps = demo_time_ps_;
                    push_input_marker(input_markers_, {t_ps, input_marker_label(false, static_cast<int>(bit), true), 17u});
                    append_demo_event_at(t_ps, 17u, demo_buttons_);
                    append_demo_event_at(t_ps, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
                    emit_demo_pmod_pin_events_at(t_ps, 0u, 8u);
                    if (bit < 4u) {
                        emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                    }
                    if ((t_ps / 1'000'000ULL) != prev_step) {
                        emit_demo_spi_pmod_events();
                    }
                }
            } else if (!down && was_down) {
                demo_buttons_ &= static_cast<uint16_t>(~mask);
                if (!analyzer_paused_ && board_power_on_) {
                    const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                    demo_time_ps_ += 500'000ULL;
                    const uint64_t t_ps = demo_time_ps_;
                    append_demo_event_at(t_ps, 17u, demo_buttons_);
                    if (bit < 4u) {
                        emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                    }
                    if ((t_ps / 1'000'000ULL) != prev_step) {
                        emit_demo_spi_pmod_events();
                    }
                }
            }
        } else if (bit < 9u) {
            const uint16_t mask = static_cast<uint16_t>(1u << bit);
            if (down) {
                const bool fresh = (demo_buttons_ & mask) == 0u;
                if (fresh && bit == 8u) {
                    trigger_reset(); // PS-RST: the full board reset (also drops latches / buttons)
                } else if (fresh && bit == 7u) {
                    trigger_prog_reconfigure();
                } else if (fresh && bit >= 5u && bit <= 6u) {
                    // PB1 / PB2 (MIO50/51): PS-side pushbuttons, visible in the Inspector PS . MIO.
                    show_toast(std::string("PS MIO") + (bit == 5u ? "50" : "51") + " pressed (PS-side, not wired to PL)", false, 1.4f);
                }
                demo_buttons_ |= mask;
            } else {
                demo_buttons_ &= static_cast<uint16_t>(~mask);
            }
        }
        external_dirty_ = true;
        return;
    }

    if (bit < 5u) {
        const uint32_t prev = src_mask;
        src_mask = down ? (src_mask | (1u << bit)) : (src_mask & ~(1u << bit));
        if (!board_power_on_) {
            // Unpowered: keep the held/release bookkeeping (and the plunger) but send nothing to
            // the frozen worker; the power-on restart clears whatever it still had pressed.
            external_dirty_ = true;
            return;
        }
        if (live() || !down) {
            if (!controls_.button(bit, ((keyboard_mask_ | mouse_mask_ | panel_mask_) >> bit) & 1u)) {
                src_mask = prev;
            }
        }
    } else if (bit >= 5u && bit < 9u) {
        // Aux pushbuttons: the plunger always animates; the PL mask never carries these bits.
        const uint16_t mask = static_cast<uint16_t>(1u << bit);
        const bool fresh = down && (aux_buttons_vis_ & mask) == 0u;
        aux_buttons_vis_ = down ? static_cast<uint16_t>(aux_buttons_vis_ | mask)
                                : static_cast<uint16_t>(aux_buttons_vis_ & ~mask);
        external_dirty_ = true;
        if (fresh && bit == 8u) {
            trigger_reset();
        } else if (fresh && bit == 7u) {
            trigger_prog_reconfigure();
        } else if (fresh) {
            show_toast(std::string("PS MIO") + (bit == 5u ? "50" : "51") + " \xC2\xB7 ARM/PS mode only (not wired to PL)", false, 1.8f);
        }
    }
}

void Bench3dApp::set_board_power(bool on) {
    if (board_power_on_ == on) {
        return;
    }
    if (!on) {
        // Power off: freeze the clock. Demo stops its free-run; Live sends the existing Pause.
        bool live_running = false;
        if (!opts_.demo_mode && live()) {
            // The latest run/pause intent wins: start from the worker's reported state, then
            // replay the queued transport ops in order (a queued Pause beats a running
            // snapshot; a queued Resume beats a paused one). The Pause below supersedes them.
            live_running = snapshot_.state == State::running;
            for (const auto& act : controls_.queue) {
                if (act.message.op == Op::resume) {
                    live_running = true;
                } else if (act.message.op == Op::pause) {
                    live_running = false;
                }
            }
            // Pause unconditionally while Live so an in-flight Resume cannot outlive power-off;
            // if the queue refuses it, abort rather than leave the worker running unpowered.
            if (!controls_.command(Op::pause)) {
                status_message_ = "Command queue full: power-off dropped; retry";
                status_is_error_ = true;
                show_toast(status_message_, true);
                return;
            }
            off_switches_ = static_cast<uint8_t>(controls_.switches & 0xFFu);
        }
        board_power_on_ = false;
        external_dirty_ = true;
        power_on_pending_resume_ = false;
        power_on_pending_switches_.reset();
        power_off_was_running_ = opts_.demo_mode ? demo_running_ : live_running;
        power_off_was_slow_running_ = slow_running_ && slow_clock_.active();
        slow_running_ = false;
        slow_clock_.reset();
        if (opts_.demo_mode) {
            demo_running_ = false;
        }
        boot_.begin(true);
        show_toast("Board powered off \xC2\xB7 SW8", false, 1.6f);
    } else {
        if (!opts_.demo_mode && live() &&
            controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) >
                bench::Controls::capacity) {
            // The cold restart (plus any latched-button releases) must fit before power is
            // committed; otherwise stay off and keep the saved run intent for the retry.
            status_message_ = "Command queue full: power-on dropped; retry";
            status_is_error_ = true;
            show_toast(status_message_, true);
            return;
        }
        board_power_on_ = true;
        external_dirty_ = true;
        const bool was_running = power_off_was_running_ || power_off_was_slow_running_;
        const bool slow_selected = slow_clock_.active() && slow_motion_available();
        // Physical switch positions survive the reset: SW8 is a power rail, not PS-RST.
        const uint8_t phys_switches = opts_.demo_mode ? demo_switches_ : off_switches_;
        // Power on: a cold start resets the design; resume only if it was running before.
        // Run state is restored in the selected clock mode only (slow motion OR free-run), and
        // before the reset so a Live restart keeps the slow-motion run.
        if (was_running && slow_selected) {
            slow_running_ = true;
        }
        power_off_was_slow_running_ = false;
        trigger_reset();
        boot_.begin(opts_.deterministic);
        if (opts_.demo_mode) {
            demo_switches_ = phys_switches;
            seed_demo_waveform();
            if (was_running && !slow_selected) {
                demo_running_ = true;
            }
        } else if (live()) {
            power_on_pending_switches_ = phys_switches;
            // The restart drops the control session, so a Resume queued behind it would be
            // lost: it is issued once the restarted generation is ready (see poll_session).
            power_on_pending_resume_ = was_running && !slow_selected;
        }
        power_off_was_running_ = false;
        show_toast("Board powered on \xC2\xB7 SW8", false, 1.6f);
    }
}

void Bench3dApp::toggle_board_power() {
    set_board_power(!board_power_on_);
}

void Bench3dApp::trigger_prog_reconfigure() {
    // PROG_B: the FPGA fabric is reconfigured; DONE drops low and rises again after ~600 ms.
    bool queued_live = false;
    if (!opts_.demo_mode && client_) {
        if (!request_board_restart(true)) {
            // Refused (queue full): keep the refusal toast and leave the boot animation alone.
            external_dirty_ = true;
            return;
        }
        queued_live = true;
    }
    boot_.begin(opts_.deterministic);
    if (opts_.demo_mode) {
        demo_switches_ = 0u;
        demo_press_count_ = 0u;
        demo_armed_ = false;
        demo_freerun_ = false;
        demo_pmod_faults_.fill(ipc::PmodPinFault::kNone);
        pending_view_range_.reset();
        clear_input_markers();
        seed_demo_waveform();
    }
    show_toast(queued_live ? "PL reconfigure queued (PROG_B)" : "PL reconfigured (PROG_B)", false, 1.6f);
    external_dirty_ = true;
}

bool Bench3dApp::request_board_restart(bool preserve_slow_run) {
    if (!client_) {
        return false;
    }
    if (!controls_.command(Op::restart)) {
        status_message_ = "Command queue full: reset dropped; retry";
        status_is_error_ = true;
        show_toast(status_message_, true);
        return false;
    }
    const bool resume = preserve_slow_run && slow_clock_.active() && slow_running_;
    slow_resume_after_restart_ = resume;
    // The restart drops the control session; keep the restart bookkeeping across the reconnect
    // so post-restart hand-offs (slow-motion run, power-on resume / switches) can fire.
    user_restart_in_flight_ = true;
    restart_had_snapshot_ = has_snapshot_;
    restart_origin_generation_ = has_snapshot_ ? snapshot_.generation : 0ULL;
    slow_clock_.reset();
    clear_input_markers();
    return true;
}

void Bench3dApp::trigger_reset() {
    // A board reset always drops hands-free Shift+Click latches.
    unlatch_all_buttons();
    if (opts_.demo_mode) {
        // Slow motion keeps its speed and run state; only the fractional backlog restarts.
        slow_clock_.reset();
        clear_input_markers();
        demo_switches_ = 0u;
        demo_press_count_ = 0u;
        demo_buttons_ = 0u;
        demo_armed_ = false;
        demo_freerun_ = false;
        demo_pmod_faults_.fill(ipc::PmodPinFault::kNone);
        pending_view_range_.reset();
        seed_demo_waveform();
        external_dirty_ = true;
    } else {
        (void)request_board_restart(true);
    }
}

void Bench3dApp::trigger_step() {
    if (!board_power_on_) {
        show_toast(bench::d3d::board_power_run_blocked_tooltip(), true, 2.0f);
        return;
    }
    note_onboarding_step(2);
    if (opts_.demo_mode) {
        // "Step one cycle" = one 100 MHz PL cycle (10 ns), identical to Live.
        demo_advance_cycles(1u);
        external_dirty_ = true;
    } else if (live() && has_snapshot_ && snapshot_.mode == 0u) {
        // Op::advance(1) = exactly one full 10 ns cycle (Op::step stops at the next clock edge,
        // i.e. half a cycle, and stays available to low-level clients).
        if (!controls_.command(Op::advance, 1u)) {
            show_toast("Command queue full: step dropped; retry", true);
        }
    }
}

void Bench3dApp::demo_advance_cycles(uint32_t cycles) {
    // The demo "counter" ticks once per PL cycle (LEDs = switches ^ count). The 100 MHz clock
    // itself is analytic (scope_truth.hpp), so no per-edge clock events are stored.
    for (uint32_t i = 0; i < cycles; ++i) {
        const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
        demo_time_ps_ += kPlCyclePs;
        ++demo_press_count_;
        if (!analyzer_paused_) {
            append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
            emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, 8u);
            if ((demo_time_ps_ / 1'000'000ULL) != prev_step) {
                emit_demo_spi_pmod_events();
            }
        }
    }
}

void Bench3dApp::trigger_run_pause() {
    if (!board_power_on_) {
        show_toast(bench::d3d::board_power_run_blocked_tooltip(), true, 2.0f);
        return;
    }
    note_onboarding_step(2);
    power_on_pending_resume_ = false; // an explicit transport command supersedes the saved intent
    if (slow_clock_.active()) {
        slow_resume_after_restart_ = false;
    }
    if (slow_clock_.active() && slow_motion_available()) {
        // Slow motion: Space starts / stops the client-side clock; the worker stays paused
        // (tick_slow_motion re-asserts the pause) and only advances by Op::advance.
        slow_running_ = !slow_running_;
        if (!slow_running_) {
            slow_clock_.reset();
        }
        external_dirty_ = true;
        return;
    }
    if (opts_.demo_mode) {
        demo_running_ = !demo_running_;
        emit_demo_spi_pmod_events();
        external_dirty_ = true;
    } else if (live()) {
        const bool is_running = (snapshot_.state == State::running);
        controls_.command(is_running ? Op::pause : Op::resume);
    }
}

void Bench3dApp::toggle_pl_pacing() {
    if (!live() || snapshot_.mode != 0u) {
        show_toast("PL speed toggle requires a live PL simulation", true);
        return;
    }
    set_speed_mode(current_speed_mode() == SpeedMode::RealTime1x ? SpeedMode::MaxSpeed : SpeedMode::RealTime1x);
}

bool Bench3dApp::slow_motion_available() const noexcept {
    return !opts_.deterministic && (opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u));
}

SpeedMode Bench3dApp::current_speed_mode() const noexcept {
    if (slow_clock_.active()) {
        return slow_clock_.mode();
    }
    if (opts_.demo_mode) {
        return SpeedMode::MaxSpeed;
    }
    return pacing_mode_ == ipc::SimPacingMode::RealTime1x ? SpeedMode::RealTime1x : SpeedMode::MaxSpeed;
}

void Bench3dApp::set_speed_mode(SpeedMode m) {
    if (is_slow_motion(m)) {
        if (!slow_motion_available()) {
            show_toast("Slow motion needs a live PL simulation (or Demo)", true);
            return;
        }
        const bool entering = !slow_clock_.active();
        if (!opts_.demo_mode && snapshot_.state == State::running && !controls_.command(Op::pause)) {
            status_message_ = "Command queue full: slow motion not started; retry";
            status_is_error_ = true;
            show_toast(status_message_, true);
            return;
        }
        slow_clock_.set_mode(m);
        slow_resume_after_restart_ = false;
        if (opts_.demo_mode) {
            demo_running_ = false;
        }
        // While the board is unpowered the mode is selected but the clock stays frozen.
        slow_running_ = board_power_on_;
        if (entering) {
            show_toast(std::string("Slow motion ") + speed_mode_short_label(m) + " \xC2\xB7 Space pauses");
        }
        external_dirty_ = true;
        return;
    }

    const bool was_slow = slow_clock_.active();
    const bool resume_after = was_slow && slow_running_;
    if (opts_.demo_mode) {
        if (m != SpeedMode::MaxSpeed) {
            show_toast("1\xC3\x97 Real-Time pacing needs a live PL simulation", true);
            return;
        }
        pacing_mode_ = ipc::SimPacingMode::MaxSpeed;
        slow_clock_.set_mode(SpeedMode::MaxSpeed);
        slow_running_ = false;
        if (resume_after) {
            demo_running_ = true;
        }
        external_dirty_ = true;
        return;
    }
    if (!pacing_available()) {
        show_toast("PL speed control requires a live PL simulation", true);
        return;
    }
    const ipc::SimPacingMode next_mode =
        (m == SpeedMode::RealTime1x) ? ipc::SimPacingMode::RealTime1x : ipc::SimPacingMode::MaxSpeed;
    const std::size_t need_slots = (next_mode != pacing_mode_ ? 1u : 0u) + (resume_after ? 1u : 0u);
    if (controls_.queue.size() + need_slots + static_cast<std::size_t>(std::popcount(controls_.buttons)) >
        bench::Controls::capacity) {
        status_message_ = "Command queue full: PL speed change dropped; retry";
        status_is_error_ = true;
        show_toast(status_message_, true);
        return;
    }
    if (next_mode != pacing_mode_) {
        ipc::SimPacingCommand cmd{};
        cmd.version = ipc::kSimPacingCmdVersion;
        cmd.mode = static_cast<uint8_t>(next_mode);
        cmd.target_hz = 0u;
        if (!controls_.command(ipc::pack_sim_pacing_set(cmd))) {
            status_message_ = "Command queue full: PL pacing change dropped; retry";
            status_is_error_ = true;
            show_toast(status_message_, true);
            return;
        }
        pacing_mode_ = next_mode;
    }
    slow_clock_.set_mode(SpeedMode::MaxSpeed);
    slow_running_ = false;
    slow_resume_after_restart_ = false;
    if (resume_after) {
        (void)controls_.command(Op::resume);
    }
    external_dirty_ = true;
}

bool Bench3dApp::tick_slow_motion(float dt_s) {
    if (!slow_clock_.active() || opts_.deterministic || !board_power_on_) {
        return false;
    }
    if (opts_.demo_mode) {
        if (!slow_running_) {
            return false;
        }
        slow_clock_.accumulate(static_cast<double>(dt_s));
        const uint32_t cycles = slow_clock_.take(false);
        if (cycles == 0u) {
            return false;
        }
        demo_advance_cycles(cycles);
        slow_pulse_t_ = 1.0f;
        external_dirty_ = true;
        return true;
    }
    if (!client_ || !slow_motion_available()) {
        return false;
    }
    // The worker must stay paused while the client drives the clock (covers restarts and an
    // external resume). Op::advance itself leaves the worker paused.
    if (snapshot_.state == State::running) {
        if (controls_.queue.empty()) {
            (void)controls_.command(Op::pause);
            return true;
        }
        return false;
    }
    if (!slow_running_) {
        return false;
    }
    slow_clock_.accumulate(static_cast<double>(dt_s));
    uint32_t cycles = slow_clock_.take(!controls_.queue.empty());
    if (cycles == 0u) {
        return false;
    }
    const bool pause_trig_armed =
        (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered) &&
        analyzer_status_.active_config.pause_on_trigger != 0u;
    if (pause_trig_armed && cycles > 1u) {
        slow_clock_.refund(cycles - 1u);
        cycles = 1u;
    }
    if (!controls_.command(Op::advance, cycles)) {
        slow_clock_.refund(cycles);
        return false;
    }
    external_dirty_ = true;
    return true;
}

std::string Bench3dApp::input_marker_label(bool is_switch, int bit, bool rising) const {
    std::string name;
    const RtlPinBinding* b = is_switch ? rtl_bindings_.switch_bit(bit) : rtl_bindings_.button_bit(bit);
    if (b != nullptr) {
        name = rtl_bindings_.bit_label(*b);
    } else if (is_switch) {
        name = "SW" + std::to_string(bit);
    } else {
        static constexpr std::array<const char*, 5> kBtn{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
        name = (bit >= 0 && bit < 5) ? kBtn[static_cast<std::size_t>(bit)] : "BTN";
    }
    return name + (rising ? " \xE2\x86\x91" : " \xE2\x86\x93");
}

void Bench3dApp::stamp_input_markers(uint64_t time_ps, uint8_t old_sw, uint8_t new_sw, uint8_t old_btn, uint8_t new_btn) {
    if (analyzer_paused_) {
        return;
    }
    const auto sw_diff = static_cast<uint8_t>(old_sw ^ new_sw);
    for (int b = 0; b < 8; ++b) {
        if (((sw_diff >> b) & 1u) != 0u) {
            push_input_marker(input_markers_, {time_ps, input_marker_label(true, b, ((new_sw >> b) & 1u) != 0u), 16u});
        }
    }
    const auto bt_diff = static_cast<uint8_t>(old_btn ^ new_btn);
    for (int b = 0; b < 5; ++b) {
        // Only presses are causes worth marking; releases would double the clutter.
        if (((bt_diff >> b) & 1u) != 0u && ((new_btn >> b) & 1u) != 0u) {
            push_input_marker(input_markers_, {time_ps, input_marker_label(false, b, true), 17u});
        }
    }
    external_dirty_ = true;
}

void Bench3dApp::clear_input_markers() noexcept {
    input_markers_.clear();
    external_dirty_ = true;
}

bool Bench3dApp::queue_trigger_reconfigure() {
    // Disarm + Configure must both fit: a lone Disarm would leave the analyzer disarmed
    // with the edit silently lost.
    if (controls_.queue.size() + 2u + static_cast<std::size_t>(std::popcount(controls_.buttons)) >
        bench::Controls::capacity) {
        return false;
    }
    if (!controls_.command(pack_analyzer_control(AnalyzerSubop::disarm))) {
        return false;
    }
    const TriggerConfig cfg = build_current_trigger_config();
    Message msg{};
    pack_analyzer_configure(msg, cfg);
    msg.request_id = next_req_id_++;
    if (!controls_.command(msg)) {
        return false;
    }
    // The worker's Configure itself arms a non-Off trigger (and disarms Off), so the ack only
    // settles the reconfiguration; no redundant Arm follows.
    pending_arm_req_id_ = msg.request_id;
    pending_arm_channel_mask_ = cfg.channel_mask;
    pending_arm_retrying_ = false;
    pending_arm_deferred_ = false;
    pending_configure_only_ = true;
    trigger_reconfig_rearm_ = true;
    return true;
}

void Bench3dApp::reconfigure_armed_trigger() {
    if (opts_.demo_mode || !live()) {
        return;
    }
    if (trigger_reconfig_rearm_) {
        // A reconfiguration is still in flight: remember the latest edit and resend once it settles.
        trigger_reconfig_dirty_ = true;
        return;
    }
    const bool is_armed =
        (analyzer_status_.state == AnalyzerState::armed ||
         analyzer_status_.state == AnalyzerState::triggered);
    if (!is_armed) {
        return;
    }
    if (!queue_trigger_reconfigure()) {
        show_toast("Command queue full: trigger change dropped; retry", true);
    }
}

void Bench3dApp::trigger_arm_or_disarm() {
    if (opts_.demo_mode) {
        if (!demo_armed_ && build_current_trigger_config().kind == TriggerKind::none) {
            show_toast("Choose a trigger condition before arming", true);
            return;
        }
        if (demo_armed_) {
            demo_armed_ = false; // disarm = stop acquiring: the retained capture freezes here
            demo_end_acquisition(demo_time_ps_);
        } else {
            demo_begin_acquisition();
            demo_armed_ = true;
            // Demo triggers are evaluated on the real Demo transitions from this moment on.
            demo_freerun_ = false;
            demo_arm_time_ps_ = demo_time_ps_;
            demo_trigger_ps_.reset();
            frozen_trigger_ps_.reset();
        }
        external_dirty_ = true;
        return;
    }
    if (!live()) {
        return;
    }
    const bool is_armed =
        (analyzer_status_.state == AnalyzerState::armed ||
         analyzer_status_.state == AnalyzerState::triggered);
    if (is_armed) {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = false;
        pending_arm_deferred_ = false;
        pending_configure_only_ = false;
        trigger_reconfig_rearm_ = false;
        trigger_reconfig_dirty_ = false;
        controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
        return;
    }
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.kind == TriggerKind::none) {
        // An Off trigger can never fire: refuse to show it as "waiting".
        show_toast("Choose a trigger condition before arming", true);
        return;
    }
    Message msg{};
    pack_analyzer_configure(msg, cfg);
    msg.request_id = next_req_id_++;
    // Configure arms a non-Off trigger by itself: it is the whole arming transaction.
    if (controls_.command(msg)) {
        pending_arm_req_id_ = msg.request_id;
        pending_arm_channel_mask_ = cfg.channel_mask;
        pending_arm_retrying_ = false;
        pending_arm_deferred_ = false;
        pending_configure_only_ = true;
    } else {
        show_toast("Command queue full: arm dropped; retry", true);
    }
}

void Bench3dApp::save_workspace_file(const std::string& path) {
    Workspace3dConfig ws3d{};
    bench::WorkspaceConfig& cfg = ws3d.base;
    cfg = workspace_cfg_;
    cfg.schema_version = 1u;
    cfg.profile = opts_.demo_mode ? "demo" : (snapshot_.mode == 0u ? "pl" : "arm");
    cfg.switches = physical_switches(); // includes positions moved while SW8 is off
    cfg.buttons = opts_.demo_mode ? static_cast<uint8_t>(demo_buttons_) : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[17].bits) : 0u);
    cfg.view_start_ps = view_start_ps_;
    cfg.view_end_ps = view_end_ps_;
    cfg.active_decoder = static_cast<uint32_t>(protocol_decoder_);
    cfg.faults.clear();
    cfg.trigger = build_current_trigger_config();
    cfg.trigger.pause_on_trigger = pause_on_trigger_ ? 1u : 0u;
    cfg.channel_mask = analyzer_channel_mask_ | required_probed_channel_mask();
    cfg.trigger.channel_mask = cfg.channel_mask;
    if (live()) {
        for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
            if ((analyzer_status_.active_fault_mask & (1ULL << i)) != 0ULL &&
                analyzer_status_.net_fault_kind[i] != 0u) {
                cfg.faults.push_back(bench::FaultPresetEntry{
                    i,
                    static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]),
                    analyzer_status_.net_fault_mask[i]});
            }
        }
        cfg.analyzer_freerun = (analyzer_status_.state == AnalyzerState::freerun);
        cfg.analyzer_armed =
            (analyzer_status_.state == AnalyzerState::armed ||
             analyzer_status_.state == AnalyzerState::triggered);
    } else {
        cfg.analyzer_freerun = demo_freerun_;
        cfg.analyzer_armed = demo_armed_;
    }

    ws3d.has_3d_state = true;
    const OrbitCamera& cam = scene_.camera();
    ws3d.camera = Camera3dState{
        cam.target.x,
        cam.target.y,
        cam.target.z,
        cam.yaw_deg,
        cam.pitch_deg,
        cam.distance_mm,
        cam.fov_deg,
        cam.ortho_mode,
        active_preset_,
    };
    ws3d.layout = Layout3dState{
        layout_.bottom_open,
        layout_.right_open,
        layout_.full_bleed,
        layout_.bottom_px,
        layout_.right_px,
        static_cast<int>(active_theme_),
        static_cast<int>(active_rig_),
        show_pin_overlays_,
        false,
        static_cast<int>(layout_.mode),
        layout_.vga_popped_out,
        layout_.deck_open,
    };
    ws3d.probed_pmod_nets = probed_pmod_nets_;
    ws3d.pmod_cards = pmod_cards_;
    // Distinguish never-assigned cards (keys omitted) from explicit detach (-1 written).
    ws3d.has_acl_oled_ports = (pmod_cards_.oled_port >= 0) || (pmod_cards_.acl_port >= 0) ||
                              acl_oled_explicit_detach_intent_ ||
                              acl_oled_explicit_detach_history_;
    ws3d.has_ssd_port = (pmod_cards_.ssd_port >= 0) || ssd_explicit_detach_intent_ ||
                        ssd_explicit_detach_history_;

    std::string err;
    if (save_workspace3d_file(path, ws3d, err)) {
        workspace_status_ = "Saved " + path;
    } else {
        workspace_status_ = "Could not save: " + err;
    }
}

bool Bench3dApp::apply_workspace_file(const std::filesystem::path& path, bool from_preload) {
    Workspace3dConfig ws3d{};
    std::string err;
    const std::string path_str = path.string();
    if (!load_workspace3d_file(path, ws3d, err)) {
        workspace_status_ = (from_preload ? "Preload error: " : "Load error: ") + err;
        if (from_preload) {
            show_toast(workspace_status_, true);
        }
        return false;
    }

    if (!opts_.demo_mode && live()) {
        if (ws3d.base.faults.size() > ipc::analyzer_max_nets) {
            workspace_status_ =
                "Restore aborted: " + std::to_string(ws3d.base.faults.size()) +
                " faults exceed analyzer limit (" + std::to_string(ipc::analyzer_max_nets) + ")";
            show_toast(workspace_status_, true);
            return false;
        }
        // Freerun = Configure + Freerun. Otherwise one Configure suffices when it arms the trigger
        // (armed preset) or disarms it (Off); only a disarmed preset with a real trigger needs
        // the trailing Disarm because Configure arms any non-Off trigger by itself.
        const bool restore_trigger_off = ws3d.base.trigger.kind == TriggerKind::none;
        const std::size_t analyzer_cmds =
            ws3d.base.analyzer_freerun ? 2u : ((ws3d.base.analyzer_armed || restore_trigger_off) ? 1u : 2u);
        const std::size_t cards_cmds = ws3d.has_3d_state ? 2u : 0u;
        const std::size_t batch_cmds = 2u + ws3d.base.faults.size() + analyzer_cmds + cards_cmds;
        const std::size_t btn_reserve =
            static_cast<std::size_t>(std::popcount(static_cast<uint32_t>(ws3d.base.buttons)));
        const std::size_t used_slots = controls_.queue.size() + btn_reserve;
        const std::size_t avail_slots =
            (used_slots < bench::Controls::capacity) ? (bench::Controls::capacity - used_slots) : 0u;
        if (batch_cmds > avail_slots) {
            workspace_status_ =
                "Restore aborted: batch requires " + std::to_string(batch_cmds) +
                " command slot(s) (" + std::to_string(ws3d.base.faults.size()) +
                " fault(s)), only " + std::to_string(avail_slots) + " available";
            show_toast(workspace_status_, true);
            return false;
        }
    }

    if (ws3d.has_3d_state) {
        OrbitCamera& cam = scene_.camera();
        cam.target = {
            std::clamp(ws3d.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm),
            std::clamp(ws3d.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm),
            std::clamp(ws3d.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm),
        };
        cam.yaw_deg = std::clamp(ws3d.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg);
        cam.pitch_deg = std::clamp(ws3d.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg);
        cam.distance_mm = std::clamp(ws3d.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm);
        cam.fov_deg = std::clamp(ws3d.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg);
        cam.ortho_mode = ws3d.camera.ortho_mode;
        cam.transitioning = false;
        cam.yaw_vel_deg_s = 0.0f;
        cam.pitch_vel_deg_s = 0.0f;
        cam.cancel_zoom();
        cam.yaw_magnet_active = false;
        cam.target_dirty = true;
        active_preset_ = std::clamp(ws3d.camera.preset, kCamPresetMin, kCamPresetMax);

        // A restored camera is authoritative: stop following the layout until the next Fit.
        auto_frame_ = false;
        fit_requested_ = false;

        layout_.right_open = ws3d.layout.right_open;
        layout_.full_bleed = ws3d.layout.full_bleed;
        layout_.bottom_px = std::clamp(ws3d.layout.bottom_px, 100.0f, 2000.0f);
        layout_.right_px = std::clamp(ws3d.layout.right_px, 300.0f, 2000.0f);
        layout_.vga_popped_out = ws3d.layout.vga_popped_out;
        layout_.mode = workspace_mode_from_int(ws3d.layout.workspace_mode);
        layout_.bottom_open = ws3d.layout.bottom_open;
        layout_.deck_open = ws3d.layout.deck_open;
        if (from_preload && opts_.workspace_explicit) {
            // An explicit --workspace mode on the command line wins over the file's saved mode.
            layout_.mode = opts_.initial_workspace;
            layout_.bottom_open = (layout_.mode == WorkspaceMode::Scope);
            layout_.deck_open = (layout_.mode != WorkspaceMode::Scope);
        }
        if (layout_.mode == WorkspaceMode::Video) {
            layout_.vga_popped_out = false; // Video always docks; normalise hand-edited files
        }
        if (from_preload && opts_.vga_monitor && layout_.mode != WorkspaceMode::Video) {
            layout_.vga_popped_out = true; // --vga-monitor keeps the monitor visible over Bench/Scope
        }
        // Visibility follows the restored state only (Video docks it, a popped-out monitor floats
        // over Bench/Scope), never whatever was on screen before the load.
        vga_.open = (layout_.mode == WorkspaceMode::Video) || layout_.vga_popped_out;
        show_pin_overlays_ = ws3d.layout.show_pin_overlays;
        set_theme(static_cast<ThemeId>(std::clamp(ws3d.layout.theme_id, 0, 1)));
        set_lighting_rig(static_cast<LightingRig>(std::clamp(ws3d.layout.lighting_rig, 0, 2)));

        probed_pmod_nets_ = ws3d.probed_pmod_nets;
        scroll_to_probed_net_.reset();

        const bool had_attached_acl_oled =
            (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0);
        const int prev_ssd_port = pmod_cards_.ssd_port;
        pmod_cards_ = ws3d.pmod_cards;
        bool detached_acl_oled_by_reassignment = false;
        bool detached_ssd_by_reassignment = false;
        if (from_preload) {
            if (opts_.initial_pmod_oled_port >= 0) {
                pmod_cards_.oled_port = opts_.initial_pmod_oled_port;
                if (opts_.initial_pmod_acl_port < 0 && pmod_cards_.acl_port == pmod_cards_.oled_port) {
                    pmod_cards_.acl_port = -1;
                }
                if (opts_.initial_pmod_ssd_port < 0 &&
                    (pmod_cards_.ssd_port == pmod_cards_.oled_port ||
                     pmod_cards_.ssd_dual_port == pmod_cards_.oled_port)) {
                    pmod_cards_.ssd_port = -1;
                    pmod_cards_.ssd_dual_port = -1;
                    detached_ssd_by_reassignment = true;
                }
            }
            if (opts_.initial_pmod_acl_port >= 0) {
                pmod_cards_.acl_port = opts_.initial_pmod_acl_port;
                if (opts_.initial_pmod_oled_port < 0 && pmod_cards_.oled_port == pmod_cards_.acl_port) {
                    pmod_cards_.oled_port = -1;
                }
                if (opts_.initial_pmod_ssd_port < 0 &&
                    (pmod_cards_.ssd_port == pmod_cards_.acl_port ||
                     pmod_cards_.ssd_dual_port == pmod_cards_.acl_port)) {
                    pmod_cards_.ssd_port = -1;
                    pmod_cards_.ssd_dual_port = -1;
                    detached_ssd_by_reassignment = true;
                }
            }
            if (opts_.initial_pmod_ssd_port >= 0) {
                pmod_cards_.ssd_port = opts_.initial_pmod_ssd_port;
                pmod_cards_.ssd_dual_port = opts_.initial_pmod_ssd_dual_port;
                if (opts_.initial_pmod_oled_port < 0 &&
                    pmod_cards_.oled_port >= 0 &&
                    (pmod_cards_.oled_port == pmod_cards_.ssd_port ||
                     pmod_cards_.oled_port == pmod_cards_.ssd_dual_port)) {
                    pmod_cards_.oled_port = -1;
                    detached_acl_oled_by_reassignment = true;
                }
                if (opts_.initial_pmod_acl_port < 0 &&
                    pmod_cards_.acl_port >= 0 &&
                    (pmod_cards_.acl_port == pmod_cards_.ssd_port ||
                     pmod_cards_.acl_port == pmod_cards_.ssd_dual_port)) {
                    pmod_cards_.acl_port = -1;
                    detached_acl_oled_by_reassignment = true;
                }
            }
            if (opts_.initial_acl_tilt_explicit) {
                pmod_cards_.acl_pitch_deg = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
                pmod_cards_.acl_roll_deg = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
            }
        }
        apply_tracked_pmod_state(current_tracked_pmod_state());
        sync_demo_acl_from_state();
        pmod_oled_tex_dirty_ = true;
        mark_pmod_cards_edited(PmodCardCmdScope::all);
        if (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0) {
            acl_oled_explicit_detach_intent_ = false;
            acl_oled_explicit_detach_rev_ = 0u;
            acl_oled_explicit_detach_history_ = false;
        } else {
            if (had_attached_acl_oled || ws3d.has_acl_oled_ports || detached_acl_oled_by_reassignment) {
                acl_oled_explicit_detach_intent_ = true;
                acl_oled_explicit_detach_rev_ = pmod_card_tracker_.acl_oled_rev();
            }
            // Explicit -1 in the file (or a reassignment detach) is sticky history;
            // a never-assigned workspace resets it.
            acl_oled_explicit_detach_history_ =
                ws3d.has_acl_oled_ports || detached_acl_oled_by_reassignment;
        }
        if (pmod_cards_.ssd_port >= 0) {
            ssd_explicit_detach_intent_ = false;
            ssd_explicit_detach_rev_ = 0u;
            ssd_explicit_detach_history_ = false;
        } else {
            if (prev_ssd_port >= 0 || ws3d.has_ssd_port || detached_ssd_by_reassignment) {
                ssd_explicit_detach_intent_ = true;
                ssd_explicit_detach_rev_ = pmod_card_tracker_.ssd_rev();
            }
            ssd_explicit_detach_history_ = ws3d.has_ssd_port || detached_ssd_by_reassignment;
        }
        external_dirty_ = true;
    }

    bench::WorkspaceConfig& cfg = ws3d.base;
    selected_net_ = std::clamp(
        static_cast<int>(cfg.trigger.net_id),
        0,
        static_cast<int>(std::size(kCanonicalNetItems)) - 1);
    selected_kind_ = std::clamp(static_cast<int>(cfg.trigger.kind), 0, 6);
    {
        // Normalise a legacy preset's mask to the Scope's mask policy (one selected bit for bus
        // Rising / Falling, whole bus for Any / X / Z) so the restored worker condition always
        // equals the condition the Scope displays and manual arm would send.
        const auto restored_kind = static_cast<TriggerKind>(selected_kind_);
        const unsigned width = std::max(1u, canonical_net_width(selected_net_));
        const uint64_t ws_mask = cfg.trigger.mask & net_bus_mask(width);
        cfg.trigger.mask = trigger_mask_for(restored_kind, width, trigger_selected_bit(ws_mask), ws_mask);
        cfg.trigger.expected = restored_kind == TriggerKind::value_eq
            ? (cfg.trigger.expected & cfg.trigger.mask)
            : cfg.trigger.mask;
    }
    pause_on_trigger_ = (cfg.trigger.pause_on_trigger != 0u);
    uint64_t loaded_ch_mask =
        (cfg.channel_mask != 0ULL)
            ? cfg.channel_mask
            : ((cfg.trigger.channel_mask != 0ULL) ? cfg.trigger.channel_mask : 0xFFFFFFFFFFFFFFFFULL);
    loaded_ch_mask |= required_probed_channel_mask();
    analyzer_channel_mask_ = loaded_ch_mask;
    cfg.channel_mask = loaded_ch_mask;
    cfg.trigger.channel_mask = loaded_ch_mask;

    const std::size_t pre_queue_size = controls_.queue.size();
    std::size_t refused_base_cmds = 0u;
    if (opts_.demo_mode) {
        demo_switches_ = cfg.switches;
        demo_buttons_ = cfg.buttons;
        demo_freerun_ = cfg.analyzer_freerun;
        demo_armed_ = false; // stay disarmed while the baseline is recorded
        demo_capture_end_ps_.reset();
        demo_trigger_ps_.reset();
        demo_pmod_faults_.fill(ipc::PmodPinFault::kNone);
        for (const auto& f : cfg.faults) {
            if (f.net_id >= ipc::kPmodBaseNetId &&
                f.net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
                demo_pmod_faults_[static_cast<std::size_t>(f.net_id - ipc::kPmodBaseNetId)] =
                    pmod_pin_fault_from_kind(f.kind);
            }
        }
        // Switches/buttons/faults changed without a toggle event: record the new source
        // and pin levels so waveforms match the board (skipped while frozen).
        record_demo_baseline();
        demo_armed_ = cfg.analyzer_armed && !cfg.analyzer_freerun;
        if (demo_armed_) {
            demo_arm_time_ps_ = demo_time_ps_; // arm after the baseline: it must not trigger itself
        }
        external_dirty_ = true;
    } else if (live()) {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = false;
        pending_arm_deferred_ = false;
        pending_configure_only_ = false;
        trigger_reconfig_rearm_ = false;
        trigger_reconfig_dirty_ = false;
        pending_arm_deferred_from_preload_ = false;
        if (!controls_.inputs(cfg.switches, cfg.buttons)) {
            ++refused_base_cmds;
        }
        if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) {
            ++refused_base_cmds;
        }
        for (const auto& f : cfg.faults) {
            if (!controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}))) {
                ++refused_base_cmds;
            }
        }

        TriggerConfig trig_cfg = cfg.trigger;
        trig_cfg.net_id = static_cast<uint32_t>(selected_net_);
        trig_cfg.kind = static_cast<TriggerKind>(selected_kind_);
        trig_cfg.channel_mask = loaded_ch_mask;
        trig_cfg.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
        // An explicit post_trigger_limit of 0 (stop right at the trigger) is preserved; the
        // 4,096-event default only applies when the workspace never set one.
        Message trig_msg{};
        pack_analyzer_configure(trig_msg, trig_cfg);

        bool queued_mask = false;
        if (cfg.analyzer_freerun) {
            const bool ok_cfg = controls_.command(trig_msg);
            const bool ok_ctrl = controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, loaded_ch_mask));
            if (!ok_cfg) ++refused_base_cmds;
            if (!ok_ctrl) ++refused_base_cmds;
            queued_mask = ok_cfg && ok_ctrl;
        } else if (cfg.analyzer_armed && trig_cfg.kind != TriggerKind::none) {
            // Configure is the single arming transaction (it arms a non-Off trigger itself).
            trig_msg.request_id = next_req_id_++;
            if (controls_.command(trig_msg)) {
                pending_arm_req_id_ = trig_msg.request_id;
                pending_arm_channel_mask_ = loaded_ch_mask;
                pending_arm_retrying_ = false;
                pending_arm_deferred_ = false;
                pending_configure_only_ = true;
                queued_mask = true;
            } else {
                ++refused_base_cmds;
            }
        } else {
            // Configure already disarms an Off trigger; a real trigger restored disarmed needs the
            // trailing Disarm because Configure would arm it.
            const bool ok_cfg = controls_.command(trig_msg);
            const bool ok_disarm = trig_cfg.kind == TriggerKind::none
                ? true
                : controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
            if (!ok_cfg) ++refused_base_cmds;
            if (!ok_disarm) ++refused_base_cmds;
            queued_mask = ok_cfg;
        }
        pending_probe_mask_sync_ = !queued_mask && !probed_pmod_nets_.empty();
    } else {
        pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
    }

    bool cards_queued_ok = true;
    // A base-only preset carries no 3D card state: keep any pending SSD pre-detach
    // (and its preload markers) so it still runs before an overlapping OLED/ACL assign.
    if (ws3d.has_3d_state) {
        pending_pmod_cards_from_preload_ = false;
        pending_pmod_ssd_from_preload_ = false;
        pending_pmod_ssd_pre_detach_ = false;
        pending_pmod_ssd_pre_detach_from_preload_ = false;
        bool acl_oled_pend = false;
        bool ssd_pend = false;
        bool ssd_detach_pend = false;
        cards_queued_ok = send_pmod_restore_transition(
            from_preload, acl_oled_pend, ssd_pend, ssd_detach_pend);
        if (from_preload && !opts_.demo_mode && live()) {
            pending_pmod_cards_from_preload_ = acl_oled_pend;
            pending_pmod_ssd_from_preload_ = ssd_pend;
            pending_pmod_ssd_pre_detach_from_preload_ = ssd_detach_pend;
        }
    }
    if (from_preload) {
        for (std::size_t i = pre_queue_size; i < controls_.queue.size(); ++i) {
            mark_action_from_preload(controls_.queue[i]);
        }
    }

    constexpr uint64_t kMaxSpan = 100'000'000'000'000ULL;
    const uint64_t loaded_span = (cfg.view_end_ps > cfg.view_start_ps)
        ? std::clamp<uint64_t>(cfg.view_end_ps - cfg.view_start_ps, 1000ULL, kMaxSpan)
        : 100'000ULL;
    view_start_ps_ = std::min(cfg.view_start_ps, std::numeric_limits<uint64_t>::max() - loaded_span);
    view_end_ps_ = view_start_ps_ + loaded_span;
    protocol_decoder_ = std::clamp(static_cast<int>(cfg.active_decoder), 0, 2);
    workspace_cfg_ = cfg;
    if (refused_base_cmds > 0u) {
        workspace_status_ =
            "Restore incomplete: " + std::to_string(refused_base_cmds) +
            " command(s) refused (queue full)";
        show_toast(workspace_status_, true);
        return false;
    } else if (!opts_.demo_mode && live() && ws3d.has_3d_state && !cards_queued_ok) {
        workspace_status_ = std::string("Loaded ") + path_str + " (3D Pmod cards queued)";
        show_toast(workspace_status_, false);
    } else {
        workspace_status_ = std::string(from_preload ? "Preloaded " : "Loaded ") + path_str;
    }
    return true;
}

void Bench3dApp::apply_pmod_fault_overlay(ipc::PmodPinVisual& pv, uint8_t fault) noexcept {
    pv.fault = fault;
    switch (fault) {
    case ipc::PmodPinFault::kStuck0:
        pv.level = ipc::PmodPinLevel::kLow;
        break;
    case ipc::PmodPinFault::kStuck1:
        pv.level = ipc::PmodPinLevel::kHigh;
        break;
    case ipc::PmodPinFault::kOpen:
        pv.level = ipc::PmodPinLevel::kZ;
        pv.direction = ipc::PmodPinDir::kHiZ;
        break;
    case ipc::PmodPinFault::kStuckX:
        pv.level = ipc::PmodPinLevel::kX;
        pv.direction = ipc::PmodPinDir::kConflict;
        break;
    case ipc::PmodPinFault::kInvert:
        if (pv.level == ipc::PmodPinLevel::kLow) {
            pv.level = ipc::PmodPinLevel::kHigh;
        } else if (pv.level == ipc::PmodPinLevel::kHigh) {
            pv.level = ipc::PmodPinLevel::kLow;
        }
        break;
    case ipc::PmodPinFault::kNone:
    default:
        break;
    }
}

std::array<ipc::PmodPinVisual, 32> Bench3dApp::synthesize_demo_pmod_pins(bool apply_faults) const noexcept {
    std::array<ipc::PmodPinVisual, 32> pins{};
    const uint8_t demo_leds = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
    const uint64_t tick_step = demo_time_ps_ / 1'000'000ULL;

    // JA1..JA4, JA7..JA10 (indices 0..7): LD0..LD7 push-pull output
    for (std::size_t i = 0u; i < 8u; ++i) {
        pins[i].direction = ipc::PmodPinDir::kOutput;
        pins[i].level = (((demo_leds >> i) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
    }

    // JB1..JB4 (indices 8..11): SPI CS_N, MOSI, MISO, SCLK
    pins[8].direction = ipc::PmodPinDir::kOutput;
    pins[8].level = demo_running_
        ? (((tick_step / 4ULL) & 1ULL) != 0ULL ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow)
        : ipc::PmodPinLevel::kLow;
    pins[9].direction = ipc::PmodPinDir::kOutput;
    pins[9].level = (((0xA5u >> (tick_step & 7ULL)) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
    pins[10].direction = ipc::PmodPinDir::kOutput;
    pins[10].level = ipc::PmodPinLevel::kLow;
    pins[11].direction = ipc::PmodPinDir::kOutput;
    pins[11].level = ((tick_step & 1ULL) != 0ULL) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;

    // JB7..JB10 (indices 12..15): BTN0..BTN3
    for (std::size_t i = 0u; i < 4u; ++i) {
        pins[12u + i].direction = ipc::PmodPinDir::kOutput;
        pins[12u + i].level = (((demo_buttons_ >> i) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
    }

    // JC1..JC2 (indices 16..17): I2C_SCL / I2C_SDA open-drain pulled high
    pins[16].direction = ipc::PmodPinDir::kOpenDrain;
    pins[16].level = ipc::PmodPinLevel::kHigh;
    pins[17].direction = ipc::PmodPinDir::kOpenDrain;
    pins[17].level = ipc::PmodPinLevel::kHigh;

    // JC3..JD10 (indices 18..31): GPIO / Hi-Z
    for (std::size_t i = 18u; i < 32u; ++i) {
        pins[i].direction = ipc::PmodPinDir::kHiZ;
        pins[i].level = ipc::PmodPinLevel::kZ;
    }

    if (apply_faults) {
        for (std::size_t i = 0u; i < 32u; ++i) {
            if (demo_pmod_faults_[i] != ipc::PmodPinFault::kNone) {
                apply_pmod_fault_overlay(pins[i], demo_pmod_faults_[i]);
            }
        }
    }
    return pins;
}

// Version-neutral wording unless the client genuinely fell back to IPC v11
// (visual region not attached); a missing/stale v12 sample is not a v11 fallback.
const char* Bench3dApp::pmod_unavailable_label() const noexcept {
    if (!live()) {
        return "Unavailable";
    }
    if (client_ && !client_->visual_attached()) {
        return "Unavailable (IPC v11)";
    }
    return "Unavailable (no visual sample)";
}

bool Bench3dApp::has_valid_pmod_visual() const noexcept {
    return opts_.demo_mode ||
           (live() && has_visual_state_ && ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u));
}

ipc::PmodPinVisual Bench3dApp::current_pmod_pin_visual(uint32_t net_id) const noexcept {
    ipc::PmodPinVisual pv{};
    pv.direction = ipc::PmodPinDir::kHiZ;
    pv.level = ipc::PmodPinLevel::kZ;
    if (net_id < ipc::kPmodBaseNetId || net_id >= ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
        return pv;
    }
    const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
    if (opts_.demo_mode) {
        return synthesize_demo_pmod_pins()[idx];
    }
    if (has_visual_state_ && live() && ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u)) {
        return visual_state_.pmod_pins[idx];
    }
    return pv;
}

bool Bench3dApp::is_pmod_net_probed(uint32_t net_id) const noexcept {
    return std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), net_id) != probed_pmod_nets_.end();
}

uint32_t Bench3dApp::compute_probed_pmod_mask() const noexcept {
    uint32_t mask = 0u;
    for (const uint32_t nid : probed_pmod_nets_) {
        if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
            mask |= (1u << (nid - ipc::kPmodBaseNetId));
        }
    }
    return mask;
}

uint64_t Bench3dApp::required_probed_channel_mask() const noexcept {
    uint64_t mask = 0ULL;
    for (const uint32_t nid : probed_pmod_nets_) {
        if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
            mask |= (1ULL << nid);
        }
    }
    return mask;
}

bool Bench3dApp::analyzer_is_capturing_or_armed() const noexcept {
    return analyzer_status_.state == AnalyzerState::armed ||
           analyzer_status_.state == AnalyzerState::triggered ||
           analyzer_status_.state == AnalyzerState::freerun ||
           analyzer_status_.state == AnalyzerState::captured;
}

bool Bench3dApp::has_pending_analyzer_command() const noexcept {
    if (pending_arm_deferred_ || pending_arm_req_id_.has_value() || pending_arm_retrying_) {
        return true;
    }
    for (const auto& act : controls_.queue) {
        if (act.message.op == Op::analyzer_configure || act.message.op == Op::analyzer_control) {
            return true;
        }
    }
    return false;
}

TriggerConfig Bench3dApp::build_current_trigger_config() const noexcept {
    TriggerConfig cfg{};
    cfg.kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
    cfg.net_id = static_cast<uint32_t>(std::clamp(
        selected_net_,
        0,
        static_cast<int>(std::size(kCanonicalNetItems)) - 1));
    // Mask policy (scope_truth.hpp): Rising / Falling on a bus watch ONE selected bit, Any / X / Z
    // watch the whole bus, = Value keeps its explicit (in-range) mask.
    const unsigned width = canonical_net_width(static_cast<int>(cfg.net_id));
    const uint64_t ws_mask = workspace_cfg_.trigger.mask & net_bus_mask(std::max(1u, width));
    cfg.mask = trigger_mask_for(cfg.kind, width, trigger_selected_bit(ws_mask), ws_mask);
    cfg.expected = cfg.kind == TriggerKind::value_eq ? (workspace_cfg_.trigger.expected & cfg.mask) : cfg.mask;
    cfg.qual_enabled = workspace_cfg_.trigger.qual_enabled;
    cfg.qual_net_id = workspace_cfg_.trigger.qual_net_id;
    cfg.qual_mask = workspace_cfg_.trigger.qual_mask;
    cfg.qual_expected = workspace_cfg_.trigger.qual_expected;
    cfg.channel_mask = analyzer_channel_mask_;
    // Explicit 0 = stop acquiring at the trigger itself (never silently widened to 4,096).
    cfg.post_trigger_limit = workspace_cfg_.trigger.post_trigger_limit;
    cfg.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
    return cfg;
}

ProbeMaskSyncAction Bench3dApp::probe_mask_sync_decision() const noexcept {
    ProbeMaskSyncInput in{};
    in.required_mask = required_probed_channel_mask();
    in.status_seq = analyzer_status_.status_seq;
    in.active_mask = analyzer_status_.active_config.channel_mask;
    in.awaiting_status_poll = analyzer_status_fence_.awaiting_poll;
    in.command_pending = has_pending_analyzer_command();
    in.capturing_or_armed = analyzer_is_capturing_or_armed();
    return decide_probe_mask_sync(in);
}

bool Bench3dApp::send_probe_mask_configure() {
    switch (probe_mask_sync_decision()) {
    case ProbeMaskSyncAction::keep_pending:
        pending_probe_mask_sync_ = true;
        return false;
    case ProbeMaskSyncAction::clear:
        pending_probe_mask_sync_ = false;
        return true;
    case ProbeMaskSyncAction::send:
        break;
    }
    const TriggerConfig cfg = widen_probe_config(analyzer_status_.active_config, required_probed_channel_mask());
    // Stay pending after a successful enqueue: the flag is only cleared
    // once a fenced-fresh status (polled after the command ack) shows the
    // mask applied.
    pending_probe_mask_sync_ = true;
    return controls_.command(ipc::pack_analyzer_configure(cfg));
}

void Bench3dApp::toggle_probe_net(uint32_t net_id, bool force_enable, bool silent) {
    const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
    if (meta == nullptr) {
        return;
    }
    const auto it = std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), net_id);
    if (it != probed_pmod_nets_.end()) {
        if (force_enable) {
            if (!layout_.bottom_open) {
                set_workspace_mode(WorkspaceMode::Scope);
            }
            scroll_to_probed_net_ = net_id;
            external_dirty_ = true;
            return;
        }
        probed_pmod_nets_.erase(it);
        if (scroll_to_probed_net_.has_value() && *scroll_to_probed_net_ == net_id) {
            scroll_to_probed_net_.reset();
        }
        if (!silent) {
            show_toast(std::string("Removed probe ") + meta->name + " (Net " + std::to_string(net_id) + ")");
        }
        external_dirty_ = true;
        return;
    }
    if (probed_pmod_nets_.size() >= 16u) {
        if (!silent) {
            show_toast("Maximum 16 Pmod probes active", true);
        }
        return;
    }
    probed_pmod_nets_.push_back(net_id);
    if (!layout_.bottom_open) {
        set_workspace_mode(WorkspaceMode::Scope);
    }
    const float target_bottom = 286.0f + static_cast<float>(std::min<std::size_t>(probed_pmod_nets_.size(), 3u)) * 24.0f;
    if (layout_.bottom_px < target_bottom) {
        layout_.bottom_px = target_bottom;
    }
    scroll_to_probed_net_ = net_id;

    const uint64_t ch_bit = 1ULL << net_id;
    const bool mask_changed = (analyzer_channel_mask_ & ch_bit) == 0ULL;
    analyzer_channel_mask_ |= ch_bit;
    const bool worker_missing_bit = !opts_.demo_mode && live() &&
        (analyzer_status_.status_seq == 0u || (analyzer_status_.active_config.channel_mask & ch_bit) == 0ULL);
    bool deferred_sync = false;
    if ((mask_changed || pending_probe_mask_sync_ || worker_missing_bit) && !opts_.demo_mode && live()) {
        pending_probe_mask_sync_ = true;
        if (!send_probe_mask_configure()) {
            deferred_sync = true;
        }
    }
    if (!silent) {
        if (deferred_sync) {
            show_toast(std::string("Probed ") + meta->name + " locally; worker channel mask will sync when disarmed/re-armed");
        } else {
            show_toast(std::string("Probed ") + meta->name + " (Net " + std::to_string(net_id) + ")");
        }
    }
    external_dirty_ = true;
}

void Bench3dApp::inject_pin_fault(uint32_t net_id, FaultKind kind) {
    const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
    if (meta == nullptr) {
        if (opts_.demo_mode) {
            show_toast("Demo faults apply to Pmod JA..JD nets (27\xE2\x80\x93" "58)", true);
        }
        return;
    }
    if (opts_.demo_mode) {
        const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
        demo_pmod_faults_[idx] = pmod_pin_fault_from_kind(kind);
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            const uint64_t t_ps = demo_time_ps_;
            emit_demo_pmod_pin_events_at(t_ps, idx, idx + 1u);
            if ((t_ps / 1'000'000ULL) != prev_step) {
                emit_demo_spi_pmod_events();
            }
        }
        show_toast(std::string("Injected ") + std::string(fault_kind_name(kind)) + " on " + meta->name);
        external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) {
            show_toast("Board powered off (SW8): power on to inject faults", true);
            return;
        }
        if (!controls_.command(pack_fault_inject({net_id, kind, 1ULL}))) {
            show_toast("Command queue full: fault request dropped", true);
        } else {
            show_toast(std::string("Fault inject queued: ") + std::string(fault_kind_name(kind)) + " on " + meta->name);
        }
        external_dirty_ = true;
    } else {
        show_toast("Connect to a live worker or use Demo mode to inject faults", true);
    }
}

void Bench3dApp::clear_pin_fault(uint32_t net_id) {
    const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
    if (meta == nullptr) {
        return;
    }
    if (opts_.demo_mode) {
        const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
        demo_pmod_faults_[idx] = ipc::PmodPinFault::kNone;
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            const uint64_t t_ps = demo_time_ps_;
            emit_demo_pmod_pin_events_at(t_ps, idx, idx + 1u);
            if ((t_ps / 1'000'000ULL) != prev_step) {
                emit_demo_spi_pmod_events();
            }
        }
        show_toast(std::string("Cleared fault on ") + meta->name);
        external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) {
            show_toast("Board powered off (SW8): power on to clear faults", true);
            return;
        }
        if (!controls_.command(pack_fault_clear(net_id))) {
            show_toast("Command queue full: fault request dropped", true);
        } else {
            show_toast(std::string("Fault clear queued on ") + meta->name);
        }
        external_dirty_ = true;
    }
}

bool Bench3dApp::matches_board_highlight(uint32_t ch_net_id) const noexcept {
    // HighlightBus: a Hardware Deck control, an AR pin label or a 3D click pulse names its nets.
    if (deck_hover_.valid()) {
        return deck_hover_.lights_net(ch_net_id);
    }
    if (ar_hover_.valid()) {
        return ar_hover_.lights_net(ch_net_id);
    }
    if (click_pulse_t_ > 0.0f && click_pulse_.valid()) {
        return click_pulse_.lights_net(ch_net_id);
    }
    const auto& active_hit = scene_.hovered().has_value() ? scene_.hovered() : scene_.selected();
    if (!active_hit.has_value()) {
        return false;
    }
    if (active_hit->kind == PickHit::Kind::PmodPin) {
        return ch_net_id == active_hit->id;
    }
    const PartSpec* part = find_part_by_id(active_hit->id);
    if (part == nullptr) {
        return false;
    }
    switch (part->kind) {
    case PartKind::SlideSwitch:
        return part->interactive && ch_net_id == 16u;
    case PartKind::LedSmd:
        return part->signal_net_id == 18 && ch_net_id == 18u;
    case PartKind::TactButton:
        return part->signal_net_id == 17 && ch_net_id == 17u;
    case PartKind::Heatsink:
        return ch_net_id == 0u;
    case PartKind::PmodHeader2x6:
        if (part->id == 28u) {
            return ch_net_id >= 27u && ch_net_id <= 34u;
        }
        if (part->id == 29u) {
            return (ch_net_id >= 21u && ch_net_id <= 25u) || (ch_net_id >= 35u && ch_net_id <= 42u);
        }
        if (part->id == 30u) {
            return ch_net_id == 10u || ch_net_id == 11u || ch_net_id == 26u ||
                   (ch_net_id >= 43u && ch_net_id <= 50u);
        }
        if (part->id == 31u) {
            return ch_net_id >= 51u && ch_net_id <= 58u;
        }
        return false;
    default:
        return false;
    }
}

void Bench3dApp::clear_live_vga() noexcept {
    vga_.last_epoch = 0u;
    vga_.info = ipc::VgaFrameInfo{};
    vga_.signal = static_cast<uint32_t>(ipc::VgaSignal::NoSignal);
    vga_.source = static_cast<uint32_t>(ipc::VgaSource::Unbound);
    vga_.has_frame = false;
    vga_.tex_dirty = false;
    vga_.fps_ema = 0.0;
    vga_.last_frame_ns = 0u;
    vga_.demo_frame_seq = 0u;
}

void Bench3dApp::poll_vga(uint64_t now_ns) {
    if (!client_ || !client_->vga_attached()) {
        if (vga_.source != static_cast<uint32_t>(ipc::VgaSource::Unbound) ||
            vga_.signal != static_cast<uint32_t>(ipc::VgaSignal::NoSignal) ||
            vga_.has_frame) {
            clear_live_vga();
            external_dirty_ = true;
        }
        return;
    }
    const ipc::VgaVisualRegion* reg = client_->vga_region();
    if (reg == nullptr) {
        return;
    }
    const uint32_t next_source = static_cast<uint32_t>(ipc::get_vga_source_state(*reg));
    const uint32_t next_signal = static_cast<uint32_t>(ipc::get_vga_live_signal(*reg));
    if (next_source != vga_.source || next_signal != vga_.signal) {
        vga_.source = next_source;
        vga_.signal = next_signal;
        external_dirty_ = true;
    }

    ipc::VgaFrameInfo next_info{};
    if (!ipc::read_vga_frame(*reg, vga_.last_epoch, next_info, vga_.rgb444.data(), ipc::kVgaMaxPixels)) {
        return;
    }
    if (next_info.width == 0u || next_info.height == 0u ||
        next_info.width > ipc::kVgaMaxWidth || next_info.height > ipc::kVgaMaxHeight) {
        vga_.last_epoch = next_info.epoch;
        return;
    }
    if (vga_.rgb444.size() < ipc::kVgaMaxPixels) {
        vga_.rgb444.assign(ipc::kVgaMaxPixels, 0u);
    }
    if (vga_.rgba.size() < std::size_t{ipc::kVgaMaxPixels} * 4u) {
        vga_.rgba.assign(std::size_t{ipc::kVgaMaxPixels} * 4u, 0u);
    }
    const std::size_t total_px = static_cast<std::size_t>(next_info.width) * next_info.height;
    const uint32_t valid_rows = std::min(next_info.rows_valid, next_info.height);
    const std::size_t valid_px = static_cast<std::size_t>(next_info.width) * valid_rows;
    if (valid_px < total_px) {
        std::fill(
            vga_.rgb444.begin() + static_cast<std::ptrdiff_t>(valid_px),
            vga_.rgb444.begin() + static_cast<std::ptrdiff_t>(total_px),
            uint16_t{0u});
    }
    ipc::vga_rgb444_to_rgba8(vga_.rgb444.data(), total_px, vga_.rgba.data());
    vga_.last_epoch = next_info.epoch;
    vga_.info = next_info;
    vga_.has_frame = true;
    vga_.tex_dirty = true;
    external_dirty_ = true;

    if ((next_info.flags & ipc::kVgaFrameComplete) != 0u) {
        if (vga_.last_frame_ns != 0u && now_ns > vga_.last_frame_ns) {
            const double frame_dt_s = static_cast<double>(now_ns - vga_.last_frame_ns) * 1e-9;
            if (frame_dt_s > 1e-6) {
                const double inst_fps = 1.0 / frame_dt_s;
                constexpr double kAlpha = 0.2;
                vga_.fps_ema = (vga_.fps_ema <= 0.0)
                    ? inst_fps
                    : ((1.0 - kAlpha) * vga_.fps_ema + kAlpha * inst_fps);
            }
        }
        vga_.last_frame_ns = now_ns;
    }
}

} // namespace vzlab::bench3d_app
