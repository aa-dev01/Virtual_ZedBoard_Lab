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

inline constexpr uint16_t kStaticBoardLedMask = static_cast<uint16_t>((1u << ipc::kBoardLedPower) | (1u << ipc::kBoardLedDone));
inline constexpr uint64_t kPublishIntervalNs = 16'666'667ULL, kFastVisiblePublishNs = 8'333'333ULL, kSlowChunkPs = 320'000ULL;

inline Logic apply_fault_logic(Logic v, ipc::FaultKind kind, uint64_t bit_mask, uint64_t width_mask) noexcept {
    if (kind == ipc::FaultKind::none) return v;
    const uint64_t m = bit_mask & width_mask;
    switch (kind) {
    case ipc::FaultKind::stuck_0: v.bits &= ~m; v.x &= ~m; v.z &= ~m; break;
    case ipc::FaultKind::stuck_1: v.bits |= m; v.x &= ~m; v.z &= ~m; break;
    case ipc::FaultKind::force_x: v.bits &= ~m; v.z &= ~m; v.x |= m; break;
    case ipc::FaultKind::open_z:  v.bits &= ~m; v.x &= ~m; v.z |= m; break;
    case ipc::FaultKind::invert:  v.bits ^= (~(v.x | v.z) & m); break;
    default: break;
    }
    return v;
}

inline uint16_t current_led_fault_mask(const trace::Analyzer& a, uint32_t led_net_id = 18u) noexcept {
    return a.net_fault_kind(led_net_id) != ipc::FaultKind::none ? static_cast<uint16_t>(a.net_fault_mask(led_net_id) & 0xFFu) : 0u;
}

class LedPwmTracker {
public:
    void sync_to(uint64_t time_ps, uint16_t initial_mask) noexcept {
        acc_.reset(); held_since_ps_ = time_ps; held_mask_ = last_published_mask_ = initial_mask;
        has_last_duty_.fill(false); in_batch_ = false;
    }
    void on_edge(uint64_t time_ps, uint16_t next_mask) noexcept {
        if (in_batch_ || next_mask == held_mask_) return;
        if (time_ps > held_since_ps_) { acc_.accumulate(time_ps - held_since_ps_, held_mask_); held_since_ps_ = time_ps; }
        held_mask_ = next_mask;
    }
    void begin_batch(uint64_t time_ps) noexcept {
        if (time_ps > held_since_ps_) { acc_.accumulate(time_ps - held_since_ps_, held_mask_); held_since_ps_ = time_ps; }
        in_batch_ = true;
    }
    void commit_batch(uint64_t end_time_ps, uint64_t cycles_run, uint64_t cycle_ps,
                      const uint64_t (&led_high_cycles)[8], uint16_t final_mask) noexcept {
        in_batch_ = false;
        if (cycles_run && cycle_ps) {
            const uint64_t dt_ps = cycles_run * cycle_ps;
            std::array<uint64_t, ipc::kBoardLedCount> high_ps{};
            for (uint32_t ch = 0u; ch < 8u; ++ch) high_ps[ch] = std::min(led_high_cycles[ch], cycles_run) * cycle_ps;
            for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch)
                if ((kStaticBoardLedMask >> ch) & 1u) high_ps[ch] = dt_ps;
            acc_.accumulate_bulk(dt_ps, high_ps);
        }
        held_since_ps_ = end_time_ps; held_mask_ = final_mask;
    }
    void cancel_batch() noexcept { in_batch_ = false; }
    bool in_batch() const noexcept { return in_batch_; }
    void update_after_fault(uint64_t time_ps, uint16_t faulted_led_mask, uint16_t affected_bits = 0u) noexcept {
        acc_.reset(); held_since_ps_ = time_ps;
        const uint16_t next = static_cast<uint16_t>((faulted_led_mask & 0xFFu) | kStaticBoardLedMask);
        const uint16_t refresh = static_cast<uint16_t>(((next ^ held_mask_) | (next ^ last_published_mask_) | affected_bits) & 0xFFu);
        for (uint32_t ch = 0u; ch < 8u; ++ch) if ((refresh >> ch) & 1u) {
            last_duty_q16_[ch] = ((next >> ch) & 1u) ? 65535u : 0u;
            has_last_duty_[ch] = true;
        }
        held_mask_ = last_published_mask_ = next;
    }
    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t time_ps, uint16_t full_active_mask) noexcept {
        if (time_ps > held_since_ps_) { acc_.accumulate(time_ps - held_since_ps_, held_mask_); held_since_ps_ = time_ps; }
        const uint16_t next_gpio = static_cast<uint16_t>((full_active_mask & 0xFFu) | kStaticBoardLedMask);
        std::array<uint16_t, ipc::kBoardLedCount> duty{};
        if (acc_.total_ps() == 0u) {
            for (uint32_t ch = 0u; ch < 8u; ++ch) {
                const bool now = ((next_gpio >> ch) & 1u) != 0u, prev = ((last_published_mask_ >> ch) & 1u) != 0u;
                duty[ch] = (has_last_duty_[ch] && now == prev) ? last_duty_q16_[ch] : (now ? 65535u : 0u);
            }
            acc_.reset();
        } else duty = acc_.consume_window_q16(next_gpio);
        for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch)
            duty[ch] = ((full_active_mask >> ch) & 1u) ? 65535u : 0u;
        held_mask_ = last_published_mask_ = next_gpio; last_duty_q16_ = duty; has_last_duty_.fill(true);
        return duty;
    }
private:
    ipc::PwmDutyAccumulator acc_{};
    uint64_t held_since_ps_{0};
    uint16_t held_mask_{kStaticBoardLedMask}, last_published_mask_{kStaticBoardLedMask};
    std::array<uint16_t, ipc::kBoardLedCount> last_duty_q16_{};
    std::array<bool, ipc::kBoardLedCount> has_last_duty_{};
    bool in_batch_{false};
};

struct VisualPublisher {
    ipc::VisualMapping mapping{};
    ipc::BoardVisualState last{};
    bool has_last{false};
    uint32_t generation{0u};
    void map_fd(ipc::Fd& raw, uint32_t visual_gen, const char* prefix) {
        generation = visual_gen;
        if (!raw) return;
        std::string err;
        if (!ipc::map_board_visual_fd(raw.value, visual_gen, ipc::kBoardVisualRoleWorker, mapping, err))
            std::cerr << prefix << "board visual map failed (continuing without visual telemetry): " << err << '\n';
        raw = ipc::Fd{};
    }
    bool active() const noexcept { return mapping.region != nullptr; }
    bool publish(ipc::BoardVisualState& cand, bool force = false) noexcept {
        if (!mapping.region) return false;
        cand.generation = mapping.region->header.generation;
        if (!force && has_last && ipc::visual_payload_equal(last, cand)) return false;
        const bool written = ipc::publish_board_visual(*mapping.region, cand, true);
        if (written) { last = cand; has_last = true; }
        return written;
    }
};

inline void map_vga_fd(ipc::Fd& raw, uint32_t visual_gen, const char* prefix, ipc::VgaMapping& out) {
    if (!raw) return;
    std::string err;
    if (!ipc::map_vga_visual_fd(raw.value, visual_gen, false, out, err))
        std::cerr << prefix << "VGA map failed (continuing without VGA): " << err << '\n';
    raw = ipc::Fd{};
}

inline std::unique_ptr<VgaCapture> create_vga_capture(ipc::VgaMapping& vga_mapping, bool has_vga) {
    if (auto* reg = vga_mapping.rw()) {
        if (has_vga) {
            auto vga = std::make_unique<VgaCapture>(*reg, VgaCaptureConfig::from_env());
            ipc::set_vga_source_state(*reg, ipc::VgaSource::Live);
            return vga;
        }
        ipc::set_vga_source_state(*reg, ipc::VgaSource::NoVgaPorts);
    }
    return {};
}

struct PmodObserverGuard {
    PmodVisualBridge& bridge;
    ~PmodObserverGuard() { bridge.set_pin_change_observer({}); }
};

inline void render_disp1_from_snapshot(ipc::OledVisualFrame& frame, uint32_t mode, const ipc::Snapshot& snap,
                                       const std::array<uint16_t, ipc::kBoardLedCount>& duty_q16,
                                       uint8_t phy_link_up = 0u, uint8_t phy_speed_code = 0u) noexcept {
    ipc::Disp1StatusInput in{};
    in.mode = mode; in.state = snap.state; in.cycles = snap.cycles;
    in.switches = static_cast<uint8_t>(snap.signals[16].bits & 0xFFu);
    in.leds = static_cast<uint8_t>(snap.signals[18].bits & 0xFFu);
    in.buttons = static_cast<uint8_t>(snap.signals[17].bits & 0x1Fu);
    in.phy_link_up = phy_link_up; in.phy_speed_code = phy_speed_code;
    for (uint32_t i = 0u; i < 8u; ++i) in.led_duty_q16[i] = duty_q16[i];
    ipc::render_worker_disp1_oled(frame, in);
}

inline void handle_pmod_acl_set(const ipc::Message& cmd_msg, ipc::Message& ack,
                                PmodCardRuntime& cards, const sim::PmodMux& mux, uint64_t sim_time_ps) {
    ipc::PmodAclCommand cmd{};
    if (!ipc::unpack_pmod_acl_set(cmd_msg, cmd)) {
        ack.status = ipc::Status::invalid; std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodAclCommand payload"); return;
    }
    std::string err;
    if (!cards.apply_command(cmd, err)) { ack.status = ipc::Status::invalid; std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", err.c_str()); }
    else cards.step(mux, sim_time_ps);
}

inline void handle_pmod_ssd_set(const ipc::Message& cmd_msg, ipc::Message& ack,
                                PmodCardRuntime& cards, const sim::PmodMux& mux, uint64_t sim_time_ps) {
    ipc::PmodSsdCommand cmd{};
    if (!ipc::unpack_pmod_ssd_set(cmd_msg, cmd)) {
        ack.status = ipc::Status::invalid; std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodSsdCommand payload"); return;
    }
    std::string err;
    if (!cards.apply_ssd_command(cmd, err)) { ack.status = ipc::Status::invalid; std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", err.c_str()); }
    else cards.step(mux, sim_time_ps);
}

template <typename SeedExtraFn>
inline void handle_analyzer_control(const ipc::Message& command, trace::Analyzer& analyzer,
                                    ipc::Region& region, sim::PmodMux& pmod_mux, SeedExtraFn&& seed_extra) {
    const auto [subop, ch_mask] = ipc::unpack_analyzer_control(command);
    seed_extra();
    pmod_mux.seed_analyzer(analyzer);
    analyzer.control(subop, ch_mask);
    if (subop == ipc::AnalyzerSubop::clear) ipc::clear_analyzer_events(region);
}

template <typename InjectTargetFn, typename PostCommitFn>
inline void handle_fault_inject(const ipc::Message& command, ipc::Message& ack, trace::Analyzer& analyzer,
                                sim::PmodMux& pmod_mux, InjectTargetFn&& inject_target, PostCommitFn&& post_commit) {
    const auto cfg = ipc::unpack_fault_inject(command);
    const uint16_t prev = current_led_fault_mask(analyzer);
    if (is_pmod_canonical_net(cfg.net_id)) {
        if (!pmod_mux.inject_fault(cfg.net_id, cfg.kind, cfg.bit_mask, &analyzer)) { ack.status = ipc::Status::invalid; return; }
    } else {
        if (!inject_target(cfg.net_id, cfg.kind, cfg.bit_mask)) { ack.status = ipc::Status::invalid; return; }
        analyzer.set_fault_state(cfg.net_id, cfg.kind, cfg.bit_mask);
    }
    const uint16_t cur = current_led_fault_mask(analyzer);
    post_commit(static_cast<uint16_t>(((prev ^ cur) | (cfg.net_id == 18u ? cur : 0u)) & 0xFFu));
}

template <typename ClearTargetFn, typename PostCommitFn>
inline void handle_fault_clear(const ipc::Message& command, ipc::Message& ack, trace::Analyzer& analyzer,
                               sim::PmodMux& pmod_mux, ClearTargetFn&& clear_target, PostCommitFn&& post_commit) {
    const auto net_id = ipc::unpack_fault_clear(command);
    const uint16_t prev = current_led_fault_mask(analyzer);
    if (net_id == 0xFFFFFFFFu) {
        (void)clear_target(0xFFFFFFFFu); (void)pmod_mux.clear_fault(0xFFFFFFFFu, nullptr); analyzer.clear_fault_state(0xFFFFFFFFu);
    } else if (is_pmod_canonical_net(net_id)) {
        if (!pmod_mux.clear_fault(net_id, &analyzer)) { ack.status = ipc::Status::invalid; return; }
    } else {
        if (!clear_target(net_id)) { ack.status = ipc::Status::invalid; return; }
        analyzer.clear_fault_state(net_id);
    }
    post_commit(static_cast<uint16_t>((prev ^ current_led_fault_mask(analyzer)) & 0xFFu));
}

} // namespace vzlab::worker
