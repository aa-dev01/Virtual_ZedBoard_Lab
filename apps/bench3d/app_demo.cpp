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
    uint64_t t = 0ULL, seq = 1ULL;

    auto push_ev = [&](uint64_t tp, uint32_t nid, uint8_t w, uint64_t bits, uint64_t xm = 0ULL, uint64_t zm = 0ULL) {
        EventSlot ev{};
        ev.time_ps = tp; ev.sequence = seq++; ev.net_id = nid;
        ev.value.width = w; ev.value.bits = bits; ev.value.x = xm; ev.value.z = zm;
        demo_events_.push_back(ev);
    };
    auto push_pmod = [&](uint64_t tp, std::size_t idx, uint8_t base_lvl) {
        PmodPinVisual pv{}; pv.level = base_lvl;
        if (demo_pmod_faults_[idx] != PmodPinFault::kNone) apply_pmod_fault_overlay(pv, demo_pmod_faults_[idx]);
        push_ev(tp, kPmodBaseNetId + static_cast<uint32_t>(idx), 1u,
                pv.level == PmodPinLevel::kHigh ? 1ULL : 0ULL,
                pv.level == PmodPinLevel::kX ? 1ULL : 0ULL,
                pv.level == PmodPinLevel::kZ ? 1ULL : 0ULL);
    };

    const uint8_t final_sw = demo_switches_;
    const uint8_t final_ld = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);

    push_ev(0ULL, 16u, 8u, 0x00u); push_ev(0ULL, 18u, 8u, 0x00u);
    push_ev(0ULL, 22u, 1u, 1u);    push_ev(0ULL, 23u, 1u, 0u);
    push_ev(0ULL, 10u, 1u, 1u);    push_ev(0ULL, 11u, 1u, 1u);
    for (std::size_t b = 0u; b < 8u; ++b) push_pmod(0ULL, b, PmodPinLevel::kLow);
    push_pmod(0ULL, 8u, PmodPinLevel::kHigh);
    for (std::size_t i = 9u; i < 16u; ++i) push_pmod(0ULL, i, PmodPinLevel::kLow);
    push_pmod(0ULL, 16u, PmodPinLevel::kHigh); push_pmod(0ULL, 17u, PmodPinLevel::kHigh);
    for (std::size_t i = 18u; i < 32u; ++i) push_pmod(0ULL, i, PmodPinLevel::kZ);

    for (int i = 0; i < 64; ++i, t += 1'000'000ULL) {
        if (i == 12 || i == 28 || i == 44) {
            const uint8_t sw = (i == 12) ? 0x3Cu : (i == 28 ? 0x5Au : final_sw);
            const uint8_t ld = (i == 44) ? final_ld : sw;
            push_ev(t, 16u, 8u, sw); push_ev(t, 18u, 8u, ld);
            for (std::size_t b = 0u; b < 8u; ++b) push_pmod(t, b, ((ld >> b) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow);
        }
        if (i % 4 == 0) {
            const uint64_t sc = static_cast<uint64_t>((i / 4) & 1);
            push_ev(t, 21u, 1u, sc);
            push_pmod(t, 11u, sc ? PmodPinLevel::kHigh : PmodPinLevel::kLow);
        }
        if (i == 4 || i == 60) {
            const uint64_t cs = (i == 4) ? 0u : 1u;
            push_ev(t, 22u, 1u, cs);
            push_pmod(t, 8u, cs ? PmodPinLevel::kHigh : PmodPinLevel::kLow);
        }
        if (i >= 4 && i < 60 && (i % 8 == 0)) {
            const uint64_t mo = static_cast<uint64_t>((0xA5u >> ((i / 8) & 7)) & 1u);
            push_ev(t, 23u, 1u, mo);
            push_pmod(t, 9u, mo ? PmodPinLevel::kHigh : PmodPinLevel::kLow);
        }
    }
    demo_time_ps_ = t;
    const auto end_pins = synthesize_demo_pmod_pins();
    const auto end_raw = synthesize_demo_pmod_pins(false);
    demo_spi_last_levels_.emplace();
    demo_spi_last_raw_.emplace();
    for (std::size_t k = 0u; k < 4u; ++k) {
        const auto& pv = end_pins[8u + k];
        (*demo_spi_last_levels_)[k] = pv.level;
        push_ev(demo_time_ps_, kPmodBaseNetId + static_cast<uint32_t>(8u + k), 1u,
                pv.level == PmodPinLevel::kHigh ? 1ULL : 0ULL,
                pv.level == PmodPinLevel::kX ? 1ULL : 0ULL,
                pv.level == PmodPinLevel::kZ ? 1ULL : 0ULL);
        const uint8_t rl = end_raw[8u + k].level;
        (*demo_spi_last_raw_)[k] = rl;
        if (kDemoSpiRawNets[k] != 0u) push_ev(demo_time_ps_, kDemoSpiRawNets[k], 1u, rl == PmodPinLevel::kHigh ? 1ULL : 0ULL);
    }
    view_start_ps_ = 0ULL;
    view_end_ps_ = std::max<uint64_t>(t, 64'000'000ULL);
    base_span_ps_ = view_end_ps_ - view_start_ps_;
}

void Bench3dApp::trim_demo_history(std::size_t drop_count) {
    if (drop_count == 0u || demo_events_.empty()) return;
    if (drop_count >= demo_events_.size()) { demo_events_.clear(); return; }
    const auto split = demo_events_.begin() + static_cast<std::ptrdiff_t>(drop_count);
    const uint64_t boundary = split->time_ps;
    std::map<uint32_t, EventSlot> last;
    for (auto it = demo_events_.begin(); it != split; ++it) last[it->net_id] = *it;
    for (auto it = split; it != demo_events_.end() && !last.empty() && it->time_ps <= boundary; ++it) last.erase(it->net_id);
    std::vector<EventSlot> base;
    base.reserve(last.size());
    for (auto& [nid, ev] : last) { (void)nid; ev.time_ps = boundary; base.push_back(ev); }
    std::sort(base.begin(), base.end(), [](const EventSlot& a, const EventSlot& b) { return a.sequence < b.sequence; });
    demo_events_.erase(demo_events_.begin(), split);
    demo_events_.insert(demo_events_.begin(), base.begin(), base.end());
}

void Bench3dApp::append_demo_event_at(uint64_t t_ps, uint32_t net_id, uint64_t bits, uint64_t x_m, uint64_t z_m) {
    if (analyzer_paused_ || (demo_capture_end_ps_ && t_ps > *demo_capture_end_ps_)) return;
    EventSlot ev{};
    ev.time_ps = t_ps;
    ev.sequence = demo_events_.empty() ? 1ULL : (demo_events_.back().sequence + 1ULL);
    ev.net_id = net_id;
    ev.value.width = (net_id == 16u || net_id == 18u || net_id == 17u) ? 8u : 1u;
    ev.value.bits = bits; ev.value.x = x_m; ev.value.z = z_m;
    demo_check_trigger(ev);
    demo_events_.push_back(ev);
    if (demo_events_.size() > 4096u) trim_demo_history(512u);
    if (t_ps > view_end_ps_) view_end_ps_ = t_ps + 2'000'000ULL;
}

void Bench3dApp::demo_end_acquisition(uint64_t end_ps) {
    if (!demo_capture_end_ps_) { demo_capture_end_ps_ = end_ps; external_dirty_ = true; }
}

void Bench3dApp::demo_begin_acquisition() {
    if (demo_capture_end_ps_) { demo_capture_end_ps_.reset(); record_demo_baseline(); }
}

bool Bench3dApp::demo_qualifier_passes(const TriggerConfig& cfg, uint64_t at_ps, const EventSlot* incoming) const {
    if (!cfg.qual_enabled) return true;
    bench::d3d::ScopeLevel q{};
    bool valid = false;
    if (incoming && incoming->net_id == cfg.qual_net_id) {
        q = {incoming->value.bits, incoming->value.x, incoming->value.z}; valid = true;
    } else if (cfg.qual_net_id == bench::d3d::kLaneNetClk) {
        q.bits = bench::d3d::demo_clock_level(at_ps) ? 1ULL : 0ULL; valid = true;
    } else {
        for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it) {
            if (it->net_id == cfg.qual_net_id && it->time_ps <= at_ps) {
                q = {it->value.bits, it->value.x, it->value.z}; valid = true; break;
            }
        }
    }
    return bench::d3d::scope_qualifier_pass(true, cfg.qual_mask, cfg.qual_expected, valid, q);
}

void Bench3dApp::demo_poll_clock_trigger() {
    if (!demo_armed_) return;
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.net_id != bench::d3d::kLaneNetClk) return;
    constexpr uint64_t half = bench::d3d::kStudioCyclePs / 2u;
    uint64_t after = demo_arm_time_ps_;
    for (unsigned g = 0u; g < 64u; ++g) {
        const auto hit = bench::d3d::demo_clock_next_edge(cfg.kind, after, cfg.expected);
        if (!hit || *hit > demo_time_ps_) return;
        if (demo_qualifier_passes(cfg, *hit, nullptr)) {
            demo_armed_ = false; demo_trigger_ps_ = frozen_trigger_ps_ = *hit;
            std::erase_if(demo_events_, [h = *hit](const EventSlot& e) { return e.time_ps > h; });
            demo_end_acquisition(*hit);
            external_dirty_ = true;
            return;
        }
        uint64_t resume = std::max(*hit, after);
        if (cfg.qual_net_id == bench::d3d::kLaneNetClk) {
            resume = std::max(resume, (*hit / half + 1u) * half - 1u);
        } else {
            const auto it = std::find_if(demo_events_.begin(), demo_events_.end(),
                                         [&](const EventSlot& e) { return e.net_id == cfg.qual_net_id && e.time_ps > *hit; });
            if (it == demo_events_.end()) return;
            resume = std::max(resume, it->time_ps - 1u);
        }
        after = resume;
    }
}

void Bench3dApp::demo_check_trigger(const EventSlot& ev) {
    if (!demo_armed_ || ev.time_ps <= demo_arm_time_ps_) return;
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.kind == TriggerKind::none || ev.net_id != cfg.net_id) return;
    bench::d3d::ScopeLevel prev{};
    bool had_prev = false;
    for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it) {
        if (it->net_id == ev.net_id) { prev = {it->value.bits, it->value.x, it->value.z}; had_prev = true; break; }
    }
    if (bench::d3d::scope_trigger_hit(cfg.kind, cfg.mask, cfg.expected, prev, had_prev, {ev.value.bits, ev.value.x, ev.value.z}) &&
        demo_qualifier_passes(cfg, ev.time_ps, &ev)) {
        demo_armed_ = false; demo_trigger_ps_ = frozen_trigger_ps_ = ev.time_ps;
        demo_end_acquisition(ev.time_ps);
        external_dirty_ = true;
    }
}

void Bench3dApp::emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t idx_begin, std::size_t idx_end) {
    if (analyzer_paused_) return;
    const auto pins = synthesize_demo_pmod_pins();
    for (std::size_t i = idx_begin, end = std::min(idx_end, pins.size()); i < end; ++i) {
        const uint8_t lv = pins[i].level;
        append_demo_event_at(t_ps, kPmodBaseNetId + static_cast<uint32_t>(i),
                             lv == PmodPinLevel::kHigh ? 1ULL : 0ULL,
                             lv == PmodPinLevel::kX ? 1ULL : 0ULL,
                             lv == PmodPinLevel::kZ ? 1ULL : 0ULL);
        if (demo_spi_last_levels_ && i >= 8u && i < 12u) (*demo_spi_last_levels_)[i - 8u] = lv;
    }
}

void Bench3dApp::emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force) {
    if (analyzer_paused_) return;
    const auto raw = synthesize_demo_pmod_pins(false);
    for (std::size_t k = 0u; k < 4u; ++k) {
        const uint8_t lv = raw[8u + k].level;
        if (kDemoSpiRawNets[k] && (force || !demo_spi_last_raw_ || (*demo_spi_last_raw_)[k] != lv)) {
            append_demo_event_at(t_ps, kDemoSpiRawNets[k], lv == PmodPinLevel::kHigh ? 1ULL : 0ULL);
        }
    }
    if (!demo_spi_last_raw_) demo_spi_last_raw_.emplace();
    for (std::size_t k = 0u; k < 4u; ++k) (*demo_spi_last_raw_)[k] = raw[8u + k].level;
}

void Bench3dApp::record_demo_baseline() {
    if (!opts_.demo_mode || analyzer_paused_) return;
    demo_time_ps_ += 500'000ULL;
    append_demo_event_at(demo_time_ps_, 16u, demo_switches_);
    append_demo_event_at(demo_time_ps_, 17u, demo_buttons_);
    append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
    emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, kPmodPinCount);
    emit_demo_spi_raw_sources_at(demo_time_ps_, true);
    external_dirty_ = true;
}

void Bench3dApp::set_analyzer_paused(bool paused) {
    if (analyzer_paused_ == paused) return;
    analyzer_paused_ = paused;
    external_dirty_ = true;
    if (!paused) record_demo_baseline();
}

void Bench3dApp::emit_demo_spi_pmod_events() {
    if (analyzer_paused_) return;
    emit_demo_spi_raw_sources_at(demo_time_ps_, false);
    const auto pins = synthesize_demo_pmod_pins();
    for (std::size_t k = 0u; k < 4u; ++k) {
        const uint8_t lv = pins[8u + k].level;
        if (demo_spi_last_levels_ && (*demo_spi_last_levels_)[k] == lv) continue;
        append_demo_event_at(demo_time_ps_, kPmodBaseNetId + static_cast<uint32_t>(8u + k),
                             lv == PmodPinLevel::kHigh ? 1ULL : 0ULL,
                             lv == PmodPinLevel::kX ? 1ULL : 0ULL,
                             lv == PmodPinLevel::kZ ? 1ULL : 0ULL);
    }
    if (!demo_spi_last_levels_) demo_spi_last_levels_.emplace();
    for (std::size_t k = 0u; k < 4u; ++k) (*demo_spi_last_levels_)[k] = pins[8u + k].level;
}

void Bench3dApp::fill_demo_vga_smpte(uint64_t demo_t_ps) {
    constexpr uint32_t kW = 640u, kH = 480u, kBox = 32u;
    const std::size_t n_px = std::size_t{kW} * kH;
    if (vga_.rgb444.size() < n_px) vga_.rgb444.assign(kVgaMaxPixels, 0u);
    if (vga_.rgba.size() < n_px * 4u) vga_.rgba.assign(std::size_t{kVgaMaxPixels} * 4u, 0u);
    vzlab::bench::vga::fill_smpte(kW, kH, vga_.rgb444.data());

    uint32_t bx = 304u, by = 224u;
    if (!opts_.deterministic) {
        auto tri = [](uint64_t pos, uint32_t span) {
            const uint64_t p = pos % (2ULL * span);
            return static_cast<uint32_t>(p <= span ? p : 2ULL * span - p);
        };
        bx = tri(304ULL + demo_t_ps / 5'000'000ULL, kW - kBox);
        by = tri(224ULL + demo_t_ps / 7'000'000ULL, kH - kBox);
    }
    for (uint32_t dy = 0u; dy < kBox; ++dy)
        for (uint32_t dx = 0u; dx < kBox; ++dx)
            vga_.rgb444[static_cast<std::size_t>(by + dy) * kW + (bx + dx)] = 0xFFFu;

    vga_rgb444_to_rgba8(vga_.rgb444.data(), n_px, vga_.rgba.data());
    ++vga_.demo_frame_seq;
    VgaFrameInfo info{};
    info.epoch = info.frame_seq = vga_.demo_frame_seq;
    info.sim_time_ps = demo_t_ps;
    info.width = kW; info.height = info.rows_valid = kH;
    info.flags = kVgaFrameComplete | kVgaFrameStandardTiming;
    if (const VgaModeSpec* m = find_vga_mode(1u)) {
        info.width = m->h_act; info.height = info.rows_valid = m->v_act;
        info.h_total_px = m->h_total(); info.v_total_lines = m->v_total();
        info.h_sync_px = m->h_sync; info.v_sync_lines = m->v_sync;
        info.h_back_px = m->h_bp; info.v_back_lines = m->v_bp;
        info.line_clocks = m->h_total() * 4u; info.cpp_q8 = 4u << 8u; info.timing_id = m->id;
    }
    info.signal = static_cast<uint32_t>(VgaSignal::Locked);
    vga_.info = info;
    vga_.source = static_cast<uint32_t>(VgaSource::Live);
    vga_.signal = static_cast<uint32_t>(VgaSignal::Locked);
    vga_.has_frame = vga_.tex_dirty = true;
}

} // namespace vzlab::bench3d_app
