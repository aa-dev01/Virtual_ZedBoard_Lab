#pragma once

// Cause-and-effect scope markers (SDL/ImGui-free so it is unit tested headlessly).
//
// Every switch / button edge the student makes is stamped on the analyzer timeline
// ("en \xE2\x86\x91 (you)"); the first following LED change is measured against it
// ("LD +3 cyc (30 ns)", or "LD 0 ns (comb)" for purely combinational logic).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {

struct InputMarker {
    uint64_t time_ps{0u};
    std::string label{}; // e.g. "SW0 \xE2\x86\x91 (you)" or "en \xE2\x86\x91 (you)"
    uint32_t source_net{0u};
};

inline constexpr std::size_t kInputMarkerCap = 32u;
inline constexpr uint64_t kMarkerPlCyclePs = 10'000ULL;

inline void push_input_marker(std::deque<InputMarker>& ring, InputMarker m) {
    ring.push_back(std::move(m));
    while (ring.size() > kInputMarkerCap) {
        ring.pop_front();
    }
}

// "0 ns (comb)", "+800 ps (comb)" (sub-cycle), "+3 cyc (30 ns)", "+1 cyc (12.5 ns)".
inline std::string format_effect_delta(uint64_t delta_ps) {
    char buf[64];
    if (delta_ps == 0u) {
        return "0 ns (comb)";
    }
    if (delta_ps < kMarkerPlCyclePs) {
        std::snprintf(buf, sizeof(buf), "+%llu ps (comb)", static_cast<unsigned long long>(delta_ps));
        return buf;
    }
    const uint64_t cycles = (delta_ps + kMarkerPlCyclePs / 2u) / kMarkerPlCyclePs;
    if (delta_ps % 1000u == 0u) {
        std::snprintf(buf, sizeof(buf), "+%llu cyc (%llu ns)", static_cast<unsigned long long>(cycles),
                      static_cast<unsigned long long>(delta_ps / 1000u));
    } else {
        std::snprintf(buf, sizeof(buf), "+%llu cyc (%.1f ns)", static_cast<unsigned long long>(cycles),
                      static_cast<double>(delta_ps) / 1000.0);
    }
    return buf;
}

// First value change of `net` at or after t0 (and before t_limit) relative to the value the
// net held just before t0. Events must be time-ordered (analyzer / demo capture order).
// nullopt when the net has no earlier value (nothing to compare) or never changes in range.
template <class Event>
std::optional<uint64_t> first_net_change_at_or_after(
    const std::vector<Event>& events,
    uint32_t net,
    uint64_t t0,
    uint64_t t_limit = UINT64_MAX) {
    bool have_prev = false;
    uint64_t pb = 0u;
    uint64_t px = 0u;
    uint64_t pz = 0u;
    for (const Event& ev : events) {
        if (ev.net_id != net) {
            continue;
        }
        if (ev.time_ps >= t_limit) {
            break;
        }
        if (ev.time_ps < t0) {
            have_prev = true;
            pb = ev.value.bits;
            px = ev.value.x;
            pz = ev.value.z;
            continue;
        }
        if (!have_prev) {
            return std::nullopt;
        }
        if (ev.value.bits != pb || ev.value.x != px || ev.value.z != pz) {
            return ev.time_ps;
        }
    }
    return std::nullopt;
}

} // namespace vzlab::bench::d3d
