#include "app.hpp"

#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/vga_test_pattern.hpp"

#include <algorithm>
#include <cstddef>
#include <map>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;

void Bench3dApp::seed_demo_waveform() {
    demo_events_.clear();
    demo_capture_end_ps_.reset();
    demo_spi_last_levels_.reset();
    demo_spi_last_raw_.reset();
    uint64_t t = 0ULL;
    uint64_t seq = 1ULL;

    auto push_ev = [&](uint64_t time_ps, uint32_t net_id, uint8_t width, uint64_t bits, uint64_t x_m = 0ULL, uint64_t z_m = 0ULL) {
        EventSlot ev{};
        ev.time_ps = time_ps;
        ev.sequence = seq++;
        ev.net_id = net_id;
        ev.value.width = width;
        ev.value.bits = bits;
        ev.value.x = x_m;
        ev.value.z = z_m;
        demo_events_.push_back(ev);
    };

    auto push_pmod_ev = [&](uint64_t time_ps, std::size_t idx, uint8_t base_level) {
        ipc::PmodPinVisual pv{};
        pv.level = base_level;
        if (demo_pmod_faults_[idx] != ipc::PmodPinFault::kNone) {
            apply_pmod_fault_overlay(pv, demo_pmod_faults_[idx]);
        }
        const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
        const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
        const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
        push_ev(time_ps, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), 1u, b, xm, zm);
    };

    const uint8_t final_sw = demo_switches_;
    const uint8_t final_ld = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);

    // Initial bus, SPI, I2C & Pmod JA..JD states at t = 0
    push_ev(0ULL, 16u, 8u, 0x00u);
    push_ev(0ULL, 18u, 8u, 0x00u);
    push_ev(0ULL, 22u, 1u, 1u);
    push_ev(0ULL, 23u, 1u, 0u);
    push_ev(0ULL, 10u, 1u, 1u);
    push_ev(0ULL, 11u, 1u, 1u);
    for (std::size_t b = 0u; b < 8u; ++b) {
        push_pmod_ev(0ULL, b, ipc::PmodPinLevel::kLow);
    }
    push_pmod_ev(0ULL, 8u, ipc::PmodPinLevel::kHigh);  // JB1 SPI_CS_N
    push_pmod_ev(0ULL, 9u, ipc::PmodPinLevel::kLow);   // JB2 SPI_MOSI
    push_pmod_ev(0ULL, 10u, ipc::PmodPinLevel::kLow);  // JB3 SPI_MISO
    push_pmod_ev(0ULL, 11u, ipc::PmodPinLevel::kLow);  // JB4 SPI_SCLK
    for (std::size_t b = 0u; b < 4u; ++b) {
        push_pmod_ev(0ULL, 12u + b, ipc::PmodPinLevel::kLow);
    }
    push_pmod_ev(0ULL, 16u, ipc::PmodPinLevel::kHigh); // JC1 I2C_SCL
    push_pmod_ev(0ULL, 17u, ipc::PmodPinLevel::kHigh); // JC2 I2C_SDA
    for (std::size_t i = 18u; i < 32u; ++i) {
        push_pmod_ev(0ULL, i, ipc::PmodPinLevel::kZ);
    }

    // The demo clock is the real 100 MHz FCLK0 (10 ns period), synthesized analytically by the
    // Scope (scope_truth.hpp) so the waveform always agrees with the cycle counter.
    for (int i = 0; i < 64; ++i) {

        if (i == 12) {
            push_ev(t, 16u, 8u, 0x3Cu);
            push_ev(t, 18u, 8u, 0x3Cu);
            for (std::size_t b = 0u; b < 8u; ++b) {
                push_pmod_ev(t, b, ((0x3Cu >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
        } else if (i == 28) {
            push_ev(t, 16u, 8u, 0x5Au);
            push_ev(t, 18u, 8u, 0x5Au);
            for (std::size_t b = 0u; b < 8u; ++b) {
                push_pmod_ev(t, b, ((0x5Au >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
        } else if (i == 44) {
            push_ev(t, 16u, 8u, final_sw);
            push_ev(t, 18u, 8u, final_ld);
            for (std::size_t b = 0u; b < 8u; ++b) {
                push_pmod_ev(t, b, ((final_ld >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
        }

        if (i % 4 == 0) {
            const uint64_t sclk = static_cast<uint64_t>((i / 4) & 1);
            push_ev(t, 21u, 1u, sclk);
            push_pmod_ev(t, 11u, sclk ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
        }
        if (i == 4 || i == 60) {
            const uint64_t cs_n = (i == 4) ? 0u : 1u;
            push_ev(t, 22u, 1u, cs_n);
            push_pmod_ev(t, 8u, cs_n ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
        }
        if (i >= 4 && i < 60 && (i % 8 == 0)) {
            const uint64_t mosi = static_cast<uint64_t>((0xA5u >> ((i / 8) & 7)) & 1u);
            push_ev(t, 23u, 1u, mosi);
            push_pmod_ev(t, 9u, mosi ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
        }
        t += 1'000'000ULL;
    }
    demo_time_ps_ = t;
    const auto end_pins = synthesize_demo_pmod_pins();
    demo_spi_last_levels_.emplace();
    for (std::size_t k = 0u; k < 4u; ++k) {
        const std::size_t idx = 8u + k;
        const auto& pv = end_pins[idx];
        (*demo_spi_last_levels_)[k] = pv.level;
        const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
        const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
        const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
        push_ev(demo_time_ps_, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), 1u, b, xm, zm);
    }
    // Raw SPI source nets are recorded fault-free at the same timestamp as
    // their JB pin aliases; pin faults only affect the aliases.
    const auto end_raw = synthesize_demo_pmod_pins(false);
    demo_spi_last_raw_.emplace();
    for (std::size_t k = 0u; k < 4u; ++k) {
        const uint8_t level = end_raw[8u + k].level;
        (*demo_spi_last_raw_)[k] = level;
        if (kDemoSpiRawNets[k] != 0u) {
            push_ev(demo_time_ps_, kDemoSpiRawNets[k], 1u, (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL);
        }
    }
    view_start_ps_ = 0ULL;
    view_end_ps_ = std::max<uint64_t>(t, 64'000'000ULL);
    base_span_ps_ = view_end_ps_ - view_start_ps_;
}

// Drops the oldest `drop_count` demo events while preserving each channel's
// effective value at the new history boundary: any channel that would lose
// all samples at or before the boundary (e.g. a signal held since its seeded
// t=0 event) gets one baseline event re-inserted at the boundary timestamp.
// Baselines keep their original (smaller) sequence numbers, so ordering by
// (time, sequence) stays valid and back().sequence stays monotonic.
void Bench3dApp::trim_demo_history(std::size_t drop_count) {
    if (drop_count == 0u || demo_events_.empty()) {
        return;
    }
    if (drop_count >= demo_events_.size()) {
        demo_events_.clear();
        return;
    }
    const auto split = demo_events_.begin() + static_cast<std::ptrdiff_t>(drop_count);
    const uint64_t boundary_ps = split->time_ps;

    std::map<uint32_t, EventSlot> last_dropped;
    for (auto it = demo_events_.begin(); it != split; ++it) {
        last_dropped[it->net_id] = *it;
    }
    for (auto it = split; it != demo_events_.end() && !last_dropped.empty(); ++it) {
        if (it->time_ps > boundary_ps) {
            break;
        }
        last_dropped.erase(it->net_id);
    }

    std::vector<EventSlot> baselines;
    baselines.reserve(last_dropped.size());
    for (auto& [net_id, ev] : last_dropped) {
        (void)net_id;
        ev.time_ps = boundary_ps;
        baselines.push_back(ev);
    }
    std::sort(baselines.begin(), baselines.end(), [](const EventSlot& a, const EventSlot& b) {
        return a.sequence < b.sequence;
    });

    demo_events_.erase(demo_events_.begin(), split);
    demo_events_.insert(demo_events_.begin(), baselines.begin(), baselines.end());
}

void Bench3dApp::append_demo_event_at(uint64_t t_ps, uint32_t net_id, uint64_t bits, uint64_t x_m, uint64_t z_m) {
    if (analyzer_paused_) {
        return;
    }
    // A completed / stopped acquisition retains nothing newer than its end (the Demo board
    // itself keeps running); same-instant events of the final transition still belong to it.
    if (demo_capture_end_ps_.has_value() && t_ps > *demo_capture_end_ps_) {
        return;
    }
    EventSlot ev{};
    ev.time_ps = t_ps;
    ev.sequence = demo_events_.empty() ? 1ULL : (demo_events_.back().sequence + 1ULL);
    ev.net_id = net_id;
    ev.value.width = (net_id == 16u || net_id == 18u || net_id == 17u) ? 8u : 1u;
    ev.value.bits = bits;
    ev.value.x = x_m;
    ev.value.z = z_m;
    demo_check_trigger(ev);
    demo_events_.push_back(ev);
    if (demo_events_.size() > 4096u) {
        trim_demo_history(512u);
    }
    if (t_ps > view_end_ps_) {
        view_end_ps_ = t_ps + 2'000'000ULL;
    }
}

void Bench3dApp::demo_end_acquisition(uint64_t end_ps) {
    if (!demo_capture_end_ps_.has_value()) {
        demo_capture_end_ps_ = end_ps;
        external_dirty_ = true;
    }
}

// A new capture re-opens acquisition; the inputs changed while it was closed are re-sampled so
// the waveform never carries a stale level across the closed interval.
void Bench3dApp::demo_begin_acquisition() {
    if (demo_capture_end_ps_.has_value()) {
        demo_capture_end_ps_.reset();
        record_demo_baseline();
    }
}

// The trigger qualifier at the observation instant: the incoming event's own net wins, the
// analytic clock is evaluated analytically, every other net uses its latest retained value.
bool Bench3dApp::demo_qualifier_passes(const TriggerConfig& cfg, uint64_t at_ps, const EventSlot* incoming) const {
    if (!cfg.qual_enabled) {
        return true;
    }
    bench::d3d::ScopeLevel q{};
    bool valid = false;
    if (incoming != nullptr && incoming->net_id == cfg.qual_net_id) {
        q = {incoming->value.bits, incoming->value.x, incoming->value.z};
        valid = true;
    } else if (cfg.qual_net_id == bench::d3d::kLaneNetClk) {
        q.bits = bench::d3d::demo_clock_level(at_ps) ? 1ULL : 0ULL;
        valid = true;
    } else {
        for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it) {
            if (it->net_id == cfg.qual_net_id && it->time_ps <= at_ps) {
                q = {it->value.bits, it->value.x, it->value.z};
                valid = true;
                break;
            }
        }
    }
    return bench::d3d::scope_qualifier_pass(true, cfg.qual_mask, cfg.qual_expected, valid, q);
}

// The Demo clk is analytic (never stored as events), so a clk trigger fires once Demo time
// reaches the first matching edge after arming whose qualifier (if any) holds.
void Bench3dApp::demo_poll_clock_trigger() {
    if (!demo_armed_) {
        return;
    }
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.net_id != bench::d3d::kLaneNetClk) {
        return;
    }
    constexpr uint64_t half = bench::d3d::kStudioCyclePs / 2u;
    uint64_t after = demo_arm_time_ps_;
    for (unsigned guard = 0u; guard < 64u; ++guard) {
        const std::optional<uint64_t> hit = bench::d3d::demo_clock_next_edge(cfg.kind, after, cfg.expected);
        if (!hit.has_value() || *hit > demo_time_ps_) {
            return; // not reached yet
        }
        if (demo_qualifier_passes(cfg, *hit, nullptr)) {
            demo_armed_ = false;
            demo_trigger_ps_ = *hit;
            frozen_trigger_ps_ = *hit;
            // Events already appended past the hit must not draw beyond the frozen "now".
            const uint64_t hit_ps = *hit;
            std::erase_if(demo_events_, [hit_ps](const EventSlot& e) { return e.time_ps > hit_ps; });
            demo_end_acquisition(*hit);
            external_dirty_ = true;
            return;
        }
        // Qualifier false at this candidate: it can only change at a qualifier-net event (or at
        // a clock half period when the qualifier is the clock), so resume just before that.
        uint64_t resume = std::max(*hit, after);
        if (cfg.qual_net_id == bench::d3d::kLaneNetClk) {
            resume = std::max(resume, (*hit / half + 1u) * half - 1u);
        } else {
            std::optional<uint64_t> next_change;
            for (const auto& ev : demo_events_) {
                if (ev.net_id == cfg.qual_net_id && ev.time_ps > *hit) {
                    next_change = ev.time_ps;
                    break;
                }
            }
            if (!next_change.has_value()) {
                return; // qualifier holds its failing level: no hit until it changes
            }
            resume = std::max(resume, *next_change - 1u);
        }
        after = resume;
    }
}

void Bench3dApp::demo_check_trigger(const EventSlot& ev) {
    if (!demo_armed_ || ev.time_ps <= demo_arm_time_ps_) {
        return;
    }
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.kind == TriggerKind::none || ev.net_id != cfg.net_id) {
        return;
    }
    bench::d3d::ScopeLevel prev{};
    bool had_prev = false;
    for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it) {
        if (it->net_id == ev.net_id) {
            prev = {it->value.bits, it->value.x, it->value.z};
            had_prev = true;
            break;
        }
    }
    const bench::d3d::ScopeLevel curr{ev.value.bits, ev.value.x, ev.value.z};
    if (bench::d3d::scope_trigger_hit(cfg.kind, cfg.mask, cfg.expected, prev, had_prev, curr) &&
        demo_qualifier_passes(cfg, ev.time_ps, &ev)) {
        demo_armed_ = false;
        demo_trigger_ps_ = ev.time_ps;
        frozen_trigger_ps_ = ev.time_ps;
        demo_end_acquisition(ev.time_ps);
        external_dirty_ = true;
    }
}

void Bench3dApp::emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t idx_begin, std::size_t idx_end) {
    if (analyzer_paused_) {
        return;
    }
    const auto pins = synthesize_demo_pmod_pins();
    const std::size_t end_clamped = std::min<std::size_t>(idx_end, pins.size());
    for (std::size_t i = idx_begin; i < end_clamped; ++i) {
        const auto& pv = pins[i];
        const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
        const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
        const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
        append_demo_event_at(t_ps, ipc::kPmodBaseNetId + static_cast<uint32_t>(i), b, xm, zm);
        if (demo_spi_last_levels_.has_value() && i >= 8u && i < 12u) {
            (*demo_spi_last_levels_)[i - 8u] = pv.level;
        }
    }
}

// Records the fault-free SPI source nets (CS_N/MOSI/SCLK) that back the JB1..JB4
// pin aliases. Pin faults never apply to these raw nets.
void Bench3dApp::emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force) {
    if (analyzer_paused_) {
        return;
    }
    const auto raw = synthesize_demo_pmod_pins(false);
    for (std::size_t k = 0u; k < 4u; ++k) {
        const uint8_t level = raw[8u + k].level;
        if (kDemoSpiRawNets[k] != 0u &&
            (force || !demo_spi_last_raw_.has_value() || (*demo_spi_last_raw_)[k] != level)) {
            append_demo_event_at(t_ps, kDemoSpiRawNets[k], (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL);
        }
    }
    if (!demo_spi_last_raw_.has_value()) {
        demo_spi_last_raw_.emplace();
    }
    for (std::size_t k = 0u; k < 4u; ++k) {
        (*demo_spi_last_raw_)[k] = raw[8u + k].level;
    }
}

// Samples sw/btn/led, all 32 Pmod pins and the raw SPI source nets at a fresh timestamp.
// Used when demo inputs change outside the toggle/press paths (analyzer resume after a
// freeze, workspace preset load): history recorded earlier is left untouched. A no-op
// while Freeze is active; resume records the baseline instead.
void Bench3dApp::record_demo_baseline() {
    if (!opts_.demo_mode || analyzer_paused_) {
        return;
    }
    demo_time_ps_ += 500'000ULL;
    const uint64_t t_ps = demo_time_ps_;
    append_demo_event_at(t_ps, 16u, demo_switches_);
    append_demo_event_at(t_ps, 17u, demo_buttons_);
    append_demo_event_at(t_ps, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
    emit_demo_pmod_pin_events_at(t_ps, 0u, ipc::kPmodPinCount);
    emit_demo_spi_raw_sources_at(t_ps, true);
    external_dirty_ = true;
}

void Bench3dApp::set_analyzer_paused(bool paused) {
    if (analyzer_paused_ == paused) {
        return;
    }
    analyzer_paused_ = paused;
    external_dirty_ = true;
    if (!paused) {
        record_demo_baseline();
    }
}

void Bench3dApp::emit_demo_spi_pmod_events() {
    if (analyzer_paused_) {
        return;
    }
    emit_demo_spi_raw_sources_at(demo_time_ps_, false);
    const auto pins = synthesize_demo_pmod_pins();
    for (std::size_t k = 0u; k < 4u; ++k) {
        const std::size_t idx = 8u + k;
        const uint8_t level = pins[idx].level;
        if (demo_spi_last_levels_.has_value() && (*demo_spi_last_levels_)[k] == level) {
            continue;
        }
        const uint64_t b = (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
        const uint64_t xm = (level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
        const uint64_t zm = (level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
        append_demo_event_at(demo_time_ps_, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), b, xm, zm);
    }
    if (!demo_spi_last_levels_.has_value()) {
        demo_spi_last_levels_.emplace();
    }
    for (std::size_t k = 0u; k < 4u; ++k) {
        (*demo_spi_last_levels_)[k] = pins[8u + k].level;
    }
}

void Bench3dApp::fill_demo_vga_smpte(uint64_t demo_t_ps) {
    constexpr uint32_t kDemoW = 640u;
    constexpr uint32_t kDemoH = 480u;
    constexpr uint32_t kBoxSize = 32u;
    const std::size_t total_px = static_cast<std::size_t>(kDemoW) * kDemoH;
    if (vga_.rgb444.size() < total_px) {
        vga_.rgb444.assign(ipc::kVgaMaxPixels, 0u);
    }
    if (vga_.rgba.size() < total_px * 4u) {
        vga_.rgba.assign(std::size_t{ipc::kVgaMaxPixels} * 4u, 0u);
    }

    vzlab::bench::vga::fill_smpte(kDemoW, kDemoH, vga_.rgb444.data());

    uint32_t box_x = 304u;
    uint32_t box_y = 224u;
    if (!opts_.deterministic) {
        auto tri_wave = [](uint64_t pos, uint32_t span) -> uint32_t {
            const uint64_t period = 2ULL * span;
            const uint64_t phase = pos % period;
            return static_cast<uint32_t>(phase <= span ? phase : (period - phase));
        };
        const uint32_t max_x = kDemoW - kBoxSize;
        const uint32_t max_y = kDemoH - kBoxSize;
        box_x = tri_wave(304ULL + demo_t_ps / 5'000'000ULL, max_x);
        box_y = tri_wave(224ULL + demo_t_ps / 7'000'000ULL, max_y);
    }
    for (uint32_t dy = 0u; dy < kBoxSize; ++dy) {
        for (uint32_t dx = 0u; dx < kBoxSize; ++dx) {
            vga_.rgb444[static_cast<std::size_t>(box_y + dy) * kDemoW + (box_x + dx)] = 0xFFFu;
        }
    }

    ipc::vga_rgb444_to_rgba8(vga_.rgb444.data(), total_px, vga_.rgba.data());

    ++vga_.demo_frame_seq;
    ipc::VgaFrameInfo info{};
    info.epoch = vga_.demo_frame_seq;
    info.frame_seq = vga_.demo_frame_seq;
    info.sim_time_ps = demo_t_ps;
    info.width = kDemoW;
    info.height = kDemoH;
    info.rows_valid = kDemoH;
    info.flags = ipc::kVgaFrameComplete | ipc::kVgaFrameStandardTiming;
    if (const ipc::VgaModeSpec* mode = ipc::find_vga_mode(1u)) {
        info.width = mode->h_act;
        info.height = mode->v_act;
        info.rows_valid = mode->v_act;
        info.h_total_px = mode->h_total();
        info.v_total_lines = mode->v_total();
        info.h_sync_px = mode->h_sync;
        info.v_sync_lines = mode->v_sync;
        info.h_back_px = mode->h_bp;
        info.v_back_lines = mode->v_bp;
        info.line_clocks = mode->h_total() * 4u;
        info.cpp_q8 = 4u << 8u;
        info.timing_id = mode->id;
    }
    info.signal = static_cast<uint32_t>(ipc::VgaSignal::Locked);

    vga_.info = info;
    vga_.source = static_cast<uint32_t>(ipc::VgaSource::Live);
    vga_.signal = static_cast<uint32_t>(ipc::VgaSignal::Locked);
    vga_.has_frame = true;
    vga_.tex_dirty = true;
}

} // namespace vzlab::bench3d_app
