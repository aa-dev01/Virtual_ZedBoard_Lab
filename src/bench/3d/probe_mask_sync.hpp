#pragma once

#include "ipc/protocol.hpp"

#include <cstdint>

namespace vzlab::bench::d3d {

enum class ProbeMaskSyncAction : uint8_t { keep_pending, clear, send };

struct AnalyzerStatusFence {
    bool awaiting_poll{false};
    constexpr void on_command_acked() noexcept { awaiting_poll = true; }
    constexpr void on_status_polled() noexcept { awaiting_poll = false; }
    constexpr void reset() noexcept { awaiting_poll = false; }
};

struct ProbeMaskSyncInput {
    uint64_t required_mask{}, status_seq{}, active_mask{};
    bool command_pending{false}, awaiting_status_poll{false}, capturing_or_armed{false};
};

[[nodiscard]] constexpr ProbeMaskSyncAction decide_probe_mask_sync(const ProbeMaskSyncInput& in) noexcept {
    if (in.command_pending || in.status_seq == 0u || in.awaiting_status_poll) return ProbeMaskSyncAction::keep_pending;
    if (in.required_mask == 0ULL || (in.active_mask & in.required_mask) == in.required_mask) return ProbeMaskSyncAction::clear;
    return in.capturing_or_armed ? ProbeMaskSyncAction::keep_pending : ProbeMaskSyncAction::send;
}

[[nodiscard]] inline ipc::TriggerConfig widen_probe_config(ipc::TriggerConfig active, uint64_t required_mask) noexcept {
    active.channel_mask |= required_mask;
    return active;
}

} // namespace vzlab::bench::d3d
