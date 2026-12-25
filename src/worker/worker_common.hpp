#pragma once

#include "common/logic.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"
#include "sim/pmod_mux.hpp"
#include "trace/analyzer.hpp"
#include "worker/pmod_card_runtime.hpp"
#include "worker/pmod_visual_bridge.hpp"
#include "worker/vga_capture.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>

namespace vzlab::worker {

inline constexpr uint16_t kStaticBoardLedMask =
    static_cast<uint16_t>((1u << ipc::kBoardLedPower) | (1u << ipc::kBoardLedDone));
inline constexpr uint64_t kPublishIntervalNs = 16'666'667ULL;    // ~60 Hz
inline constexpr uint64_t kFastVisiblePublishNs = 8'333'333ULL;  // ~120 Hz visible-change cap
inline constexpr uint64_t kSlowChunkPs = 320'000ULL;             // 320 ns (32 cycles @ 100 MHz)

inline Logic apply_fault_logic(Logic v, ipc::FaultKind kind, uint64_t bit_mask, uint64_t width_mask) noexcept {
    if (kind == ipc::FaultKind::none) {
        return v;
    }
    const uint64_t mask = bit_mask & width_mask;
    switch (kind) {
    case ipc::FaultKind::stuck_0:
        v.bits &= ~mask; v.x &= ~mask; v.z &= ~mask; break;
    case ipc::FaultKind::stuck_1:
        v.bits |= mask; v.x &= ~mask; v.z &= ~mask; break;
    case ipc::FaultKind::force_x:
        v.bits &= ~mask; v.z &= ~mask; v.x |= mask; break;
    case ipc::FaultKind::open_z:
        v.bits &= ~mask; v.x &= ~mask; v.z |= mask; break;
    case ipc::FaultKind::invert:
        v.bits ^= (~(v.x | v.z) & mask); break;
    default: break;
    }
    return v;
}

inline uint16_t current_led_fault_mask(const trace::Analyzer& analyzer, uint32_t led_net_id = 18u) noexcept {
    return (analyzer.net_fault_kind(led_net_id) != ipc::FaultKind::none)
        ? static_cast<uint16_t>(analyzer.net_fault_mask(led_net_id) & 0xFFu)
        : static_cast<uint16_t>(0u);
}

// Shared PWM duty tracker used by both PL and ARM LED observers.
// Guarantees consistent update_after_fault() semantics (resetting pre-fault accumulation)
// and zero-alloc consume_window() duty computation.
class LedPwmTracker {
public:
    void sync_to(uint64_t time_ps, uint16_t initial_mask) noexcept {
        acc_.reset();
        held_since_ps_ = time_ps;
        held_mask_ = initial_mask;
        last_published_mask_ = initial_mask;
        has_last_duty_.fill(false);
        in_batch_ = false;
    }

    void on_edge(uint64_t time_ps, uint16_t next_mask) noexcept {
        if (in_batch_ || next_mask == held_mask_) {
            return;
        }
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        held_mask_ = next_mask;
    }

    void begin_batch(uint64_t time_ps) noexcept {
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        in_batch_ = true;
    }

    void commit_batch(uint64_t end_time_ps,
                      uint64_t cycles_run,
                      uint64_t cycle_ps,
                      const uint64_t (&led_high_cycles)[8],
                      uint16_t final_mask) noexcept {
        in_batch_ = false;
        if (cycles_run > 0u && cycle_ps > 0u) {
            const uint64_t dt_ps = cycles_run * cycle_ps;
            std::array<uint64_t, ipc::kBoardLedCount> high_ps{};
            for (uint32_t ch = 0u; ch < 8u; ++ch) {
                const uint64_t hi = led_high_cycles[ch] > cycles_run ? cycles_run : led_high_cycles[ch];
                high_ps[ch] = hi * cycle_ps;
            }
            for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch) {
                if (((kStaticBoardLedMask >> ch) & 1u) != 0u) {
                    high_ps[ch] = dt_ps;
                }
            }
            acc_.accumulate_bulk(dt_ps, high_ps);
        }
        held_since_ps_ = end_time_ps;
        held_mask_ = final_mask;
    }

    void cancel_batch() noexcept { in_batch_ = false; }
    bool in_batch() const noexcept { return in_batch_; }

    void update_after_fault(uint64_t time_ps, uint16_t faulted_led_mask, uint16_t affected_fault_bits = 0u) noexcept {
        acc_.reset();
        held_since_ps_ = time_ps;
        const uint16_t next_mask = static_cast<uint16_t>((faulted_led_mask & 0xFFu) | kStaticBoardLedMask);
        const uint16_t refresh_mask = static_cast<uint16_t>(
            ((next_mask ^ held_mask_) | (next_mask ^ last_published_mask_) | affected_fault_bits) & 0xFFu);
        for (uint32_t ch = 0u; ch < 8u; ++ch) {
            if (((refresh_mask >> ch) & 1u) != 0u) {
                last_duty_q16_[ch] = (((next_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
                has_last_duty_[ch] = true;
            }
        }
        held_mask_ = next_mask;
        last_published_mask_ = next_mask;
    }

    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t time_ps, uint16_t full_active_mask) noexcept {
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        const uint16_t next_gpio_mask = static_cast<uint16_t>((full_active_mask & 0xFFu) | kStaticBoardLedMask);
        std::array<uint16_t, ipc::kBoardLedCount> duty{};
        if (acc_.total_ps() == 0u) {
            for (uint32_t ch = 0u; ch < 8u; ++ch) {
                const bool bit_now = (((next_gpio_mask >> ch) & 1u) != 0u);
                const bool bit_prev = (((last_published_mask_ >> ch) & 1u) != 0u);
                duty[ch] = (has_last_duty_[ch] && bit_now == bit_prev)
                    ? last_duty_q16_[ch]
                    : (bit_now ? 65535u : 0u);
            }
            acc_.reset();
        } else {
            duty = acc_.consume_window_q16(next_gpio_mask);
        }
        for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch) {
            duty[ch] = (((full_active_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
        }
        held_mask_ = next_gpio_mask;
        last_published_mask_ = next_gpio_mask;
        last_duty_q16_ = duty;
        has_last_duty_.fill(true);
        return duty;
    }

private:
    ipc::PwmDutyAccumulator acc_{};
    uint64_t held_since_ps_{0};
    uint16_t held_mask_{kStaticBoardLedMask};
    uint16_t last_published_mask_{kStaticBoardLedMask};
    std::array<uint16_t, ipc::kBoardLedCount> last_duty_q16_{};
    std::array<bool, ipc::kBoardLedCount> has_last_duty_{};
    bool in_batch_{false};
};

// Producer-local cached visual publisher: skips the 1.3 KB SHM atomic readback when unchanged.
struct VisualPublisher {
    ipc::VisualMapping mapping{};
    ipc::BoardVisualState last{};
    bool has_last{false};
    uint32_t generation{0u};

    void map_fd(ipc::Fd& raw_visual, uint32_t visual_gen, const char* log_prefix) {
        generation = visual_gen;
        if (!raw_visual) {
            return;
        }
        std::string err;
        if (!ipc::map_board_visual_fd(raw_visual.value, visual_gen, ipc::kBoardVisualRoleWorker, mapping, err)) {
            std::cerr << log_prefix << "board visual map failed (continuing without visual telemetry): " << err << '\n';
        }
        raw_visual = ipc::Fd{};
    }

    bool active() const noexcept { return mapping.region != nullptr; }

    bool publish(ipc::BoardVisualState& candidate, bool force = false) noexcept {
        if (mapping.region == nullptr) {
            return false;
        }
        candidate.generation = mapping.region->header.generation;
        if (!force && has_last && ipc::visual_payload_equal(last, candidate)) {
            return false;
        }
        const bool written = ipc::publish_board_visual(*mapping.region, candidate, /*force=*/true);
        if (written) {
            last = candidate;
            has_last = true;
        }
        return written;
    }
};

inline void map_vga_fd(ipc::Fd& raw_vga, uint32_t visual_gen, const char* log_prefix, ipc::VgaMapping& out) {
    if (!raw_vga) {
        return;
    }
    std::string err;
    if (!ipc::map_vga_visual_fd(raw_vga.value, visual_gen, false, out, err)) {
        std::cerr << log_prefix << "VGA map failed (continuing without VGA): " << err << '\n';
    }
    raw_vga = ipc::Fd{};
}

inline std::unique_ptr<VgaCapture> create_vga_capture(ipc::VgaMapping& vga_mapping, bool has_vga) {
    std::unique_ptr<VgaCapture> vga;
    if (auto* vga_region = vga_mapping.rw()) {
        if (has_vga) {
            vga = std::make_unique<VgaCapture>(*vga_region, VgaCaptureConfig::from_env());
            ipc::set_vga_source_state(*vga_region, ipc::VgaSource::Live);
        } else {
            ipc::set_vga_source_state(*vga_region, ipc::VgaSource::NoVgaPorts);
        }
    }
    return vga;
}

struct PmodObserverGuard {
    PmodVisualBridge& bridge;
    ~PmodObserverGuard() { bridge.set_pin_change_observer({}); }
};

inline void render_disp1_from_snapshot(
    ipc::OledVisualFrame& frame,
    uint32_t mode,
    const ipc::Snapshot& snapshot,
    const std::array<uint16_t, ipc::kBoardLedCount>& duty_q16,
    uint8_t phy_link_up = 0u,
    uint8_t phy_speed_code = 0u) noexcept {
    ipc::Disp1StatusInput in{};
    in.mode = mode;
    in.state = snapshot.state;
    in.cycles = snapshot.cycles;
    in.switches = static_cast<uint8_t>(snapshot.signals[16].bits & 0xFFu);
    in.leds = static_cast<uint8_t>(snapshot.signals[18].bits & 0xFFu);
    in.buttons = static_cast<uint8_t>(snapshot.signals[17].bits & 0x1Fu);
    in.phy_link_up = phy_link_up;
    in.phy_speed_code = phy_speed_code;
    for (uint32_t i = 0u; i < 8u; ++i) {
        in.led_duty_q16[i] = duty_q16[i];
    }
    ipc::render_worker_disp1_oled(frame, in);
}

inline void handle_pmod_acl_set(
    const ipc::Message& command,
    ipc::Message& ack,
    PmodCardRuntime& pmod_cards,
    const sim::PmodMux& pmod_mux,
    uint64_t sim_time_ps) {
    ipc::PmodAclCommand cmd{};
    if (!ipc::unpack_pmod_acl_set(command, cmd)) {
        ack.status = ipc::Status::invalid;
        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodAclCommand payload");
        return;
    }
    std::string pmod_err;
    if (!pmod_cards.apply_command(cmd, pmod_err)) {
        ack.status = ipc::Status::invalid;
        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", pmod_err.c_str());
    } else {
        pmod_cards.step(pmod_mux, sim_time_ps);
    }
}

inline void handle_pmod_ssd_set(
    const ipc::Message& command,
    ipc::Message& ack,
    PmodCardRuntime& pmod_cards,
    const sim::PmodMux& pmod_mux,
    uint64_t sim_time_ps) {
    ipc::PmodSsdCommand cmd{};
    if (!ipc::unpack_pmod_ssd_set(command, cmd)) {
        ack.status = ipc::Status::invalid;
        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodSsdCommand payload");
        return;
    }
    std::string pmod_err;
    if (!pmod_cards.apply_ssd_command(cmd, pmod_err)) {
        ack.status = ipc::Status::invalid;
        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", pmod_err.c_str());
    } else {
        pmod_cards.step(pmod_mux, sim_time_ps);
    }
}

template <typename SeedExtraFn>
inline void handle_analyzer_control(
    const ipc::Message& command,
    trace::Analyzer& analyzer,
    ipc::Region& region,
    sim::PmodMux& pmod_mux,
    SeedExtraFn&& seed_extra) {
    const auto [subop, ch_mask] = ipc::unpack_analyzer_control(command);
    seed_extra();
    pmod_mux.seed_analyzer(analyzer);
    analyzer.control(subop, ch_mask);
    if (subop == ipc::AnalyzerSubop::clear) {
        ipc::clear_analyzer_events(region);
    }
}

template <typename InjectTargetFn, typename PostCommitFn>
inline void handle_fault_inject(
    const ipc::Message& command,
    ipc::Message& ack,
    trace::Analyzer& analyzer,
    sim::PmodMux& pmod_mux,
    InjectTargetFn&& inject_target,
    PostCommitFn&& post_commit) {
    const auto cfg = ipc::unpack_fault_inject(command);
    const uint16_t prev_led_fault = current_led_fault_mask(analyzer);
    if (is_pmod_canonical_net(cfg.net_id)) {
        if (!pmod_mux.inject_fault(cfg.net_id, cfg.kind, cfg.bit_mask, &analyzer)) {
            ack.status = ipc::Status::invalid;
            return;
        }
    } else {
        if (!inject_target(cfg.net_id, cfg.kind, cfg.bit_mask)) {
            ack.status = ipc::Status::invalid;
            return;
        }
        analyzer.set_fault_state(cfg.net_id, cfg.kind, cfg.bit_mask);
    }
    const uint16_t new_led_fault = current_led_fault_mask(analyzer);
    const uint16_t affected = static_cast<uint16_t>(
        ((prev_led_fault ^ new_led_fault) | (cfg.net_id == 18u ? new_led_fault : 0u)) & 0xFFu);
    post_commit(affected);
}

template <typename ClearTargetFn, typename PostCommitFn>
inline void handle_fault_clear(
    const ipc::Message& command,
    ipc::Message& ack,
    trace::Analyzer& analyzer,
    sim::PmodMux& pmod_mux,
    ClearTargetFn&& clear_target,
    PostCommitFn&& post_commit) {
    const auto net_id = ipc::unpack_fault_clear(command);
    const uint16_t prev_led_fault = current_led_fault_mask(analyzer);
    if (net_id == 0xFFFFFFFFu) {
        (void)clear_target(0xFFFFFFFFu);
        (void)pmod_mux.clear_fault(0xFFFFFFFFu, nullptr);
        analyzer.clear_fault_state(0xFFFFFFFFu);
    } else if (is_pmod_canonical_net(net_id)) {
        if (!pmod_mux.clear_fault(net_id, &analyzer)) {
            ack.status = ipc::Status::invalid;
            return;
        }
    } else {
        if (!clear_target(net_id)) {
            ack.status = ipc::Status::invalid;
            return;
        }
        analyzer.clear_fault_state(net_id);
    }
    const uint16_t new_led_fault = current_led_fault_mask(analyzer);
    const uint16_t affected = static_cast<uint16_t>((prev_led_fault ^ new_led_fault) & 0xFFu);
    post_commit(affected);
}

} // namespace vzlab::worker
