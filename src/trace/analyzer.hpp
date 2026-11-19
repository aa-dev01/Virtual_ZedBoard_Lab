#pragma once
#include "common/logic.hpp"
#include "ipc/protocol.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace vzlab::trace {

std::string_view analyzer_net_name(uint32_t net_id, bool arm_mode = false);
std::optional<uint32_t> parse_analyzer_net(std::string_view text);

struct RawEvent {
    uint64_t time_ps{};
    uint64_t local_delta{};
    uint32_t net_id{};
    Logic value;
};

class Analyzer {
public:
    using EventSink = void(*)(ipc::Region&, const ipc::EventSlot&);
    using StatusSink = void(*)(ipc::Region&, const ipc::AnalyzerStatus&);

    Analyzer();
    ~Analyzer() = default;

    void bind_region(ipc::Region* region, EventSink event_sink = nullptr, StatusSink status_sink = nullptr);
    void seed_net(uint32_t net_id, const Logic& value);
    void configure(const ipc::TriggerConfig& cfg);
    void configure_trigger(const ipc::TriggerConfig& cfg) { configure(cfg); }
    void control(ipc::AnalyzerSubop subop, uint64_t channel_mask = 0xFFFFFFFFFFFFFFFFULL);
    void configure_control(ipc::AnalyzerSubop subop, uint64_t channel_mask = 0xFFFFFFFFFFFFFFFFULL) { control(subop, channel_mask); }

    void ingest_batch(const std::vector<RawEvent>& batch);

    bool pause_on_trigger_armed() const;
    bool consume_pause_trigger();

    const ipc::AnalyzerStatus& status() const { return status_; }
    const std::vector<ipc::EventSlot>& internal_events() const { return internal_ring_; }
    void clear_internal_events();

    void set_fault_state(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = 0xFFFFFFFFFFFFFFFFULL);
    void clear_fault_state(uint32_t net_id = 0xFFFFFFFFu);
    uint64_t active_fault_mask() const noexcept { return status_.active_fault_mask; }
    uint32_t fault_generation() const noexcept { return status_.fault_generation; }
    ipc::FaultKind net_fault_kind(uint32_t net_id) const noexcept {
        return (net_id < ipc::analyzer_max_nets) ? static_cast<ipc::FaultKind>(status_.net_fault_kind[net_id]) : ipc::FaultKind::none;
    }
    uint64_t net_fault_mask(uint32_t net_id) const noexcept {
        return (net_id < ipc::analyzer_max_nets) ? status_.net_fault_mask[net_id] : 0xFFFFFFFFFFFFFFFFULL;
    }

private:
    void publish_status();
    void record_event(ipc::EventSlot slot);
    bool evaluate_trigger(uint32_t net_id, const Logic& prev, bool had_prev,
                          const Logic& curr, const Logic& qual_val, bool qual_valid);

    ipc::Region* region_{nullptr};
    EventSink event_sink_{nullptr};
    StatusSink status_sink_{nullptr};

    ipc::TriggerConfig config_{};
    ipc::AnalyzerStatus status_{};

    std::array<Logic, ipc::analyzer_max_nets> known_{};
    std::array<bool, ipc::analyzer_max_nets> valid_{};

    uint64_t sequence_{0};
    uint64_t events_recorded_{0};
    uint64_t post_trigger_remaining_{0};
    bool pause_trigger_fired_{false};

    std::vector<ipc::EventSlot> internal_ring_{};
};

} // namespace vzlab::trace
