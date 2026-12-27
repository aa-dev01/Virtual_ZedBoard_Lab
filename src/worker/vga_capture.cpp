#include "worker/vga_capture.hpp"
#include "ipc/protocol.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace vzlab::worker {

VgaCaptureConfig VgaCaptureConfig::from_env() {
    VgaCaptureConfig cfg{};
    if (const char* commit = std::getenv("VZLAB_VGA_COMMIT")) {
        const std::string_view v(commit);
        if (v == "every-frame") cfg.min_commit_interval_ns = 0u;
        else if (v != "throttled" && !v.empty())
            throw ipc::Error("invalid VZLAB_VGA_COMMIT (expected every-frame or throttled): " + std::string(v));
    }
    if (const char* cpp = std::getenv("VZLAB_VGA_CLKS_PER_PIXEL"); cpp && *cpp) {
        const std::string_view v(cpp);
        uint32_t n = 0u;
        const auto r = std::from_chars(v.data(), v.data() + v.size(), n);
        if (r.ec != std::errc{} || r.ptr != v.data() + v.size() || n < 1u || n > 16u)
            throw ipc::Error("invalid VZLAB_VGA_CLKS_PER_PIXEL (expected 1..16): " + std::string(v));
        cfg.cpp_override = n;
    }
    return cfg;
}

VgaCapture::VgaCapture(ipc::VgaVisualRegion& region, VgaCaptureConfig cfg)
    : region_(region), cfg_(cfg), back_(std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels)),
      ready_(std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels)) {
    ipc::set_vga_live_signal(region_, ipc::VgaSignal::NoSignal);
    reset_polarity(); reset_measure();
}

void VgaCapture::begin_bulk(vzlab_vga_bulk_state& bulk) noexcept {
    bulk = {};
    bulk.held_rgb12 = held_rgb_; bulk.prev_rgb12 = prev_rgb_;
    bulk.held_hs = held_hs_; bulk.held_vs = held_vs_;
    bulk.expected_hs = prev_hs_raw_ ? 1u : 0u; bulk.expected_vs = prev_vs_raw_ ? 1u : 0u;
    bulk.clk_in_line = clk_in_line_; bulk.px_idx = px_; bulk.row_nonblack = row_nonblack_ ? 1u : 0u;
    bulk_start_clk_in_line_ = clk_in_line_;
    if (locked_ && is_bulk_eligible_ && clks_since_hs_toggle_ < kNoSignalClocks &&
        clks_since_vs_toggle_ < kHsyncOnlyClocks && clk_in_line_ != UINT32_MAX) {
        const uint32_t lim = std::min(kNoSignalClocks - clks_since_hs_toggle_, kHsyncOnlyClocks - clks_since_vs_toggle_);
        bulk.max_clk_in_line = (UINT32_MAX - clk_in_line_ < lim) ? UINT32_MAX : (clk_in_line_ + lim);
        bulk.row_buf = in_active_ ? (back_.get() + row_base_) : nullptr;
        bulk.sample_clks = sample_clk_.data(); bulk.sample_count = width_; bulk.active = 1u;
        bulk_armed_ = true;
    } else {
        bulk.max_clk_in_line = clk_in_line_; bulk.active = 0u; bulk_armed_ = false;
    }
}

void VgaCapture::commit_bulk(const vzlab_vga_bulk_state& bulk) noexcept {
    if (bulk_armed_ && bulk.clk_in_line > bulk_start_clk_in_line_) {
        const uint32_t steady = bulk.clk_in_line - bulk_start_clk_in_line_;
        hs_run_ = (UINT32_MAX - hs_run_ < steady) ? UINT32_MAX : (hs_run_ + steady);
        vs_run_ = (UINT32_MAX - vs_run_ < steady) ? UINT32_MAX : (vs_run_ + steady);
        clks_since_hs_toggle_ += steady; clks_since_vs_toggle_ += steady;
        clk_in_line_ = bulk.clk_in_line; px_ = bulk.px_idx;
        next_sample_ = (in_active_ && px_ < width_) ? static_cast<uint32_t>(sample_clk_[px_]) : UINT32_MAX;
        row_nonblack_ = (bulk.row_nonblack != 0u); prev_rgb_ = bulk.prev_rgb12 & 0xFFFu;
    }
    bulk_armed_ = false; bulk_start_clk_in_line_ = clk_in_line_;
    held_rgb_ = bulk.held_rgb12 & 0xFFFu; held_hs_ = static_cast<uint8_t>(bulk.held_hs & 1u);
    held_vs_ = static_cast<uint8_t>(bulk.held_vs & 1u); prev_clk_ = false;
}

void VgaCapture::handle_bulk_edge(vzlab_vga_bulk_state& bulk, uint64_t rise_time_ps,
                                  uint32_t edge_rgb12, uint8_t edge_hs, uint8_t edge_vs) noexcept {
    commit_bulk(bulk);
    tick(edge_rgb12 & 0xFFFu, edge_hs != 0u, edge_vs != 0u, rise_time_ps);
    held_rgb_ = bulk.held_rgb12 & 0xFFFu; held_hs_ = static_cast<uint8_t>(bulk.held_hs & 1u);
    held_vs_ = static_cast<uint8_t>(bulk.held_vs & 1u); prev_clk_ = false;
    begin_bulk(bulk);
}

VgaCapture::LockInfo VgaCapture::locked_info() const noexcept {
    return {locked_, (lock_flags_ & ipc::kVgaFrameStandardTiming) != 0u, timing_id_, width_, height_,
            cpp_q8_, L_lock_, S_lock_, Vt_lock_, VS_lock_, lock_flags_};
}

uint64_t VgaCapture::now() const noexcept {
    if (cfg_.now_fn) return cfg_.now_fn();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch()).count());
}

void VgaCapture::set_signal(ipc::VgaSignal s) noexcept {
    if (signal_ != s) { signal_ = s; ipc::set_vga_live_signal(region_, s); }
}

void VgaCapture::reset_polarity() noexcept {
    hs_idle_ = vs_idle_ = 1u; hs_transitions_ = vs_transitions_ = hs_run_ = vs_run_ = 0u;
    hs_last_run_ = vs_last_run_ = {0u, 0u};
}

void VgaCapture::reset_measure() noexcept {
    if (locked_ && pending_) {
        pending_ = false;
        region_.control.frames_dropped.store(++frames_dropped_, std::memory_order_relaxed);
    }
    locked_ = is_bulk_eligible_ = frame_bad_ = have_hs_lead_ = have_vs_lead_ = have_prev_tuple_ = false;
    in_active_ = res_seen_ = raw_phase_valid_ = nonblack_ = row_nonblack_ = false;
    s_mismatch_ = mismatch_ = hs_leads_since_vs_ = vs_lines_ = frame_l_max_ = cur_s_ = raw_phase_ = rows_done_ = last_partial_rows_ = 0u;
    next_sample_ = frame_l_min_ = UINT32_MAX;
    lat_ok_ = {true, true, true}; res_ = {0u, 0u, 0u}; line_k_ = 0;
}

void VgaCapture::track_run(bool raw, bool prev_raw, uint32_t& run, std::array<uint32_t, 2>& last_run,
                           uint32_t& transitions, uint8_t& idle, bool& changed) noexcept {
    changed = false;
    if (raw == prev_raw) { if (run != UINT32_MAX) ++run; return; }
    last_run[prev_raw ? 1u : 0u] = run; run = 1u;
    if (transitions != UINT32_MAX) ++transitions;
    if (transitions >= 4u) {
        const uint8_t next = last_run[1] >= last_run[0] ? 1u : 0u;
        if (next != idle) { idle = next; changed = true; }
    }
}

void VgaCapture::tick(uint32_t rgb, bool hs_raw, bool vs_raw, uint64_t t_ps) noexcept {
    bool hs_pol = false, vs_pol = false;
    track_run(hs_raw, prev_hs_raw_, hs_run_, hs_last_run_, hs_transitions_, hs_idle_, hs_pol);
    track_run(vs_raw, prev_vs_raw_, vs_run_, vs_last_run_, vs_transitions_, vs_idle_, vs_pol);
    if (hs_pol || vs_pol) { reset_measure(); if (signal_ == ipc::VgaSignal::Locked) set_signal(ipc::VgaSignal::Locking); }
    const bool hs_act = hs_raw != (hs_idle_ != 0u), vs_act = vs_raw != (vs_idle_ != 0u);
    const bool prev_hs_act = prev_hs_raw_ != (hs_idle_ != 0u), prev_vs_act = prev_vs_raw_ != (vs_idle_ != 0u);
    if (hs_raw != prev_hs_raw_) clks_since_hs_toggle_ = 0u; else if (clks_since_hs_toggle_ != UINT32_MAX) ++clks_since_hs_toggle_;
    if (vs_raw != prev_vs_raw_) clks_since_vs_toggle_ = 0u; else if (clks_since_vs_toggle_ != UINT32_MAX) ++clks_since_vs_toggle_;
    prev_hs_raw_ = hs_raw; prev_vs_raw_ = vs_raw;
    if (clks_since_hs_toggle_ > kNoSignalClocks) {
        if (signal_ != ipc::VgaSignal::NoSignal) { reset_measure(); reset_polarity(); set_signal(ipc::VgaSignal::NoSignal); }
        return;
    }
    if (clks_since_vs_toggle_ > kHsyncOnlyClocks) {
        if (signal_ != ipc::VgaSignal::HsyncOnly) { reset_measure(); set_signal(ipc::VgaSignal::HsyncOnly); }
    } else if ((signal_ == ipc::VgaSignal::NoSignal || signal_ == ipc::VgaSignal::HsyncOnly) && hs_transitions_ >= 2u) {
        set_signal(ipc::VgaSignal::Locking);
    }
    if (hs_act && !prev_hs_act) { on_hs_lead(vs_act); clk_in_line_ = 0u; }
    else if (clk_in_line_ != UINT32_MAX) ++clk_in_line_;
    if (!hs_act && prev_hs_act) {
        cur_s_ = clk_in_line_;
        if (locked_) {
            if ((cur_s_ > S_lock_ ? cur_s_ - S_lock_ : S_lock_ - cur_s_) > 1u) { if (++s_mismatch_ >= 2u) relock(); }
            else s_mismatch_ = 0u;
        }
    }
    if (vs_act && !prev_vs_act) on_vs_lead(t_ps);
    if (!locked_) {
        if (rgb != prev_rgb_ && have_hs_lead_) {
            for (std::size_t i = 0u; i < 3u; ++i) {
                const uint32_t k = 2u << i;
                if (!res_seen_) res_[i] = clk_in_line_ % k;
                else if (clk_in_line_ % k != res_[i]) lat_ok_[i] = false;
            }
            res_seen_ = true;
        }
    } else {
        if ((lock_flags_ & ipc::kVgaFrameRawRaster) && !cfg_.cpp_override && cpp_q8_ > 256u &&
            rgb != prev_rgb_ && clk_in_line_ >= S_lock_) {
            const uint32_t r = clk_in_line_ % (cpp_q8_ / 256u);
            if (!raw_phase_valid_) { raw_phase_ = r; raw_phase_valid_ = true; }
            else if (r != raw_phase_) relock();
        }
        if (locked_ && in_active_ && clk_in_line_ == next_sample_) {
            back_[row_base_ + px_] = static_cast<uint16_t>(rgb);
            if (rgb) row_nonblack_ = true;
            next_sample_ = (++px_ < width_) ? static_cast<uint32_t>(sample_clk_[px_]) : UINT32_MAX;
        }
    }
    prev_rgb_ = rgb;
}

void VgaCapture::finish_active_row() noexcept {
    if (!in_active_) return;
    if (px_ < width_) frame_bad_ = true;
    else if (!frame_bad_) { if (row_nonblack_) nonblack_ = true; rows_done_ = static_cast<uint32_t>(y_) + 1u; }
}

void VgaCapture::on_hs_lead(bool vs_act) noexcept {
    const uint32_t L = clk_in_line_ == UINT32_MAX ? UINT32_MAX : clk_in_line_ + 1u;
    if (hs_leads_since_vs_ != UINT32_MAX) ++hs_leads_since_vs_;
    if (vs_act) ++vs_lines_;
    if (have_hs_lead_) { frame_l_min_ = std::min(frame_l_min_, L); frame_l_max_ = std::max(frame_l_max_, L); }
    have_hs_lead_ = true;
    if (!locked_) return;
    if ((L > L_lock_ ? L - L_lock_ : L_lock_ - L) > 1u) { if (++mismatch_ >= 2u) { relock(); return; } }
    else mismatch_ = 0u;
    finish_active_row();
    if (++line_k_ > static_cast<int64_t>(Vt_lock_) + 8) { relock(); return; }
    y_ = line_k_ - static_cast<int64_t>(y_offset_);
    in_active_ = y_ >= 0 && y_ < static_cast<int64_t>(height_);
    row_nonblack_ = false;
    if (in_active_) { row_base_ = static_cast<uint32_t>(y_) * width_; px_ = 0u; next_sample_ = sample_clk_[0]; }
    else next_sample_ = UINT32_MAX;
}

void VgaCapture::relock() noexcept { reset_measure(); set_signal(ipc::VgaSignal::Locking); }

void VgaCapture::on_vs_lead(uint64_t t_ps) noexcept {
    region_.control.last_sync_sim_ps.store(t_ps, std::memory_order_relaxed);
    const uint32_t vt = hs_leads_since_vs_, vs = vs_lines_;
    hs_leads_since_vs_ = vs_lines_ = 0u;
    if (locked_) {
        if (vt != Vt_lock_ || vs != VS_lock_) { relock(); start_frame_measure(); return; }
        finish_active_row();
        frame_end(t_ps); align_line();
        return;
    }
    if (have_vs_lead_ && frame_l_min_ != UINT32_MAX && hs_transitions_ >= 4u && vs_transitions_ >= 4u)
        evaluate_lock({frame_l_min_, frame_l_max_, cur_s_, vt, vs, hs_idle_, vs_idle_});
    start_frame_measure();
    if (locked_) align_line();
}

void VgaCapture::start_frame_measure() noexcept { have_vs_lead_ = true; frame_l_min_ = UINT32_MAX; frame_l_max_ = 0u; }

void VgaCapture::align_line() noexcept {
    const uint32_t first_s = sample_clk_[0];
    const uint32_t mid = first_s + (static_cast<uint32_t>(sample_clk_[width_ - 1u]) - first_s) / 2u;
    line_k_ = (clk_in_line_ <= mid) ? 0 : -1;
    in_active_ = nonblack_ = row_nonblack_ = frame_bad_ = false;
    next_sample_ = UINT32_MAX; rows_done_ = last_partial_rows_ = 0u;
}

void VgaCapture::evaluate_lock(const Tuple& t) noexcept {
    if (t.l_max - t.l_min > 1u) { have_prev_tuple_ = false; set_signal(ipc::VgaSignal::Locking); return; }
    const uint32_t L_safe = t.l_min, L = t.l_max;
    if (L > kMaxLineClocks || !t.s || t.s >= L_safe || t.vt <= t.vs || !t.vs) {
        have_prev_tuple_ = false; set_signal(ipc::VgaSignal::OutOfRange); return;
    }
    const uint32_t pol_flags = (t.hs_idle == 0u ? ipc::kVgaFrameHsyncPositive : 0u) |
                               (t.vs_idle == 0u ? ipc::kVgaFrameVsyncPositive : 0u);
    const uint32_t ovr_flag = cfg_.cpp_override ? ipc::kVgaFrameCppOverride : 0u;
    for (const auto& m : ipc::kVgaModes) {
        const uint32_t ht = m.h_total();
        if ((uint64_t{L} * 256u) % ht != 0u) continue;
        const uint32_t cpp_q8 = static_cast<uint32_t>(uint64_t{L} * 256u / ht);
        if (cpp_q8 < 256u || cpp_q8 > 4096u || cpp_q8 % 128u != 0u) continue;
        if (cfg_.cpp_override && cpp_q8 != cfg_.cpp_override * 256u) continue;
        const int64_t sdiff = int64_t{t.s} * 256 - int64_t{m.h_sync} * cpp_q8;
        if (sdiff > 256 || sdiff < -256 || t.vt != m.v_total() || t.vs != m.v_sync) continue;
        raw_phase_ = 0u; raw_phase_valid_ = false;
        install_lock(t, m.h_act, m.v_act, cpp_q8, (uint32_t{m.h_sync} + m.h_bp) * cpp_q8, uint32_t{m.v_sync} + m.v_bp,
                     m.id, ipc::kVgaFrameStandardTiming | pol_flags | ovr_flag, ht, m.h_sync, m.h_bp, m.v_bp);
        return;
    }
    if (!have_prev_tuple_ || !(prev_tuple_ == t)) { prev_tuple_ = t; have_prev_tuple_ = true; set_signal(ipc::VgaSignal::Locking); return; }
    uint32_t cpp = cfg_.cpp_override;
    if (!cpp) {
        cpp = 1u;
        if (res_seen_) {
            for (std::size_t i = 3u; i-- > 0u;) {
                const uint32_t k = 2u << i;
                if (lat_ok_[i] && L_safe % k == 0u && t.s % k == 0u) { cpp = k; raw_phase_ = res_[i]; break; }
            }
            raw_phase_valid_ = (cpp > 1u);
        } else {
            for (const uint32_t k : {1u, 2u, 4u, 8u})
                if (L_safe % k == 0u && t.s % k == 0u && (L_safe - t.s) / k <= ipc::kVgaMaxWidth) { cpp = k; break; }
            raw_phase_valid_ = false;
        }
    } else { raw_phase_ = 0u; raw_phase_valid_ = false; }
    const uint32_t width = (L_safe - t.s) / cpp, height = t.vt - t.vs;
    if (!width || width > ipc::kVgaMaxWidth || !height || height > ipc::kVgaMaxHeight) {
        have_prev_tuple_ = false; set_signal(ipc::VgaSignal::OutOfRange); return;
    }
    install_lock(t, width, height, cpp * 256u, t.s * 256u, t.vs, 0u,
                 ipc::kVgaFrameRawRaster | pol_flags | ovr_flag, L_safe / cpp, t.s / cpp, 0u, 0u);
}

void VgaCapture::install_lock(const Tuple& t, uint32_t width, uint32_t height, uint32_t cpp_q8,
                              uint32_t active_start_q8, uint32_t y_offset, uint32_t timing_id, uint32_t flags,
                              uint32_t h_total_px, uint32_t h_sync_px, uint32_t h_back_px, uint32_t v_back) noexcept {
    int32_t r = 0;
    if (cpp_q8 % 256u == 0u) {
        const uint32_t cpp = cpp_q8 / 256u;
        for (std::size_t i = 0u; i < 3u; ++i)
            if ((2u << i) == cpp && lat_ok_[i] && res_seen_) {
                const auto rr = static_cast<int32_t>(res_[i]);
                r = rr <= static_cast<int32_t>(cpp / 2u) ? rr : rr - static_cast<int32_t>(cpp);
            }
    }
    const bool is_raw = (flags & ipc::kVgaFrameRawRaster) != 0u;
    const int64_t first = is_raw ? static_cast<int64_t>(t.s) : 0;
    const int64_t last = static_cast<int64_t>(is_raw ? t.l_min : t.l_max) - 1;
    for (uint32_t p = 0u; p < width; ++p) {
        const int64_t c = static_cast<int64_t>((uint64_t{active_start_q8} + uint64_t{p} * cpp_q8 + cpp_q8 / 2u) >> 8u) + r;
        sample_clk_[p] = static_cast<uint16_t>(std::clamp(c, first, last));
    }
    locked_ = true;
    is_bulk_eligible_ = (!(flags & ipc::kVgaFrameRawRaster) || cfg_.cpp_override || cpp_q8 <= 256u);
    width_ = width; height_ = height; cpp_q8_ = cpp_q8; y_offset_ = y_offset; timing_id_ = timing_id; lock_flags_ = flags;
    L_lock_ = t.l_max; S_lock_ = t.s; Vt_lock_ = t.vt; VS_lock_ = t.vs;
    h_total_px_ = h_total_px; h_sync_px_ = h_sync_px; h_back_px_ = h_back_px; v_back_ = v_back; mismatch_ = 0u;
    set_signal(ipc::VgaSignal::Locked);
}

ipc::VgaFrameInfo VgaCapture::make_info(uint64_t t_ps, uint32_t rows, uint32_t extra_flags, uint64_t seq) const noexcept {
    return {0u, seq, t_ps, 0u, width_, height_, rows, lock_flags_ | extra_flags | (!nonblack_ ? ipc::kVgaFrameBlack : 0u),
            h_total_px_, Vt_lock_, h_sync_px_, VS_lock_, h_back_px_, v_back_, L_lock_, cpp_q8_, timing_id_,
            static_cast<uint32_t>(ipc::VgaSignal::Locked)};
}

void VgaCapture::frame_end(uint64_t t_ps) noexcept {
    if (frame_bad_ || rows_done_ < height_) {
        region_.control.frames_dropped.store(++frames_dropped_, std::memory_order_relaxed);
        return;
    }
    ready_info_ = make_info(t_ps, height_, ipc::kVgaFrameComplete, ++frames_decoded_);
    std::swap(back_, ready_);
    if (pending_) ++frames_dropped_;
    pending_ = true; last_frame_t_ps_ = t_ps;
    const uint64_t n = now();
    if (!has_committed_ || n - last_commit_ns_ >= cfg_.min_commit_interval_ns) commit_ready(n);
    else {
        region_.control.frames_decoded.store(frames_decoded_, std::memory_order_relaxed);
        region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
    }
}

void VgaCapture::publish(const ipc::VgaFrameInfo& base, const uint16_t* px, uint64_t now_ns) noexcept {
    ipc::VgaFrameInfo info = base;
    info.content_fnv1a64 = ipc::vga_fnv1a64(px, static_cast<std::size_t>(info.width) * info.rows_valid);
    ipc::publish_vga_frame(region_, info, px);
    region_.control.frames_decoded.store(frames_decoded_, std::memory_order_relaxed);
    region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
    last_commit_ns_ = now_ns; has_committed_ = true; ++commits_;
}

void VgaCapture::commit_ready(uint64_t now_ns) noexcept { publish(ready_info_, ready_.get(), now_ns); pending_ = false; }

void VgaCapture::commit_partial(uint64_t now_ns) noexcept {
    publish(make_info(region_.control.last_sync_sim_ps.load(std::memory_order_relaxed), rows_done_,
                      ipc::kVgaFramePartial, frames_decoded_ + 1u), back_.get(), now_ns);
    last_partial_rows_ = rows_done_;
}

} // namespace vzlab::worker
