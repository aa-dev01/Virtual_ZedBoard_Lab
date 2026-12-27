#pragma once

#include "bench/3d/slow_motion.hpp"
#include "ipc/protocol.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint64_t kStudioCyclePs = kPlCyclePs;

inline constexpr uint64_t studio_cycles(uint64_t time_ps) noexcept { return time_ps / kStudioCyclePs; }
inline constexpr bool demo_clock_level(uint64_t t_ps) noexcept { return (t_ps % kStudioCyclePs) < kStudioCyclePs / 2u; }
inline constexpr uint64_t demo_clock_edges_between(uint64_t a, uint64_t b) noexcept {
    return (b <= a) ? 0u : (b / (kStudioCyclePs / 2u) - a / (kStudioCyclePs / 2u));
}
inline constexpr uint64_t net_bus_mask(unsigned width) noexcept {
    return width >= 64u ? ~0ULL : ((1ULL << width) - 1ULL);
}
inline constexpr bool trigger_needs_bit_selector(ipc::TriggerKind kind, unsigned width) noexcept {
    return width > 1u && (kind == ipc::TriggerKind::rising_edge || kind == ipc::TriggerKind::falling_edge);
}
inline constexpr uint64_t trigger_mask_for(ipc::TriggerKind kind, unsigned width, int bit, uint64_t value_mask) noexcept {
    const uint64_t bus = net_bus_mask(std::max(1u, width));
    switch (kind) {
    case ipc::TriggerKind::rising_edge:
    case ipc::TriggerKind::falling_edge:
        return 1ULL << static_cast<unsigned>(std::clamp(bit, 0, static_cast<int>(std::max(1u, width)) - 1));
    case ipc::TriggerKind::value_eq:
        return (value_mask != 0ULL && (value_mask & ~bus) == 0ULL) ? value_mask : bus;
    case ipc::TriggerKind::any_edge:
    case ipc::TriggerKind::has_unknown_x:
    case ipc::TriggerKind::has_high_z:
        return bus;
    case ipc::TriggerKind::none: break;
    }
    return 1ULL;
}
inline constexpr int trigger_selected_bit(uint64_t mask) noexcept {
    for (int b = 0; b < 64; ++b) if (((mask >> static_cast<unsigned>(b)) & 1ULL) != 0ULL) return b;
    return 0;
}

struct ScopeLevel { uint64_t bits{0u}, x{0u}, z{0u}; };

inline constexpr bool scope_trigger_hit(ipc::TriggerKind kind, uint64_t mask, uint64_t expected,
                                        const ScopeLevel& prev, bool had_prev, const ScopeLevel& curr) noexcept {
    switch (kind) {
    case ipc::TriggerKind::none: return false;
    case ipc::TriggerKind::rising_edge:
        return had_prev && (((prev.x | prev.z | curr.x | curr.z) & mask) == 0u) && (prev.bits & mask) == 0u && (curr.bits & mask) == mask;
    case ipc::TriggerKind::falling_edge:
        return had_prev && (((prev.x | prev.z | curr.x | curr.z) & mask) == 0u) && (prev.bits & mask) == mask && (curr.bits & mask) == 0u;
    case ipc::TriggerKind::any_edge:
        return had_prev && ((((prev.bits ^ curr.bits) | (prev.x ^ curr.x) | (prev.z ^ curr.z)) & mask) != 0u);
    case ipc::TriggerKind::value_eq:
        return ((curr.x | curr.z) & mask) == 0u && (curr.bits & mask) == (expected & mask);
    case ipc::TriggerKind::has_unknown_x: return (curr.x & mask) != 0u;
    case ipc::TriggerKind::has_high_z:    return (curr.z & mask) != 0u;
    }
    return false;
}

inline constexpr bool scope_qualifier_pass(bool enabled, uint64_t qmask, uint64_t qexp, bool valid,
                                           const ScopeLevel& qual) noexcept {
    return !enabled || (valid && (qual.bits & qmask) == (qexp & qmask) && ((qual.x | qual.z) & qmask) == 0u);
}

inline constexpr bool trigger_retained(uint64_t trigger_ps, uint64_t earliest_event_ps) noexcept {
    return trigger_ps >= earliest_event_ps;
}

std::optional<uint64_t> demo_clock_next_edge(ipc::TriggerKind kind, uint64_t after_ps, uint64_t expected = 1u) noexcept;
std::string group_thousands(uint64_t v);
double view_fraction_at(uint64_t ps, uint64_t view_start_ps, uint64_t view_end_ps) noexcept;
std::optional<uint64_t> first_sample_ps(std::span<const ipc::EventSlot> events, uint32_t net_id) noexcept;
std::vector<uint8_t> waveform_unavailable_columns(
    std::optional<uint64_t> first, uint64_t view_start_ps, uint64_t view_end_ps, uint32_t width_px);
std::vector<uint8_t> merge_unavailable_columns(const std::vector<uint8_t>& prev);

} // namespace vzlab::bench::d3d
