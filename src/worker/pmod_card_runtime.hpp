#pragma once

#include "ipc/board_visual.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/plugin_v1.h"
#include "vzlab/pmod_acl_ext_v1.h"
#include "vzlab/pmod_oled_ext_v1.h"
#include "vzlab/pmod_ssd_ext_v1.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace vzlab::worker {

namespace detail_pmod_cards {

inline vzlab_logic64 make_logic_known(uint64_t bit) noexcept {
    vzlab_logic64 v{};
    v.bits = bit & 1ULL;
    v.x_mask = 0u;
    v.z_mask = 0u;
    v.width = 1u;
    v.reserved = 0u;
    return v;
}

inline vzlab_logic64 make_logic_released() noexcept {
    vzlab_logic64 v{};
    v.bits = 0u;
    v.x_mask = 0u;
    v.z_mask = 1u;
    v.width = 1u;
    v.reserved = 0u;
    return v;
}

inline vzlab_logic64 logic_to_vzlab(const Logic& src) noexcept {
    vzlab_logic64 v{};
    v.bits = src.bits & 1ULL;
    v.x_mask = src.x & 1ULL;
    v.z_mask = src.z & 1ULL;
    v.width = 1u;
    v.reserved = 0u;
    return v;
}

inline bool logic_equal(const vzlab_logic64& a, const vzlab_logic64& b) noexcept {
    return a.bits == b.bits &&
           a.x_mask == b.x_mask &&
           a.z_mask == b.z_mask &&
           a.width == b.width;
}

inline bool logic_is_known_high(const vzlab_logic64& v) noexcept {
    return v.x_mask == 0u && v.z_mask == 0u && (v.bits & 1ULL) != 0ULL;
}

struct MiniHost {
    struct PinSlot {
        const char* name{nullptr};
        vzlab_logic64 value{};
    };

    struct Snapshot {
        std::vector<PinSlot> pins;
        std::vector<const char*> driver_names;
        uint64_t current_sim_time_ps{0u};
        uint64_t timer_cookie{0u};
        uint64_t timer_delay_ps{0u};
        uint64_t timer_deadline_ps{0u};
        bool timer_armed{false};
    };

    Snapshot snapshot_state() const {
        return Snapshot{
            pins,
            driver_names,
            current_sim_time_ps,
            timer_cookie,
            timer_delay_ps,
            timer_deadline_ps,
            timer_armed,
        };
    }

    void restore_state(const Snapshot& snap) noexcept {
        pins = snap.pins;
        driver_names = snap.driver_names;
        current_sim_time_ps = snap.current_sim_time_ps;
        timer_cookie = snap.timer_cookie;
        timer_delay_ps = snap.timer_delay_ps;
        timer_deadline_ps = snap.timer_deadline_ps;
        timer_armed = snap.timer_armed;
    }

    vzlab_host_v1 table{};
    std::vector<PinSlot> pins;
    // Driver names registered solely to satisfy plugin connect()/bind()/drive() ABI contracts.
    std::vector<const char*> driver_names;
    uint64_t current_sim_time_ps{0u};
    uint64_t timer_cookie{0u};
    uint64_t timer_delay_ps{0u};
    uint64_t timer_deadline_ps{0u};
    bool timer_armed{false};
    uint64_t published_count{0u};
};

} // namespace detail_pmod_cards

extern "C" {

inline vzlab_status vzlab_pmod_card_host_resolve(
    void* ctx,
    const char* name,
    uint32_t width,
    uint32_t /*rights*/,
    vzlab_pin* out) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr || name == nullptr || out == nullptr || width != 1u) {
        return VZLAB_E_ARGUMENT;
    }
    for (std::size_t i = 0u; i < host->pins.size(); ++i) {
        if (host->pins[i].name != nullptr && std::strcmp(host->pins[i].name, name) == 0) {
            *out = static_cast<vzlab_pin>(i + 1u);
            return VZLAB_OK;
        }
    }
    return VZLAB_E_NOT_FOUND;
}

inline vzlab_status vzlab_pmod_card_host_bind(
    void* ctx,
    const char* name,
    uint32_t width,
    uint32_t /*drive_mode*/,
    vzlab_driver* out) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr || name == nullptr || out == nullptr || width != 1u) {
        return VZLAB_E_ARGUMENT;
    }
    for (std::size_t i = 0u; i < host->driver_names.size(); ++i) {
        if (host->driver_names[i] != nullptr && std::strcmp(host->driver_names[i], name) == 0) {
            *out = static_cast<vzlab_driver>(i + 1u);
            return VZLAB_OK;
        }
    }
    return VZLAB_E_NOT_FOUND;
}

inline vzlab_status vzlab_pmod_card_host_read(
    void* ctx,
    vzlab_pin pin,
    vzlab_logic64* out) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr || out == nullptr || pin == 0u || pin > host->pins.size()) {
        return VZLAB_E_HANDLE;
    }
    *out = host->pins[static_cast<std::size_t>(pin - 1u)].value;
    return VZLAB_OK;
}

inline vzlab_status vzlab_pmod_card_host_drive(
    void* ctx,
    vzlab_driver drv,
    const vzlab_logic64* val) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr || val == nullptr || drv == 0u || drv > host->driver_names.size()) {
        return VZLAB_E_HANDLE;
    }
    return VZLAB_OK;
}

inline vzlab_status vzlab_pmod_card_host_timer_set(
    void* ctx,
    uint64_t cookie,
    uint64_t delay_ps) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr) {
        return VZLAB_E_ARGUMENT;
    }
    if (delay_ps >= std::numeric_limits<uint64_t>::max() - host->current_sim_time_ps) {
        return VZLAB_E_ARGUMENT;
    }
    host->timer_cookie = cookie;
    host->timer_delay_ps = delay_ps;
    host->timer_deadline_ps = host->current_sim_time_ps + delay_ps;
    host->timer_armed = true;
    return VZLAB_OK;
}

inline vzlab_status vzlab_pmod_card_host_timer_cancel(
    void* ctx,
    uint64_t cookie) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr) {
        return VZLAB_E_ARGUMENT;
    }
    if (host->timer_armed && host->timer_cookie == cookie) {
        host->timer_armed = false;
    }
    return VZLAB_OK;
}

inline vzlab_status vzlab_pmod_card_host_publish(
    void* ctx,
    const vzlab_message* msg) {
    auto* host = static_cast<detail_pmod_cards::MiniHost*>(ctx);
    if (host == nullptr || msg == nullptr) {
        return VZLAB_E_ARGUMENT;
    }
    ++host->published_count;
    return VZLAB_OK;
}

} // extern "C"

// Phase 6 M4 Pmod card runtime hosted inside the PL and ARM simulation workers.
//
// Architectural bus contract:
//   - Pmod ACL (vzlab_pmod_acl.so): runs the real ADXL345 plugin kinematics engine
//     (pitch/roll/yaw gravity projection, free-fall, sinusoidal vibration, and timed
//     shock impulses in real elapsed sim_time_ps) and publishes live telemetry into
//     BoardVisualState::pmod_acl (raw_x/y/z, int_source, int1/int2, sample_count)
//     without colliding with PmodVisualBridge's fixed JA/JB/JC PmodMux driver bindings.
//     Full guest-firmware SPI Mode 3 / I2C slave bus multiplexing back onto PmodMux
//     is scoped as a follow-up slice.
//   - Pmod OLED (vzlab_pmod_oled.so): observes every SystemC PmodMux pin transition
//     on the attached header via PmodVisualBridge::set_pin_change_observer() (calling
//     on_pmod_pins_changed() at exact simulation timestamps) as well as worker step()
//     boundaries, dispatching events in hardware-safe order (reset -> power rails
//     ordered by transition -> res -> cs -> dc -> mosi -> sclk last).
class PmodCardRuntime {
public:
    static constexpr uint64_t kAclSamplePeriodPs = 10'000'000'000ULL; // 10 ms (100 Hz ODR)
    static constexpr uint32_t kMaxAclSamplesPerStep = 8u;

    PmodCardRuntime() = default;
    ~PmodCardRuntime() {
        acl_.unload();
        oled_.unload();
        ssd_.unload();
    }

    PmodCardRuntime(const PmodCardRuntime&) = delete;
    PmodCardRuntime& operator=(const PmodCardRuntime&) = delete;

    uint8_t acl_port() const noexcept { return acl_port_; }
    uint8_t oled_port() const noexcept { return oled_port_; }
    uint8_t ssd_port() const noexcept { return ssd_port_; }
    uint8_t ssd_dual_port() const noexcept { return ssd_dual_port_; }

    bool apply_command(const ipc::PmodAclCommand& cmd, std::string& err) {
        err.clear();
        const uint8_t next_acl = (cmd.acl_port == ipc::kPmodPortUnchanged) ? acl_port_ : cmd.acl_port;
        const uint8_t next_oled = (cmd.oled_port == ipc::kPmodPortUnchanged) ? oled_port_ : cmd.oled_port;

        if (!is_valid_port(next_acl) || !is_valid_port(next_oled)) {
            err = "invalid Pmod card port assignment";
            return false;
        }
        if (has_port_collision(next_acl, next_oled, ssd_port_, ssd_dual_port_, err)) {
            return false;
        }

        const bool acl_port_changed = (next_acl != acl_port_);
        const bool oled_port_changed = (next_oled != oled_port_);
        const bool keep_kin = (cmd.flags & ipc::kPmodAclCmdKeepKinematics) != 0u;

        // 1. Ensure required plugins are loaded before mutating any state.
        if (next_acl <= 3u && !ensure_acl_loaded(err)) {
            return false;
        }
        if (next_oled <= 3u && !ensure_oled_loaded(err)) {
            return false;
        }

        // 2. Stage all candidate state in locals and snapshot host/lifecycle state;
        //    commit only after every plugin call succeeds.
        int32_t staged_pitch_mdeg = pitch_mdeg_;
        int32_t staged_roll_mdeg = roll_mdeg_;
        int32_t staged_yaw_mdeg = yaw_mdeg_;
        int32_t staged_vib_amp_mg = vib_amp_mg_;
        int32_t staged_vib_freq_mhz = vib_freq_mhz_;
        uint32_t staged_cmd_flags = cmd_flags_;
        uint64_t staged_shock_remaining_ps = shock_remaining_ps_;
        bool staged_shock_active = shock_active_;
        bool staged_has_last_acl_time = has_last_acl_time_;
        uint64_t staged_acl_accum_ps = acl_accum_ps_;
        bool staged_acl_has_state = acl_has_state_;
        vzlab_pmod_acl_state_v1 staged_acl_state = acl_state_;

        bool staged_oled_pins_initialized = oled_pins_initialized_;
        bool staged_oled_has_state = oled_has_state_;
        ipc::OledVisualFrame staged_oled_frame = oled_frame_;

        const auto prev_acl_snap = acl_host_.snapshot_state();
        const bool prev_acl_started = acl_.started;

        const auto prev_oled_snap = oled_host_.snapshot_state();
        const bool prev_oled_started = oled_.started;

        bool acl_lifecycle_mutated = false;
        bool acl_kin_mutated = false;
        bool oled_lifecycle_mutated = false;

        auto detach_acl_unstarted = [&]() noexcept {
            acl_.started = false;
            acl_port_ = ipc::kPmodPortDetached;
            acl_has_state_ = false;
            acl_state_ = vzlab_pmod_acl_state_v1{};
            has_last_acl_time_ = false;
            acl_accum_ps_ = 0u;
            shock_active_ = false;
            shock_remaining_ps_ = 0u;
            shock_mg_ = 0;
        };

        auto detach_oled_unstarted = [&]() noexcept {
            oled_.started = false;
            oled_port_ = ipc::kPmodPortDetached;
            oled_has_state_ = false;
            oled_pins_initialized_ = false;
            oled_frame_ = ipc::OledVisualFrame{};
        };

        auto rollback_all = [&]() noexcept {
            if (acl_lifecycle_mutated || acl_kin_mutated) {
                acl_host_.restore_state(prev_acl_snap);
                if (acl_port_ <= 3u && acl_.instance != nullptr && acl_ext_ != nullptr) {
                    bool restored = true;
                    if (!acl_.started && prev_acl_started) {
                        if (acl_.api != nullptr &&
                            acl_.api->reset(acl_.instance) == VZLAB_OK &&
                            acl_.api->start(acl_.instance) == VZLAB_OK) {
                            acl_.started = true;
                        } else {
                            restored = false;
                        }
                    }
                    if (restored && acl_.started) {
                        const bool prev_ff = (cmd_flags_ & ipc::kPmodAclCmdFreeFall) != 0u;
                        const bool prev_shock = shock_active_ && !prev_ff;
                        const auto prev_kin = build_acl_kinematics(
                            pitch_mdeg_, roll_mdeg_, cmd_flags_, vib_amp_mg_, vib_freq_mhz_,
                            prev_shock, prev_shock ? shock_mg_ : 0,
                            prev_shock ? (shock_remaining_ps_ > 0u ? std::numeric_limits<uint32_t>::max() : 1u) : 0u);
                        if (acl_ext_->set_kinematics(acl_.instance, &prev_kin) != VZLAB_OK ||
                            acl_ext_->step_sample(acl_.instance, 0.0) != VZLAB_OK) {
                            restored = false;
                        }
                    }
                    if (!restored || !acl_.started) {
                        detach_acl_unstarted();
                    }
                } else if (acl_port_ == ipc::kPmodPortDetached && acl_lifecycle_mutated) {
                    if (acl_.started && acl_.instance != nullptr && acl_.api != nullptr && acl_.api->stop != nullptr) {
                        (void)acl_.api->stop(acl_.instance);
                    }
                    acl_.started = false;
                }
            }
            if (oled_lifecycle_mutated) {
                oled_host_.restore_state(prev_oled_snap);
                if (oled_port_ <= 3u && oled_.instance != nullptr && oled_ext_ != nullptr) {
                    bool restored = true;
                    if (!oled_.started && prev_oled_started) {
                        if (oled_.api != nullptr &&
                            oled_.api->reset(oled_.instance) == VZLAB_OK &&
                            oled_.api->start(oled_.instance) == VZLAB_OK) {
                            oled_.started = true;
                        } else {
                            restored = false;
                        }
                    }
                    if (restored && oled_.started) {
                        oled_pins_initialized_ = false;
                    } else {
                        detach_oled_unstarted();
                    }
                } else if (oled_port_ == ipc::kPmodPortDetached) {
                    if (oled_.started && oled_.instance != nullptr && oled_.api != nullptr && oled_.api->stop != nullptr) {
                        (void)oled_.api->stop(oled_.instance);
                    }
                    oled_.started = false;
                }
            }
        };

        // 3. Execute ACL plugin operations before committing any fields.
        int32_t staged_shock_mg = shock_mg_;
        if (next_acl == ipc::kPmodPortDetached) {
            staged_acl_has_state = false;
            staged_has_last_acl_time = false;
            staged_acl_accum_ps = 0u;
            staged_shock_remaining_ps = 0u;
            staged_shock_active = false;
            staged_shock_mg = 0;
        } else {
            if (acl_port_changed || !acl_.started) {
                acl_lifecycle_mutated = true;
                reset_acl_host_pins();
                acl_.started = false;
                if (acl_.api->reset(acl_.instance) != VZLAB_OK ||
                    acl_.api->start(acl_.instance) != VZLAB_OK) {
                    rollback_all();
                    err = "failed to reset/start vzlab_pmod_acl plugin instance";
                    return false;
                }
                acl_.started = true;
                staged_has_last_acl_time = false;
                staged_acl_accum_ps = 0u;
            }

            if (!keep_kin || acl_port_changed || !acl_has_state_) {
                if (!keep_kin) {
                    staged_pitch_mdeg = cmd.pitch_mdeg;
                    staged_roll_mdeg = cmd.roll_mdeg;
                    staged_yaw_mdeg = cmd.yaw_mdeg;
                    staged_vib_amp_mg = cmd.vib_amp_mg;
                    staged_vib_freq_mhz = cmd.vib_freq_mhz;
                    staged_cmd_flags = cmd.flags & ~ipc::kPmodAclCmdKeepKinematics;
                }

                const bool free_fall = (staged_cmd_flags & ipc::kPmodAclCmdFreeFall) != 0u;
                const bool shock = !keep_kin && ((cmd.flags & ipc::kPmodAclCmdShock) != 0u) && !free_fall;
                if (shock) {
                    staged_shock_remaining_ps = static_cast<uint64_t>(cmd.shock_dur_ms) * 1'000'000'000ULL;
                    staged_shock_active = true;
                    staged_shock_mg = cmd.shock_mg;
                    // Anchor elapsed shock duration at the next step(sim_time_ps) call.
                    staged_has_last_acl_time = false;
                    staged_acl_accum_ps = 0u;
                } else if (!keep_kin) {
                    staged_shock_remaining_ps = 0u;
                    staged_shock_active = false;
                    staged_shock_mg = 0;
                }

                const bool apply_shock = staged_shock_active && !free_fall;
                const uint32_t shock_samples = apply_shock
                    ? (staged_shock_remaining_ps > 0u ? std::numeric_limits<uint32_t>::max() : 1u)
                    : 0u;
                const auto kin = build_acl_kinematics(
                    staged_pitch_mdeg,
                    staged_roll_mdeg,
                    staged_cmd_flags,
                    staged_vib_amp_mg,
                    staged_vib_freq_mhz,
                    apply_shock,
                    apply_shock ? staged_shock_mg : 0,
                    shock_samples);

                if (acl_ext_->set_kinematics(acl_.instance, &kin) != VZLAB_OK) {
                    rollback_all();
                    err = "vzlab_pmod_acl set_kinematics failed";
                    return false;
                }
                acl_kin_mutated = true;

                // Take 1 immediate zero-dt sample for instant telemetry without advancing
                // plugin sim_time_s, vibration phase, detector timers, or shock duration.
                if (acl_ext_->step_sample(acl_.instance, 0.0) != VZLAB_OK) {
                    rollback_all();
                    err = "vzlab_pmod_acl step_sample failed";
                    return false;
                }
                vzlab_pmod_acl_state_v1 next_acl_st{};
                next_acl_st.struct_bytes = static_cast<uint32_t>(sizeof(next_acl_st));
                if (acl_ext_->read_state(acl_.instance, &next_acl_st) != VZLAB_OK) {
                    rollback_all();
                    err = "vzlab_pmod_acl read_state failed";
                    return false;
                }
                staged_acl_state = next_acl_st;
                staged_acl_has_state = true;
            }
        }

        // 4. Execute OLED plugin operations before committing any fields.
        if (next_oled == ipc::kPmodPortDetached) {
            staged_oled_has_state = false;
            staged_oled_pins_initialized = false;
            staged_oled_frame = ipc::OledVisualFrame{};
        } else {
            if (oled_port_changed || !oled_.started) {
                oled_lifecycle_mutated = true;
                reset_oled_host_pins();
                oled_.started = false;
                if (oled_.api->reset(oled_.instance) != VZLAB_OK ||
                    oled_.api->start(oled_.instance) != VZLAB_OK) {
                    rollback_all();
                    err = "failed to reset/start vzlab_pmod_oled plugin instance";
                    return false;
                }
                oled_.started = true;
                staged_oled_pins_initialized = false;
                staged_oled_frame = ipc::OledVisualFrame{};
            }
            ipc::OledVisualFrame next_oled_frame{};
            if (!read_oled_frame_into(next_oled_frame)) {
                rollback_all();
                err = "vzlab_pmod_oled read_state failed";
                return false;
            }
            staged_oled_frame = next_oled_frame;
            staged_oled_has_state = true;
        }

        // 5. Commit all staged state atomically (no-throw).
        acl_port_ = next_acl;
        oled_port_ = next_oled;
        pitch_mdeg_ = staged_pitch_mdeg;
        roll_mdeg_ = staged_roll_mdeg;
        yaw_mdeg_ = staged_yaw_mdeg;
        vib_amp_mg_ = staged_vib_amp_mg;
        vib_freq_mhz_ = staged_vib_freq_mhz;
        cmd_flags_ = staged_cmd_flags;
        shock_mg_ = staged_shock_mg;
        shock_remaining_ps_ = staged_shock_remaining_ps;
        shock_active_ = staged_shock_active;
        has_last_acl_time_ = staged_has_last_acl_time;
        acl_accum_ps_ = staged_acl_accum_ps;
        acl_state_ = staged_acl_state;
        acl_has_state_ = staged_acl_has_state;

        oled_pins_initialized_ = staged_oled_pins_initialized;
        oled_frame_ = staged_oled_frame;
        oled_has_state_ = staged_oled_has_state;
        return true;
    }

    bool apply_ssd_command(const ipc::PmodSsdCommand& cmd, std::string& err) {
        err.clear();
        if (cmd.version != ipc::kPmodSsdCmdVersion || cmd.flags != 0u) {
            err = "invalid PmodSsdCommand header";
            return false;
        }
        for (uint8_t b : cmd.reserved) {
            if (b != 0u) {
                err = "non-zero reserved field in PmodSsdCommand";
                return false;
            }
        }
        if (!ipc::is_valid_pmod_ssd_ports(cmd.port, cmd.dual_port)) {
            err = "invalid Pmod SSD port assignment";
            return false;
        }
        if (has_port_collision(acl_port_, oled_port_, cmd.port, cmd.dual_port, err)) {
            return false;
        }

        const uint8_t next_port = cmd.port;
        const uint8_t next_dual = cmd.dual_port;
        if (next_port <= 3u && !ensure_ssd_loaded(err)) {
            return false;
        }

        const bool port_changed = (next_port != ssd_port_ || next_dual != ssd_dual_port_);
        bool staged_pins_init = ssd_pins_initialized_;
        bool staged_has_state = ssd_has_state_;
        vzlab_pmod_ssd_state_v1 staged_state = ssd_state_;

        const auto prev_snap = ssd_host_.snapshot_state();
        const bool prev_started = ssd_.started;
        bool lifecycle_mutated = false;

        auto rollback_ssd = [&]() noexcept {
            if (!lifecycle_mutated) {
                return;
            }
            ssd_host_.restore_state(prev_snap);
            if (ssd_port_ <= 3u && ssd_.instance != nullptr && ssd_ext_ != nullptr) {
                bool restored = true;
                if (!ssd_.started && prev_started) {
                    if (ssd_.api != nullptr &&
                        ssd_.api->reset(ssd_.instance) == VZLAB_OK &&
                        ssd_.api->start(ssd_.instance) == VZLAB_OK) {
                        ssd_.started = true;
                    } else {
                        restored = false;
                    }
                }
                if (restored && ssd_.started) {
                    ssd_pins_initialized_ = false;
                } else {
                    ssd_.started = false;
                    ssd_port_ = ipc::kPmodPortDetached;
                    ssd_dual_port_ = ipc::kPmodPortDetached;
                    ssd_has_state_ = false;
                    ssd_pins_initialized_ = false;
                    ssd_state_ = vzlab_pmod_ssd_state_v1{};
                }
            } else if (ssd_port_ == ipc::kPmodPortDetached) {
                if (ssd_.started && ssd_.instance != nullptr && ssd_.api != nullptr && ssd_.api->stop != nullptr) {
                    (void)ssd_.api->stop(ssd_.instance);
                }
                ssd_.started = false;
            }
        };

        if (next_port == ipc::kPmodPortDetached) {
            staged_has_state = false;
            staged_pins_init = false;
            staged_state = vzlab_pmod_ssd_state_v1{};
        } else {
            if (port_changed || !ssd_.started) {
                lifecycle_mutated = true;
                reset_ssd_host_pins();
                ssd_.started = false;
                if (ssd_.api->reset(ssd_.instance) != VZLAB_OK ||
                    ssd_.api->start(ssd_.instance) != VZLAB_OK) {
                    rollback_ssd();
                    err = "failed to reset/start vzlab_pmod_ssd plugin instance";
                    return false;
                }
                ssd_.started = true;
                staged_pins_init = false;
            }
            vzlab_pmod_ssd_state_v1 next_st{};
            next_st.struct_bytes = static_cast<uint32_t>(sizeof(next_st));
            if (ssd_ext_->read_state(ssd_.instance, &next_st) != VZLAB_OK) {
                rollback_ssd();
                err = "vzlab_pmod_ssd read_state failed";
                return false;
            }
            staged_state = next_st;
            staged_has_state = true;
        }

        ssd_port_ = next_port;
        ssd_dual_port_ = next_dual;
        ssd_pins_initialized_ = staged_pins_init;
        ssd_has_state_ = staged_has_state;
        ssd_state_ = staged_state;
        return true;
    }

    // Called from PmodVisualBridge::on_pmod_net_changed() at the exact SystemC timestamp
    // of every PmodMux pin transition so sub-step SPI clocks and power-rail edges are
    // forwarded to vzlab_pmod_oled.so / vzlab_pmod_ssd.so in order without losing edges between publishes.
    void on_pmod_pins_changed(
        const sim::PmodMux& mux,
        uint64_t sim_time_ps,
        uint32_t changed_mask) noexcept {
        if (oled_port_ <= 3u && oled_.started && oled_.instance != nullptr && oled_ext_ != nullptr) {
            const uint32_t port_mask = 0xFFu << (static_cast<uint32_t>(oled_port_) * 8u);
            if (!oled_pins_initialized_ || (changed_mask & port_mask) != 0u) {
                step_oled_pins(mux, sim_time_ps);
            }
        }
        if (ssd_port_ <= 3u && ssd_.started && ssd_.instance != nullptr && ssd_ext_ != nullptr) {
            uint32_t ssd_mask = 0xFFu << (static_cast<uint32_t>(ssd_port_) * 8u);
            if (ssd_dual_port_ <= 3u) {
                ssd_mask |= 0xFFu << (static_cast<uint32_t>(ssd_dual_port_) * 8u);
            }
            if (!ssd_pins_initialized_ || (changed_mask & ssd_mask) != 0u) {
                step_ssd_pins(mux, sim_time_ps);
            }
        }
    }

    // Fast-path exact-timestamp pin forwarding directly from RTL (pmod_out, pmod_oe) bitmasks
    // when no Pmod faults are active and RTL owns the Pmod pins with Pull::none.
    void on_pmod_pins_changed_bits(
        uint32_t pmod_out,
        uint32_t pmod_oe,
        uint64_t sim_time_ps,
        uint32_t changed_mask) noexcept {
        auto read_bit = [pmod_out, pmod_oe](std::size_t pin_idx) noexcept -> vzlab_logic64 {
            const bool is_out = ((pmod_oe >> pin_idx) & 1u) != 0u;
            if (!is_out) {
                return detail_pmod_cards::make_logic_released();
            }
            return detail_pmod_cards::make_logic_known((pmod_out >> pin_idx) & 1u);
        };
        if (oled_port_ <= 3u && oled_.started && oled_.instance != nullptr && oled_ext_ != nullptr) {
            const uint32_t port_mask = 0xFFu << (static_cast<uint32_t>(oled_port_) * 8u);
            if (!oled_pins_initialized_ || (changed_mask & port_mask) != 0u) {
                step_oled_pins_with(read_bit, sim_time_ps);
            }
        }
        if (ssd_port_ <= 3u && ssd_.started && ssd_.instance != nullptr && ssd_ext_ != nullptr) {
            uint32_t ssd_mask = 0xFFu << (static_cast<uint32_t>(ssd_port_) * 8u);
            if (ssd_dual_port_ <= 3u) {
                ssd_mask |= 0xFFu << (static_cast<uint32_t>(ssd_dual_port_) * 8u);
            }
            if (!ssd_pins_initialized_ || (changed_mask & ssd_mask) != 0u) {
                step_ssd_pins_with(read_bit, sim_time_ps);
            }
        }
    }

    void step(const sim::PmodMux& mux, uint64_t sim_time_ps) noexcept {
        if (acl_port_ == ipc::kPmodPortDetached &&
            oled_port_ == ipc::kPmodPortDetached &&
            ssd_port_ == ipc::kPmodPortDetached) {
            return;
        }

        if (acl_port_ <= 3u && acl_.started && acl_.instance != nullptr && acl_ext_ != nullptr) {
            if (!has_last_acl_time_) {
                last_acl_time_ps_ = sim_time_ps;
                has_last_acl_time_ = true;
            } else if (sim_time_ps < last_acl_time_ps_) {
                // Clean time-reset recovery
                last_acl_time_ps_ = sim_time_ps;
                acl_accum_ps_ = 0u;
            } else if (sim_time_ps > last_acl_time_ps_) {
                const uint64_t dt_ps = sim_time_ps - last_acl_time_ps_;
                last_acl_time_ps_ = sim_time_ps;
                acl_accum_ps_ += dt_ps;

                bool shock_just_expired = false;
                if (shock_active_) {
                    if (dt_ps >= shock_remaining_ps_) {
                        shock_remaining_ps_ = 0u;
                        shock_active_ = false;
                        shock_just_expired = true;
                    } else {
                        shock_remaining_ps_ -= dt_ps;
                    }
                }

                if (shock_just_expired) {
                    const auto baseline_kin = build_acl_kinematics(
                        pitch_mdeg_, roll_mdeg_, cmd_flags_, vib_amp_mg_, vib_freq_mhz_,
                        false, 0, 0u);
                    (void)acl_ext_->set_kinematics(acl_.instance, &baseline_kin);
                }

                uint32_t samples_run = 0u;
                while (acl_accum_ps_ >= kAclSamplePeriodPs && samples_run < kMaxAclSamplesPerStep) {
                    acl_accum_ps_ -= kAclSamplePeriodPs;
                    ++samples_run;
                    if (acl_ext_->step_sample(acl_.instance, 0.01) != VZLAB_OK) {
                        break;
                    }
                }
                if (acl_accum_ps_ >= kAclSamplePeriodPs) {
                    acl_accum_ps_ %= kAclSamplePeriodPs;
                }

                if (samples_run > 0u) {
                    vzlab_pmod_acl_state_v1 next_st{};
                    next_st.struct_bytes = static_cast<uint32_t>(sizeof(next_st));
                    if (acl_ext_->read_state(acl_.instance, &next_st) == VZLAB_OK) {
                        acl_state_ = next_st;
                        acl_has_state_ = true;
                    }
                } else if (shock_just_expired) {
                    if (acl_ext_->step_sample(acl_.instance, 0.0) == VZLAB_OK) {
                        vzlab_pmod_acl_state_v1 next_st{};
                        next_st.struct_bytes = static_cast<uint32_t>(sizeof(next_st));
                        if (acl_ext_->read_state(acl_.instance, &next_st) == VZLAB_OK) {
                            acl_state_ = next_st;
                            acl_has_state_ = true;
                        }
                    }
                }
            }
        }

        if (oled_port_ <= 3u && oled_.started && oled_.instance != nullptr && oled_ext_ != nullptr) {
            step_oled_pins(mux, sim_time_ps);
            refresh_oled_frame();
        }
        if (ssd_port_ <= 3u && ssd_.started && ssd_.instance != nullptr && ssd_ext_ != nullptr) {
            step_ssd_pins(mux, sim_time_ps);
            if (sim_time_ps > ssd_host_.current_sim_time_ps) {
                ssd_host_.current_sim_time_ps = sim_time_ps;
            }
            (void)ssd_ext_->advance_time(ssd_.instance, sim_time_ps);
            refresh_ssd_state();
        }
    }

    void populate_visual(ipc::BoardVisualState& out) const noexcept {
        out.pmod_acl = ipc::PmodAclVisualState{};
        out.pmod_ssd = ipc::PmodSsdVisualState{};
        const bool acl_live = (acl_port_ <= 3u && acl_.started);
        const bool oled_live = (oled_port_ <= 3u && oled_.started);
        const bool ssd_live = (ssd_port_ <= 3u && ssd_.started);
        out.pmod_acl.acl_port = acl_live ? acl_port_ : ipc::kPmodPortDetached;
        out.pmod_acl.oled_port = oled_live ? oled_port_ : ipc::kPmodPortDetached;

        if (acl_live && acl_has_state_) {
            out.pmod_acl.raw_x = acl_state_.raw_x;
            out.pmod_acl.raw_y = acl_state_.raw_y;
            out.pmod_acl.raw_z = acl_state_.raw_z;
            out.pmod_acl.pitch_cdeg = static_cast<int16_t>(std::clamp(pitch_mdeg_ / 10, -9000, 9000));
            out.pmod_acl.roll_cdeg = static_cast<int16_t>(std::clamp(roll_mdeg_ / 10, -9000, 9000));
            out.pmod_acl.yaw_cdeg = static_cast<int16_t>(std::clamp(yaw_mdeg_ / 10, -18000, 18000));
            uint8_t vflags = 0u;
            if ((cmd_flags_ & ipc::kPmodAclCmdFreeFall) != 0u) {
                vflags |= ipc::kPmodAclVisualFreeFall;
            }
            if ((cmd_flags_ & ipc::kPmodAclCmdVibration) != 0u) {
                vflags |= ipc::kPmodAclVisualVibration;
            }
            if (shock_active_) {
                vflags |= ipc::kPmodAclVisualShock;
            }
            if (acl_state_.int1_level != 0u) {
                vflags |= ipc::kPmodAclVisualInt1;
            }
            if (acl_state_.int2_level != 0u) {
                vflags |= ipc::kPmodAclVisualInt2;
            }
            out.pmod_acl.flags = vflags;
            out.pmod_acl.int_source = acl_state_.int_source;
            out.pmod_acl.sample_count = acl_state_.sample_count;
            out.pmod_acl.reserved = 0u;
            out.flags |= ipc::kVisualFlagPmodAclValid;
        }

        if (oled_live && oled_has_state_) {
            out.oled[1] = oled_frame_;
            out.flags |= ipc::kVisualFlagOled1Valid;
        }
        if (ssd_live && ssd_has_state_) {
            out.pmod_ssd.port = ssd_port_;
            out.pmod_ssd.dual_port = ssd_dual_port_;
            out.pmod_ssd.flags = static_cast<uint8_t>(ssd_state_.flags & 0x07u);
            out.pmod_ssd.digit_seg_mask[0] = ssd_state_.digit_seg_mask[0];
            out.pmod_ssd.digit_seg_mask[1] = ssd_state_.digit_seg_mask[1];
            out.pmod_ssd.reserved0 = {};
            for (std::size_t d = 0u; d < 2u; ++d) {
                for (std::size_t s = 0u; s < 7u; ++s) {
                    const uint32_t q16 = ssd_state_.seg_intensity_q16[d][s];
                    out.pmod_ssd.seg_glow_q8[d * 7u + s] =
                        static_cast<uint8_t>((q16 * 255u + 32767u) / 65535u);
                }
            }
            out.pmod_ssd.reserved1 = {};
            out.flags |= ipc::kVisualFlagPmodSsdValid;
        }
    }

private:
    struct LoadedPlugin {
        void* dl{nullptr};
        const vzlab_plugin_v1* api{nullptr};
        void* instance{nullptr};
        bool connected{false};
        bool started{false};

        void unload() noexcept {
            if (instance != nullptr && api != nullptr) {
                if (started && api->stop != nullptr) {
                    (void)api->stop(instance);
                }
                if (api->destroy != nullptr) {
                    api->destroy(instance);
                }
            }
            instance = nullptr;
            connected = false;
            started = false;
            api = nullptr;
            if (dl != nullptr) {
                ::dlclose(dl);
                dl = nullptr;
            }
        }
    };

    static constexpr bool is_valid_port(uint8_t port) noexcept {
        return port <= 3u || port == ipc::kPmodPortDetached;
    }

    static bool has_port_collision(
        uint8_t acl_p,
        uint8_t oled_p,
        uint8_t ssd_p,
        uint8_t ssd_dp,
        std::string& err) {
        if (acl_p <= 3u && oled_p <= 3u && acl_p == oled_p) {
            err = "Pmod port collision: ACL and OLED cannot attach to the same header";
            return true;
        }
        if (ssd_p <= 3u) {
            if (ssd_p == acl_p || (ssd_dp <= 3u && ssd_dp == acl_p)) {
                err = "Pmod port collision: SSD and ACL cannot share a header";
                return true;
            }
            if (ssd_p == oled_p || (ssd_dp <= 3u && ssd_dp == oled_p)) {
                err = "Pmod port collision: SSD and OLED cannot share a header";
                return true;
            }
        }
        return false;
    }

    static vzlab_pmod_acl_kinematics_v1 build_acl_kinematics(
        int32_t pitch_mdeg,
        int32_t roll_mdeg,
        uint32_t cmd_flags,
        int32_t vib_amp_mg,
        int32_t vib_freq_mhz,
        bool shock_on,
        int32_t shock_mg,
        uint32_t shock_samples) noexcept {
        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
        const double p = (static_cast<double>(pitch_mdeg) * 1e-3) * kDegToRad;
        const double r = (static_cast<double>(roll_mdeg) * 1e-3) * kDegToRad;
        const bool free_fall = (cmd_flags & ipc::kPmodAclCmdFreeFall) != 0u;
        const bool vibration = (cmd_flags & ipc::kPmodAclCmdVibration) != 0u;

        vzlab_pmod_acl_kinematics_v1 kin{};
        kin.struct_bytes = static_cast<uint32_t>(sizeof(kin));
        kin.flags = (free_fall ? VZLAB_ACL_KIN_FREE_FALL : 0u) |
                    (vibration ? VZLAB_ACL_KIN_VIBRATION : 0u);
        if (free_fall) {
            kin.ax_g = 0.0;
            kin.ay_g = 0.0;
            kin.az_g = 0.0;
        } else {
            kin.ax_g = -std::sin(p);
            kin.ay_g = std::cos(p) * std::sin(r);
            kin.az_g = std::cos(p) * std::cos(r);
        }
        kin.vib_amp_g = static_cast<double>(vib_amp_mg) * 1e-3;
        kin.vib_freq_hz = static_cast<double>(vib_freq_mhz) * 1e-3;
        kin.shock_ax_g = 0.0;
        kin.shock_ay_g = 0.0;
        kin.shock_az_g = (shock_on && !free_fall) ? (static_cast<double>(shock_mg) * 1e-3) : 0.0;
        kin.shock_samples = (shock_on && !free_fall) ? shock_samples : 0u;
        kin.reserved = 0u;
        return kin;
    }

    static std::filesystem::path resolve_plugin_path(const char* filename) {
        if (const char* env_dir = std::getenv("VZLAB_PMOD_PLUGIN_DIR");
            env_dir != nullptr && env_dir[0] != '\0') {
            return std::filesystem::path(env_dir) / filename;
        }
        std::array<char, 4096> exe_buf{};
        const ssize_t n = ::readlink("/proc/self/exe", exe_buf.data(), exe_buf.size() - 1u);
        if (n > 0) {
            exe_buf[static_cast<std::size_t>(n)] = '\0';
            return std::filesystem::path(exe_buf.data()).parent_path() / filename;
        }
        return std::filesystem::path(filename);
    }

    static void init_host_table(detail_pmod_cards::MiniHost& host) noexcept {
        host.table.header = VZLAB_HEADER(vzlab_host_v1);
        host.table.context = &host;
        host.table.resolve = &vzlab_pmod_card_host_resolve;
        host.table.bind = &vzlab_pmod_card_host_bind;
        host.table.read = &vzlab_pmod_card_host_read;
        host.table.drive = &vzlab_pmod_card_host_drive;
        host.table.timer_set = &vzlab_pmod_card_host_timer_set;
        host.table.timer_cancel = &vzlab_pmod_card_host_timer_cancel;
        host.table.publish = &vzlab_pmod_card_host_publish;
        host.table.extension = nullptr;
    }

    static bool open_plugin_entry(
        const char* filename,
        LoadedPlugin& slot,
        std::string& err) {
        const std::filesystem::path path = resolve_plugin_path(filename);
        void* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            const char* dl_err = ::dlerror();
            err = "dlopen(" + path.string() + ") failed: " + (dl_err ? dl_err : "unknown");
            return false;
        }
        void* sym = ::dlsym(handle, "vzlab_plugin_entry_v1");
        if (sym == nullptr) {
            ::dlclose(handle);
            err = "missing vzlab_plugin_entry_v1 in " + path.string();
            return false;
        }
        vzlab_plugin_entry_fn entry_fn = nullptr;
        std::memcpy(&entry_fn, &sym, sizeof(entry_fn));
        const vzlab_plugin_v1* api = entry_fn();
        if (api == nullptr ||
            api->header.abi_major != 1u ||
            api->header.struct_bytes < VZLAB_PLUGIN_REQUIRED_BYTES ||
            api->create == nullptr ||
            api->connect == nullptr ||
            api->reset == nullptr ||
            api->start == nullptr ||
            api->dispatch == nullptr ||
            api->stop == nullptr ||
            api->destroy == nullptr ||
            api->extension == nullptr) {
            ::dlclose(handle);
            err = "invalid vzlab_plugin_v1 table in " + path.string();
            return false;
        }
        slot.dl = handle;
        slot.api = api;
        return true;
    }

    void reset_acl_host_pins() noexcept {
        acl_host_.pins = {
            {"reset", detail_pmod_cards::make_logic_known(1u)},
            {"cs", detail_pmod_cards::make_logic_known(1u)},
            {"sdo", detail_pmod_cards::make_logic_released()},
            {"sda_sdi", detail_pmod_cards::make_logic_known(1u)},
            {"scl_sclk", detail_pmod_cards::make_logic_known(1u)},
        };
        acl_host_.driver_names = {"sdo", "sda_sdi", "int1", "int2"};
        acl_host_.timer_armed = false;
    }

    void reset_oled_host_pins() noexcept {
        // Order matches resolved pin handles 1..8:
        // 1=reset, 2=cs(pin1), 3=mosi(pin2), 4=sclk(pin4), 5=dc(pin7), 6=res(pin8), 7=vbat(pin9), 8=vdd(pin10)
        oled_host_.pins = {
            {"reset", detail_pmod_cards::make_logic_known(1u)},
            {"cs", detail_pmod_cards::make_logic_known(1u)},
            {"mosi", detail_pmod_cards::make_logic_known(0u)},
            {"sclk", detail_pmod_cards::make_logic_known(0u)},
            {"dc", detail_pmod_cards::make_logic_known(0u)},
            {"res", detail_pmod_cards::make_logic_known(1u)},
            {"vbat", detail_pmod_cards::make_logic_known(1u)},
            {"vdd", detail_pmod_cards::make_logic_known(1u)},
        };
        oled_host_.driver_names.clear();
        oled_host_.current_sim_time_ps = 0u;
        oled_host_.timer_cookie = 0u;
        oled_host_.timer_delay_ps = 0u;
        oled_host_.timer_deadline_ps = 0u;
        oled_host_.timer_armed = false;
    }

    void reset_ssd_host_pins() noexcept {
        ssd_host_.pins = {
            {"aa", detail_pmod_cards::make_logic_known(0u)},
            {"ab", detail_pmod_cards::make_logic_known(0u)},
            {"ac", detail_pmod_cards::make_logic_known(0u)},
            {"ad", detail_pmod_cards::make_logic_known(0u)},
            {"ae", detail_pmod_cards::make_logic_known(0u)},
            {"af", detail_pmod_cards::make_logic_known(0u)},
            {"ag", detail_pmod_cards::make_logic_known(0u)},
            {"cat", detail_pmod_cards::make_logic_known(0u)},
        };
        ssd_host_.driver_names.clear();
        ssd_host_.current_sim_time_ps = 0u;
        ssd_host_.timer_cookie = 0u;
        ssd_host_.timer_delay_ps = 0u;
        ssd_host_.timer_deadline_ps = 0u;
        ssd_host_.timer_armed = false;
    }

    bool ensure_acl_loaded(std::string& err) {
        if (acl_.instance != nullptr && acl_ext_ != nullptr) {
            return true;
        }
        acl_.unload();
        acl_ext_ = nullptr;

        if (!open_plugin_entry("vzlab_pmod_acl.so", acl_, err)) {
            return false;
        }
        const auto* ext = static_cast<const vzlab_pmod_acl_ext_v1*>(
            acl_.api->extension(VZLAB_PMOD_ACL_EXT_V1));
        if (ext == nullptr ||
            ext->struct_bytes < sizeof(vzlab_pmod_acl_ext_v1) ||
            ext->abi_major != 1u ||
            ext->set_kinematics == nullptr ||
            ext->step_sample == nullptr ||
            ext->read_state == nullptr) {
            acl_.unload();
            err = "vzlab_pmod_acl.so missing valid VZLAB_PMOD_ACL_EXT_V1";
            return false;
        }

        init_host_table(acl_host_);
        reset_acl_host_pins();

        vzlab_instance_v1 desc{};
        desc.header = VZLAB_HEADER(vzlab_instance_v1);
        desc.instance_id = 1u;
        desc.configuration = "";

        if (acl_.api->create(&acl_host_.table, &desc, &acl_.instance) != VZLAB_OK ||
            acl_.instance == nullptr) {
            acl_.unload();
            err = "vzlab_pmod_acl create failed";
            return false;
        }
        if (acl_.api->connect(acl_.instance) != VZLAB_OK) {
            acl_.unload();
            err = "vzlab_pmod_acl connect failed";
            return false;
        }
        acl_.connected = true;
        if (acl_.api->reset(acl_.instance) != VZLAB_OK ||
            acl_.api->start(acl_.instance) != VZLAB_OK) {
            acl_.unload();
            err = "vzlab_pmod_acl reset/start failed";
            return false;
        }
        acl_.started = true;
        acl_ext_ = ext;
        return true;
    }

    bool ensure_oled_loaded(std::string& err) {
        if (oled_.instance != nullptr && oled_ext_ != nullptr) {
            return true;
        }
        oled_.unload();
        oled_ext_ = nullptr;

        if (!open_plugin_entry("vzlab_pmod_oled.so", oled_, err)) {
            return false;
        }
        const auto* ext = static_cast<const vzlab_pmod_oled_ext_v1*>(
            oled_.api->extension(VZLAB_PMOD_OLED_EXT_V1));
        if (ext == nullptr ||
            ext->struct_bytes < sizeof(vzlab_pmod_oled_ext_v1) ||
            ext->abi_major != 1u ||
            ext->read_state == nullptr) {
            oled_.unload();
            err = "vzlab_pmod_oled.so missing valid VZLAB_PMOD_OLED_EXT_V1";
            return false;
        }

        init_host_table(oled_host_);
        reset_oled_host_pins();

        vzlab_instance_v1 desc{};
        desc.header = VZLAB_HEADER(vzlab_instance_v1);
        desc.instance_id = 2u;
        desc.configuration = "";

        if (oled_.api->create(&oled_host_.table, &desc, &oled_.instance) != VZLAB_OK ||
            oled_.instance == nullptr) {
            oled_.unload();
            err = "vzlab_pmod_oled create failed";
            return false;
        }
        if (oled_.api->connect(oled_.instance) != VZLAB_OK) {
            oled_.unload();
            err = "vzlab_pmod_oled connect failed";
            return false;
        }
        oled_.connected = true;
        if (oled_.api->reset(oled_.instance) != VZLAB_OK ||
            oled_.api->start(oled_.instance) != VZLAB_OK) {
            oled_.unload();
            err = "vzlab_pmod_oled reset/start failed";
            return false;
        }
        oled_.started = true;
        oled_ext_ = ext;
        oled_pins_initialized_ = false;
        return true;
    }

    void step_oled_pins(const sim::PmodMux& mux, uint64_t sim_time_ps) noexcept {
        step_oled_pins_with(
            [&mux](std::size_t pin_idx) noexcept -> vzlab_logic64 {
                return detail_pmod_cards::logic_to_vzlab(mux.net_by_index(pin_idx).read());
            },
            sim_time_ps);
    }

    template <typename PinReader>
    void step_oled_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept {
        if (!oled_.started || oled_.instance == nullptr || oled_.api == nullptr || oled_port_ > 3u) {
            return;
        }
        // Digilent Pmod OLED pinout on a 2x6 header (slots 0..7 = physical pins 1,2,3,4,7,8,9,10):
        //   slot 0 (pin 1)  -> cs    (host idx 1, handle 2)
        //   slot 1 (pin 2)  -> mosi  (host idx 2, handle 3)
        //   slot 3 (pin 4)  -> sclk  (host idx 3, handle 4)
        //   slot 4 (pin 7)  -> dc    (host idx 4, handle 5)
        //   slot 5 (pin 8)  -> res   (host idx 5, handle 6)
        //   slot 6 (pin 9)  -> vbat  (host idx 6, handle 7)
        //   slot 7 (pin 10) -> vdd   (host idx 7, handle 8)
        const std::size_t port_base = static_cast<std::size_t>(oled_port_) * sim::kPinsPerHeader;

        alignas(8) std::array<vzlab_event, 8> events{};
        uint32_t count = 0u;

        auto push_if_changed = [&](std::size_t host_idx, const vzlab_logic64& next) noexcept {
            if (!oled_pins_initialized_ || !detail_pmod_cards::logic_equal(oled_host_.pins[host_idx].value, next)) {
                oled_host_.pins[host_idx].value = next;
                vzlab_event& ev = events[count++];
                ev.time_ps = sim_time_ps;
                ev.local_delta = 0u;
                ev.sequence = ++oled_event_seq_;
                ev.target = static_cast<vzlab_pin>(host_idx + 1u);
                ev.kind = VZLAB_EVENT_PIN;
                ev.flags = 0u;
                ev.cookie = 0u;
                ev.value.logic = next;
            }
        };

        auto read_mux = [&](std::size_t slot) noexcept -> vzlab_logic64 {
            return read_pin(port_base + slot);
        };

        const vzlab_logic64 next_reset = detail_pmod_cards::make_logic_known(1u);
        const vzlab_logic64 next_cs = read_mux(0u);
        const vzlab_logic64 next_mosi = read_mux(1u);
        const vzlab_logic64 next_sclk = read_mux(3u);
        const vzlab_logic64 next_dc = read_mux(4u);
        const vzlab_logic64 next_res = read_mux(5u);
        const vzlab_logic64 next_vbat = read_mux(6u);
        const vzlab_logic64 next_vdd = read_mux(7u);

        // Hardware-safe intra-batch event ordering:
        //   1. reset first
        //   2. power rails ordered by transition:
        //      - power-up (active-low 0): vdd BEFORE vbat (prevents spurious VBAT_BEFORE_VDD)
        //      - power-down (inactive-high 1): vbat BEFORE vdd (prevents spurious VDD_OFF_BEFORE_VBAT)
        //   3. res, cs, dc, mosi
        //   4. sclk LAST so rising sclk edges always observe settled res/cs/dc/mosi
        push_if_changed(0u, next_reset);
        const bool vdd_powering_down = detail_pmod_cards::logic_is_known_high(next_vdd);
        if (vdd_powering_down) {
            push_if_changed(6u, next_vbat);
            push_if_changed(7u, next_vdd);
        } else {
            push_if_changed(7u, next_vdd);
            push_if_changed(6u, next_vbat);
        }
        push_if_changed(5u, next_res);
        push_if_changed(1u, next_cs);
        push_if_changed(4u, next_dc);
        push_if_changed(2u, next_mosi);
        push_if_changed(3u, next_sclk);

        oled_pins_initialized_ = true;

        if (count > 0u) {
            vzlab_batch_v1 batch{};
            batch.header = VZLAB_HEADER(vzlab_batch_v1);
            batch.events = events.data();
            batch.count = count;
            batch.stride = static_cast<uint32_t>(sizeof(vzlab_event));
            (void)oled_.api->dispatch(oled_.instance, &batch);
        }
    }

    bool read_oled_frame_into(ipc::OledVisualFrame& out) const noexcept {
        if (!oled_.started || oled_.instance == nullptr || oled_ext_ == nullptr) {
            return false;
        }
        vzlab_pmod_oled_state_v1 st{};
        st.struct_bytes = static_cast<uint32_t>(sizeof(st));
        if (oled_ext_->read_state(oled_.instance, &st) != VZLAB_OK) {
            return false;
        }
        out.frame_seq = static_cast<uint32_t>(st.frame_seq);
        out.display_on = st.display_on != 0u ? 1u : 0u;
        out.inverted = st.inverted != 0u ? 1u : 0u;
        out.entire_on = st.entire_on != 0u ? 1u : 0u;
        out.contrast = static_cast<uint8_t>(st.contrast & 0xFFu);
        std::memcpy(out.gddram.data(), st.gddram, out.gddram.size());
        return true;
    }

    void refresh_oled_frame() noexcept {
        ipc::OledVisualFrame next{};
        if (read_oled_frame_into(next)) {
            oled_frame_ = next;
            oled_has_state_ = true;
        }
    }

    bool ensure_ssd_loaded(std::string& err) {
        if (ssd_.instance != nullptr && ssd_ext_ != nullptr) {
            return true;
        }
        ssd_.unload();
        ssd_ext_ = nullptr;

        if (!open_plugin_entry("vzlab_pmod_ssd.so", ssd_, err)) {
            return false;
        }
        const auto* ext = static_cast<const vzlab_pmod_ssd_ext_v1*>(
            ssd_.api->extension(VZLAB_PMOD_SSD_EXT_V1));
        if (ext == nullptr ||
            ext->struct_bytes < sizeof(vzlab_pmod_ssd_ext_v1) ||
            ext->abi_major != 1u ||
            ext->read_state == nullptr ||
            ext->advance_time == nullptr) {
            ssd_.unload();
            err = "vzlab_pmod_ssd.so missing valid VZLAB_PMOD_SSD_EXT_V1";
            return false;
        }

        init_host_table(ssd_host_);
        reset_ssd_host_pins();

        vzlab_instance_v1 desc{};
        desc.header = VZLAB_HEADER(vzlab_instance_v1);
        desc.instance_id = 3u;
        desc.configuration = "";

        if (ssd_.api->create(&ssd_host_.table, &desc, &ssd_.instance) != VZLAB_OK ||
            ssd_.instance == nullptr) {
            ssd_.unload();
            err = "vzlab_pmod_ssd create failed";
            return false;
        }
        if (ssd_.api->connect(ssd_.instance) != VZLAB_OK) {
            ssd_.unload();
            err = "vzlab_pmod_ssd connect failed";
            return false;
        }
        ssd_.connected = true;
        if (ssd_.api->reset(ssd_.instance) != VZLAB_OK ||
            ssd_.api->start(ssd_.instance) != VZLAB_OK) {
            ssd_.unload();
            err = "vzlab_pmod_ssd reset/start failed";
            return false;
        }
        ssd_.started = true;
        ssd_ext_ = ext;
        ssd_pins_initialized_ = false;
        return true;
    }

    void pump_ssd_timers(uint64_t sim_time_ps) noexcept {
        constexpr uint32_t kMaxTimerPumps = 256u;
        uint32_t pumped = 0u;
        while (ssd_host_.timer_armed &&
               ssd_host_.timer_deadline_ps <= sim_time_ps &&
               pumped < kMaxTimerPumps) {
            const uint64_t fire_time = ssd_host_.timer_deadline_ps;
            const uint64_t cookie = ssd_host_.timer_cookie;
            ssd_host_.current_sim_time_ps = fire_time;
            ssd_host_.timer_armed = false;

            vzlab_event ev{};
            ev.time_ps = fire_time;
            ev.local_delta = 0u;
            ev.sequence = ++ssd_event_seq_;
            ev.target = 0u;
            ev.kind = VZLAB_EVENT_TIMER;
            ev.flags = 0u;
            ev.cookie = cookie;

            vzlab_batch_v1 batch{};
            batch.header = VZLAB_HEADER(vzlab_batch_v1);
            batch.events = &ev;
            batch.count = 1u;
            batch.stride = static_cast<uint32_t>(sizeof(vzlab_event));
            (void)ssd_.api->dispatch(ssd_.instance, &batch);
            ++pumped;
        }
        if (ssd_host_.timer_armed && ssd_host_.timer_deadline_ps <= sim_time_ps) {
            const uint64_t step = std::max<uint64_t>(ssd_host_.timer_delay_ps, 1ULL);
            const uint64_t max_val = std::numeric_limits<uint64_t>::max();
            ssd_host_.timer_deadline_ps = (step >= max_val - sim_time_ps) ? max_val : (sim_time_ps + step);
        }
    }

    void step_ssd_pins(const sim::PmodMux& mux, uint64_t sim_time_ps) noexcept {
        step_ssd_pins_with(
            [&mux](std::size_t pin_idx) noexcept -> vzlab_logic64 {
                return detail_pmod_cards::logic_to_vzlab(mux.net_by_index(pin_idx).read());
            },
            sim_time_ps);
    }

    template <typename PinReader>
    void step_ssd_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept {
        if (!ssd_.started || ssd_.instance == nullptr || ssd_.api == nullptr || ssd_port_ > 3u) {
            return;
        }
        if (sim_time_ps < ssd_host_.current_sim_time_ps) {
            reset_ssd_host_pins();
            (void)ssd_.api->reset(ssd_.instance);
            (void)ssd_.api->start(ssd_.instance);
            ssd_pins_initialized_ = false;
        }
        pump_ssd_timers(sim_time_ps);
        ssd_host_.current_sim_time_ps = sim_time_ps;

        const std::size_t prim_base = static_cast<std::size_t>(ssd_port_) * sim::kPinsPerHeader;
        const std::size_t sec_base = (ssd_dual_port_ <= 3u)
            ? (static_cast<std::size_t>(ssd_dual_port_) * sim::kPinsPerHeader)
            : (prim_base + 4u);

        alignas(8) std::array<vzlab_event, 8> events{};
        uint32_t count = 0u;

        auto push_if_changed = [&](std::size_t host_idx, const vzlab_logic64& next) noexcept {
            if (!ssd_pins_initialized_ || !detail_pmod_cards::logic_equal(ssd_host_.pins[host_idx].value, next)) {
                ssd_host_.pins[host_idx].value = next;
                vzlab_event& ev = events[count++];
                ev.time_ps = sim_time_ps;
                ev.local_delta = 0u;
                ev.sequence = ++ssd_event_seq_;
                ev.target = static_cast<vzlab_pin>(host_idx + 1u);
                ev.kind = VZLAB_EVENT_PIN;
                ev.flags = 0u;
                ev.cookie = 0u;
                ev.value.logic = next;
            }
        };

        for (std::size_t i = 0u; i < 4u; ++i) {
            push_if_changed(i, read_pin(prim_base + i));
        }
        for (std::size_t i = 0u; i < 4u; ++i) {
            push_if_changed(4u + i, read_pin(sec_base + i));
        }

        ssd_pins_initialized_ = true;

        if (count > 0u) {
            vzlab_batch_v1 batch{};
            batch.header = VZLAB_HEADER(vzlab_batch_v1);
            batch.events = events.data();
            batch.count = count;
            batch.stride = static_cast<uint32_t>(sizeof(vzlab_event));
            (void)ssd_.api->dispatch(ssd_.instance, &batch);
        }
    }

    void refresh_ssd_state() noexcept {
        if (!ssd_.started || ssd_.instance == nullptr || ssd_ext_ == nullptr) {
            return;
        }
        vzlab_pmod_ssd_state_v1 next{};
        next.struct_bytes = static_cast<uint32_t>(sizeof(next));
        if (ssd_ext_->read_state(ssd_.instance, &next) == VZLAB_OK) {
            ssd_state_ = next;
            ssd_has_state_ = true;
        }
    }

    detail_pmod_cards::MiniHost acl_host_{};
    detail_pmod_cards::MiniHost oled_host_{};
    detail_pmod_cards::MiniHost ssd_host_{};
    LoadedPlugin acl_{};
    LoadedPlugin oled_{};
    LoadedPlugin ssd_{};
    const vzlab_pmod_acl_ext_v1* acl_ext_{nullptr};
    const vzlab_pmod_oled_ext_v1* oled_ext_{nullptr};
    const vzlab_pmod_ssd_ext_v1* ssd_ext_{nullptr};

    uint8_t acl_port_{ipc::kPmodPortDetached};
    uint8_t oled_port_{ipc::kPmodPortDetached};
    uint8_t ssd_port_{ipc::kPmodPortDetached};
    uint8_t ssd_dual_port_{ipc::kPmodPortDetached};

    int32_t pitch_mdeg_{0};
    int32_t roll_mdeg_{0};
    int32_t yaw_mdeg_{0};
    int32_t vib_amp_mg_{0};
    int32_t vib_freq_mhz_{0};
    uint32_t cmd_flags_{0u};
    int32_t shock_mg_{0};
    uint64_t shock_remaining_ps_{0u};
    bool shock_active_{false};

    bool has_last_acl_time_{false};
    uint64_t last_acl_time_ps_{0u};
    uint64_t acl_accum_ps_{0u};
    bool acl_has_state_{false};
    vzlab_pmod_acl_state_v1 acl_state_{};

    bool oled_pins_initialized_{false};
    bool oled_has_state_{false};
    uint64_t oled_event_seq_{0u};
    ipc::OledVisualFrame oled_frame_{};

    bool ssd_pins_initialized_{false};
    bool ssd_has_state_{false};
    uint64_t ssd_event_seq_{0u};
    vzlab_pmod_ssd_state_v1 ssd_state_{};
};

} // namespace vzlab::worker
