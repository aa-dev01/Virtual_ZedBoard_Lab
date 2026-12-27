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
    constexpr uint8_t kMap[] = {ipc::PmodPinFault::kNone, ipc::PmodPinFault::kStuck0, ipc::PmodPinFault::kStuck1,
                                ipc::PmodPinFault::kOpen, ipc::PmodPinFault::kStuckX, ipc::PmodPinFault::kInvert};
    const auto idx = static_cast<unsigned>(kind);
    return idx < std::size(kMap) ? kMap[idx] : static_cast<uint8_t>(ipc::PmodPinFault::kNone);
}
inline constexpr uint8_t pmod_pin_level_from_logic(const Logic& v) noexcept {
    if (v.x & 1ULL) return ipc::PmodPinLevel::kX;
    if (v.z & 1ULL) return ipc::PmodPinLevel::kZ;
    return (v.bits & 1ULL) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
}
inline Logic extract_bit_logic(const Logic& src, unsigned bit_idx) noexcept {
    if (bit_idx >= src.width) return Logic::released(1);
    const uint64_t m = 1ULL << bit_idx;
    if (src.x & m) return Logic::unknown(1);
    if (src.z & m) return Logic::released(1);
    return Logic::known((src.bits & m) ? 1u : 0u, 1);
}
inline Logic open_drain_drive_from_logic(const Logic& src, unsigned bit_idx = 0u) noexcept {
    if (bit_idx >= src.width) return Logic::released(1);
    const uint64_t m = 1ULL << bit_idx;
    if (src.x & m) return Logic::unknown(1);
    return (!(src.z & m) && !(src.bits & m)) ? Logic::known(0, 1) : Logic::released(1);
}

inline std::array<ipc::PmodPinVisual, sim::kPinCount> sample_pmod_mux_visual(
    const sim::PmodMux& mux, const std::array<uint8_t, sim::kPinCount>& base_dirs) noexcept {
    std::array<ipc::PmodPinVisual, sim::kPinCount> out{};
    for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
        const Net& net = mux.net_by_index(i);
        const uint8_t level = pmod_pin_level_from_logic(net.read());
        const auto fk = (net.fault_mask() & 1ULL) ? net.fault_kind() : ipc::FaultKind::none;
        const uint8_t dir = (net.contention() > 0u || level == ipc::PmodPinLevel::kX)
                                ? static_cast<uint8_t>(ipc::PmodPinDir::kConflict) : base_dirs[i];
        out[i] = {dir, level, pmod_pin_fault_from_kind(fk), 0u};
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

inline std::array<Pull, sim::kPinCount> pmod_pulls_for_wiring(const PmodSourceWiring& w) noexcept {
    std::array<Pull, sim::kPinCount> pulls{};
    pulls.fill(Pull::none);
    if (!w.rtl_pmod_active) {
        if (w.i2c_scl) pulls[16] = Pull::up;
        if (w.i2c_sda) pulls[17] = Pull::up;
    }
    return pulls;
}

class PmodVisualBridge final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(PmodVisualBridge);
    PmodVisualBridge(sc_core::sc_module_name name, sim::PmodMux& mux, PmodSourceWiring wiring)
        : sc_module(name), mux_(mux), wiring_(std::move(wiring)) {
        base_dirs_.fill(ipc::PmodPinDir::kHiZ); bound_.fill(false);
        if (wiring_.rtl_pmod_active) {
            for (std::size_t i = 0u; i < sim::kPinCount; ++i) bind_pin(i, Logic::released(1u), ipc::PmodPinDir::kHiZ);
        } else {
            if (wiring_.leds_net || wiring_.leds_override)
                for (std::size_t i = 0u; i < 8u; ++i) bind_pin(i, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
            const std::pair<std::size_t, std::pair<const Net*, uint8_t>> spi_map[] = {
                {8u, {wiring_.spi_cs_n, 1u}}, {9u, {wiring_.spi_mosi, 0u}},
                {10u, {wiring_.spi_miso, 0u}}, {11u, {wiring_.spi_sclk, 0u}},
            };
            for (auto [idx, cfg] : spi_map) if (cfg.first) bind_pin(idx, Logic::known(cfg.second, 1), ipc::PmodPinDir::kOutput);
            if (wiring_.buttons_net)
                for (std::size_t i = 0u; i < 4u; ++i) bind_pin(12u + i, Logic::known(0, 1), ipc::PmodPinDir::kOutput);
            if (wiring_.i2c_scl) bind_pin(16u, Logic::released(1), ipc::PmodPinDir::kOpenDrain);
            if (wiring_.i2c_sda) bind_pin(17u, Logic::released(1), ipc::PmodPinDir::kOpenDrain);
        }
        SC_METHOD(on_sources_changed);
        sensitive << async_sync_event_;
        if (!wiring_.rtl_pmod_active) {
            for (const Net* n : {wiring_.leds_net, wiring_.buttons_net, wiring_.spi_cs_n, wiring_.spi_mosi,
                                 wiring_.spi_miso, wiring_.spi_sclk, wiring_.i2c_scl, wiring_.i2c_sda})
                if (n) sensitive << n->changed_event();
        }
        dont_initialize();
        SC_METHOD(on_pmod_net_changed);
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) sensitive << mux_.net_by_index(i).changed_event();
        dont_initialize();
    }
    void notify_async_source() noexcept { async_sync_event_.notify(sc_core::SC_ZERO_TIME); }
    void sync_now() { on_sources_changed(); }
    void reset_activity() noexcept {
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) last_observed_[i] = mux_.net_by_index(i).read();
        toggled_mask_ = 0u;
    }
    void set_pin_change_observer(std::function<void(uint64_t, uint32_t)> obs) { pin_change_observer_ = std::move(obs); }
    uint32_t consume_toggled_mask() noexcept { const uint32_t m = toggled_mask_; toggled_mask_ = 0u; return m; }
    const std::array<uint8_t, sim::kPinCount>& base_directions() const noexcept { return base_dirs_; }
    std::array<ipc::PmodPinVisual, sim::kPinCount> sample_visual() const noexcept { return sample_pmod_mux_visual(mux_, base_dirs_); }

private:
    void bind_pin(std::size_t idx, Logic init, uint8_t base_dir) {
        handles_[idx] = mux_.net_by_index(idx).bind(kPmodBridgeActorId, DriveMode::push_pull, init);
        bound_[idx] = true; base_dirs_[idx] = base_dir;
    }
    void drive_pin(std::size_t idx, Logic v) { if (bound_[idx]) mux_.net_by_index(idx).drive(handles_[idx], kPmodBridgeActorId, v); }
    void on_sources_changed() {
        if (wiring_.rtl_pmod_active) {
            uint32_t out = 0u, oe = 0u;
            if (wiring_.rtl_pmod_state) wiring_.rtl_pmod_state(out, oe);
            for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
                const bool is_out = ((oe >> i) & 1u) != 0u;
                base_dirs_[i] = is_out ? ipc::PmodPinDir::kOutput : ipc::PmodPinDir::kHiZ;
                drive_pin(i, is_out ? Logic::known((out >> i) & 1u, 1u) : Logic::released(1u));
            }
            return;
        }
        if (wiring_.leds_net || wiring_.leds_override) {
            const Logic leds = wiring_.leds_override ? wiring_.leds_override() : wiring_.leds_net->read();
            for (std::size_t i = 0u; i < 8u; ++i) drive_pin(i, extract_bit_logic(leds, static_cast<unsigned>(i)));
        }
        const std::pair<std::size_t, const Net*> spi_nets[] = {
            {8u, wiring_.spi_cs_n}, {9u, wiring_.spi_mosi}, {10u, wiring_.spi_miso}, {11u, wiring_.spi_sclk}};
        for (auto [idx, n] : spi_nets) if (n) drive_pin(idx, extract_bit_logic(n->read(), 0u));
        if (wiring_.buttons_net) {
            const Logic btns = wiring_.buttons_net->read();
            for (std::size_t i = 0u; i < 4u; ++i) drive_pin(12u + i, extract_bit_logic(btns, static_cast<unsigned>(i)));
        }
        if (wiring_.i2c_scl) drive_pin(16u, open_drain_drive_from_logic(wiring_.i2c_scl->read(), 0u));
        if (wiring_.i2c_sda) drive_pin(17u, open_drain_drive_from_logic(wiring_.i2c_sda->read(), 0u));
    }
    void on_pmod_net_changed() {
        uint32_t delta = 0u;
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
            const Logic cur = mux_.net_by_index(i).read();
            if (cur != last_observed_[i]) { last_observed_[i] = cur; delta |= (1u << i); }
        }
        toggled_mask_ |= delta;
        if (delta && pin_change_observer_) pin_change_observer_(static_cast<uint64_t>(sc_core::sc_time_stamp().value()), delta);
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
