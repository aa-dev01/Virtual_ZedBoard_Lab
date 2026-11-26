#pragma once

#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include "sim/pmod_mux.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <systemc>

namespace vzlab::worker {

inline constexpr ActorId kPmodBridgeActorId = 0x504D4F44u; // "PMOD"

inline constexpr bool is_pmod_canonical_net(uint32_t net_id) noexcept {
    return net_id >= sim::kBaseNetId && net_id < (sim::kBaseNetId + static_cast<uint32_t>(sim::kPinCount));
}

inline constexpr uint8_t pmod_pin_fault_from_kind(ipc::FaultKind kind) noexcept {
    switch (kind) {
    case ipc::FaultKind::none:    return ipc::PmodPinFault::kNone;
    case ipc::FaultKind::stuck_0: return ipc::PmodPinFault::kStuck0;
    case ipc::FaultKind::stuck_1: return ipc::PmodPinFault::kStuck1;
    case ipc::FaultKind::open_z:  return ipc::PmodPinFault::kOpen;
    case ipc::FaultKind::force_x: return ipc::PmodPinFault::kStuckX;
    case ipc::FaultKind::invert:  return ipc::PmodPinFault::kInvert;
    }
    return ipc::PmodPinFault::kNone;
}

inline constexpr uint8_t pmod_pin_level_from_logic(const Logic& v) noexcept {
    if ((v.x & 1ULL) != 0ULL) {
        return ipc::PmodPinLevel::kX;
    }
    if ((v.z & 1ULL) != 0ULL) {
        return ipc::PmodPinLevel::kZ;
    }
    return ((v.bits & 1ULL) != 0ULL) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
}

inline Logic extract_bit_logic(const Logic& src, unsigned bit_idx) noexcept {
    if (bit_idx >= src.width) {
        return Logic::released(1);
    }
    const uint64_t mask = 1ULL << bit_idx;
    if ((src.x & mask) != 0ULL) {
        return Logic::unknown(1);
    }
    if ((src.z & mask) != 0ULL) {
        return Logic::released(1);
    }
    return Logic::known(((src.bits & mask) != 0ULL) ? 1u : 0u, 1);
}

inline Logic open_drain_drive_from_logic(const Logic& src, unsigned bit_idx = 0u) noexcept {
    if (bit_idx >= src.width) {
        return Logic::released(1);
    }
    const uint64_t mask = 1ULL << bit_idx;
    const bool is_x = (src.x & mask) != 0ULL;
    const bool is_z = (src.z & mask) != 0ULL;
    const bool is_one = (src.bits & mask) != 0ULL;
    if (is_x) {
        return Logic::unknown(1);
    }
    if (!is_z && !is_one) {
        return Logic::known(0, 1);
    }
    return Logic::released(1);
}

inline std::array<ipc::PmodPinVisual, sim::kPinCount> sample_pmod_mux_visual(
    const sim::PmodMux& mux,
    const std::array<uint8_t, sim::kPinCount>& base_directions) noexcept {
    std::array<ipc::PmodPinVisual, sim::kPinCount> out{};
    for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
        const Net& net = mux.net_by_index(i);
        const Logic v = net.read();
        const uint8_t level = pmod_pin_level_from_logic(v);
        const ipc::FaultKind fk = ((net.fault_mask() & 1ULL) != 0ULL) ? net.fault_kind() : ipc::FaultKind::none;
        const uint8_t fault = pmod_pin_fault_from_kind(fk);
        uint8_t dir = base_directions[i];
        if (net.contention() > 0u || level == ipc::PmodPinLevel::kX) {
            dir = ipc::PmodPinDir::kConflict;
        }
        out[i].direction = dir;
        out[i].level = level;
        out[i].fault = fault;
        out[i].activity_q8 = 0u;
    }
    return out;
}

struct PmodSourceWiring {
    bool rtl_pmod_active{false};
    std::function<void(uint32_t& out, uint32_t& oe)> rtl_pmod_state{};
    const Net* leds_net{nullptr};
    std::function<Logic()> leds_override{};
    const Net* buttons_net{nullptr};
    const Net* spi_cs_n{nullptr};
    const Net* spi_mosi{nullptr};
    const Net* spi_miso{nullptr};
    const Net* spi_sclk{nullptr};
    const Net* i2c_scl{nullptr};
    const Net* i2c_sda{nullptr};
};

inline std::array<Pull, sim::kPinCount> pmod_pulls_for_wiring(const PmodSourceWiring& wiring) noexcept {
    std::array<Pull, sim::kPinCount> pulls{};
    pulls.fill(Pull::none);
    if (!wiring.rtl_pmod_active) {
        if (wiring.i2c_scl != nullptr) {
            pulls[16] = Pull::up; // JC1
        }
        if (wiring.i2c_sda != nullptr) {
            pulls[17] = Pull::up; // JC2
        }
    }
    return pulls;
}

class PmodVisualBridge final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(PmodVisualBridge);

    PmodVisualBridge(sc_core::sc_module_name name, sim::PmodMux& mux, PmodSourceWiring wiring)
        : sc_module(name), mux_(mux), wiring_(std::move(wiring)) {
        base_dirs_.fill(ipc::PmodPinDir::kHiZ);
        bound_.fill(false);

        if (wiring_.rtl_pmod_active) {
            for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
                bind_pin(i, DriveMode::push_pull, Logic::released(1u), ipc::PmodPinDir::kHiZ);
            }
        } else {
            // JA1..JA4, JA7..JA10 (indices 0..7, nets 27..34): LEDs[0..7] (push-pull output)
            if (wiring_.leds_net != nullptr || static_cast<bool>(wiring_.leds_override)) {
                for (std::size_t i = 0u; i < 8u; ++i) {
                    bind_pin(i, DriveMode::push_pull, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
                }
            }

            // JB1..JB4 (indices 8..11, nets 35..38): SPI cs_n, mosi, miso, sclk (push-pull output)
            if (wiring_.spi_cs_n != nullptr) {
                bind_pin(8u, DriveMode::push_pull, Logic::known(1, 1), ipc::PmodPinDir::kOutput);
            }
            if (wiring_.spi_mosi != nullptr) {
                bind_pin(9u, DriveMode::push_pull, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
            }
            if (wiring_.spi_miso != nullptr) {
                bind_pin(10u, DriveMode::push_pull, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
            }
            if (wiring_.spi_sclk != nullptr) {
                bind_pin(11u, DriveMode::push_pull, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
            }

            // JB7..JB10 (indices 12..15, nets 39..42): buttons[0..3] (push-pull output)
            if (wiring_.buttons_net != nullptr) {
                for (std::size_t i = 0u; i < 4u; ++i) {
                    bind_pin(12u + i, DriveMode::push_pull, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
                }
            }

            // JC1..JC2 (indices 16..17, nets 43..44): I2C SCL/SDA (open-drain semantics with pull-up).
            // Bound with DriveMode::push_pull so upstream X can propagate without Net::validate_value
            // rejecting open-drain X; open_drain_drive_from_logic never emits strong 1 (only 0, X, or Z).
            if (wiring_.i2c_scl != nullptr) {
                bind_pin(16u, DriveMode::push_pull, Logic::released(1), ipc::PmodPinDir::kOpenDrain);
            }
            if (wiring_.i2c_sda != nullptr) {
                bind_pin(17u, DriveMode::push_pull, Logic::released(1), ipc::PmodPinDir::kOpenDrain);
            }
        }

        SC_METHOD(on_sources_changed);
        sensitive << async_sync_event_;
        if (!wiring_.rtl_pmod_active) {
            if (wiring_.leds_net != nullptr) sensitive << wiring_.leds_net->changed_event();
            if (wiring_.buttons_net != nullptr) sensitive << wiring_.buttons_net->changed_event();
            if (wiring_.spi_cs_n != nullptr) sensitive << wiring_.spi_cs_n->changed_event();
            if (wiring_.spi_mosi != nullptr) sensitive << wiring_.spi_mosi->changed_event();
            if (wiring_.spi_miso != nullptr) sensitive << wiring_.spi_miso->changed_event();
            if (wiring_.spi_sclk != nullptr) sensitive << wiring_.spi_sclk->changed_event();
            if (wiring_.i2c_scl != nullptr) sensitive << wiring_.i2c_scl->changed_event();
            if (wiring_.i2c_sda != nullptr) sensitive << wiring_.i2c_sda->changed_event();
        }
        dont_initialize();

        SC_METHOD(on_pmod_net_changed);
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
            sensitive << mux_.net_by_index(i).changed_event();
        }
        dont_initialize();
    }

    void notify_async_source() noexcept {
        async_sync_event_.notify(sc_core::SC_ZERO_TIME);
    }

    void sync_now() {
        on_sources_changed();
    }

    void reset_activity() noexcept {
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
            last_observed_[i] = mux_.net_by_index(i).read();
        }
        toggled_mask_ = 0u;
    }

    void set_pin_change_observer(std::function<void(uint64_t sim_time_ps, uint32_t changed_mask)> observer) {
        pin_change_observer_ = std::move(observer);
    }

    uint32_t consume_toggled_mask() noexcept {
        const uint32_t mask = toggled_mask_;
        toggled_mask_ = 0u;
        return mask;
    }

    const std::array<uint8_t, sim::kPinCount>& base_directions() const noexcept {
        return base_dirs_;
    }

    std::array<ipc::PmodPinVisual, sim::kPinCount> sample_visual() const noexcept {
        return sample_pmod_mux_visual(mux_, base_dirs_);
    }

private:
    void bind_pin(std::size_t idx, DriveMode mode, Logic initial, uint8_t base_dir) {
        handles_[idx] = mux_.net_by_index(idx).bind(kPmodBridgeActorId, mode, initial);
        bound_[idx] = true;
        base_dirs_[idx] = base_dir;
    }

    void drive_pin(std::size_t idx, Logic value) {
        if (bound_[idx]) {
            mux_.net_by_index(idx).drive(handles_[idx], kPmodBridgeActorId, value);
        }
    }

    void on_sources_changed() {
        if (wiring_.rtl_pmod_active) {
            uint32_t out = 0u;
            uint32_t oe = 0u;
            if (wiring_.rtl_pmod_state) {
                wiring_.rtl_pmod_state(out, oe);
            }
            for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
                const bool is_out = ((oe >> i) & 1u) != 0u;
                base_dirs_[i] = is_out ? ipc::PmodPinDir::kOutput : ipc::PmodPinDir::kHiZ;
                drive_pin(i, is_out ? Logic::known((out >> i) & 1u, 1u) : Logic::released(1u));
            }
            return;
        }
        if (wiring_.leds_net != nullptr || static_cast<bool>(wiring_.leds_override)) {
            const Logic leds = wiring_.leds_override ? wiring_.leds_override() : wiring_.leds_net->read();
            for (std::size_t i = 0u; i < 8u; ++i) {
                drive_pin(i, extract_bit_logic(leds, static_cast<unsigned>(i)));
            }
        }
        if (wiring_.spi_cs_n != nullptr) {
            drive_pin(8u, extract_bit_logic(wiring_.spi_cs_n->read(), 0u));
        }
        if (wiring_.spi_mosi != nullptr) {
            drive_pin(9u, extract_bit_logic(wiring_.spi_mosi->read(), 0u));
        }
        if (wiring_.spi_miso != nullptr) {
            drive_pin(10u, extract_bit_logic(wiring_.spi_miso->read(), 0u));
        }
        if (wiring_.spi_sclk != nullptr) {
            drive_pin(11u, extract_bit_logic(wiring_.spi_sclk->read(), 0u));
        }
        if (wiring_.buttons_net != nullptr) {
            const Logic btns = wiring_.buttons_net->read();
            for (std::size_t i = 0u; i < 4u; ++i) {
                drive_pin(12u + i, extract_bit_logic(btns, static_cast<unsigned>(i)));
            }
        }
        if (wiring_.i2c_scl != nullptr) {
            drive_pin(16u, open_drain_drive_from_logic(wiring_.i2c_scl->read(), 0u));
        }
        if (wiring_.i2c_sda != nullptr) {
            drive_pin(17u, open_drain_drive_from_logic(wiring_.i2c_sda->read(), 0u));
        }
    }

    void on_pmod_net_changed() {
        uint32_t delta_mask = 0u;
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
            const Logic cur = mux_.net_by_index(i).read();
            if (cur != last_observed_[i]) {
                last_observed_[i] = cur;
                const uint32_t bit = 1u << i;
                toggled_mask_ |= bit;
                delta_mask |= bit;
            }
        }
        if (delta_mask != 0u && static_cast<bool>(pin_change_observer_)) {
            pin_change_observer_(static_cast<uint64_t>(sc_core::sc_time_stamp().value()), delta_mask);
        }
    }

    sim::PmodMux& mux_;
    PmodSourceWiring wiring_;
    std::array<DriverHandle, sim::kPinCount> handles_{};
    std::array<bool, sim::kPinCount> bound_{};
    std::array<uint8_t, sim::kPinCount> base_dirs_{};
    std::array<Logic, sim::kPinCount> last_observed_{};
    uint32_t toggled_mask_{0u};
    sc_core::sc_event async_sync_event_{};
    std::function<void(uint64_t, uint32_t)> pin_change_observer_{};
};

} // namespace vzlab::worker
