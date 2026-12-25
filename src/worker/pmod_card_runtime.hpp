#pragma once

#include "ipc/board_visual.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/plugin_v1.h"
#include "vzlab/pmod_acl_ext_v1.h"
#include "vzlab/pmod_oled_ext_v1.h"
#include "vzlab/pmod_ssd_ext_v1.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vzlab::worker {

namespace detail_pmod_cards {

struct MiniHost {
    static constexpr std::size_t kMaxPins = 8u;
    static constexpr std::size_t kMaxDrivers = 8u;
    static constexpr std::size_t kMaxTimers = 8u;

    struct PinSlot {
        const char* name{nullptr};
        vzlab_logic64 value{};
    };
    struct TimerSlot {
        uint64_t cookie{0u}, delay_ps{0u}, deadline_ps{0u};
        bool armed{false};
    };
    struct Snapshot {
        std::array<PinSlot, kMaxPins> pins{};
        std::size_t pin_count{0u};
        std::array<const char*, kMaxDrivers> driver_names{};
        std::size_t driver_count{0u};
        uint64_t current_sim_time_ps{0u};
        std::array<TimerSlot, kMaxTimers> timers{};
    };

    Snapshot snapshot_state() const noexcept {
        return Snapshot{pins, pin_count, driver_names, driver_count, current_sim_time_ps, timers};
    }
    void restore_state(const Snapshot& s) noexcept {
        pins = s.pins; pin_count = s.pin_count;
        driver_names = s.driver_names; driver_count = s.driver_count;
        current_sim_time_ps = s.current_sim_time_ps; timers = s.timers;
    }
    void clear_timers() noexcept { timers.fill(TimerSlot{}); }

    vzlab_host_v1 table{};
    std::array<PinSlot, kMaxPins> pins{};
    std::size_t pin_count{0u};
    std::array<const char*, kMaxDrivers> driver_names{};
    std::size_t driver_count{0u};
    uint64_t current_sim_time_ps{0u};
    std::array<TimerSlot, kMaxTimers> timers{};
    uint64_t published_count{0u};
};

} // namespace detail_pmod_cards

// Phase 6 M4 / Phase 7 Pmod card runtime hosted inside the PL and ARM simulation workers.
class PmodCardRuntime {
public:
    static constexpr uint64_t kAclSamplePeriodPs = 10'000'000'000ULL; // 10 ms (100 Hz ODR)
    static constexpr uint32_t kMaxAclSamplesPerStep = 8u;

    PmodCardRuntime() = default;
    ~PmodCardRuntime();
    PmodCardRuntime(const PmodCardRuntime&) = delete;
    PmodCardRuntime& operator=(const PmodCardRuntime&) = delete;

    uint8_t acl_port() const noexcept { return acl_port_; }
    uint8_t oled_port() const noexcept { return oled_port_; }
    uint8_t ssd_port() const noexcept { return ssd_port_; }
    uint8_t ssd_dual_port() const noexcept { return ssd_dual_port_; }

    bool apply_command(const ipc::PmodAclCommand& cmd, std::string& err);
    bool apply_ssd_command(const ipc::PmodSsdCommand& cmd, std::string& err);
    void on_pmod_pins_changed(const sim::PmodMux& mux, uint64_t sim_time_ps, uint32_t changed_mask) noexcept;
    void on_pmod_pins_changed_bits(uint32_t pmod_out, uint32_t pmod_oe, uint64_t sim_time_ps, uint32_t changed_mask) noexcept;
    void step(const sim::PmodMux& mux, uint64_t sim_time_ps) noexcept;
    void populate_visual(ipc::BoardVisualState& out) const noexcept;

private:
    struct LoadedPlugin {
        void* dl{nullptr};
        const vzlab_plugin_v1* api{nullptr};
        void* instance{nullptr};
        bool connected{false}, started{false};
        void unload() noexcept;
    };
    struct AclKinState {
        int32_t pitch_mdeg{0}, roll_mdeg{0}, yaw_mdeg{0};
        int32_t vib_amp_mg{0}, vib_freq_mhz{0}, shock_mg{0};
        uint32_t cmd_flags{0u};
        uint64_t shock_remaining_ps{0u}, accum_ps{0u};
        bool shock_active{false}, has_last_time{false}, has_state{false};
        vzlab_pmod_acl_state_v1 state{};
    };

    using ResetPinsFn = void (*)(detail_pmod_cards::MiniHost&) noexcept;
    using ValidateExtFn = bool (*)(const void*) noexcept;

    bool ensure_plugin_loaded(const char* filename, const char* ext_name, uint32_t instance_id,
                              LoadedPlugin& slot, detail_pmod_cards::MiniHost& host,
                              ResetPinsFn reset_pins, ValidateExtFn validate_ext,
                              const void*& ext_out, bool* pins_initialized, std::string& err);
    bool read_oled_frame_into(ipc::OledVisualFrame& out) const noexcept;
    void pump_ssd_timers(uint64_t sim_time_ps) noexcept;

    template <typename PinReader>
    void dispatch_pmod_pins(PinReader&& read_pin, uint64_t sim_time_ps, uint32_t changed_mask) noexcept;
    template <typename PinReader>
    void step_oled_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept;
    template <typename PinReader>
    void step_ssd_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept;

    detail_pmod_cards::MiniHost acl_host_{}, oled_host_{}, ssd_host_{};
    LoadedPlugin acl_{}, oled_{}, ssd_{};
    const vzlab_pmod_acl_ext_v1* acl_ext_{nullptr};
    const vzlab_pmod_oled_ext_v1* oled_ext_{nullptr};
    const vzlab_pmod_ssd_ext_v1* ssd_ext_{nullptr};

    uint8_t acl_port_{ipc::kPmodPortDetached}, oled_port_{ipc::kPmodPortDetached};
    uint8_t ssd_port_{ipc::kPmodPortDetached}, ssd_dual_port_{ipc::kPmodPortDetached};

    AclKinState acl_kin_{};
    uint64_t last_acl_time_ps_{0u};

    bool oled_pins_initialized_{false}, oled_has_state_{false};
    uint64_t oled_event_seq_{0u};
    ipc::OledVisualFrame oled_frame_{};

    bool ssd_pins_initialized_{false}, ssd_has_state_{false};
    uint64_t ssd_event_seq_{0u};
    vzlab_pmod_ssd_state_v1 ssd_state_{};
};

} // namespace vzlab::worker
