#pragma once

#include "ipc/protocol.hpp"

#include <cstdint>

namespace vzlab::bench::d3d {

// Pure decision logic for synchronising the worker analyzer channel mask with
// the Pmod pins probed in the bench3d UI.  Kept header-only so the headless
// tests can exercise it without linking the GUI application.
//
// The cached AnalyzerStatus is only authoritative once it is known to reflect
// every analyzer command that has completed.  status_seq alone cannot tell us
// that: Analyzer::publish_status() also advances status_seq for fault changes
// and event processing, so a status published after enqueue but BEFORE the
// configure is applied would look "newer than the command" while still
// carrying the old mask.  Instead the decision is fenced on command
// completion (see AnalyzerStatusFence): the worker publishes status while it
// applies analyzer_configure/analyzer_control and only then acknowledges the
// command, so any status poll performed after the app observes the
// acknowledgement is guaranteed to see the applied state.
enum class ProbeMaskSyncAction : uint8_t {
    keep_pending, // not decidable yet; leave pending_probe_mask_sync_ set
    clear,        // worker mask already covers every probed channel
    send,         // worker mask is missing probe bits; send a widened configure
};

// Completion fence for the cached analyzer status.
//
//  * on_command_acked(): the app observed the worker's acknowledgement of an
//    analyzer_configure/analyzer_control command.  The cache may predate the
//    command's effect, so it is distrusted until the next poll.
//  * on_status_polled(): the app finished a poll of the shared status slots
//    AFTER that acknowledgement.  Call it for every poll, whether or not it
//    returned a newer status: the poll drains every ready slot, so a poll that
//    finds nothing proves the post-apply status (published before the ack) was
//    already consumed into the cache.  Requiring a *returned* status instead
//    would stall forever when the worker has nothing further to publish.
struct AnalyzerStatusFence {
    bool awaiting_poll{false};

    constexpr void on_command_acked() noexcept { awaiting_poll = true; }
    constexpr void on_status_polled() noexcept { awaiting_poll = false; }
    constexpr void reset() noexcept { awaiting_poll = false; }
};

struct ProbeMaskSyncInput {
    uint64_t required_mask{};     // channel bits for all probed Pmod nets
    uint64_t status_seq{};        // status_seq of the cached analyzer status (0 = none yet)
    uint64_t active_mask{};       // cached status active_config.channel_mask
    bool command_pending{false};  // an analyzer command is still queued/in flight
    bool awaiting_status_poll{false}; // AnalyzerStatusFence::awaiting_poll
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
    // A command completed since the cache was last refreshed: the cached mask
    // may predate it, so it must not be used to clear nor to re-send.
    if (in.awaiting_status_poll) {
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
