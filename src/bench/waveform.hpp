#pragma once

#include "ipc/protocol.hpp"
#include "trace/decoder.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vzlab::bench {

struct WaveformColumnSummary {
    uint32_t transition_count{};
    uint8_t state_mask{};
    trace::BitState first_state{trace::BitState::x};
    trace::BitState last_state{trace::BitState::x};
    bool contains_trigger{false};
};

struct ChannelWaveformSummary {
    uint32_t net_id{};
    uint64_t view_start_ps{};
    uint64_t view_end_ps{};
    uint32_t width_px{};
    std::vector<WaveformColumnSummary> columns{};
};

inline ChannelWaveformSummary build_channel_waveform(
    std::span<const ipc::EventSlot> events,
    uint32_t net_id,
    uint32_t bit_index,
    uint64_t view_start_ps,
    uint64_t view_end_ps,
    uint32_t width_px,
    std::optional<uint64_t> trigger_time_ps = std::nullopt) {

    ChannelWaveformSummary summary;
    summary.net_id = net_id;
    summary.view_start_ps = view_start_ps;
    summary.view_end_ps = view_end_ps;
    summary.width_px = width_px;

    if (width_px == 0) {
        return summary;
    }
    if (view_end_ps <= view_start_ps) {
        view_end_ps = view_start_ps + 1;
    }

    summary.columns.resize(width_px);

    struct NetEv {
        uint64_t time_ps;
        trace::BitState state;
        bool is_trigger;
    };
    std::vector<NetEv> net_events;
    net_events.reserve(events.size());

    trace::BitState initial_state = trace::BitState::zero;
    bool found_initial = false;

    for (const auto& ev : events) {
        if (ev.net_id == net_id) {
            const auto st = trace::extract_bit_state(ev.value, bit_index);
            const bool trig = (ev.flags & ipc::event_flag_trigger_hit) != 0;
            if (ev.time_ps <= view_start_ps) {
                initial_state = st;
                found_initial = true;
            }
            net_events.push_back({ev.time_ps, st, trig});
        }
    }

    if (!found_initial && !net_events.empty()) {
        initial_state = net_events.front().state;
    }

    const uint64_t total_span = view_end_ps - view_start_ps;
    trace::BitState current_state = initial_state;
    size_t ev_idx = 0;

    while (ev_idx < net_events.size() && net_events[ev_idx].time_ps < view_start_ps) {
        current_state = net_events[ev_idx].state;
        ev_idx++;
    }

    __extension__ typedef unsigned __int128 uint128_t;
    for (uint32_t col = 0; col < width_px; ++col) {
        const uint64_t col_start_time = view_start_ps + static_cast<uint64_t>((static_cast<uint128_t>(col) * total_span) / width_px);
        const uint64_t col_end_time = view_start_ps + static_cast<uint64_t>((static_cast<uint128_t>(col + 1) * total_span) / width_px);

        WaveformColumnSummary cs;
        cs.first_state = current_state;
        cs.state_mask = static_cast<uint8_t>(1u << static_cast<uint8_t>(current_state));

        const bool is_last_col = (col + 1 == width_px);
        if (trigger_time_ps.has_value()) {
            if (*trigger_time_ps >= col_start_time &&
                (is_last_col ? *trigger_time_ps <= col_end_time : *trigger_time_ps < col_end_time)) {
                cs.contains_trigger = true;
            }
        }

        while (ev_idx < net_events.size() &&
               (is_last_col ? net_events[ev_idx].time_ps <= col_end_time : net_events[ev_idx].time_ps < col_end_time)) {
            const auto& ev = net_events[ev_idx];
            if (ev.time_ps >= col_start_time) {
                if (ev.state != current_state) {
                    cs.transition_count++;
                    current_state = ev.state;
                    cs.state_mask |= static_cast<uint8_t>(1u << static_cast<uint8_t>(current_state));
                }
                if (ev.is_trigger) {
                    cs.contains_trigger = true;
                }
            }
            ev_idx++;
        }

        cs.last_state = current_state;
        summary.columns[col] = cs;
    }

    return summary;
}

inline std::vector<ChannelWaveformSummary> build_waveform_pyramid(
    const ChannelWaveformSummary& base,
    size_t levels = 3) {

    std::vector<ChannelWaveformSummary> pyramid;
    if (levels == 0) {
        return pyramid;
    }

    pyramid.reserve(levels);
    pyramid.push_back(base);

    for (size_t lvl = 1; lvl < levels; ++lvl) {
        const auto& prev = pyramid.back();
        if (prev.columns.empty()) {
            break;
        }

        ChannelWaveformSummary next;
        next.net_id = base.net_id;
        next.view_start_ps = base.view_start_ps;
        next.view_end_ps = base.view_end_ps;

        const size_t n_cols = prev.columns.size();
        const size_t next_cols = (n_cols + 1) / 2;
        next.width_px = static_cast<uint32_t>(next_cols);
        next.columns.reserve(next_cols);

        for (size_t i = 0; i < n_cols; i += 2) {
            if (i + 1 < n_cols) {
                const auto& colA = prev.columns[i];
                const auto& colB = prev.columns[i + 1];
                WaveformColumnSummary merged;
                merged.first_state = colA.first_state;
                merged.last_state = colB.last_state;
                merged.transition_count = colA.transition_count + colB.transition_count +
                    (colA.last_state != colB.first_state ? 1 : 0);
                merged.state_mask = colA.state_mask | colB.state_mask;
                merged.contains_trigger = colA.contains_trigger || colB.contains_trigger;
                next.columns.push_back(merged);
            } else {
                next.columns.push_back(prev.columns[i]);
            }
        }

        pyramid.push_back(std::move(next));
    }

    return pyramid;
}

} // namespace vzlab::bench
