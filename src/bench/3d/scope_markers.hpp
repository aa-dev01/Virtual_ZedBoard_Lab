#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

struct InputMarker {
    uint64_t time_ps{0u};
    std::string label{};
    uint32_t source_net{0u};
};

inline constexpr std::size_t kInputMarkerCap = 32u;
inline constexpr uint64_t kMarkerPlCyclePs = 10'000ULL;

void push_input_marker(std::deque<InputMarker>& ring, InputMarker m);
std::string format_effect_delta(uint64_t delta_ps);

template <class Event>
std::optional<uint64_t> first_net_change_at_or_after(
    const std::vector<Event>& events, uint32_t net, uint64_t t0, uint64_t t_limit = UINT64_MAX) {
    bool have_prev = false;
    uint64_t pb = 0u, px = 0u, pz = 0u;
    for (const Event& ev : events) {
        if (ev.net_id != net) continue;
        if (ev.time_ps >= t_limit) break;
        if (ev.time_ps < t0) { have_prev = true; pb = ev.value.bits; px = ev.value.x; pz = ev.value.z; continue; }
        if (!have_prev) return std::nullopt;
        if (ev.value.bits != pb || ev.value.x != px || ev.value.z != pz) return ev.time_ps;
    }
    return std::nullopt;
}

} // namespace vzlab::bench::d3d
