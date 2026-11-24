#pragma once

#include "ipc/protocol.hpp"

#include <cstdint>

namespace vzlab::bench::d3d {

// Pure decision logic for synchronising the worker analyzer channel mask with
// the Pmod pins probed in the bench3d UI.  Kept header-only so the headless
// tests can exercise it without linking the GUI application.
//
// The cached AnalyzerStatus is only authoritative once the worker has
// published a status newer than the one that was current when the latest
// analyzer command was enqueued (the worker publishes a new status_seq after
// every analyzer_configure/analyzer_control it applies).  Without that check a
// command that completes between two status polls leaves a stale mask in the
// cache, which could wrongly clear or re-send the sync.
enum class ProbeMaskSyncAction : uint8_t {
    keep_pending, // not decidable yet; leave pending_probe_mask_sync_ set
    clear,        // worker mask already covers every probed channel
    send,         // worker mask is missing probe bits; send a widened configure
};

struct ProbeMaskSyncInput {
    uint64_t required_mask{};     // channel bits for all probed Pmod nets
    uint64_t status_seq{};        // status_seq of the cached analyzer status (0 = none yet)
    uint64_t active_mask{};       // cached status active_config.channel_mask
    uint64_t cmd_status_seq{};    // status_seq observed when the last analyzer command was enqueued
    bool command_pending{false};  // an analyzer command is still queued/in flight
    bool capturing_or_armed{false};
};

[[nodiscard]] constexpr ProbeMaskSyncAction decide_probe_mask_sync(const ProbeMaskSyncInput& in) noexcept {
    if (in.command_pending) {
        return ProbeMaskSyncAction::keep_pending;
    }
    // No worker status yet: never guess the worker's trigger settings.
    if (in.status_seq == 0u) {
        return ProbeMaskSyncAction::keep_pending;
    }
    // The cache predates the effect of the most recent analyzer command.
    if (in.status_seq <= in.cmd_status_seq) {
        return ProbeMaskSyncAction::keep_pending;
    }
    // A satisfied mask is a no-op regardless of capture state.
    if (in.required_mask == 0ULL || (in.active_mask & in.required_mask) == in.required_mask) {
        return ProbeMaskSyncAction::clear;
    }
    if (in.capturing_or_armed) {
        return ProbeMaskSyncAction::keep_pending;
    }
    return ProbeMaskSyncAction::send;
}

// Automatic probe sync preserves the worker's active trigger settings and only
// widens the channel mask with the required probe bits.
[[nodiscard]] inline ipc::TriggerConfig widen_probe_config(ipc::TriggerConfig active, uint64_t required_mask) noexcept {
    active.channel_mask |= required_mask;
    return active;
}

} // namespace vzlab::bench::d3d
