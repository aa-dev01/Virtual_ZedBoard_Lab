#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/scope_truth.hpp"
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

namespace {

bool pmod_bay_matches_net(int bay, uint32_t net_id) noexcept {
    switch (bay) {
    case 0: return net_id >= 27u && net_id <= 34u;
    case 1: return (net_id >= 21u && net_id <= 25u) || (net_id >= 35u && net_id <= 42u);
    case 2: return net_id == 10u || net_id == 11u || net_id == 26u || (net_id >= 43u && net_id <= 50u);
    case 3: return net_id >= 51u && net_id <= 58u;
    default: return false;
    }
}

} // namespace

bool Bench3dApp::tick(float dt_s) {
    // Bug #5 fix: sanitize dt_s before any time/cycle casts.
    dt_s = std::isfinite(dt_s) ? std::clamp(dt_s, 0.0f, 0.25f) : 0.0f;
    const auto now = monotonic_ns();
    bool changed = tick_project();

    if (render_rate_shows_fps_ && last_render_ns_ && now - last_render_ns_ >= 250'000'000ULL) {
        render_rate_shows_fps_ = false; external_dirty_ = changed = true;
    }
    if (!(layout_.deck_open && last_deck_h_ > 0.0f) && !(layout_.right_open && active_right_tab_ == 0)) release_ui_held_buttons();
    if (toast_remaining_s_ > 0.0f && !palette_open_) { toast_remaining_s_ = std::max(0.0f, toast_remaining_s_ - dt_s); changed = true; }
    if (slow_pulse_t_ > 0.0f) { slow_pulse_t_ = std::max(0.0f, slow_pulse_t_ - dt_s / 0.14f); changed = true; }
    if (click_pulse_t_ > 0.0f) {
        click_pulse_t_ = std::max(0.0f, click_pulse_t_ - dt_s);
        if (click_pulse_t_ <= 0.0f) click_pulse_ = {};
        changed = true;
    }
    if (!opts_.deterministic && step_oled_phosphor_and_mark_dirty(dt_s)) changed = true;

    if (opts_.demo_mode) {
        if (tick_slow_motion(dt_s)) changed = true;
        bool update_vga = vga_.open && (!vga_.has_frame || (!opts_.deterministic && vga_.info.sim_time_ps != demo_time_ps_));
        if (demo_running_ && !opts_.deterministic) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            const uint64_t next_ps = demo_time_ps_ + static_cast<uint64_t>(std::max(1.0f, dt_s * 1e9f));
            const uint64_t next_step = next_ps / 1'000'000ULL;
            if (next_step > prev_step) {
                const uint64_t first = (next_step - prev_step > 64ULL) ? (next_step - 63ULL) : (prev_step + 1ULL);
                for (uint64_t s = first; s <= next_step; ++s) { demo_time_ps_ = s * 1'000'000ULL; emit_demo_spi_pmod_events(); }
            }
            demo_time_ps_ = next_ps;
            if (pmod_cards_.ssd_port >= 0) {
                demo_ssd_accum_s_ += dt_s;
                if (demo_ssd_accum_s_ >= 0.5f) {
                    demo_ssd_value_ = static_cast<uint8_t>(demo_ssd_value_ + static_cast<uint32_t>(demo_ssd_accum_s_ / 0.5f));
                    demo_ssd_accum_s_ = std::fmod(demo_ssd_accum_s_, 0.5f);
                }
            }
            if (vga_.open) update_vga = true;
            changed = true;
        }
        if (update_vga) { fill_demo_vga_smpte(opts_.deterministic ? 0ULL : demo_time_ps_); changed = true; }
        if (!workspace_preloaded_ && !opts_.workspace_preload.empty()) {
            workspace_preloaded_ = true;
            if (!apply_workspace_file(opts_.workspace_preload, true)) workspace_preload_failed_ = true;
            changed = true;
        }
        return changed;
    }

    if (!client_ && !connecting_.valid() && now >= retry_connect_ns_) {
        const auto path = opts_.socket_path;
        auto* cancel = &cancel_connect_;
        connecting_ = std::async(std::launch::async, [path, cancel]() {
            std::string reason;
            if (!verify_trusted_socket_path(path, reason)) throw ipc::Error("untrusted or missing socket: " + reason);
            // Bug #2 fix: cooperative cancellation during handshake on shutdown.
            return std::make_unique<VerifiedControlClient>(path, cancel);
        });
    }
    if (connecting_.valid() && connecting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            client_ = connecting_.get();
            reset_session_state();
            status_message_ = "Connected; awaiting settled worker snapshot"; status_is_error_ = false;
            changed = true;
        } catch (const std::exception& e) {
            user_restart_in_flight_ = slow_resume_after_restart_ = false;
            reset_session_state();
            status_message_ = e.what(); status_is_error_ = true;
            retry_connect_ns_ = now + 500'000'000ULL;
            changed = true;
        }
    }

    if (!client_) return changed;

    try {
        Snapshot next{};
        if (client_->snapshot(next)) {
            if (next.state != State::running) {
                throughput_ = 0.0;
            } else if (has_snapshot_ && snapshot_.state == State::running && next.generation == snapshot_.generation &&
                       next.wall_ns > snapshot_.wall_ns && next.cycles >= snapshot_.cycles) {
                const double dt_w = static_cast<double>(next.wall_ns - snapshot_.wall_ns) * 1e-9;
                const double inst = static_cast<double>(next.cycles - snapshot_.cycles) / dt_w;
                const double alpha = 1.0 - std::exp(-dt_w / 0.25);
                throughput_ = (throughput_ <= 0.0) ? inst : (throughput_ + alpha * (inst - throughput_));
            } else if (has_snapshot_ && (next.generation != snapshot_.generation || next.cycles < snapshot_.cycles)) {
                throughput_ = 0.0;
            }
            if (has_snapshot_ && analyzer_events_generation_ && next.generation != analyzer_events_generation_) {
                analyzer_events_.clear(); analyzer_read_cursor_.reset(); frozen_trigger_ps_.reset();
            }
            analyzer_events_generation_ = next.generation;
            snapshot_ = next; has_snapshot_ = changed = true;

            if (user_restart_in_flight_ && live() && (!restart_had_snapshot_ || snapshot_.generation != restart_origin_generation_)) {
                if (slow_resume_after_restart_ && snapshot_.mode == 0u && slow_clock_.active() && board_power_on_) {
                    slow_running_ = true; slow_clock_.reset();
                }
                slow_resume_after_restart_ = user_restart_in_flight_ = restart_had_snapshot_ = false;
                restart_origin_generation_ = 0ULL;
            }
            if (controls_.queue.empty()) {
                controls_.switches = static_cast<uint32_t>(next.signals[16].bits);
                controls_.buttons = static_cast<uint32_t>(next.signals[17].bits);
                committed_switches_ = static_cast<uint8_t>(next.signals[16].bits & 0xFFu);
                committed_buttons_ = static_cast<uint8_t>(next.signals[17].bits & 0x1Fu);
            }
            if (live() && !user_restart_in_flight_) {
                if (power_on_pending_switches_ &&
                    (!board_power_on_ || static_cast<uint32_t>(*power_on_pending_switches_) == controls_.switches ||
                     controls_.inputs(*power_on_pending_switches_, controls_.buttons))) {
                    power_on_pending_switches_.reset();
                }
                if (power_on_pending_resume_ && !power_on_pending_switches_ &&
                    (!board_power_on_ || slow_clock_.active() || controls_.command(Op::resume))) {
                    power_on_pending_resume_ = false;
                }
            }
            if (!opts_.workspace_preload.empty() && !workspace_preloaded_ && live()) {
                workspace_preloaded_ = true;
                if (!apply_workspace_file(opts_.workspace_preload, true)) workspace_preload_failed_ = true;
                changed = true;
            }
        }

        for (const auto& reply : client_->receive()) {
            changed = true;
            if (reply.kind == Kind::session_lost) throw ipc::Error("worker session lost; pending actions discarded");
            if (controls_.queue.empty() || reply.request_id != controls_.queue.front().message.request_id) continue;
            auto& act = controls_.queue.front();
            if (reply.kind != Kind::completed || act.complete) continue;
            const bool is_card_op = (act.message.op == kOpPmodAclSet || act.message.op == kOpPmodSsdSet);

            if (reply.status == again) {
                if (preload_req_ids_.erase(reply.request_id) > 0u) front_retry_from_preload_ = true;
                if (is_card_op) (void)pmod_card_tracker_.on_reply(false, true, pmod_sync_.acl_oled_pending, pmod_sync_.ssd_pending || pmod_sync_.ssd_pre_detach);
                if (pending_arm_req_id_ && reply.request_id == *pending_arm_req_id_) { pending_arm_req_id_.reset(); pending_arm_retrying_ = true; }
                act.sent = false; act.message.request_id = 0; retry_send_ns_ = now + 10'000'000ULL;
                status_message_ = "Worker queue full: pending command retained"; status_is_error_ = false;
            } else if (reply.status) {
                const bool is_preload = preload_req_ids_.contains(reply.request_id);
                if (pending_arm_req_id_ && reply.request_id == *pending_arm_req_id_) {
                    pending_arm_req_id_.reset(); pending_arm_retrying_ = pending_arm_deferred_ = pending_configure_only_ = false;
                }
                bool cancelled_shock = false;
                if (is_card_op) {
                    const auto dec = pmod_card_tracker_.on_reply(false, false, pmod_sync_.acl_oled_pending,
                                                                 pmod_sync_.ssd_pending || pmod_sync_.ssd_pre_detach,
                                                                 pmod_card_visual_fallback(has_visual_state_, visual_state_));
                    if (dec.should_rollback) apply_pmod_rollback(dec.restore_state, dec.rollback_acl_oled, dec.rollback_ssd, cancelled_shock);
                    if (dec.resync_acl_oled) pmod_sync_.acl_oled_pending = true;
                    if (dec.resync_ssd) pmod_sync_.ssd_pending = true;
                }
                ++controls_.rejected;
                if (act.message.op == Op::restart) {
                    slow_resume_after_restart_ = user_restart_in_flight_ = restart_had_snapshot_ = false;
                    restart_origin_generation_ = 0ULL;
                }
                status_message_ = "Command rejected: " + std::to_string(reply.status) + " " + reply.diagnostic;
                status_is_error_ = true;
                if (is_preload) { workspace_preload_failed_ = true; workspace_status_ = "Preload error: " + status_message_; }
                show_toast(cancelled_shock ? (status_message_ + "; Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed") : status_message_, true);
                pop_front_control_action();
            } else {
                if (is_card_op) {
                    const auto dec = pmod_card_tracker_.on_reply(true, false, pmod_sync_.acl_oled_pending,
                                                                 pmod_sync_.ssd_pending || pmod_sync_.ssd_pre_detach,
                                                                 pmod_card_visual_fallback(has_visual_state_, visual_state_));
                    if (dec.acked_acl_oled_detached && pmod_sync_.acl_oled_detach_intent &&
                        dec.acked_acl_oled_rev >= pmod_sync_.acl_oled_detach_rev && !pmod_sync_.acl_oled_pending) {
                        pmod_sync_.acl_oled_detach_intent = false; pmod_sync_.acl_oled_detach_rev = 0u;
                    }
                    if (dec.acked_ssd_detached && pmod_sync_.ssd_detach_intent &&
                        dec.acked_ssd_rev >= pmod_sync_.ssd_detach_rev && !pmod_sync_.ssd_pending && !pmod_sync_.ssd_pre_detach) {
                        pmod_sync_.ssd_detach_intent = false; pmod_sync_.ssd_detach_rev = 0u;
                    }
                    if (dec.acked_ssd && !dec.more_ssd_queued && !pmod_sync_.ssd_pending && !pmod_sync_.ssd_pre_detach &&
                        pmod_card_tracker_.last_accepted_state()) {
                        const auto& acc = *pmod_card_tracker_.last_accepted_state();
                        if (pmod_cards_.ssd_port != acc.ssd_port || pmod_cards_.ssd_dual_port != acc.ssd_dual_port) {
                            pmod_cards_.ssd_port = acc.ssd_port; pmod_cards_.ssd_dual_port = acc.ssd_dual_port;
                            prune_stale_card_selection(); external_dirty_ = true;
                        }
                    }
                    if (dec.should_rollback) {
                        bool cs = false;
                        apply_pmod_rollback(dec.restore_state, dec.rollback_acl_oled, dec.rollback_ssd, cs);
                        if (cs) show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
                    }
                }
                if (pending_arm_req_id_ && reply.request_id == *pending_arm_req_id_) {
                    pending_configure_only_ = pending_arm_retrying_ = false; pending_arm_req_id_.reset();
                }
                act.complete = true; act.boundary = reply.boundary; act.snapshot_serial = reply.value;
                if (act.message.op == Op::advance) slow_pulse_t_ = 1.0f;
                if (act.message.op == Op::analyzer_configure || act.message.op == Op::analyzer_control) analyzer_status_fence_.on_command_acked();
                if (act.message.op == Op::inputs) {
                    const auto sw = static_cast<uint8_t>(act.message.value & 0xFFu), bt = static_cast<uint8_t>(act.message.extra & 0x1Fu);
                    if (committed_switches_ && committed_buttons_) stamp_input_markers(reply.time_ps, *committed_switches_, sw, *committed_buttons_, bt);
                    committed_switches_ = sw; committed_buttons_ = bt;
                }
                status_message_ = "Confirmed cmd " + std::to_string(reply.command_id) + " @ " + std::to_string(reply.time_ps) + " ps";
                status_is_error_ = false;
                if (act.message.op == Op::fault_inject) {
                    const FaultConfig fc = unpack_fault_inject(act.message);
                    if (const auto* m = find_pmod_pin_meta(fc.net_id)) show_toast("Injected " + std::string(fault_kind_name(fc.kind)) + " on " + m->name);
                } else if (act.message.op == Op::fault_clear) {
                    if (const auto* m = find_pmod_pin_meta(unpack_fault_clear(act.message))) show_toast(std::string("Cleared fault on ") + m->name);
                }
                if (has_snapshot_ && snapshot_.boundary >= act.boundary && snapshot_.serial >= act.snapshot_serial) pop_front_control_action();
            }
        }

        if (has_snapshot_) {
            AnalyzerStatus next_st{};
            if (latest_analyzer_status(client_->region(), next_st)) {
                analyzer_status_ = next_st;
                const bool pt = analyzer_status_.pause_triggered != 0u;
                if (pt && !prev_pause_triggered_ && slow_clock_.active() && slow_running_) {
                    slow_running_ = false; slow_clock_.reset(); show_toast("Paused on analyzer trigger");
                }
                prev_pause_triggered_ = pt; changed = true;
            }
            analyzer_status_fence_.on_status_polled();
            if (pending_probe_mask_sync_ && probe_mask_sync_decision() == ProbeMaskSyncAction::clear) pending_probe_mask_sync_ = false;
            if (!analyzer_paused_) {
                const bool had = !analyzer_events_.empty();
                read_analyzer_events_since(client_->region(), analyzer_read_cursor_, analyzer_events_);
                if (!had && !analyzer_events_.empty() && !pending_view_range_) { fit_waveform_requested_ = changed = true; }
                frozen_trigger_ps_ = analyzer_status_.trigger_hit ? std::make_optional(analyzer_status_.trigger_time_ps) : std::nullopt;
            }
        }

        if (tick_slow_motion(dt_s)) changed = true;
        if (!controls_.queue.empty()) {
            auto& act = controls_.queue.front();
            if (act.complete && has_snapshot_ && snapshot_.boundary >= act.boundary && snapshot_.serial >= act.snapshot_serial) {
                pop_front_control_action(); changed = true;
            } else if (!act.sent && now >= retry_send_ns_) {
                if (!act.message.request_id) act.message.request_id = next_req_id_++;
                if (front_retry_from_preload_) { preload_req_ids_.insert(act.message.request_id); front_retry_from_preload_ = false; }
                if (pending_arm_retrying_ && act.message.op == Op::analyzer_configure) {
                    pending_arm_req_id_ = act.message.request_id; pending_arm_retrying_ = false;
                }
                act.sent = client_->send(act.message);
                if (!act.sent) retry_send_ns_ = now + 10'000'000ULL;
                changed = true;
            }
        }

        const auto queue_has_room = [&](std::size_t n) {
            return controls_.queue.size() + n + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity;
        };
        if (trigger_reconfig_rearm_ && live() && !has_pending_analyzer_command()) {
            if (!trigger_reconfig_dirty_) trigger_reconfig_rearm_ = false;
            else if (queue_trigger_reconfigure()) { trigger_reconfig_dirty_ = false; changed = true; }
        }
        if (live() && pending_probe_mask_sync_ && !pending_arm_req_id_ && analyzer_status_.status_seq > 0u &&
            !analyzer_is_capturing_or_armed() && !has_pending_analyzer_command() && queue_has_room(1u)) {
            if (send_probe_mask_configure()) changed = true;
        }
        if (live()) {
            for (int step_i = 0; step_i < 3 && queue_has_room(1u); ++step_i) {
                const auto st = next_pmod_card_flush_step(pmod_sync_.acl_oled_pending, pmod_sync_.ssd_pending, pmod_sync_.ssd_pre_detach, pmod_cards_.ssd_port);
                if (st == PmodCardFlushStep::none) break;
                if (st == PmodCardFlushStep::ssd_pre_detach) {
                    if (!enqueue_pmod_ssd_detach()) break;
                    if (pmod_sync_.ssd_pre_detach_from_preload && !controls_.queue.empty()) mark_action_from_preload(controls_.queue.back());
                    pmod_sync_.ssd_pre_detach = pmod_sync_.ssd_pre_detach_from_preload = false;
                } else if (st == PmodCardFlushStep::ssd_detach || st == PmodCardFlushStep::ssd_attach) {
                    if (!send_pmod_ssd_command()) break;
                    if (pmod_sync_.ssd_from_preload && !controls_.queue.empty()) mark_action_from_preload(controls_.queue.back());
                    pmod_sync_.ssd_from_preload = false;
                } else if (st == PmodCardFlushStep::acl_oled) {
                    if (!send_pmod_cards_command()) break;
                    if (pmod_sync_.acl_oled_from_preload && !controls_.queue.empty()) mark_action_from_preload(controls_.queue.back());
                    pmod_sync_.acl_oled_from_preload = false;
                }
                changed = true;
            }
            if (pmod_sync_.shock_pending) {
                if (pmod_sync_.shock_port < 0 || pmod_cards_.acl_port != pmod_sync_.shock_port) {
                    pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
                    show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true); changed = true;
                } else if (pmod_cards_.acl_free_fall) {
                    pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
                    show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 Free-Fall is enabled", true); changed = true;
                } else if (!pmod_sync_.acl_oled_pending && pmod_cards_.acl_port >= 0 && queue_has_room(1u) &&
                           enqueue_pmod_cards_command(true, pmod_sync_.shock_mg, pmod_sync_.shock_dur_ms)) {
                    pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1; changed = true;
                }
            }
        }

        if (!live()) {
            const bool had = has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_ || has_live_pmod_ssd_;
            visual_state_ = {}; has_visual_state_ = visual_expired_ = has_visual_v11_baseline_ = false;
            last_visual_epoch_ = last_v11_time_ps_ = last_v11_cycles_ = last_v11_leds_ = 0u;
            v11_advance_without_visual_since_.reset(); visual_attach_wait_since_.reset();
            clear_live_oled(); clear_live_pmod_cards();
            pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
            if (had) changed = true;
        } else if (client_->visual_attached()) {
            const auto steady_now = SteadyClock::now();
            if (!visual_attach_wait_since_) visual_attach_wait_since_ = steady_now;
            const uint64_t cur_leds = snapshot_.signals[18].bits & 0xFFu;
            const bool v11_prog = has_visual_v11_baseline_ &&
                (snapshot_.time_ps != last_v11_time_ps_ || snapshot_.cycles != last_v11_cycles_ || cur_leds != last_v11_leds_);
            auto handle_stall = [&]() {
                if (!has_visual_state_) return;
                if (snapshot_.state == static_cast<uint32_t>(State::paused)) { v11_advance_without_visual_since_.reset(); return; }
                if (v11_prog) {
                    if (!v11_advance_without_visual_since_) v11_advance_without_visual_since_ = steady_now;
                    else if ((steady_now - *v11_advance_without_visual_since_) >= kVisualStaleTimeout) {
                        visual_state_ = {}; has_visual_state_ = false; visual_expired_ = true;
                        v11_advance_without_visual_since_.reset();
                        clear_live_oled(); clear_live_pmod_cards(); changed = true;
                    }
                }
            };
            BoardVisualState nv{};
            if (client_->read_visual(nv)) {
                const bool valid = (nv.flags & kVisualFlagValid) != 0u, fresh = (nv.epoch != last_visual_epoch_);
                if (!valid) {
                    if (has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_ || has_live_pmod_ssd_ || fresh) {
                        visual_state_ = {}; has_visual_state_ = false; last_visual_epoch_ = nv.epoch;
                        v11_advance_without_visual_since_.reset(); clear_live_oled(); clear_live_pmod_cards(); changed = true;
                    }
                } else if (fresh) {
                    visual_state_ = nv; last_visual_epoch_ = nv.epoch; has_visual_state_ = true; visual_expired_ = false;
                    v11_advance_without_visual_since_.reset(); changed = true;
                    if (nv.flags & kVisualFlagOled0Valid) {
                        const auto& ov = nv.oled[0];
                        if (!oled_live_uploaded_ || ov.frame_seq != last_oled_frame_seq_) {
                            oled_.vdd_on = oled_.vbat_on = true;
                            oled_.display_on = ov.display_on != 0u; oled_.inverted = ov.inverted != 0u;
                            oled_.entire_on = ov.entire_on != 0u; oled_.contrast = ov.contrast;
                            oled_.start_line = oled_.com_scan_desc = oled_.display_offset = oled_.seg_remap = 0u;
                            oled_.frame_seq = ov.frame_seq; oled_.gddram = ov.gddram;
                            if (opts_.deterministic || !oled_live_uploaded_) { oled_.phosphor.fill(0.0f); oled_.step_phosphor(1.0f); }
                            else oled_.step_phosphor(dt_s);
                            last_oled_frame_seq_ = ov.frame_seq; oled_live_uploaded_ = oled_dirty_ = true;
                        }
                    } else if (oled_live_uploaded_) clear_live_oled();

                    if (nv.flags & kVisualFlagOled1Valid) {
                        const auto& ov1 = nv.oled[1];
                        if (!has_live_pmod_oled_ || ov1.frame_seq != last_pmod_oled_frame_seq_ ||
                            ov1.display_on != live_pmod_oled_.display_on || ov1.inverted != live_pmod_oled_.inverted ||
                            ov1.entire_on != live_pmod_oled_.entire_on || ov1.contrast != live_pmod_oled_.contrast ||
                            ov1.gddram != live_pmod_oled_.gddram) {
                            live_pmod_oled_ = ov1; last_pmod_oled_frame_seq_ = ov1.frame_seq; has_live_pmod_oled_ = true;
                            renderer_.upload_pmod_oled_gddram(live_pmod_oled_.gddram.data()); pmod_oled_tex_dirty_ = false;
                        }
                    } else if (has_live_pmod_oled_) {
                        live_pmod_oled_ = {}; last_pmod_oled_frame_seq_ = 0u; has_live_pmod_oled_ = pmod_oled_tex_dirty_ = false;
                        renderer_.upload_pmod_oled_gddram(nullptr);
                    }
                    live_pmod_acl_port_ = nv.pmod_acl.acl_port; live_pmod_oled_port_ = nv.pmod_acl.oled_port;
                    if (nv.flags & kVisualFlagPmodAclValid) { live_pmod_acl_ = nv.pmod_acl; has_live_pmod_acl_ = true; }
                    else { live_pmod_acl_ = {}; live_pmod_acl_.acl_port = live_pmod_acl_port_; live_pmod_acl_.oled_port = live_pmod_oled_port_; has_live_pmod_acl_ = false; }
                    if (nv.flags & kVisualFlagPmodSsdValid) { live_pmod_ssd_ = nv.pmod_ssd; has_live_pmod_ssd_ = true; }
                    else { live_pmod_ssd_ = {}; has_live_pmod_ssd_ = false; }
                } else handle_stall();
            } else handle_stall();
            has_visual_v11_baseline_ = true; last_v11_time_ps_ = snapshot_.time_ps; last_v11_cycles_ = snapshot_.cycles; last_v11_leds_ = cur_leds;
        }
        {
            const uint64_t pe = vga_.last_epoch; const uint32_t ps = vga_.signal, psrc = vga_.source;
            poll_vga(now);
            if (vga_.last_epoch != pe || vga_.signal != ps || vga_.source != psrc) changed = true;
        }
    } catch (const std::exception& e) {
        controls_.lost += controls_.queue.size();
        if (client_) client_->close();
        reset_session_state();
        status_message_ = std::string(e.what()) + "; pending actions discarded"; status_is_error_ = true;
        client_.reset(); retry_connect_ns_ = now + 100'000'000ULL; changed = true;
    }
    return changed;
}

void Bench3dApp::set_theme(ThemeId next) {
    if (active_theme_ != next) { active_theme_ = settings_.theme = next; theme_dirty_ = external_dirty_ = true; save_studio_settings(); }
}

void Bench3dApp::set_lighting_rig(LightingRig next) {
    if (active_rig_ != next) { active_rig_ = settings_.rig = next; renderer_.set_backdrop_theme(active_theme_, active_rig_); external_dirty_ = true; save_studio_settings(); }
}

void Bench3dApp::release_ui_held_buttons() { for (unsigned b = 0u; b < ui_btn_held_.size(); ++b) set_ui_button_hold(b, false); }
bool Bench3dApp::ui_button_engaged(unsigned b) const noexcept { return b < ui_btn_held_.size() && (ui_btn_held_[b] || ui_btn_latched_[b]); }

void Bench3dApp::set_ui_button_hold(unsigned b, bool held) {
    if (b >= ui_btn_held_.size() || ui_btn_held_[b] == held) return;
    const bool before = ui_button_engaged(b);
    ui_btn_held_[b] = held;
    if (before != ui_button_engaged(b)) press_button(b, ui_button_engaged(b), ButtonSource::Panel);
}

void Bench3dApp::set_ui_button_latch(unsigned b, bool latched) {
    if (b >= ui_btn_latched_.size() || ui_btn_latched_[b] == latched) return;
    const bool before = ui_button_engaged(b);
    ui_btn_latched_[b] = latched;
    if (before != ui_button_engaged(b)) press_button(b, ui_button_engaged(b), ButtonSource::Panel);
    external_dirty_ = true;
}

void Bench3dApp::unlatch_all_buttons() { for (unsigned b = 0u; b < ui_btn_latched_.size(); ++b) set_ui_button_latch(b, false); }

void Bench3dApp::apply_panel_button_holds() {
    for (unsigned b = 0u; b < panel_hold_req_.size(); ++b) { set_ui_button_hold(b, panel_hold_req_[b]); panel_hold_req_[b] = false; }
    if (latch_consumed_item_ && ImGui::GetActiveID() != latch_consumed_item_) latch_consumed_item_ = 0u;
}

void Bench3dApp::clear_live_oled() noexcept {
    if (oled_live_uploaded_) { oled_.clear(); oled_.phosphor.fill(0.0f); oled_.display_on = oled_live_uploaded_ = false; oled_dirty_ = true; }
    last_oled_frame_seq_ = 0u;
}

void Bench3dApp::clear_live_pmod_cards() noexcept {
    live_pmod_acl_ = {}; live_pmod_acl_port_ = live_pmod_oled_port_ = kPmodPortDetached;
    has_live_pmod_acl_ = has_live_pmod_ssd_ = false; live_pmod_ssd_ = {};
    if (has_live_pmod_oled_) { live_pmod_oled_ = {}; has_live_pmod_oled_ = false; pmod_oled_tex_dirty_ = true; }
    last_pmod_oled_frame_seq_ = 0u;
}

bool Bench3dApp::has_pending_pmod_cards_command() const noexcept {
    return std::any_of(controls_.queue.begin(), controls_.queue.end(),
                       [](const auto& a) { return a.message.op == kOpPmodAclSet || a.message.op == kOpPmodSsdSet; });
}

void Bench3dApp::pop_front_control_action() noexcept {
    if (controls_.queue.empty()) return;
    if (const uint64_t id = controls_.queue.front().message.request_id) preload_req_ids_.erase(id);
    controls_.queue.pop_front();
}

void Bench3dApp::mark_action_from_preload(bench::Action& act) {
    if (!act.message.request_id) act.message.request_id = next_req_id_++;
    preload_req_ids_.insert(act.message.request_id);
}

void Bench3dApp::mark_pmod_cards_edited(PmodCardCmdScope scope) noexcept { (void)pmod_card_tracker_.mark_edited(scope); }

bool Bench3dApp::is_card_hit_valid(const PickHit& hit) const noexcept {
    if (hit.kind != PickHit::Kind::PmodCard) return true;
    if (hit.card_part_id == kPmodCardPartIdOled) return pmod_cards_.oled_port >= 0 && hit.card_port == pmod_cards_.oled_port;
    if (hit.card_part_id == kPmodCardPartIdAcl) return pmod_cards_.acl_port >= 0 && hit.card_port == pmod_cards_.acl_port;
    if (hit.card_part_id == kPmodCardPartIdSsd) return pmod_cards_.ssd_port >= 0 && hit.card_port == pmod_cards_.ssd_port;
    return false;
}

bool Bench3dApp::has_matching_live_pmod_acl(int expected_port) const noexcept {
    return !opts_.demo_mode && live() && expected_port >= 0 && expected_port <= 3 && has_live_pmod_acl_ &&
           live_pmod_acl_port_ == static_cast<uint8_t>(expected_port) && live_pmod_acl_.acl_port == static_cast<uint8_t>(expected_port);
}

void Bench3dApp::prune_stale_card_selection() noexcept {
    if (const auto& s = scene_.selected(); s && !is_card_hit_valid(*s)) scene_.set_selected(std::nullopt);
    if (const auto& h = scene_.hovered(); h && !is_card_hit_valid(*h)) scene_.set_hovered(std::nullopt);
    if (pressed_hit_ && !is_card_hit_valid(*pressed_hit_)) pressed_hit_.reset();
}

PmodCardTrackedState Bench3dApp::current_tracked_pmod_state() const noexcept {
    return normalize_pmod_card_state({
        pmod_cards_.oled_port, pmod_cards_.acl_port, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg,
        pmod_cards_.acl_yaw_deg, pmod_cards_.acl_free_fall, pmod_cards_.acl_vibration,
        pmod_cards_.acl_vib_amp_g, pmod_cards_.acl_vib_freq_hz, pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port});
}

void Bench3dApp::apply_tracked_pmod_state(const PmodCardTrackedState& st) noexcept {
    const auto n = normalize_pmod_card_state(st);
    pmod_cards_.oled_port = n.oled_port; pmod_cards_.acl_port = n.acl_port;
    pmod_cards_.acl_pitch_deg = n.acl_pitch_deg; pmod_cards_.acl_roll_deg = n.acl_roll_deg; pmod_cards_.acl_yaw_deg = n.acl_yaw_deg;
    pmod_cards_.acl_free_fall = n.acl_free_fall; pmod_cards_.acl_vibration = n.acl_vibration;
    pmod_cards_.acl_vib_amp_g = n.acl_vib_amp_g; pmod_cards_.acl_vib_freq_hz = n.acl_vib_freq_hz;
    pmod_cards_.ssd_port = n.ssd_port; pmod_cards_.ssd_dual_port = n.ssd_dual_port;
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

bool Bench3dApp::enqueue_pmod_cards_command(bool include_shock, uint16_t shock_mg, uint16_t shock_dur_ms) {
    apply_tracked_pmod_state(current_tracked_pmod_state());
    if (pmod_cards_.acl_port < 0) dragging_acl_card_ = false;
    if (pmod_sync_.shock_pending && (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != pmod_sync_.shock_port)) {
        pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
        if (!include_shock) show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
    }
    prune_stale_card_selection();
    sync_demo_acl_from_state();
    if (include_shock && opts_.demo_mode) { pmod_acl_demo_.trigger_shock(4u); acl_.trigger_shock(4u); }
    external_dirty_ = true;
    if (opts_.demo_mode) { if (pmod_cards_.oled_port >= 0) pmod_oled_tex_dirty_ = true; return true; }
    if (!live() || (include_shock && pmod_cards_.acl_free_fall)) return false;

    PmodAclCommand cmd{};
    cmd.version = kPmodAclCmdVersion;
    if (pmod_cards_.acl_free_fall) cmd.flags |= kPmodAclCmdFreeFall;
    if (pmod_cards_.acl_vibration) cmd.flags |= kPmodAclCmdVibration;
    if (include_shock) { cmd.flags |= kPmodAclCmdShock; cmd.shock_mg = shock_mg; cmd.shock_dur_ms = shock_dur_ms; }
    cmd.acl_port = (pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3) ? static_cast<uint8_t>(pmod_cards_.acl_port) : kPmodPortDetached;
    cmd.oled_port = (pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3) ? static_cast<uint8_t>(pmod_cards_.oled_port) : kPmodPortDetached;
    cmd.pitch_mdeg = std::clamp(static_cast<int32_t>(std::llround(pmod_cards_.acl_pitch_deg * 1000.0)), -90000, 90000);
    cmd.roll_mdeg = std::clamp(static_cast<int32_t>(std::llround(pmod_cards_.acl_roll_deg * 1000.0)), -90000, 90000);
    cmd.yaw_mdeg = std::clamp(static_cast<int32_t>(std::llround(pmod_cards_.acl_yaw_deg * 1000.0)), -180000, 180000);
    cmd.vib_amp_mg = std::clamp(static_cast<int32_t>(std::llround(pmod_cards_.acl_vib_amp_g * 1000.0)), 0, 16000);
    cmd.vib_freq_mhz = std::clamp(static_cast<int32_t>(std::llround(pmod_cards_.acl_vib_freq_hz * 1000.0)), 0, 500000);
    if (controls_.command(pack_pmod_acl_set(cmd))) {
        pmod_card_tracker_.record_enqueued(current_tracked_pmod_state(), PmodCardCmdScope::acl_oled);
        return true;
    }
    return false;
}

void Bench3dApp::apply_pmod_rollback(const PmodCardTrackedState& restore, bool rb_acl_oled, bool rb_ssd, bool& cancelled_shock) noexcept {
    if (rb_acl_oled) {
        pmod_sync_.acl_oled_pending = pmod_sync_.acl_oled_from_preload = pmod_sync_.acl_oled_detach_intent = false;
        pmod_sync_.acl_oled_detach_rev = 0u;
    }
    if (rb_ssd) {
        pmod_sync_.ssd_pending = pmod_sync_.ssd_from_preload = pmod_sync_.ssd_pre_detach =
            pmod_sync_.ssd_pre_detach_from_preload = pmod_sync_.ssd_detach_intent = false;
        pmod_sync_.ssd_detach_rev = 0u;
    }
    const int rej_acl = pmod_cards_.acl_port;
    const auto norm = normalize_pmod_card_state(restore);
    if (rb_acl_oled && rb_ssd) {
        apply_tracked_pmod_state(norm);
    } else if (rb_acl_oled) {
        pmod_cards_.oled_port = norm.oled_port; pmod_cards_.acl_port = norm.acl_port;
        pmod_cards_.acl_pitch_deg = norm.acl_pitch_deg; pmod_cards_.acl_roll_deg = norm.acl_roll_deg; pmod_cards_.acl_yaw_deg = norm.acl_yaw_deg;
        pmod_cards_.acl_free_fall = norm.acl_free_fall; pmod_cards_.acl_vibration = norm.acl_vibration;
        pmod_cards_.acl_vib_amp_g = norm.acl_vib_amp_g; pmod_cards_.acl_vib_freq_hz = norm.acl_vib_freq_hz;
    } else if (rb_ssd) {
        const bool hit = pmod_sync_.acl_oled_pending && norm.ssd_port >= 0 &&
            (norm.ssd_port == pmod_cards_.oled_port || norm.ssd_port == pmod_cards_.acl_port ||
             (norm.ssd_dual_port >= 0 && (norm.ssd_dual_port == pmod_cards_.oled_port || norm.ssd_dual_port == pmod_cards_.acl_port)));
        if (hit) {
            pmod_cards_.ssd_port = pmod_cards_.ssd_dual_port = -1;
            pmod_sync_.ssd_pre_detach = pmod_sync_.ssd_detach_intent = true;
            pmod_sync_.ssd_pre_detach_from_preload = pmod_sync_.acl_oled_from_preload;
            pmod_sync_.ssd_detach_rev = pmod_card_tracker_.ssd_rev();
        } else {
            pmod_cards_.ssd_port = norm.ssd_port; pmod_cards_.ssd_dual_port = norm.ssd_dual_port;
        }
    }
    if (rb_acl_oled) {
        if (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != rej_acl) dragging_acl_card_ = false;
        if (pmod_sync_.shock_pending && (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != pmod_sync_.shock_port)) {
            pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1; cancelled_shock = true;
        }
        sync_demo_acl_from_state();
        if (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0) pmod_sync_.acl_oled_detach_history = false;
    }
    if (rb_ssd && pmod_cards_.ssd_port >= 0) pmod_sync_.ssd_detach_history = false;
    prune_stale_card_selection(); external_dirty_ = true;
}

bool Bench3dApp::send_pmod_cards_command() {
    if (enqueue_pmod_cards_command(false) || opts_.demo_mode) { pmod_sync_.acl_oled_pending = false; return true; }
    pmod_sync_.acl_oled_pending = live() || pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0 || pmod_sync_.acl_oled_detach_intent;
    return false;
}

bool Bench3dApp::enqueue_pmod_ssd_detach() {
    if (opts_.demo_mode) return true;
    if (!live()) return false;
    PmodSsdCommand cmd{kPmodSsdCmdVersion, 0u, kPmodPortDetached, kPmodPortDetached};
    if (!controls_.command(pack_pmod_ssd_set(cmd))) return false;
    auto st = current_tracked_pmod_state(); st.ssd_port = st.ssd_dual_port = -1;
    pmod_card_tracker_.record_enqueued(st, PmodCardCmdScope::ssd);
    return true;
}

bool Bench3dApp::send_pmod_ssd_command() {
    if (pmod_cards_.ssd_port >= 0 &&
        (pmod_cards_.ssd_port == pmod_cards_.oled_port || pmod_cards_.ssd_port == pmod_cards_.acl_port ||
         (pmod_cards_.ssd_dual_port >= 0 && (pmod_cards_.ssd_dual_port == pmod_cards_.oled_port || pmod_cards_.ssd_dual_port == pmod_cards_.acl_port)))) {
        const auto fb = pmod_card_tracker_.last_accepted_state().value_or(pmod_card_visual_fallback(has_visual_state_, visual_state_));
        pmod_cards_.ssd_port = fb.ssd_port; pmod_cards_.ssd_dual_port = fb.ssd_dual_port;
        apply_tracked_pmod_state(current_tracked_pmod_state());
        if (pmod_sync_.ssd_from_preload) {
            workspace_preload_failed_ = true;
            workspace_status_ = "Preload error: pending Pmod SSD assignment cancelled (header occupied by ACL/OLED)";
        }
        pmod_sync_.ssd_pending = pmod_sync_.ssd_from_preload = pmod_sync_.ssd_detach_intent = false;
        pmod_sync_.ssd_detach_rev = 0u;
        if (pmod_cards_.ssd_port >= 0) pmod_sync_.ssd_detach_history = false;
        prune_stale_card_selection(); external_dirty_ = true;
        show_toast("Pending Pmod SSD assignment cancelled \xE2\x80\x94 header occupied by ACL/OLED", true);
        return false;
    }
    apply_tracked_pmod_state(current_tracked_pmod_state());
    prune_stale_card_selection(); external_dirty_ = true;
    if (opts_.demo_mode) { pmod_sync_.ssd_pending = false; return true; }
    if (!live()) { pmod_sync_.ssd_pending = (pmod_cards_.ssd_port >= 0) || pmod_sync_.ssd_detach_intent; return false; }
    PmodSsdCommand cmd{kPmodSsdCmdVersion, 0u,
                       (pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_port <= 3) ? static_cast<uint8_t>(pmod_cards_.ssd_port) : kPmodPortDetached,
                       (pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_dual_port >= 0 && pmod_cards_.ssd_dual_port <= 3)
                           ? static_cast<uint8_t>(pmod_cards_.ssd_dual_port) : kPmodPortDetached};
    if (controls_.command(pack_pmod_ssd_set(cmd))) {
        pmod_card_tracker_.record_enqueued(current_tracked_pmod_state(), PmodCardCmdScope::ssd);
        pmod_sync_.ssd_pending = false; return true;
    }
    pmod_sync_.ssd_pending = true; return false;
}

bool Bench3dApp::send_pmod_restore_transition(bool from_preload, bool& out_acl, bool& out_ssd, bool& out_det) {
    out_acl = out_ssd = out_det = false;
    if (opts_.demo_mode || !live()) {
        const bool a = send_pmod_cards_command(), s = send_pmod_ssd_command();
        out_acl = !a; out_ssd = !s; return a && s;
    }
    const auto target = current_tracked_pmod_state();
    apply_tracked_pmod_state(target);
    const auto cur = pmod_card_tracker_.last_accepted_state().value_or(pmod_card_visual_fallback(has_visual_state_, visual_state_));
    auto hits_ssd = [](int p, const PmodCardTrackedState& s) { return p >= 0 && (p == s.ssd_port || (s.ssd_dual_port >= 0 && p == s.ssd_dual_port)); };
    auto hits_cards = [](int p, const PmodCardTrackedState& s) { return p >= 0 && (p == s.acl_port || p == s.oled_port); };
    const bool acl_hits = hits_ssd(target.acl_port, cur) || hits_ssd(target.oled_port, cur);
    const bool ssd_hits = hits_cards(target.ssd_port, cur) || (target.ssd_dual_port >= 0 && hits_cards(target.ssd_dual_port, cur));
    const bool uncertain = !pmod_card_tracker_.empty() || pmod_sync_.acl_oled_pending || pmod_sync_.ssd_pending;

    auto defer_all = [&]() {
        pmod_sync_.ssd_pre_detach = pmod_sync_.acl_oled_pending = true;
        pmod_sync_.ssd_pending = target.ssd_port >= 0;
        out_det = out_acl = from_preload; out_ssd = from_preload && target.ssd_port >= 0;
        return false;
    };
    if (uncertain || (acl_hits && ssd_hits)) {
        if (!enqueue_pmod_ssd_detach()) return defer_all();
        const bool a = send_pmod_cards_command();
        const bool s = target.ssd_port >= 0 ? send_pmod_ssd_command() : (pmod_sync_.ssd_pending = false, true);
        out_acl = from_preload && !a; out_ssd = from_preload && !s; return a && s;
    }
    if (acl_hits) {
        if (!send_pmod_ssd_command()) return defer_all();
        const bool a = send_pmod_cards_command(); out_acl = from_preload && !a; return a;
    }
    const bool a = send_pmod_cards_command(), s = send_pmod_ssd_command();
    out_acl = from_preload && !a; out_ssd = from_preload && !s; return a && s;
}

void Bench3dApp::request_pmod_acl_shock(uint16_t amp_mg, uint16_t dur_ms) {
    if (opts_.demo_mode) { pmod_acl_demo_.trigger_shock(4u); acl_.trigger_shock(4u); external_dirty_ = true; return; }
    if (!live()) { show_toast("Connect to a live worker to inject Shock Impulse", true); return; }
    if (pmod_cards_.acl_port < 0) { show_toast("Attach Pmod ACL to a header before injecting Shock Impulse", true); return; }
    if (pmod_cards_.acl_free_fall) {
        pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
        show_toast("Shock Impulse suppressed while Free-Fall is enabled \xE2\x80\x94 disable Free-Fall first", true); return;
    }
    if (!pmod_sync_.acl_oled_pending && enqueue_pmod_cards_command(true, amp_mg, dur_ms)) {
        pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1; return;
    }
    pmod_sync_.shock_pending = true; pmod_sync_.shock_port = pmod_cards_.acl_port;
    pmod_sync_.shock_mg = amp_mg; pmod_sync_.shock_dur_ms = dur_ms;
    show_toast("Command queue busy \xE2\x80\x94 Shock Impulse queued to send once", false);
}

bool Bench3dApp::set_pmod_oled_port(int port) {
    const int d = (port >= 0 && port <= 3) ? port : -1;
    if (d >= 0 && d == pmod_cards_.acl_port) { show_toast(std::string("Port ") + pmod_port_name(d) + " is occupied by Pmod ACL", true); return false; }
    if (d >= 0 && (d == pmod_cards_.ssd_port || d == pmod_cards_.ssd_dual_port)) { show_toast(std::string("Port ") + pmod_port_name(d) + " is occupied by Pmod SSD", true); return false; }
    if (d == pmod_cards_.oled_port) return true;
    pmod_cards_.oled_port = d;
    mark_pmod_cards_edited(PmodCardCmdScope::acl_oled);
    const bool det = (pmod_cards_.oled_port < 0 && pmod_cards_.acl_port < 0);
    pmod_sync_.acl_oled_detach_intent = pmod_sync_.acl_oled_detach_history = det;
    pmod_sync_.acl_oled_detach_rev = det ? pmod_card_tracker_.acl_oled_rev() : 0u;
    send_pmod_cards_command(); external_dirty_ = true; return true;
}

bool Bench3dApp::set_pmod_acl_port(int port) {
    const int d = (port >= 0 && port <= 3) ? port : -1;
    if (d >= 0 && d == pmod_cards_.oled_port) { show_toast(std::string("Port ") + pmod_port_name(d) + " is occupied by Pmod OLED", true); return false; }
    if (d >= 0 && (d == pmod_cards_.ssd_port || d == pmod_cards_.ssd_dual_port)) { show_toast(std::string("Port ") + pmod_port_name(d) + " is occupied by Pmod SSD", true); return false; }
    if (d == pmod_cards_.acl_port) return true;
    pmod_cards_.acl_port = d;
    mark_pmod_cards_edited(PmodCardCmdScope::acl_oled);
    const bool det = (pmod_cards_.oled_port < 0 && pmod_cards_.acl_port < 0);
    pmod_sync_.acl_oled_detach_intent = pmod_sync_.acl_oled_detach_history = det;
    pmod_sync_.acl_oled_detach_rev = det ? pmod_card_tracker_.acl_oled_rev() : 0u;
    send_pmod_cards_command(); external_dirty_ = true; return true;
}

bool Bench3dApp::set_pmod_ssd_port(int port, int dual_port) {
    const int dp = (port >= 0 && port <= 3) ? port : -1;
    int dd = (dp >= 0 && dual_port >= 0 && dual_port <= 3 && dual_port != dp) ? dual_port : -1;
    if (dd >= 0 && !((dp == 0 && dd == 1) || (dp == 2 && dd == 3))) dd = -1;
    if (dp >= 0 && (dp == pmod_cards_.oled_port || (dd >= 0 && dd == pmod_cards_.oled_port))) { show_toast("Header is occupied by Pmod OLED", true); return false; }
    if (dp >= 0 && (dp == pmod_cards_.acl_port || (dd >= 0 && dd == pmod_cards_.acl_port))) { show_toast("Header is occupied by Pmod ACL", true); return false; }
    if (dp == pmod_cards_.ssd_port && dd == pmod_cards_.ssd_dual_port) return true;
    pmod_cards_.ssd_port = dp; pmod_cards_.ssd_dual_port = dd;
    mark_pmod_cards_edited(PmodCardCmdScope::ssd);
    pmod_sync_.ssd_detach_intent = pmod_sync_.ssd_detach_history = (dp < 0);
    pmod_sync_.ssd_detach_rev = (dp < 0) ? pmod_card_tracker_.ssd_rev() : 0u;
    send_pmod_ssd_command(); external_dirty_ = true; return true;
}

void Bench3dApp::detach_pmod_bay(int bay) {
    if (bay < 0 || bay > 3) return;
    if (pmod_cards_.oled_port == bay) set_pmod_oled_port(-1);
    else if (pmod_cards_.acl_port == bay) set_pmod_acl_port(-1);
    else if (pmod_cards_.ssd_port == bay || pmod_cards_.ssd_dual_port == bay) set_pmod_ssd_port(-1, -1);
}

const char* Bench3dApp::pmod_bay_occupant(int bay) const noexcept {
    if (bay < 0 || bay > 3) return nullptr;
    if (pmod_cards_.oled_port == bay) return "OLED";
    if (pmod_cards_.acl_port == bay) return "ACL";
    if (pmod_cards_.ssd_port == bay || pmod_cards_.ssd_dual_port == bay) return pmod_cards_.ssd_dual_port >= 0 ? "SSD 2\xC3\x97" : "SSD";
    return nullptr;
}

void Bench3dApp::reset_session_state() noexcept {
    if (!opts_.workspace_preload.empty() && workspace_preloaded_ && !workspace_preload_failed_ &&
        (!preload_req_ids_.empty() || front_retry_from_preload_ || pending_arm_deferred_from_preload_ ||
         pmod_sync_.acl_oled_from_preload || pmod_sync_.ssd_from_preload || pmod_sync_.ssd_pre_detach_from_preload)) {
        workspace_preload_failed_ = true;
        workspace_status_ = "Preload error: worker session interrupted during workspace restore";
    }
    controls_.reset(); pmod_card_tracker_.reset();
    slow_running_ = prev_pause_triggered_ = false;
    if (!user_restart_in_flight_) { slow_resume_after_restart_ = restart_had_snapshot_ = false; restart_origin_generation_ = 0ULL; }
    slow_clock_.reset(); committed_switches_.reset(); committed_buttons_.reset(); clear_input_markers();
    pmod_sync_.shock_pending = false; pmod_sync_.shock_port = -1;
    has_snapshot_ = has_visual_state_ = visual_expired_ = has_visual_v11_baseline_ = dragging_acl_card_ = false;
    snapshot_ = {}; visual_state_ = {};
    last_visual_epoch_ = last_v11_time_ps_ = last_v11_cycles_ = last_v11_leds_ = 0u;
    v11_advance_without_visual_since_.reset(); visual_attach_wait_since_.reset();
    clear_live_oled(); clear_live_vga(); renderer_.clear_vga(); clear_live_pmod_cards();

    const auto plan = plan_pmod_card_reconnect_sync(current_tracked_pmod_state(), pmod_sync_.ssd_detach_intent, pmod_sync_.acl_oled_detach_intent);
    pmod_sync_.acl_oled_pending = plan.pending_acl_oled; pmod_sync_.ssd_pending = plan.pending_ssd; pmod_sync_.ssd_pre_detach = plan.pending_ssd_pre_detach;
    pmod_sync_.acl_oled_from_preload = pmod_sync_.ssd_from_preload = pmod_sync_.ssd_pre_detach_from_preload = false;
    analyzer_status_ = {}; analyzer_status_fence_.reset(); analyzer_events_.clear(); analyzer_read_cursor_.reset();
    analyzer_events_generation_ = 0u; frozen_trigger_ps_.reset(); pending_view_range_.reset();
    throughput_ = 0.0; pacing_mode_ = opts_.pacing;
    pending_arm_req_id_.reset();
    pending_arm_retrying_ = pending_arm_deferred_ = pending_configure_only_ = trigger_reconfig_rearm_ =
        trigger_reconfig_dirty_ = pending_arm_deferred_from_preload_ = front_retry_from_preload_ = false;
    preload_req_ids_.clear();
    for (uint32_t nid : probed_pmod_nets_) if (nid >= kPmodBaseNetId && nid < kPmodBaseNetId + kPmodPinCount) analyzer_channel_mask_ |= (1ULL << nid);
    pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
    keyboard_mask_ = mouse_mask_ = panel_mask_ = 0u;
    accepted_key_buttons_.fill(false); ui_btn_held_.fill(false); ui_btn_latched_.fill(false); panel_hold_req_.fill(false);
    latch_consumed_item_ = 0u; external_dirty_ = true;
}

bool Bench3dApp::live() const noexcept {
    return !opts_.demo_mode && client_ && ipc::load(client_->region().alive) && has_snapshot_ &&
           snapshot_.boundary && snapshot_.state != State::faulted && snapshot_.state != State::exited;
}

void Bench3dApp::select_preset(int idx) noexcept {
    active_preset_ = std::clamp(idx, 0, 4);
    scene_.camera().apply_preset(static_cast<CameraPreset>(active_preset_), opts_.deterministic);
    if (active_preset_ == static_cast<int>(CameraPreset::IsometricDesk) || active_preset_ == static_cast<int>(CameraPreset::TopDown)) {
        request_board_fit(opts_.deterministic);
    } else {
        auto_frame_ = fit_requested_ = false;
    }
    external_dirty_ = true;
}

void Bench3dApp::toggle_switch(unsigned bit) {
    if (bit >= 8u) return;
    note_onboarding_step(0);
    if (opts_.demo_mode) {
        demo_switches_ ^= static_cast<uint8_t>(1u << bit);
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t ps = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            push_input_marker(input_markers_, {demo_time_ps_, input_marker_label(true, static_cast<int>(bit), ((demo_switches_ >> bit) & 1u) != 0u), 16u});
            append_demo_event_at(demo_time_ps_, 16u, demo_switches_);
            append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
            emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, 8u);
            if (demo_time_ps_ / 1'000'000ULL != ps) emit_demo_spi_pmod_events();
        }
        external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) { off_switches_ ^= static_cast<uint8_t>(1u << bit); external_dirty_ = true; return; }
        controls_.toggle(bit);
    }
}

void Bench3dApp::press_button(unsigned bit, bool down, ButtonSource src) {
    uint32_t& sm = (src == ButtonSource::Keyboard) ? keyboard_mask_ : (src == ButtonSource::Pointer3d ? mouse_mask_ : panel_mask_);
    if (down && bit < 5u) note_onboarding_step(1);
    if (opts_.demo_mode) {
        if (bit < 7u) {
            sm = down ? (sm | (1u << bit)) : (sm & ~(1u << bit));
            down = (((keyboard_mask_ | mouse_mask_ | panel_mask_) >> bit) & 1u) != 0u;
        }
        const uint16_t mask = static_cast<uint16_t>(1u << bit);
        if (bit < 5u) {
            const bool was = (demo_buttons_ & mask) != 0u;
            if (down != was) {
                demo_buttons_ = down ? static_cast<uint16_t>(demo_buttons_ | mask) : static_cast<uint16_t>(demo_buttons_ & ~mask);
                if (down) ++demo_press_count_;
                if (!analyzer_paused_ && board_power_on_) {
                    const uint64_t ps = demo_time_ps_ / 1'000'000ULL;
                    demo_time_ps_ += 500'000ULL;
                    if (down) push_input_marker(input_markers_, {demo_time_ps_, input_marker_label(false, static_cast<int>(bit), true), 17u});
                    append_demo_event_at(demo_time_ps_, 17u, demo_buttons_);
                    if (down) {
                        append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
                        emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, 8u);
                    }
                    if (bit < 4u) emit_demo_pmod_pin_events_at(demo_time_ps_, 12u + bit, 13u + bit);
                    if (demo_time_ps_ / 1'000'000ULL != ps) emit_demo_spi_pmod_events();
                }
            }
        } else if (bit < 9u) {
            const bool fresh = down && (demo_buttons_ & mask) == 0u;
            if (fresh && bit == 8u) trigger_reset();
            else if (fresh && bit == 7u) trigger_prog_reconfigure();
            else if (fresh && (bit == 5u || bit == 6u)) show_toast(std::string("PS MIO") + (bit == 5u ? "50" : "51") + " pressed (PS-side, not wired to PL)", false, 1.4f);
            demo_buttons_ = down ? static_cast<uint16_t>(demo_buttons_ | mask) : static_cast<uint16_t>(demo_buttons_ & ~mask);
        }
        external_dirty_ = true;
        return;
    }
    if (bit < 5u) {
        const uint32_t prev = sm;
        sm = down ? (sm | (1u << bit)) : (sm & ~(1u << bit));
        if (!board_power_on_) { external_dirty_ = true; return; }
        if ((live() || !down) && !controls_.button(bit, ((keyboard_mask_ | mouse_mask_ | panel_mask_) >> bit) & 1u)) sm = prev;
    } else if (bit < 9u) {
        const uint16_t mask = static_cast<uint16_t>(1u << bit);
        const bool fresh = down && (aux_buttons_vis_ & mask) == 0u;
        aux_buttons_vis_ = down ? static_cast<uint16_t>(aux_buttons_vis_ | mask) : static_cast<uint16_t>(aux_buttons_vis_ & ~mask);
        external_dirty_ = true;
        if (fresh && bit == 8u) trigger_reset();
        else if (fresh && bit == 7u) trigger_prog_reconfigure();
        else if (fresh) show_toast(std::string("PS MIO") + (bit == 5u ? "50" : "51") + " \xC2\xB7 ARM/PS mode only (not wired to PL)", false, 1.8f);
    }
}

void Bench3dApp::set_board_power(bool on) {
    if (board_power_on_ == on) return;
    if (!on) {
        bool live_run = false;
        if (!opts_.demo_mode && live()) {
            live_run = snapshot_.state == State::running;
            for (const auto& a : controls_.queue) {
                if (a.message.op == Op::resume) live_run = true;
                else if (a.message.op == Op::pause) live_run = false;
            }
            if (!controls_.command(Op::pause)) {
                status_message_ = "Command queue full: power-off dropped; retry"; status_is_error_ = true; show_toast(status_message_, true); return;
            }
            off_switches_ = static_cast<uint8_t>(controls_.switches & 0xFFu);
        }
        board_power_on_ = power_on_pending_resume_ = false; power_on_pending_switches_.reset();
        power_off_was_running_ = opts_.demo_mode ? demo_running_ : live_run;
        power_off_was_slow_running_ = slow_running_ && slow_clock_.active();
        slow_running_ = false; slow_clock_.reset();
        if (opts_.demo_mode) demo_running_ = false;
        boot_.begin(true); external_dirty_ = true;
        show_toast("Board powered off \xC2\xB7 SW8", false, 1.6f);
    } else {
        if (!opts_.demo_mode && live() && controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) > bench::Controls::capacity) {
            status_message_ = "Command queue full: power-on dropped; retry"; status_is_error_ = true; show_toast(status_message_, true); return;
        }
        board_power_on_ = external_dirty_ = true;
        const bool was_run = power_off_was_running_ || power_off_was_slow_running_;
        const bool slow_sel = slow_clock_.active() && slow_motion_available();
        const uint8_t phys_sw = opts_.demo_mode ? demo_switches_ : off_switches_;
        if (was_run && slow_sel) slow_running_ = true;
        power_off_was_slow_running_ = power_off_was_running_ = false;
        trigger_reset();
        boot_.begin(opts_.deterministic);
        if (opts_.demo_mode) {
            demo_switches_ = phys_sw; seed_demo_waveform();
            if (was_run && !slow_sel) demo_running_ = true;
        } else if (live()) {
            power_on_pending_switches_ = phys_sw; power_on_pending_resume_ = was_run && !slow_sel;
        }
        show_toast("Board powered on \xC2\xB7 SW8", false, 1.6f);
    }
}

void Bench3dApp::trigger_prog_reconfigure() {
    bool queued = false;
    if (!opts_.demo_mode && client_) {
        if (!request_board_restart(true)) { external_dirty_ = true; return; }
        queued = true;
    }
    boot_.begin(opts_.deterministic);
    if (opts_.demo_mode) {
        demo_switches_ = demo_press_count_ = 0u; demo_armed_ = demo_freerun_ = false;
        demo_pmod_faults_.fill(PmodPinFault::kNone); pending_view_range_.reset(); clear_input_markers(); seed_demo_waveform();
    }
    show_toast(queued ? "PL reconfigure queued (PROG_B)" : "PL reconfigured (PROG_B)", false, 1.6f);
    external_dirty_ = true;
}

bool Bench3dApp::request_board_restart(bool preserve_slow_run) {
    if (!client_) return false;
    if (!controls_.command(Op::restart)) {
        status_message_ = "Command queue full: reset dropped; retry"; status_is_error_ = true; show_toast(status_message_, true); return false;
    }
    slow_resume_after_restart_ = preserve_slow_run && slow_clock_.active() && slow_running_;
    user_restart_in_flight_ = true; restart_had_snapshot_ = has_snapshot_;
    restart_origin_generation_ = has_snapshot_ ? snapshot_.generation : 0ULL;
    slow_clock_.reset(); clear_input_markers();
    return true;
}

void Bench3dApp::trigger_reset() {
    unlatch_all_buttons();
    if (opts_.demo_mode) {
        slow_clock_.reset(); clear_input_markers();
        demo_switches_ = demo_press_count_ = 0u; demo_buttons_ = 0u; demo_armed_ = demo_freerun_ = false;
        demo_pmod_faults_.fill(PmodPinFault::kNone); pending_view_range_.reset(); seed_demo_waveform(); external_dirty_ = true;
    } else {
        (void)request_board_restart(true);
    }
}

void Bench3dApp::trigger_step() {
    if (!board_power_on_) { show_toast(board_power_run_blocked_tooltip(), true, 2.0f); return; }
    note_onboarding_step(2);
    if (opts_.demo_mode) { demo_advance_cycles(1u); external_dirty_ = true; }
    else if (live() && has_snapshot_ && snapshot_.mode == 0u && !controls_.command(Op::advance, 1u)) {
        show_toast("Command queue full: step dropped; retry", true);
    }
}

void Bench3dApp::demo_advance_cycles(uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; ++i) {
        const uint64_t ps = demo_time_ps_ / 1'000'000ULL;
        demo_time_ps_ += kPlCyclePs; ++demo_press_count_;
        if (!analyzer_paused_) {
            append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
            emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, 8u);
            if (demo_time_ps_ / 1'000'000ULL != ps) emit_demo_spi_pmod_events();
        }
    }
}

void Bench3dApp::trigger_run_pause() {
    if (!board_power_on_) { show_toast(board_power_run_blocked_tooltip(), true, 2.0f); return; }
    note_onboarding_step(2);
    power_on_pending_resume_ = false;
    if (slow_clock_.active()) slow_resume_after_restart_ = false;
    if (slow_clock_.active() && slow_motion_available()) {
        slow_running_ = !slow_running_;
        if (!slow_running_) slow_clock_.reset();
        external_dirty_ = true; return;
    }
    if (opts_.demo_mode) { demo_running_ = !demo_running_; emit_demo_spi_pmod_events(); external_dirty_ = true; }
    else if (live()) controls_.command(snapshot_.state == State::running ? Op::pause : Op::resume);
}

void Bench3dApp::toggle_pl_pacing() {
    if (!live() || snapshot_.mode != 0u) { show_toast("PL speed toggle requires a live PL simulation", true); return; }
    set_speed_mode(current_speed_mode() == SpeedMode::RealTime1x ? SpeedMode::MaxSpeed : SpeedMode::RealTime1x);
}

bool Bench3dApp::slow_motion_available() const noexcept {
    return !opts_.deterministic && (opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u));
}

SpeedMode Bench3dApp::current_speed_mode() const noexcept {
    if (slow_clock_.active()) return slow_clock_.mode();
    if (opts_.demo_mode) return SpeedMode::MaxSpeed;
    return pacing_mode_ == SimPacingMode::RealTime1x ? SpeedMode::RealTime1x : SpeedMode::MaxSpeed;
}

void Bench3dApp::set_speed_mode(SpeedMode m) {
    if (is_slow_motion(m)) {
        if (!slow_motion_available()) { show_toast("Slow motion needs a live PL simulation (or Demo)", true); return; }
        const bool entering = !slow_clock_.active();
        if (!opts_.demo_mode && snapshot_.state == State::running && !controls_.command(Op::pause)) {
            status_message_ = "Command queue full: slow motion not started; retry"; status_is_error_ = true; show_toast(status_message_, true); return;
        }
        slow_clock_.set_mode(m); slow_resume_after_restart_ = false;
        if (opts_.demo_mode) demo_running_ = false;
        slow_running_ = board_power_on_;
        if (entering) show_toast(std::string("Slow motion ") + speed_mode_short_label(m) + " \xC2\xB7 Space pauses");
        external_dirty_ = true; return;
    }
    const bool resume_after = slow_clock_.active() && slow_running_;
    if (opts_.demo_mode) {
        if (m != SpeedMode::MaxSpeed) { show_toast("1\xC3\x97 Real-Time pacing needs a live PL simulation", true); return; }
        pacing_mode_ = SimPacingMode::MaxSpeed; slow_clock_.set_mode(SpeedMode::MaxSpeed); slow_running_ = false;
        if (resume_after) demo_running_ = true;
        external_dirty_ = true; return;
    }
    if (!pacing_available()) { show_toast("PL speed control requires a live PL simulation", true); return; }
    const SimPacingMode nm = (m == SpeedMode::RealTime1x) ? SimPacingMode::RealTime1x : SimPacingMode::MaxSpeed;
    const std::size_t need = (nm != pacing_mode_ ? 1u : 0u) + (resume_after ? 1u : 0u);
    if (controls_.queue.size() + need + static_cast<std::size_t>(std::popcount(controls_.buttons)) > bench::Controls::capacity) {
        status_message_ = "Command queue full: PL speed change dropped; retry"; status_is_error_ = true; show_toast(status_message_, true); return;
    }
    if (nm != pacing_mode_) {
        SimPacingCommand cmd{kSimPacingCmdVersion, static_cast<uint8_t>(nm), 0u};
        if (!controls_.command(pack_sim_pacing_set(cmd))) { show_toast("Command queue full: PL pacing change dropped; retry", true); return; }
        pacing_mode_ = nm;
    }
    slow_clock_.set_mode(SpeedMode::MaxSpeed); slow_running_ = slow_resume_after_restart_ = false;
    if (resume_after) (void)controls_.command(Op::resume);
    external_dirty_ = true;
}

bool Bench3dApp::tick_slow_motion(float dt_s) {
    if (!slow_clock_.active() || opts_.deterministic || !board_power_on_) return false;
    if (opts_.demo_mode) {
        if (!slow_running_) return false;
        slow_clock_.accumulate(dt_s);
        const uint32_t cyc = slow_clock_.take(false);
        if (!cyc) return false;
        demo_advance_cycles(cyc); slow_pulse_t_ = 1.0f; external_dirty_ = true; return true;
    }
    if (!client_ || !slow_motion_available()) return false;
    if (snapshot_.state == State::running) {
        if (controls_.queue.empty()) { (void)controls_.command(Op::pause); return true; }
        return false;
    }
    if (!slow_running_) return false;
    slow_clock_.accumulate(dt_s);
    uint32_t cyc = slow_clock_.take(!controls_.queue.empty());
    if (!cyc) return false;
    const bool pta = (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered) &&
                     analyzer_status_.active_config.pause_on_trigger != 0u;
    if (pta && cyc > 1u) { slow_clock_.refund(cyc - 1u); cyc = 1u; }
    if (!controls_.command(Op::advance, cyc)) { slow_clock_.refund(cyc); return false; }
    external_dirty_ = true; return true;
}

std::string Bench3dApp::input_marker_label(bool is_sw, int bit, bool rising) const {
    const RtlPinBinding* b = is_sw ? rtl_bindings_.switch_bit(bit) : rtl_bindings_.button_bit(bit);
    std::string nm;
    if (b) nm = rtl_bindings_.bit_label(*b);
    else if (is_sw) nm = "SW" + std::to_string(bit);
    else { static constexpr std::array<const char*, 5> kB{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"}; nm = (bit >= 0 && bit < 5) ? kB[static_cast<std::size_t>(bit)] : "BTN"; }
    return nm + (rising ? " \xE2\x86\x91" : " \xE2\x86\x93");
}

void Bench3dApp::stamp_input_markers(uint64_t tp, uint8_t osw, uint8_t nsw, uint8_t obt, uint8_t nbt) {
    if (analyzer_paused_) return;
    for (int b = 0; b < 8; ++b) if ((osw ^ nsw) & (1u << b)) push_input_marker(input_markers_, {tp, input_marker_label(true, b, ((nsw >> b) & 1u) != 0u), 16u});
    for (int b = 0; b < 5; ++b) if (((obt ^ nbt) & (1u << b)) && (nbt & (1u << b))) push_input_marker(input_markers_, {tp, input_marker_label(false, b, true), 17u});
    external_dirty_ = true;
}

void Bench3dApp::clear_input_markers() noexcept { input_markers_.clear(); external_dirty_ = true; }

bool Bench3dApp::queue_trigger_reconfigure() {
    if (controls_.queue.size() + 2u + static_cast<std::size_t>(std::popcount(controls_.buttons)) > bench::Controls::capacity) return false;
    if (!controls_.command(pack_analyzer_control(AnalyzerSubop::disarm))) return false;
    const TriggerConfig cfg = build_current_trigger_config();
    Message msg{}; pack_analyzer_configure(msg, cfg); msg.request_id = next_req_id_++;
    if (!controls_.command(msg)) return false;
    pending_arm_req_id_ = msg.request_id; pending_arm_channel_mask_ = cfg.channel_mask;
    pending_arm_retrying_ = pending_arm_deferred_ = false;
    pending_configure_only_ = trigger_reconfig_rearm_ = true;
    return true;
}

void Bench3dApp::reconfigure_armed_trigger() {
    if (opts_.demo_mode || !live()) return;
    if (trigger_reconfig_rearm_) { trigger_reconfig_dirty_ = true; return; }
    if (analyzer_status_.state != AnalyzerState::armed && analyzer_status_.state != AnalyzerState::triggered) return;
    if (!queue_trigger_reconfigure()) show_toast("Command queue full: trigger change dropped; retry", true);
}

void Bench3dApp::trigger_arm_or_disarm() {
    if (opts_.demo_mode) {
        if (!demo_armed_ && build_current_trigger_config().kind == TriggerKind::none) { show_toast("Choose a trigger condition before arming", true); return; }
        if (demo_armed_) { demo_armed_ = false; demo_end_acquisition(demo_time_ps_); }
        else { demo_begin_acquisition(); demo_armed_ = true; demo_freerun_ = false; demo_arm_time_ps_ = demo_time_ps_; demo_trigger_ps_.reset(); frozen_trigger_ps_.reset(); }
        external_dirty_ = true; return;
    }
    if (!live()) return;
    if (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered) {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = pending_arm_deferred_ = pending_configure_only_ = trigger_reconfig_rearm_ = trigger_reconfig_dirty_ = false;
        controls_.command(pack_analyzer_control(AnalyzerSubop::disarm)); return;
    }
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.kind == TriggerKind::none) { show_toast("Choose a trigger condition before arming", true); return; }
    Message msg{}; pack_analyzer_configure(msg, cfg); msg.request_id = next_req_id_++;
    if (controls_.command(msg)) {
        pending_arm_req_id_ = msg.request_id; pending_arm_channel_mask_ = cfg.channel_mask;
        pending_arm_retrying_ = pending_arm_deferred_ = false; pending_configure_only_ = true;
    } else show_toast("Command queue full: arm dropped; retry", true);
}

void Bench3dApp::save_workspace_file(const std::string& path) {
    Workspace3dConfig ws3d{};
    auto& cfg = ws3d.base;
    cfg = workspace_cfg_; cfg.schema_version = 1u;
    cfg.profile = opts_.demo_mode ? "demo" : (snapshot_.mode == 0u ? "pl" : "arm");
    cfg.switches = physical_switches();
    cfg.buttons = opts_.demo_mode ? static_cast<uint8_t>(demo_buttons_) : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[17].bits) : 0u);
    cfg.view_start_ps = view_start_ps_; cfg.view_end_ps = view_end_ps_;
    cfg.active_decoder = static_cast<uint32_t>(protocol_decoder_);
    cfg.faults.clear();
    cfg.trigger = build_current_trigger_config();
    cfg.trigger.pause_on_trigger = pause_on_trigger_ ? 1u : 0u;
    cfg.channel_mask = cfg.trigger.channel_mask = analyzer_channel_mask_ | required_probed_channel_mask();
    if (live()) {
        for (uint32_t i = 0u; i < analyzer_max_nets; ++i) {
            if ((analyzer_status_.active_fault_mask & (1ULL << i)) && analyzer_status_.net_fault_kind[i]) {
                cfg.faults.push_back({i, static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]), analyzer_status_.net_fault_mask[i]});
            }
        }
        cfg.analyzer_freerun = analyzer_status_.state == AnalyzerState::freerun;
        cfg.analyzer_armed = analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered;
    } else { cfg.analyzer_freerun = demo_freerun_; cfg.analyzer_armed = demo_armed_; }

    ws3d.has_3d_state = true;
    const auto& cam = scene_.camera();
    ws3d.camera = {cam.target.x, cam.target.y, cam.target.z, cam.yaw_deg, cam.pitch_deg, cam.distance_mm, cam.fov_deg, cam.ortho_mode, active_preset_};
    ws3d.layout = {layout_.bottom_open, layout_.right_open, layout_.full_bleed, layout_.bottom_px, layout_.right_px,
                   static_cast<int>(active_theme_), static_cast<int>(active_rig_), show_pin_overlays_, false,
                   static_cast<int>(layout_.mode), layout_.vga_popped_out, layout_.deck_open};
    ws3d.probed_pmod_nets = probed_pmod_nets_; ws3d.pmod_cards = pmod_cards_;
    ws3d.has_acl_oled_ports = pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0 || pmod_sync_.acl_oled_detach_intent || pmod_sync_.acl_oled_detach_history;
    ws3d.has_ssd_port = pmod_cards_.ssd_port >= 0 || pmod_sync_.ssd_detach_intent || pmod_sync_.ssd_detach_history;
    std::string err;
    workspace_status_ = save_workspace3d_file(path, ws3d, err) ? ("Saved " + path) : ("Could not save: " + err);
}

bool Bench3dApp::apply_workspace_file(const std::filesystem::path& path, bool from_preload) {
    Workspace3dConfig ws3d{};
    std::string err;
    if (!load_workspace3d_file(path, ws3d, err)) {
        workspace_status_ = (from_preload ? "Preload error: " : "Load error: ") + err;
        if (from_preload) show_toast(workspace_status_, true);
        return false;
    }
    if (!opts_.demo_mode && live()) {
        if (ws3d.base.faults.size() > analyzer_max_nets) {
            workspace_status_ = "Restore aborted: " + std::to_string(ws3d.base.faults.size()) + " faults exceed analyzer limit (" + std::to_string(analyzer_max_nets) + ")";
            show_toast(workspace_status_, true); return false;
        }
        const std::size_t an_cmds = ws3d.base.analyzer_freerun ? 2u : ((ws3d.base.analyzer_armed || ws3d.base.trigger.kind == TriggerKind::none) ? 1u : 2u);
        const std::size_t need = 2u + ws3d.base.faults.size() + an_cmds + (ws3d.has_3d_state ? 2u : 0u);
        const std::size_t used = controls_.queue.size() + static_cast<std::size_t>(std::popcount(static_cast<uint32_t>(ws3d.base.buttons)));
        const std::size_t avail = used < bench::Controls::capacity ? (bench::Controls::capacity - used) : 0u;
        if (need > avail) {
            workspace_status_ = "Restore aborted: batch requires " + std::to_string(need) + " command slot(s) (" + std::to_string(ws3d.base.faults.size()) + " fault(s)), only " + std::to_string(avail) + " available";
            show_toast(workspace_status_, true); return false;
        }
    }

    if (ws3d.has_3d_state) {
        auto& cam = scene_.camera();
        cam.target = {std::clamp(ws3d.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm),
                      std::clamp(ws3d.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm),
                      std::clamp(ws3d.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm)};
        cam.yaw_deg = std::clamp(ws3d.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg);
        cam.pitch_deg = std::clamp(ws3d.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg);
        cam.distance_mm = std::clamp(ws3d.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm);
        cam.fov_deg = std::clamp(ws3d.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg);
        cam.ortho_mode = ws3d.camera.ortho_mode; cam.transitioning = cam.yaw_magnet_active = false;
        cam.yaw_vel_deg_s = cam.pitch_vel_deg_s = 0.0f; cam.cancel_zoom(); cam.target_dirty = true;
        active_preset_ = std::clamp(ws3d.camera.preset, kCamPresetMin, kCamPresetMax);
        auto_frame_ = fit_requested_ = false;

        layout_.right_open = ws3d.layout.right_open; layout_.full_bleed = ws3d.layout.full_bleed;
        layout_.bottom_px = std::clamp(ws3d.layout.bottom_px, 100.0f, 2000.0f);
        layout_.right_px = std::clamp(ws3d.layout.right_px, 300.0f, 2000.0f);
        layout_.vga_popped_out = ws3d.layout.vga_popped_out;
        layout_.mode = workspace_mode_from_int(ws3d.layout.workspace_mode);
        layout_.bottom_open = ws3d.layout.bottom_open; layout_.deck_open = ws3d.layout.deck_open;
        if (from_preload && opts_.workspace_explicit) {
            layout_.mode = opts_.initial_workspace;
            layout_.bottom_open = layout_.mode == WorkspaceMode::Scope;
            layout_.deck_open = layout_.mode != WorkspaceMode::Scope;
        }
        if (layout_.mode == WorkspaceMode::Video) layout_.vga_popped_out = false;
        if (from_preload && opts_.vga_monitor && layout_.mode != WorkspaceMode::Video) layout_.vga_popped_out = true;
        vga_.open = (layout_.mode == WorkspaceMode::Video) || layout_.vga_popped_out;
        show_pin_overlays_ = ws3d.layout.show_pin_overlays;
        set_theme(static_cast<ThemeId>(std::clamp(ws3d.layout.theme_id, 0, 1)));
        set_lighting_rig(static_cast<LightingRig>(std::clamp(ws3d.layout.lighting_rig, 0, 2)));
        probed_pmod_nets_ = ws3d.probed_pmod_nets; scroll_to_probed_net_.reset();

        const bool had_ao = pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0;
        const int prev_ssd = pmod_cards_.ssd_port;
        pmod_cards_ = ws3d.pmod_cards;
        bool det_ao = false, det_ssd = false;
        if (from_preload) {
            auto clear_ssd_if = [&](int p) {
                if (opts_.initial_pmod_ssd_port < 0 && (pmod_cards_.ssd_port == p || pmod_cards_.ssd_dual_port == p)) {
                    pmod_cards_.ssd_port = pmod_cards_.ssd_dual_port = -1; det_ssd = true;
                }
            };
            if (opts_.initial_pmod_oled_port >= 0) {
                pmod_cards_.oled_port = opts_.initial_pmod_oled_port;
                if (opts_.initial_pmod_acl_port < 0 && pmod_cards_.acl_port == pmod_cards_.oled_port) pmod_cards_.acl_port = -1;
                clear_ssd_if(pmod_cards_.oled_port);
            }
            if (opts_.initial_pmod_acl_port >= 0) {
                pmod_cards_.acl_port = opts_.initial_pmod_acl_port;
                if (opts_.initial_pmod_oled_port < 0 && pmod_cards_.oled_port == pmod_cards_.acl_port) pmod_cards_.oled_port = -1;
                clear_ssd_if(pmod_cards_.acl_port);
            }
            if (opts_.initial_pmod_ssd_port >= 0) {
                pmod_cards_.ssd_port = opts_.initial_pmod_ssd_port; pmod_cards_.ssd_dual_port = opts_.initial_pmod_ssd_dual_port;
                auto hits = [&](int p) { return p >= 0 && (p == pmod_cards_.ssd_port || p == pmod_cards_.ssd_dual_port); };
                if (opts_.initial_pmod_oled_port < 0 && hits(pmod_cards_.oled_port)) { pmod_cards_.oled_port = -1; det_ao = true; }
                if (opts_.initial_pmod_acl_port < 0 && hits(pmod_cards_.acl_port)) { pmod_cards_.acl_port = -1; det_ao = true; }
            }
            if (opts_.initial_acl_tilt_explicit) {
                pmod_cards_.acl_pitch_deg = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
                pmod_cards_.acl_roll_deg = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
            }
        }
        apply_tracked_pmod_state(current_tracked_pmod_state()); sync_demo_acl_from_state();
        pmod_oled_tex_dirty_ = true; mark_pmod_cards_edited(PmodCardCmdScope::all);
        if (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0) {
            pmod_sync_.acl_oled_detach_intent = pmod_sync_.acl_oled_detach_history = false; pmod_sync_.acl_oled_detach_rev = 0u;
        } else {
            if (had_ao || ws3d.has_acl_oled_ports || det_ao) { pmod_sync_.acl_oled_detach_intent = true; pmod_sync_.acl_oled_detach_rev = pmod_card_tracker_.acl_oled_rev(); }
            pmod_sync_.acl_oled_detach_history = ws3d.has_acl_oled_ports || det_ao;
        }
        if (pmod_cards_.ssd_port >= 0) {
            pmod_sync_.ssd_detach_intent = pmod_sync_.ssd_detach_history = false; pmod_sync_.ssd_detach_rev = 0u;
        } else {
            if (prev_ssd >= 0 || ws3d.has_ssd_port || det_ssd) { pmod_sync_.ssd_detach_intent = true; pmod_sync_.ssd_detach_rev = pmod_card_tracker_.ssd_rev(); }
            pmod_sync_.ssd_detach_history = ws3d.has_ssd_port || det_ssd;
        }
        external_dirty_ = true;
    }

    auto& cfg = ws3d.base;
    selected_net_ = std::clamp(static_cast<int>(cfg.trigger.net_id), 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1);
    selected_kind_ = std::clamp(static_cast<int>(cfg.trigger.kind), 0, 6);
    const auto rk = static_cast<TriggerKind>(selected_kind_);
    const unsigned w = std::max(1u, canonical_net_width(selected_net_));
    const uint64_t wm = cfg.trigger.mask & net_bus_mask(w);
    cfg.trigger.mask = trigger_mask_for(rk, w, trigger_selected_bit(wm), wm);
    cfg.trigger.expected = (rk == TriggerKind::value_eq) ? (cfg.trigger.expected & cfg.trigger.mask) : cfg.trigger.mask;
    pause_on_trigger_ = cfg.trigger.pause_on_trigger != 0u;
    const uint64_t ch_mask = (cfg.channel_mask ? cfg.channel_mask : (cfg.trigger.channel_mask ? cfg.trigger.channel_mask : 0xFFFFFFFFFFFFFFFFULL)) | required_probed_channel_mask();
    analyzer_channel_mask_ = cfg.channel_mask = cfg.trigger.channel_mask = ch_mask;

    const std::size_t pre_q = controls_.queue.size();
    std::size_t refused = 0u;
    if (opts_.demo_mode) {
        demo_switches_ = cfg.switches; demo_buttons_ = cfg.buttons; demo_freerun_ = cfg.analyzer_freerun;
        demo_armed_ = false; demo_capture_end_ps_.reset(); demo_trigger_ps_.reset();
        demo_pmod_faults_.fill(PmodPinFault::kNone);
        for (const auto& f : cfg.faults) {
            if (f.net_id >= kPmodBaseNetId && f.net_id < kPmodBaseNetId + kPmodPinCount)
                demo_pmod_faults_[f.net_id - kPmodBaseNetId] = pmod_pin_fault_from_kind(f.kind);
        }
        record_demo_baseline();
        demo_armed_ = cfg.analyzer_armed && !cfg.analyzer_freerun;
        if (demo_armed_) demo_arm_time_ps_ = demo_time_ps_;
        external_dirty_ = true;
    } else if (live()) {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = pending_arm_deferred_ = pending_configure_only_ = trigger_reconfig_rearm_ =
            trigger_reconfig_dirty_ = pending_arm_deferred_from_preload_ = false;
        if (!controls_.inputs(cfg.switches, cfg.buttons)) ++refused;
        if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) ++refused;
        for (const auto& f : cfg.faults) if (!controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}))) ++refused;

        TriggerConfig tc = cfg.trigger;
        tc.net_id = static_cast<uint32_t>(selected_net_); tc.kind = rk; tc.channel_mask = ch_mask;
        tc.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
        Message tmsg{}; pack_analyzer_configure(tmsg, tc);
        bool q_mask = false;
        if (cfg.analyzer_freerun) {
            const bool a = controls_.command(tmsg), b = controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, ch_mask));
            refused += (!a) + (!b); q_mask = a && b;
        } else if (cfg.analyzer_armed && tc.kind != TriggerKind::none) {
            tmsg.request_id = next_req_id_++;
            if (controls_.command(tmsg)) {
                pending_arm_req_id_ = tmsg.request_id; pending_arm_channel_mask_ = ch_mask;
                pending_arm_retrying_ = pending_arm_deferred_ = false; pending_configure_only_ = q_mask = true;
            } else ++refused;
        } else {
            const bool a = controls_.command(tmsg);
            const bool b = (tc.kind == TriggerKind::none) || controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
            refused += (!a) + (!b); q_mask = a;
        }
        pending_probe_mask_sync_ = !q_mask && !probed_pmod_nets_.empty();
    } else {
        pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
    }

    bool cards_ok = true;
    if (ws3d.has_3d_state) {
        pmod_sync_.acl_oled_from_preload = pmod_sync_.ssd_from_preload = pmod_sync_.ssd_pre_detach = pmod_sync_.ssd_pre_detach_from_preload = false;
        bool pa = false, ps = false, pd = false;
        cards_ok = send_pmod_restore_transition(from_preload, pa, ps, pd);
        if (from_preload && !opts_.demo_mode && live()) {
            pmod_sync_.acl_oled_from_preload = pa; pmod_sync_.ssd_from_preload = ps; pmod_sync_.ssd_pre_detach_from_preload = pd;
        }
    }
    if (from_preload) for (std::size_t i = pre_q; i < controls_.queue.size(); ++i) mark_action_from_preload(controls_.queue[i]);

    const uint64_t lspan = (cfg.view_end_ps > cfg.view_start_ps)
        ? std::clamp<uint64_t>(cfg.view_end_ps - cfg.view_start_ps, 1000ULL, 100'000'000'000'000ULL) : 100'000ULL;
    view_start_ps_ = std::min(cfg.view_start_ps, std::numeric_limits<uint64_t>::max() - lspan);
    view_end_ps_ = view_start_ps_ + lspan;
    protocol_decoder_ = std::clamp(static_cast<int>(cfg.active_decoder), 0, 2);
    workspace_cfg_ = cfg;
    if (refused > 0u) {
        workspace_status_ = "Restore incomplete: " + std::to_string(refused) + " command(s) refused (queue full)";
        show_toast(workspace_status_, true); return false;
    }
    if (!opts_.demo_mode && live() && ws3d.has_3d_state && !cards_ok) {
        workspace_status_ = "Loaded " + path.string() + " (3D Pmod cards queued)"; show_toast(workspace_status_, false);
    } else {
        workspace_status_ = std::string(from_preload ? "Preloaded " : "Loaded ") + path.string();
    }
    return true;
}

void Bench3dApp::apply_pmod_fault_overlay(PmodPinVisual& pv, uint8_t fault) noexcept {
    pv.fault = fault;
    switch (fault) {
    case PmodPinFault::kStuck0: pv.level = PmodPinLevel::kLow; break;
    case PmodPinFault::kStuck1: pv.level = PmodPinLevel::kHigh; break;
    case PmodPinFault::kOpen:   pv.level = PmodPinLevel::kZ; pv.direction = PmodPinDir::kHiZ; break;
    case PmodPinFault::kStuckX: pv.level = PmodPinLevel::kX; pv.direction = PmodPinDir::kConflict; break;
    case PmodPinFault::kInvert:
        if (pv.level == PmodPinLevel::kLow) pv.level = PmodPinLevel::kHigh;
        else if (pv.level == PmodPinLevel::kHigh) pv.level = PmodPinLevel::kLow;
        break;
    default: break;
    }
}

std::array<PmodPinVisual, 32> Bench3dApp::synthesize_demo_pmod_pins(bool apply_faults) const noexcept {
    std::array<PmodPinVisual, 32> p{};
    const uint8_t ld = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
    const uint64_t ts = demo_time_ps_ / 1'000'000ULL;
    for (std::size_t i = 0u; i < 8u; ++i) p[i] = {((ld >> i) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    p[8]  = {demo_running_ && ((ts / 4ULL) & 1ULL) ? PmodPinLevel::kHigh : PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    p[9]  = {((0xA5u >> (ts & 7ULL)) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    p[10] = {PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    p[11] = {(ts & 1ULL) ? PmodPinLevel::kHigh : PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    for (std::size_t i = 0u; i < 4u; ++i) p[12u + i] = {((demo_buttons_ >> i) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow, PmodPinDir::kOutput, 0u, 0u};
    p[16] = p[17] = {PmodPinLevel::kHigh, PmodPinDir::kOpenDrain, 0u, 0u};
    for (std::size_t i = 18u; i < 32u; ++i) p[i] = {PmodPinLevel::kZ, PmodPinDir::kHiZ, 0u, 0u};
    if (apply_faults) for (std::size_t i = 0u; i < 32u; ++i) if (demo_pmod_faults_[i]) apply_pmod_fault_overlay(p[i], demo_pmod_faults_[i]);
    return p;
}

const char* Bench3dApp::pmod_unavailable_label() const noexcept {
    if (!live()) return "Unavailable";
    return (client_ && !client_->visual_attached()) ? "Unavailable (IPC v11)" : "Unavailable (no visual sample)";
}

bool Bench3dApp::has_valid_pmod_visual() const noexcept {
    return opts_.demo_mode || (live() && has_visual_state_ && (visual_state_.flags & kVisualFlagPmodValid));
}

PmodPinVisual Bench3dApp::current_pmod_pin_visual(uint32_t net_id) const noexcept {
    PmodPinVisual pv{PmodPinLevel::kZ, PmodPinDir::kHiZ, 0u, 0u};
    if (net_id < kPmodBaseNetId || net_id >= kPmodBaseNetId + kPmodPinCount) return pv;
    const std::size_t idx = net_id - kPmodBaseNetId;
    if (opts_.demo_mode) return synthesize_demo_pmod_pins()[idx];
    if (has_visual_state_ && live() && (visual_state_.flags & kVisualFlagPmodValid)) return visual_state_.pmod_pins[idx];
    return pv;
}

bool Bench3dApp::is_pmod_net_probed(uint32_t nid) const noexcept {
    return std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), nid) != probed_pmod_nets_.end();
}
uint32_t Bench3dApp::compute_probed_pmod_mask() const noexcept {
    uint32_t m = 0u;
    for (uint32_t n : probed_pmod_nets_) if (n >= kPmodBaseNetId && n < kPmodBaseNetId + kPmodPinCount) m |= 1u << (n - kPmodBaseNetId);
    return m;
}
uint64_t Bench3dApp::required_probed_channel_mask() const noexcept {
    uint64_t m = 0ULL;
    for (uint32_t n : probed_pmod_nets_) if (n >= kPmodBaseNetId && n < kPmodBaseNetId + kPmodPinCount) m |= 1ULL << n;
    return m;
}
bool Bench3dApp::analyzer_is_capturing_or_armed() const noexcept {
    return analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered ||
           analyzer_status_.state == AnalyzerState::freerun || analyzer_status_.state == AnalyzerState::captured;
}
bool Bench3dApp::has_pending_analyzer_command() const noexcept {
    return pending_arm_deferred_ || pending_arm_req_id_.has_value() || pending_arm_retrying_ ||
           std::any_of(controls_.queue.begin(), controls_.queue.end(),
                       [](const auto& a) { return a.message.op == Op::analyzer_configure || a.message.op == Op::analyzer_control; });
}

TriggerConfig Bench3dApp::build_current_trigger_config() const noexcept {
    TriggerConfig c{};
    c.kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
    c.net_id = static_cast<uint32_t>(std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1));
    const unsigned w = canonical_net_width(static_cast<int>(c.net_id));
    const uint64_t wm = workspace_cfg_.trigger.mask & net_bus_mask(std::max(1u, w));
    c.mask = trigger_mask_for(c.kind, w, trigger_selected_bit(wm), wm);
    c.expected = (c.kind == TriggerKind::value_eq) ? (workspace_cfg_.trigger.expected & c.mask) : c.mask;
    c.qual_enabled = workspace_cfg_.trigger.qual_enabled; c.qual_net_id = workspace_cfg_.trigger.qual_net_id;
    c.qual_mask = workspace_cfg_.trigger.qual_mask; c.qual_expected = workspace_cfg_.trigger.qual_expected;
    c.channel_mask = analyzer_channel_mask_; c.post_trigger_limit = workspace_cfg_.trigger.post_trigger_limit;
    c.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
    return c;
}

ProbeMaskSyncAction Bench3dApp::probe_mask_sync_decision() const noexcept {
    return decide_probe_mask_sync({required_probed_channel_mask(), analyzer_status_.status_seq,
                                   analyzer_status_.active_config.channel_mask, analyzer_status_fence_.awaiting_poll,
                                   has_pending_analyzer_command(), analyzer_is_capturing_or_armed()});
}

bool Bench3dApp::send_probe_mask_configure() {
    switch (probe_mask_sync_decision()) {
    case ProbeMaskSyncAction::keep_pending: pending_probe_mask_sync_ = true; return false;
    case ProbeMaskSyncAction::clear:        pending_probe_mask_sync_ = false; return true;
    case ProbeMaskSyncAction::send:         break;
    }
    pending_probe_mask_sync_ = true;
    return controls_.command(pack_analyzer_configure(widen_probe_config(analyzer_status_.active_config, required_probed_channel_mask())));
}

void Bench3dApp::toggle_probe_net(uint32_t net_id, bool force_enable, bool silent) {
    const auto* meta = find_pmod_pin_meta(net_id);
    if (!meta) return;
    if (const auto it = std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), net_id); it != probed_pmod_nets_.end()) {
        if (force_enable) {
            if (!layout_.bottom_open) set_workspace_mode(WorkspaceMode::Scope);
            scroll_to_probed_net_ = net_id; external_dirty_ = true; return;
        }
        probed_pmod_nets_.erase(it);
        if (scroll_to_probed_net_ && *scroll_to_probed_net_ == net_id) scroll_to_probed_net_.reset();
        if (!silent) show_toast(std::string("Removed probe ") + meta->name + " (Net " + std::to_string(net_id) + ")");
        external_dirty_ = true; return;
    }
    if (probed_pmod_nets_.size() >= 16u) { if (!silent) show_toast("Maximum 16 Pmod probes active", true); return; }
    probed_pmod_nets_.push_back(net_id);
    if (!layout_.bottom_open) set_workspace_mode(WorkspaceMode::Scope);
    layout_.bottom_px = std::max(layout_.bottom_px, 286.0f + static_cast<float>(std::min<std::size_t>(probed_pmod_nets_.size(), 3u)) * 24.0f);
    scroll_to_probed_net_ = net_id;
    const uint64_t bit = 1ULL << net_id;
    const bool ch = (analyzer_channel_mask_ & bit) == 0ULL;
    analyzer_channel_mask_ |= bit;
    const bool miss = !opts_.demo_mode && live() && (analyzer_status_.status_seq == 0u || (analyzer_status_.active_config.channel_mask & bit) == 0ULL);
    bool deferred = false;
    if ((ch || pending_probe_mask_sync_ || miss) && !opts_.demo_mode && live()) {
        pending_probe_mask_sync_ = true;
        if (!send_probe_mask_configure()) deferred = true;
    }
    if (!silent) show_toast(deferred ? (std::string("Probed ") + meta->name + " locally; worker channel mask will sync when disarmed/re-armed")
                                     : (std::string("Probed ") + meta->name + " (Net " + std::to_string(net_id) + ")"));
    external_dirty_ = true;
}

void Bench3dApp::inject_pin_fault(uint32_t net_id, FaultKind kind) {
    const auto* meta = find_pmod_pin_meta(net_id);
    if (!meta) { if (opts_.demo_mode) show_toast("Demo faults apply to Pmod JA..JD nets (27\xE2\x80\x93" "58)", true); return; }
    if (opts_.demo_mode) {
        const std::size_t idx = net_id - kPmodBaseNetId;
        demo_pmod_faults_[idx] = pmod_pin_fault_from_kind(kind);
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t ps = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            emit_demo_pmod_pin_events_at(demo_time_ps_, idx, idx + 1u);
            if (demo_time_ps_ / 1'000'000ULL != ps) emit_demo_spi_pmod_events();
        }
        show_toast("Injected " + std::string(fault_kind_name(kind)) + " on " + meta->name);
        external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) { show_toast("Board powered off (SW8): power on to inject faults", true); return; }
        show_toast(controls_.command(pack_fault_inject({net_id, kind, 1ULL}))
                       ? ("Fault inject queued: " + std::string(fault_kind_name(kind)) + " on " + meta->name)
                       : std::string("Command queue full: fault request dropped"), false);
        external_dirty_ = true;
    } else show_toast("Connect to a live worker or use Demo mode to inject faults", true);
}

void Bench3dApp::clear_pin_fault(uint32_t net_id) {
    const auto* meta = find_pmod_pin_meta(net_id);
    if (!meta) return;
    if (opts_.demo_mode) {
        const std::size_t idx = net_id - kPmodBaseNetId;
        demo_pmod_faults_[idx] = PmodPinFault::kNone;
        if (!analyzer_paused_ && board_power_on_) {
            const uint64_t ps = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 500'000ULL;
            emit_demo_pmod_pin_events_at(demo_time_ps_, idx, idx + 1u);
            if (demo_time_ps_ / 1'000'000ULL != ps) emit_demo_spi_pmod_events();
        }
        show_toast(std::string("Cleared fault on ") + meta->name); external_dirty_ = true;
    } else if (live()) {
        if (!board_power_on_) { show_toast("Board powered off (SW8): power on to clear faults", true); return; }
        show_toast(controls_.command(pack_fault_clear(net_id))
                       ? (std::string("Fault clear queued on ") + meta->name)
                       : std::string("Command queue full: fault request dropped"), false);
        external_dirty_ = true;
    }
}

bool Bench3dApp::matches_board_highlight(uint32_t ch_net_id) const noexcept {
    if (deck_hover_.valid()) return deck_hover_.lights_net(ch_net_id);
    if (ar_hover_.valid()) return ar_hover_.lights_net(ch_net_id);
    if (click_pulse_t_ > 0.0f && click_pulse_.valid()) return click_pulse_.lights_net(ch_net_id);
    const auto& hit = scene_.hovered() ? scene_.hovered() : scene_.selected();
    if (!hit) return false;
    if (hit->kind == PickHit::Kind::PmodPin) return ch_net_id == hit->id;
    // Bug #9 fix: map hovered/selected PmodCard to its active Pmod bay(s)' analyzer lanes.
    if (hit->kind == PickHit::Kind::PmodCard) {
        if (pmod_bay_matches_net(hit->card_port, ch_net_id)) return true;
        if (hit->card_part_id == kPmodCardPartIdSsd && pmod_cards_.ssd_dual_port >= 0) {
            return pmod_bay_matches_net(pmod_cards_.ssd_dual_port, ch_net_id);
        }
        return false;
    }
    const PartSpec* part = find_part_by_id(hit->id);
    if (!part) return false;
    switch (part->kind) {
    case PartKind::SlideSwitch:   return part->interactive && ch_net_id == 16u;
    case PartKind::LedSmd:        return part->signal_net_id == 18 && ch_net_id == 18u;
    case PartKind::TactButton:    return part->signal_net_id == 17 && ch_net_id == 17u;
    case PartKind::Heatsink:      return ch_net_id == 0u;
    case PartKind::PmodHeader2x6: return (part->id >= 28u && part->id <= 31u) && pmod_bay_matches_net(static_cast<int>(part->id - 28u), ch_net_id);
    default: return false;
    }
}

void Bench3dApp::clear_live_vga() noexcept {
    vga_.last_epoch = vga_.last_frame_ns = vga_.demo_frame_seq = 0u;
    vga_.info = {}; vga_.signal = static_cast<uint32_t>(VgaSignal::NoSignal);
    vga_.source = static_cast<uint32_t>(VgaSource::Unbound);
    vga_.has_frame = vga_.tex_dirty = false; vga_.fps_ema = 0.0;
}

void Bench3dApp::poll_vga(uint64_t now_ns) {
    if (!client_ || !client_->vga_attached()) {
        if (vga_.source != static_cast<uint32_t>(VgaSource::Unbound) || vga_.signal != static_cast<uint32_t>(VgaSignal::NoSignal) || vga_.has_frame) {
            clear_live_vga(); external_dirty_ = true;
        }
        return;
    }
    const VgaVisualRegion* reg = client_->vga_region();
    if (!reg) return;
    const uint32_t ns = static_cast<uint32_t>(get_vga_source_state(*reg)), nsig = static_cast<uint32_t>(get_vga_live_signal(*reg));
    if (ns != vga_.source || nsig != vga_.signal) { vga_.source = ns; vga_.signal = nsig; external_dirty_ = true; }
    // Zero-cost closed VGA: skip frame copy + RGB444->RGBA8 conversion while the monitor is closed.
    if (!vga_.open) return;

    // Bug #3 fix: ensure buffer capacity BEFORE read_vga_frame writes into it.
    if (vga_.rgb444.size() < kVgaMaxPixels) vga_.rgb444.assign(kVgaMaxPixels, 0u);
    if (vga_.rgba.size() < std::size_t{kVgaMaxPixels} * 4u) vga_.rgba.assign(std::size_t{kVgaMaxPixels} * 4u, 0u);

    VgaFrameInfo info{};
    if (!read_vga_frame(*reg, vga_.last_epoch, info, vga_.rgb444.data(), kVgaMaxPixels)) return;
    if (!info.width || !info.height || info.width > kVgaMaxWidth || info.height > kVgaMaxHeight) { vga_.last_epoch = info.epoch; return; }

    const std::size_t total_px = std::size_t{info.width} * info.height;
    const std::size_t valid_px = std::size_t{info.width} * std::min(info.rows_valid, info.height);
    if (valid_px < total_px) std::fill(vga_.rgb444.begin() + static_cast<std::ptrdiff_t>(valid_px), vga_.rgb444.begin() + static_cast<std::ptrdiff_t>(total_px), uint16_t{0u});
    vga_rgb444_to_rgba8(vga_.rgb444.data(), total_px, vga_.rgba.data());
    vga_.last_epoch = info.epoch; vga_.info = info; vga_.has_frame = vga_.tex_dirty = external_dirty_ = true;

    if (info.flags & kVgaFrameComplete) {
        if (vga_.last_frame_ns && now_ns > vga_.last_frame_ns) {
            const double dt = static_cast<double>(now_ns - vga_.last_frame_ns) * 1e-9;
            if (dt > 1e-6) vga_.fps_ema = (vga_.fps_ema <= 0.0) ? (1.0 / dt) : (0.8 * vga_.fps_ema + 0.2 / dt);
        }
        vga_.last_frame_ns = now_ns;
    }
}

} // namespace vzlab::bench3d_app
