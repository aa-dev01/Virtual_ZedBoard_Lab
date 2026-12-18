#pragma once

// Measurement-truth helpers for the Studio Scope / transport (SDL/ImGui-free, headless tested).
//
//   * One clock: the PL FCLK0 runs at 100 MHz, so one cycle = 10 ns = 10,000 ps. Step advances
//     exactly one cycle, and every cycle counter is completed periods = time_ps / 10,000.
//   * The Demo clock is that same 100 MHz square wave (high for the first 5 ns of each period),
//     synthesized analytically for the visible window instead of stored as events.
//   * Trigger masks: Rising / Falling on a bus watch ONE selected bit; Any / X / Z watch the
//     whole bus; = Value keeps its explicit mask.
//   * Demo triggers are evaluated on the real Demo transitions with the worker's semantics.

#include "bench/3d/slow_motion.hpp"
#include "ipc/protocol.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint64_t kStudioCyclePs = kPlCyclePs; // 10,000 ps = one 100 MHz cycle

inline constexpr uint64_t studio_cycles(uint64_t time_ps) noexcept {
    return time_ps / kStudioCyclePs;
}

// Demo 100 MHz clock: rising edges at k * 10 ns, falling edges at k * 10 ns + 5 ns.
inline constexpr bool demo_clock_level(uint64_t t_ps) noexcept {
    return (t_ps % kStudioCyclePs) < kStudioCyclePs / 2u;
}

// Number of clock edges strictly inside (a, b].
inline constexpr uint64_t demo_clock_edges_between(uint64_t a, uint64_t b) noexcept {
    if (b <= a) {
        return 0u;
    }
    constexpr uint64_t half = kStudioCyclePs / 2u;
    return b / half - a / half;
}

// First instant strictly after `after_ps` at which the analytic clock satisfies `kind`:
// Rising / Falling / Any are edges; `= Value` (expected bit 0) fires as soon as the clock sits at
// the selected level (the very next picosecond when it already does, else the matching edge).
// X / Z / Off can never match a clean clock.
inline std::optional<uint64_t> demo_clock_next_edge(ipc::TriggerKind kind, uint64_t after_ps,
                                                    uint64_t expected = 1u) noexcept {
    constexpr uint64_t half = kStudioCyclePs / 2u;
    const uint64_t next_half = (after_ps / half + 1u) * half;
    switch (kind) {
    case ipc::TriggerKind::any_edge:
        return next_half;
    case ipc::TriggerKind::rising_edge:
        return (next_half % kStudioCyclePs) == 0u ? next_half : next_half + half;
    case ipc::TriggerKind::falling_edge:
        return (next_half % kStudioCyclePs) != 0u ? next_half : next_half + half;
    case ipc::TriggerKind::value_eq: {
        const bool want = (expected & 1u) != 0u;
        if (demo_clock_level(after_ps + 1u) == want) {
            return after_ps + 1u;
        }
        return demo_clock_next_edge(want ? ipc::TriggerKind::rising_edge : ipc::TriggerKind::falling_edge, after_ps);
    }
    default:
        break;
    }
    return std::nullopt;
}

// 6450 -> "6,450" (the Top Bar and the Inspector print cycle counts the same way).
inline std::string group_thousands(uint64_t v) {
    const std::string digits = std::to_string(v);
    const std::size_t n = digits.size();
    std::string out;
    out.reserve(n + n / 3u);
    for (std::size_t i = 0; i < n; ++i) {
        if (i != 0u && ((n - i) % 3u) == 0u) {
            out.push_back(',');
        }
        out.push_back(digits[i]);
    }
    return out;
}

inline constexpr uint64_t net_bus_mask(unsigned width) noexcept {
    return width >= 64u ? ~0ULL : ((1ULL << width) - 1ULL);
}

// Rising / Falling on a multi-bit net need a bit selector (a full-bus edge mask would mean
// "every bit rises together").
inline constexpr bool trigger_needs_bit_selector(ipc::TriggerKind kind, unsigned width) noexcept {
    return width > 1u && (kind == ipc::TriggerKind::rising_edge || kind == ipc::TriggerKind::falling_edge);
}

// The compare mask the worker receives for `kind` on a `width`-bit net with `bit` selected.
inline constexpr uint64_t trigger_mask_for(ipc::TriggerKind kind, unsigned width, int bit, uint64_t value_mask) noexcept {
    const uint64_t bus = net_bus_mask(std::max(1u, width));
    switch (kind) {
    case ipc::TriggerKind::rising_edge:
    case ipc::TriggerKind::falling_edge: {
        const int b = std::clamp(bit, 0, static_cast<int>(std::max(1u, width)) - 1);
        return 1ULL << static_cast<unsigned>(b);
    }
    case ipc::TriggerKind::value_eq:
        return (value_mask != 0ULL && (value_mask & ~bus) == 0ULL) ? value_mask : bus;
    case ipc::TriggerKind::any_edge:
    case ipc::TriggerKind::has_unknown_x:
    case ipc::TriggerKind::has_high_z:
        return bus;
    case ipc::TriggerKind::none:
        break;
    }
    return 1ULL;
}

// Index of the lowest set bit of an edge mask (the selected bit), or 0.
inline constexpr int trigger_selected_bit(uint64_t mask) noexcept {
    for (int b = 0; b < 64; ++b) {
        if (((mask >> static_cast<unsigned>(b)) & 1ULL) != 0ULL) {
            return b;
        }
    }
    return 0;
}

struct ScopeLevel {
    uint64_t bits{0u};
    uint64_t x{0u};
    uint64_t z{0u};
};

// Same semantics as the worker analyzer's evaluate_trigger (the qualifier is scope_qualifier_pass).
inline constexpr bool scope_trigger_hit(ipc::TriggerKind kind, uint64_t mask, uint64_t expected,
                                        const ScopeLevel& prev, bool had_prev, const ScopeLevel& curr) noexcept {
    switch (kind) {
    case ipc::TriggerKind::none:
        return false;
    case ipc::TriggerKind::rising_edge:
        if (!had_prev || ((prev.x | prev.z | curr.x | curr.z) & mask) != 0u) return false;
        return (prev.bits & mask) == 0u && (curr.bits & mask) == mask;
    case ipc::TriggerKind::falling_edge:
        if (!had_prev || ((prev.x | prev.z | curr.x | curr.z) & mask) != 0u) return false;
        return (prev.bits & mask) == mask && (curr.bits & mask) == 0u;
    case ipc::TriggerKind::any_edge:
        if (!had_prev) return false;
        return (((prev.bits ^ curr.bits) | (prev.x ^ curr.x) | (prev.z ^ curr.z)) & mask) != 0u;
    case ipc::TriggerKind::value_eq:
        return ((curr.x | curr.z) & mask) == 0u && (curr.bits & mask) == (expected & mask);
    case ipc::TriggerKind::has_unknown_x:
        return (curr.x & mask) != 0u;
    case ipc::TriggerKind::has_high_z:
        return (curr.z & mask) != 0u;
    }
    return false;
}

// The worker's trigger qualifier (Analyzer::evaluate_trigger): the qualifier net must have a
// value, equal the expected bits under the mask, and carry no X / Z there. A trigger whose
// qualifier fails never reports a hit, whatever its primary condition does.
inline constexpr bool scope_qualifier_pass(bool enabled, uint64_t qual_mask, uint64_t qual_expected, bool valid,
                                           const ScopeLevel& qual) noexcept {
    if (!enabled) {
        return true;
    }
    if (!valid) {
        return false;
    }
    return (qual.bits & qual_mask) == (qual_expected & qual_mask) && (qual.x & qual_mask) == 0u &&
           (qual.z & qual_mask) == 0u;
}

// Fraction (0..1) of a view [start, end] that lies before `ps`; used to clip drawing at an exact
// instant (first retained sample / "now") instead of at pyramid-column granularity.
inline double view_fraction_at(uint64_t ps, uint64_t view_start_ps, uint64_t view_end_ps) noexcept {
    if (view_end_ps <= view_start_ps || ps <= view_start_ps) {
        return 0.0;
    }
    if (ps >= view_end_ps) {
        return 1.0;
    }
    return static_cast<double>(ps - view_start_ps) / static_cast<double>(view_end_ps - view_start_ps);
}

// A retained trigger lies inside the history the Scope still holds.
inline constexpr bool trigger_retained(uint64_t trigger_ps, uint64_t earliest_event_ps) noexcept {
    return trigger_ps >= earliest_event_ps;
}

// ---- Unavailable history (hatched, never an invented level) ----
//
// bench/waveform.hpp back-fills a net's first sample to the left edge (older consumers rely on
// it), so the Scope computes separately which columns lie before the net's first retained
// sample. The masks are column-aligned with build_channel_waveform() / build_waveform_pyramid().

inline std::optional<uint64_t> first_sample_ps(std::span<const ipc::EventSlot> events, uint32_t net_id) noexcept {
    std::optional<uint64_t> first;
    for (const auto& ev : events) {
        if (ev.net_id == net_id && (!first.has_value() || ev.time_ps < *first)) {
            first = ev.time_ps;
        }
    }
    return first;
}

// 1 = the column ends before the first sample (unknown history), 0 = available.
inline std::vector<uint8_t> waveform_unavailable_columns(std::optional<uint64_t> first, uint64_t view_start_ps,
                                                         uint64_t view_end_ps, uint32_t width_px) {
    std::vector<uint8_t> out(width_px, 0u);
    if (width_px == 0u) {
        return out;
    }
    if (view_end_ps <= view_start_ps) {
        view_end_ps = view_start_ps + 1u;
    }
    const uint64_t total_span = view_end_ps - view_start_ps;
    __extension__ typedef unsigned __int128 u128;
    for (uint32_t col = 0; col < width_px; ++col) {
        const uint64_t col_end = view_start_ps + static_cast<uint64_t>((static_cast<u128>(col + 1u) * total_span) / width_px);
        const bool last = col + 1u == width_px;
        out[col] = (!first.has_value() || (last ? *first > col_end : *first >= col_end)) ? 1u : 0u;
    }
    return out;
}

// One pyramid level up: pairs merge (unavailable only if both halves are), an odd tail is kept.
inline std::vector<uint8_t> merge_unavailable_columns(const std::vector<uint8_t>& prev) {
    std::vector<uint8_t> next;
    next.reserve((prev.size() + 1u) / 2u);
    for (std::size_t i = 0; i < prev.size(); i += 2u) {
        next.push_back(i + 1u < prev.size() ? static_cast<uint8_t>(prev[i] & prev[i + 1u]) : prev[i]);
    }
    return next;
}

} // namespace vzlab::bench::d3d
