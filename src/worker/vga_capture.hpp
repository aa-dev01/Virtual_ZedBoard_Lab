#pragma once
// Phase 7 M4: SystemC-free VGA raster decoder shared by the PL and ARM workers.
//
// The worker calls on_eval() after every model evaluation. Exactly one sample is
// taken per rising clock edge, using the values held through the elapsed cycle,
// so delta re-evaluations and AXI-triggered evaluations never add samples.
// Geometry is measured in sim clocks (100 MHz), matched against a small table
// of standard modes (integer or x.5 clocks per pixel) and otherwise decoded as a
// raw raster that never crops. All buffers are allocated once in the
// constructor: on_eval(), poll() and every commit are allocation-free.

#include "ipc/protocol.hpp"
#include "ipc/vga_visual.hpp"
#include "model/private_abi.h"

#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace vzlab::worker {

struct VgaCaptureConfig {
    uint64_t min_commit_interval_ns{16'666'667}; // VZLAB_VGA_COMMIT=every-frame -> 0
    uint64_t partial_after_ns{250'000'000};      // progressive "scanning" commit for slow sims; 0 disables
    uint32_t cpp_override{0};                    // VZLAB_VGA_CLKS_PER_PIXEL=1..16
    uint64_t (*now_fn)() noexcept{nullptr};      // tests inject a fake monotonic clock

    static VgaCaptureConfig from_env() {
        VgaCaptureConfig cfg{};
        if (const char* commit = std::getenv("VZLAB_VGA_COMMIT"); commit != nullptr) {
            const std::string_view v(commit);
            if (v == "every-frame") {
                cfg.min_commit_interval_ns = 0u;
            } else if (v != "throttled" && !v.empty()) {
                throw ipc::Error("invalid VZLAB_VGA_COMMIT (expected every-frame or throttled): " + std::string(v));
            }
        }
        if (const char* cpp = std::getenv("VZLAB_VGA_CLKS_PER_PIXEL"); cpp != nullptr && *cpp != '\0') {
            const std::string_view v(cpp);
            uint32_t n = 0u;
            const auto r = std::from_chars(v.data(), v.data() + v.size(), n);
            if (r.ec != std::errc{} || r.ptr != v.data() + v.size() || n < 1u || n > 16u) {
                throw ipc::Error("invalid VZLAB_VGA_CLKS_PER_PIXEL (expected 1..16): " + std::string(v));
            }
            cfg.cpp_override = n;
        }
        return cfg;
    }
};

class VgaCapture {
public:
    static constexpr uint32_t kNoSignalClocks = 1u << 20u;
    static constexpr uint32_t kHsyncOnlyClocks = 1u << 25u;
    static constexpr uint32_t kMaxLineClocks = 65535u;

    // Geometry of the current lock (test/diagnostic accessor).
    struct LockInfo {
        bool locked{false};
        bool standard{false};
        uint32_t timing_id{0}, width{0}, height{0}, cpp_q8{0};
        uint32_t line_clocks{0}, hsync_clocks{0}, v_total{0}, v_sync{0};
        uint32_t flags{0};
    };

    VgaCapture(ipc::VgaVisualRegion& region, VgaCaptureConfig cfg)
        : region_(region),
          cfg_(cfg),
          back_(std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels)),
          ready_(std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels)) {
        ipc::set_vga_live_signal(region_, ipc::VgaSignal::NoSignal);
        reset_polarity();
        reset_measure();
    }
    VgaCapture(const VgaCapture&) = delete;
    VgaCapture& operator=(const VgaCapture&) = delete;

    // Called after every model evaluation.
    void on_eval(bool clk, uint32_t rgb12, uint8_t hs, uint8_t vs, uint64_t t_ps) noexcept {
        if (clk && !prev_clk_) {
            tick(held_rgb_, held_hs_ != 0u, held_vs_ != 0u, t_ps);
        }
        prev_clk_ = clk;
        held_rgb_ = rgb12 & 0xFFFu;
        held_hs_ = static_cast<uint8_t>(hs & 1u);
        held_vs_ = static_cast<uint8_t>(vs & 1u);
    }

    // Export locked bulk-counter capture state into the C11 fast-batch ABI.
    // Allocation-free and bit-exact with per-cycle on_eval().
    void begin_bulk(vzlab_vga_bulk_state& bulk) noexcept {
        bulk = vzlab_vga_bulk_state{};
        bulk.held_rgb12 = held_rgb_;
        bulk.prev_rgb12 = prev_rgb_;
        bulk.held_hs = held_hs_;
        bulk.held_vs = held_vs_;
        bulk.expected_hs = prev_hs_raw_ ? 1u : 0u;
        bulk.expected_vs = prev_vs_raw_ ? 1u : 0u;
        bulk.clk_in_line = clk_in_line_;
        bulk.px_idx = px_;
        bulk.row_nonblack = row_nonblack_ ? 1u : 0u;
        if (locked_ && is_bulk_eligible_ &&
            clks_since_hs_toggle_ < kNoSignalClocks &&
            clks_since_vs_toggle_ < kHsyncOnlyClocks &&
            clk_in_line_ != UINT32_MAX) {
            const uint32_t lim_hs = kNoSignalClocks - clks_since_hs_toggle_;
            const uint32_t lim_vs = kHsyncOnlyClocks - clks_since_vs_toggle_;
            const uint32_t lim = lim_hs < lim_vs ? lim_hs : lim_vs;
            bulk.max_clk_in_line = (UINT32_MAX - clk_in_line_ < lim) ? UINT32_MAX : (clk_in_line_ + lim);
            bulk.row_buf = in_active_ ? (back_.get() + row_base_) : nullptr;
            bulk.sample_clks = sample_clk_u16_.data();
            bulk.sample_count = width_;
            bulk.active = 1u;
            bulk_start_clk_in_line_ = clk_in_line_;
            bulk_armed_ = true;
        } else {
            bulk.max_clk_in_line = clk_in_line_;
            bulk.active = 0u;
            bulk_start_clk_in_line_ = clk_in_line_;
            bulk_armed_ = false;
        }
    }

    // Commit steady bulk counters and post-cycle held values back from step_batch().
    void commit_bulk(const vzlab_vga_bulk_state& bulk) noexcept {
        if (bulk_armed_ && bulk.clk_in_line >= bulk_start_clk_in_line_) {
            const uint32_t steady = bulk.clk_in_line - bulk_start_clk_in_line_;
            if (steady > 0u) {
                hs_run_ = (UINT32_MAX - hs_run_ < steady) ? UINT32_MAX : (hs_run_ + steady);
                vs_run_ = (UINT32_MAX - vs_run_ < steady) ? UINT32_MAX : (vs_run_ + steady);
                clks_since_hs_toggle_ += steady;
                clks_since_vs_toggle_ += steady;
                clk_in_line_ = bulk.clk_in_line;
                px_ = bulk.px_idx;
                next_sample_ = (in_active_ && px_ < width_) ? sample_clk_[px_] : UINT32_MAX;
                row_nonblack_ = (bulk.row_nonblack != 0u);
                prev_rgb_ = bulk.prev_rgb12 & 0xFFFu;
            }
        }
        bulk_armed_ = false;
        bulk_start_clk_in_line_ = clk_in_line_;
        held_rgb_ = bulk.held_rgb12 & 0xFFFu;
        held_hs_ = static_cast<uint8_t>(bulk.held_hs & 1u);
        held_vs_ = static_cast<uint8_t>(bulk.held_vs & 1u);
        prev_clk_ = false;
    }

    // Handle a sync edge (or locking/raw-raster cycle) seamlessly inside step_batch().
    void handle_bulk_edge(vzlab_vga_bulk_state& bulk,
                          uint64_t rise_time_ps,
                          uint32_t edge_rgb12,
                          uint8_t edge_hs,
                          uint8_t edge_vs) noexcept {
        commit_bulk(bulk);
        tick(edge_rgb12 & 0xFFFu, edge_hs != 0u, edge_vs != 0u, rise_time_ps);
        held_rgb_ = bulk.held_rgb12 & 0xFFFu;
        held_hs_ = static_cast<uint8_t>(bulk.held_hs & 1u);
        held_vs_ = static_cast<uint8_t>(bulk.held_vs & 1u);
        prev_clk_ = false;
        begin_bulk(bulk);
    }

    // Called from the worker publish path; O(1) unless a commit is due.
    void poll(uint64_t now_ns) noexcept {
        if (pending_) {
            if (!has_committed_ || now_ns - last_commit_ns_ >= cfg_.min_commit_interval_ns) {
                commit_ready(now_ns);
            }
            return;
        }
        if (locked_ && cfg_.partial_after_ns != 0u && (!has_committed_ || now_ns - last_commit_ns_ >= cfg_.partial_after_ns) &&
            rows_done_ > last_partial_rows_) {
            commit_partial(now_ns);
        }
    }

    // Monotonic deadline (ns) at which a throttled complete frame becomes due,
    // or 0 when nothing is pending. Idle (paused) workers bound their wait with it.
    uint64_t pending_deadline_ns() const noexcept {
        if (!pending_) return 0u;
        return has_committed_ ? last_commit_ns_ + cfg_.min_commit_interval_ns : 1u;
    }

    ipc::VgaSignal signal() const noexcept { return signal_; }
    uint64_t frames_decoded() const noexcept { return frames_decoded_; }
    uint64_t frames_dropped() const noexcept { return frames_dropped_; }
    uint64_t commits() const noexcept { return commits_; }
    LockInfo locked_info() const noexcept {
        LockInfo li{};
        li.locked = locked_;
        li.standard = (lock_flags_ & ipc::kVgaFrameStandardTiming) != 0u;
        li.timing_id = timing_id_;
        li.width = width_;
        li.height = height_;
        li.cpp_q8 = cpp_q8_;
        li.line_clocks = L_lock_;
        li.hsync_clocks = S_lock_;
        li.v_total = Vt_lock_;
        li.v_sync = VS_lock_;
        li.flags = lock_flags_;
        return li;
    }

private:
    struct Tuple {
        uint32_t l_min{0}, l_max{0}, s{0}, vt{0}, vs{0};
        uint8_t hs_idle{1}, vs_idle{1};
        bool operator==(const Tuple&) const = default;
    };

    uint64_t now() const noexcept {
        if (cfg_.now_fn != nullptr) return cfg_.now_fn();
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch())
                                         .count());
    }

    void set_signal(ipc::VgaSignal s) noexcept {
        if (signal_ != s) {
            signal_ = s;
            ipc::set_vga_live_signal(region_, s);
        }
    }

    void reset_polarity() noexcept {
        hs_idle_ = 1u;
        vs_idle_ = 1u;
        hs_transitions_ = 0u;
        vs_transitions_ = 0u;
        hs_run_ = 0u;
        vs_run_ = 0u;
        hs_last_run_ = {0u, 0u};
        vs_last_run_ = {0u, 0u};
    }

    // Drop any lock and restart geometry measurement from the next vsync lead.
    void reset_measure() noexcept {
        if (locked_ && pending_) {
            // The pending frame belongs to the lock that just ended; never publish it later.
            pending_ = false;
            ++frames_dropped_;
            region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
        }
        locked_ = false;
        is_bulk_eligible_ = false;
        s_mismatch_ = 0u;
        frame_bad_ = false;
        have_hs_lead_ = false;
        have_vs_lead_ = false;
        have_prev_tuple_ = false;
        mismatch_ = 0u;
        in_active_ = false;
        next_sample_ = UINT32_MAX;
        hs_leads_since_vs_ = 0u;
        vs_lines_ = 0u;
        frame_l_min_ = UINT32_MAX;
        frame_l_max_ = 0u;
        cur_s_ = 0u;
        res_seen_ = false;
        lat_ok_ = {true, true, true};
        res_ = {0u, 0u, 0u};
        raw_phase_ = 0u;
        raw_phase_valid_ = false;
        line_k_ = 0;
        rows_done_ = 0u;
        last_partial_rows_ = 0u;
        nonblack_ = false;
        row_nonblack_ = false;
    }

    // Records one raw-level run on a sync line and returns its idle level once
    // it has toggled at least 4 times: the level with the longer last run.
    static void track_run(bool raw, bool prev_raw, uint32_t& run, std::array<uint32_t, 2>& last_run,
                          uint32_t& transitions, uint8_t& idle, bool& changed) noexcept {
        changed = false;
        if (raw == prev_raw) {
            if (run != UINT32_MAX) ++run;
            return;
        }
        last_run[prev_raw ? 1u : 0u] = run;
        run = 1u;
        if (transitions != UINT32_MAX) ++transitions;
        if (transitions >= 4u) {
            const uint8_t next = last_run[1] >= last_run[0] ? 1u : 0u;
            if (next != idle) {
                idle = next;
                changed = true;
            }
        }
    }

    void tick(uint32_t rgb, bool hs_raw, bool vs_raw, uint64_t t_ps) noexcept {
        // 1. Polarity (pulse = the shorter phase); a change restarts measurement.
        bool hs_pol_changed = false, vs_pol_changed = false;
        track_run(hs_raw, prev_hs_raw_, hs_run_, hs_last_run_, hs_transitions_, hs_idle_, hs_pol_changed);
        track_run(vs_raw, prev_vs_raw_, vs_run_, vs_last_run_, vs_transitions_, vs_idle_, vs_pol_changed);
        if (hs_pol_changed || vs_pol_changed) {
            reset_measure();
            if (signal_ == ipc::VgaSignal::Locked) set_signal(ipc::VgaSignal::Locking);
        }
        const bool hs_act = hs_raw != (hs_idle_ != 0u);
        const bool vs_act = vs_raw != (vs_idle_ != 0u);
        const bool prev_hs_act = prev_hs_raw_ != (hs_idle_ != 0u);
        const bool prev_vs_act = prev_vs_raw_ != (vs_idle_ != 0u);

        // 2. No-signal detection.
        if (hs_raw != prev_hs_raw_) {
            clks_since_hs_toggle_ = 0u;
        } else if (clks_since_hs_toggle_ != UINT32_MAX) {
            ++clks_since_hs_toggle_;
        }
        if (vs_raw != prev_vs_raw_) {
            clks_since_vs_toggle_ = 0u;
        } else if (clks_since_vs_toggle_ != UINT32_MAX) {
            ++clks_since_vs_toggle_;
        }
        prev_hs_raw_ = hs_raw;
        prev_vs_raw_ = vs_raw;
        if (clks_since_hs_toggle_ > kNoSignalClocks) {
            if (signal_ != ipc::VgaSignal::NoSignal) {
                reset_measure();
                reset_polarity();
                set_signal(ipc::VgaSignal::NoSignal);
            }
            return;
        }
        if (clks_since_vs_toggle_ > kHsyncOnlyClocks) {
            if (signal_ != ipc::VgaSignal::HsyncOnly) {
                reset_measure();
                set_signal(ipc::VgaSignal::HsyncOnly);
            }
        } else if (signal_ == ipc::VgaSignal::NoSignal || signal_ == ipc::VgaSignal::HsyncOnly) {
            if (hs_transitions_ >= 2u) set_signal(ipc::VgaSignal::Locking);
        }

        // 3. Hsync lead / trail.
        if (hs_act && !prev_hs_act) {
            on_hs_lead(vs_act);
            clk_in_line_ = 0u;
        } else if (clk_in_line_ != UINT32_MAX) {
            ++clk_in_line_;
        }
        if (!hs_act && prev_hs_act) {
            cur_s_ = clk_in_line_;
            if (locked_) {
                const uint32_t sd = cur_s_ > S_lock_ ? cur_s_ - S_lock_ : S_lock_ - cur_s_;
                if (sd > 1u) {
                    if (++s_mismatch_ >= 2u) relock();
                } else {
                    s_mismatch_ = 0u;
                }
            }
        }

        // 4. Vsync lead.
        if (vs_act && !prev_vs_act) {
            on_vs_lead(t_ps);
        }

        // 5. Measuring: RGB transition lattice relative to the hsync lead.
        if (!locked_) {
            if (rgb != prev_rgb_ && have_hs_lead_) {
                const uint32_t o = clk_in_line_;
                for (std::size_t i = 0u; i < 3u; ++i) {
                    const uint32_t k = 2u << i; // 2, 4, 8
                    if (!res_seen_) {
                        res_[i] = o % k;
                    } else if (o % k != res_[i]) {
                        lat_ok_[i] = false;
                    }
                }
                res_seen_ = true;
            }
        } else {
            // 6. Locked: revalidate raw raster divider if live RGB transitions break the phase lattice.
            if ((lock_flags_ & ipc::kVgaFrameRawRaster) != 0u && cfg_.cpp_override == 0u && cpp_q8_ > 256u &&
                rgb != prev_rgb_ && clk_in_line_ >= S_lock_) {
                const uint32_t cpp = cpp_q8_ / 256u;
                const uint32_t r = clk_in_line_ % cpp;
                if (!raw_phase_valid_) {
                    raw_phase_ = r;
                    raw_phase_valid_ = true;
                } else if (r != raw_phase_) {
                    relock();
                }
            }
            if (locked_ && in_active_ && clk_in_line_ == next_sample_) {
                // 7. Store one sample per pixel.
                back_[row_base_ + px_] = static_cast<uint16_t>(rgb);
                if (rgb != 0u) row_nonblack_ = true;
                next_sample_ = (++px_ < width_) ? sample_clk_[px_] : UINT32_MAX;
            }
        }
        prev_rgb_ = rgb;
    }

    void on_hs_lead(bool vs_act) noexcept {
        const uint32_t L = clk_in_line_ == UINT32_MAX ? UINT32_MAX : clk_in_line_ + 1u;
        if (hs_leads_since_vs_ != UINT32_MAX) ++hs_leads_since_vs_;
        if (vs_act) ++vs_lines_;
        if (have_hs_lead_) {
            if (L < frame_l_min_) frame_l_min_ = L;
            if (L > frame_l_max_) frame_l_max_ = L;
        }
        have_hs_lead_ = true;
        if (!locked_) {
            return;
        }
        const uint32_t diff = L > L_lock_ ? L - L_lock_ : L_lock_ - L;
        if (diff > 1u) {
            if (++mismatch_ >= 2u) {
                relock();
                return;
            }
        } else {
            mismatch_ = 0u;
        }
        if (in_active_) {
            if (px_ < width_) {
                frame_bad_ = true; // truncated scanline: never publish stale pixels as complete or partial
            } else if (!frame_bad_) {
                if (row_nonblack_) nonblack_ = true;
                rows_done_ = static_cast<uint32_t>(y_) + 1u;
            }
        }
        ++line_k_;
        if (line_k_ > static_cast<int64_t>(Vt_lock_) + 8) {
            relock();
            return;
        }
        y_ = line_k_ - static_cast<int64_t>(y_offset_);
        in_active_ = y_ >= 0 && y_ < static_cast<int64_t>(height_);
        row_nonblack_ = false;
        if (in_active_) {
            row_base_ = static_cast<uint32_t>(y_) * width_;
            px_ = 0u;
            next_sample_ = sample_clk_[0];
        } else {
            next_sample_ = UINT32_MAX;
        }
    }

    void relock() noexcept {
        reset_measure();
        set_signal(ipc::VgaSignal::Locking);
    }

    void on_vs_lead(uint64_t t_ps) noexcept {
        region_.control.last_sync_sim_ps.store(t_ps, std::memory_order_relaxed);
        const uint32_t vt = hs_leads_since_vs_;
        const uint32_t vs = vs_lines_;
        hs_leads_since_vs_ = 0u;
        vs_lines_ = 0u;
        if (locked_) {
            if (vt != Vt_lock_ || vs != VS_lock_) {
                relock();
                start_frame_measure();
                return;
            }
            if (in_active_) {
                if (px_ < width_) {
                    frame_bad_ = true;
                } else if (!frame_bad_) {
                    if (row_nonblack_) nonblack_ = true;
                    rows_done_ = static_cast<uint32_t>(y_) + 1u;
                }
            }
            frame_end(t_ps);
            align_line();
            return;
        }
        if (have_vs_lead_ && frame_l_min_ != UINT32_MAX && hs_transitions_ >= 4u && vs_transitions_ >= 4u) {
            Tuple t{frame_l_min_, frame_l_max_, cur_s_, vt, vs, hs_idle_, vs_idle_};
            evaluate_lock(t);
        }
        start_frame_measure();
        if (locked_) {
            align_line();
        }
    }

    void start_frame_measure() noexcept {
        have_vs_lead_ = true;
        frame_l_min_ = UINT32_MAX;
        frame_l_max_ = 0u;
    }

    // The in-progress line is k=0 unless the vsync lead falls in the second half
    // of its sampled window. That covers RTL that bumps vcount at hsync start
    // (lead at clock 0), at the hcount wrap / first active pixel, or at the end
    // of active video; for a raw raster the window also spans the back porch.
    void align_line() noexcept {
        const uint32_t mid = sample_clk_[0] + (sample_clk_[width_ - 1u] - sample_clk_[0]) / 2u;
        line_k_ = (clk_in_line_ <= mid) ? 0 : -1;
        in_active_ = false;
        next_sample_ = UINT32_MAX;
        rows_done_ = 0u;
        last_partial_rows_ = 0u;
        nonblack_ = false;
        row_nonblack_ = false;
        frame_bad_ = false;
    }

    void evaluate_lock(const Tuple& t) noexcept {
        if (t.l_max - t.l_min > 1u) {
            have_prev_tuple_ = false;
            set_signal(ipc::VgaSignal::Locking);
            return;
        }
        const uint32_t L_safe = t.l_min;
        const uint32_t L = t.l_max;
        if (L > kMaxLineClocks || t.s == 0u || t.s >= L_safe || t.vt <= t.vs || t.vs == 0u) {
            have_prev_tuple_ = false;
            set_signal(ipc::VgaSignal::OutOfRange);
            return;
        }
        const uint32_t pol_flags = (t.hs_idle == 0u ? ipc::kVgaFrameHsyncPositive : 0u) |
                                   (t.vs_idle == 0u ? ipc::kVgaFrameVsyncPositive : 0u);
        const uint32_t ovr_flag = cfg_.cpp_override != 0u ? ipc::kVgaFrameCppOverride : 0u;
        // Standard table: one strictly matching frame is enough.
        for (const auto& m : ipc::kVgaModes) {
            const uint32_t ht = m.h_total();
            if ((static_cast<uint64_t>(L) * 256u) % ht != 0u) continue;
            const uint32_t cpp_q8 = static_cast<uint32_t>(static_cast<uint64_t>(L) * 256u / ht);
            if (cpp_q8 < 256u || cpp_q8 > 4096u || cpp_q8 % 128u != 0u) continue;
            if (cfg_.cpp_override != 0u && cpp_q8 != cfg_.cpp_override * 256u) continue;
            const int64_t sdiff = static_cast<int64_t>(t.s) * 256 - static_cast<int64_t>(m.h_sync) * cpp_q8;
            if (sdiff > 256 || sdiff < -256) continue;
            if (t.vt != m.v_total() || t.vs != m.v_sync) continue;
            raw_phase_ = 0u;
            raw_phase_valid_ = false;
            install_lock(t, m.h_act, m.v_act, cpp_q8, (uint32_t{m.h_sync} + m.h_bp) * cpp_q8,
                         uint32_t{m.v_sync} + m.v_bp, m.id,
                         ipc::kVgaFrameStandardTiming | pol_flags | ovr_flag,
                         m.h_total(), m.h_sync, m.h_bp, m.v_bp);
            return;
        }
        // Raw raster: two consecutive identical frames.
        if (!have_prev_tuple_ || !(prev_tuple_ == t)) {
            prev_tuple_ = t;
            have_prev_tuple_ = true;
            set_signal(ipc::VgaSignal::Locking);
            return;
        }
        uint32_t cpp = cfg_.cpp_override;
        if (cpp == 0u) {
            cpp = 1u;
            if (res_seen_) {
                for (std::size_t i = 3u; i-- > 0u;) {
                    const uint32_t k = 2u << i;
                    if (lat_ok_[i] && L_safe % k == 0u && t.s % k == 0u) {
                        cpp = k;
                        raw_phase_ = res_[i];
                        break;
                    }
                }
                raw_phase_valid_ = (cpp > 1u);
            } else {
                for (const uint32_t k : {1u, 2u, 4u, 8u}) {
                    if (L_safe % k == 0u && t.s % k == 0u && (L_safe - t.s) / k <= ipc::kVgaMaxWidth) {
                        cpp = k;
                        break;
                    }
                }
                raw_phase_valid_ = false;
            }
        } else {
            raw_phase_ = 0u;
            raw_phase_valid_ = false;
        }
        const uint32_t width = (L_safe - t.s) / cpp;
        const uint32_t height = t.vt - t.vs;
        if (width == 0u || width > ipc::kVgaMaxWidth || height == 0u || height > ipc::kVgaMaxHeight) {
            have_prev_tuple_ = false;
            set_signal(ipc::VgaSignal::OutOfRange);
            return;
        }
        install_lock(t, width, height, cpp * 256u, t.s * 256u, t.vs, 0u,
                     ipc::kVgaFrameRawRaster | pol_flags | ovr_flag, L_safe / cpp, t.s / cpp, 0u, 0u);
    }

    void install_lock(const Tuple& t, uint32_t width, uint32_t height, uint32_t cpp_q8, uint32_t active_start_q8,
                      uint32_t y_offset, uint32_t timing_id, uint32_t flags, uint32_t h_total_px,
                      uint32_t h_sync_px, uint32_t h_back_px, uint32_t v_back) noexcept {
        // Sample-phase residue absorbs a one-clock RGB pipeline skew.
        int32_t r = 0;
        if (cpp_q8 % 256u == 0u) {
            const uint32_t cpp = cpp_q8 / 256u;
            for (std::size_t i = 0u; i < 3u; ++i) {
                if ((2u << i) == cpp && lat_ok_[i] && res_seen_) {
                    const auto rr = static_cast<int32_t>(res_[i]);
                    r = rr <= static_cast<int32_t>(cpp / 2u) ? rr : rr - static_cast<int32_t>(cpp);
                }
            }
        }
        const bool is_raw = (flags & ipc::kVgaFrameRawRaster) != 0u;
        const int64_t first = is_raw ? static_cast<int64_t>(t.s) : 0;
        const int64_t last = static_cast<int64_t>(is_raw ? t.l_min : t.l_max) - 1;
        for (uint32_t p = 0u; p < width; ++p) {
            const int64_t c = static_cast<int64_t>((static_cast<uint64_t>(active_start_q8) +
                                                    static_cast<uint64_t>(p) * cpp_q8 + cpp_q8 / 2u) >> 8u) + r;
            // Keep raw-raster samples inside [t.s, L_safe - 1] even with a phase residue.
            const uint32_t sc = static_cast<uint32_t>(c < first ? first : (c > last ? last : c));
            sample_clk_[p] = sc;
            sample_clk_u16_[p] = static_cast<uint16_t>(sc);
        }
        locked_ = true;
        is_bulk_eligible_ = ((flags & ipc::kVgaFrameRawRaster) == 0u || cfg_.cpp_override != 0u || cpp_q8 <= 256u);
        width_ = width;
        height_ = height;
        cpp_q8_ = cpp_q8;
        y_offset_ = y_offset;
        timing_id_ = timing_id;
        lock_flags_ = flags;
        L_lock_ = t.l_max;
        S_lock_ = t.s;
        Vt_lock_ = t.vt;
        VS_lock_ = t.vs;
        h_total_px_ = h_total_px;
        h_sync_px_ = h_sync_px;
        h_back_px_ = h_back_px;
        v_back_ = v_back;
        mismatch_ = 0u;
        set_signal(ipc::VgaSignal::Locked);
    }

    ipc::VgaFrameInfo make_info(uint64_t t_ps, uint32_t rows, uint32_t extra_flags, uint64_t seq) const noexcept {
        ipc::VgaFrameInfo info{};
        info.frame_seq = seq;
        info.sim_time_ps = t_ps;
        info.width = width_;
        info.height = height_;
        info.rows_valid = rows;
        info.flags = lock_flags_ | extra_flags | (!nonblack_ ? ipc::kVgaFrameBlack : 0u);
        info.h_total_px = h_total_px_;
        info.v_total_lines = Vt_lock_;
        info.h_sync_px = h_sync_px_;
        info.v_sync_lines = VS_lock_;
        info.h_back_px = h_back_px_;
        info.v_back_lines = v_back_;
        info.line_clocks = L_lock_;
        info.cpp_q8 = cpp_q8_;
        info.timing_id = timing_id_;
        info.signal = static_cast<uint32_t>(ipc::VgaSignal::Locked);
        return info;
    }

    void frame_end(uint64_t t_ps) noexcept {
        if (frame_bad_ || rows_done_ < height_) {
            // A truncated active scanline or incomplete frame left stale pixels: drop the frame, keep the lock.
            ++frames_dropped_;
            region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
            return;
        }
        ready_info_ = make_info(t_ps, height_, ipc::kVgaFrameComplete, ++frames_decoded_);
        std::swap(back_, ready_);
        if (pending_) {
            ++frames_dropped_;
        }
        pending_ = true;
        last_frame_t_ps_ = t_ps;
        const uint64_t n = now();
        if (!has_committed_ || n - last_commit_ns_ >= cfg_.min_commit_interval_ns) {
            commit_ready(n);
        } else {
            region_.control.frames_decoded.store(frames_decoded_, std::memory_order_relaxed);
            region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
        }
    }

    void publish(const ipc::VgaFrameInfo& base, const uint16_t* px, uint64_t now_ns) noexcept {
        ipc::VgaFrameInfo info = base;
        info.content_fnv1a64 = ipc::vga_fnv1a64(px, static_cast<std::size_t>(info.width) * info.rows_valid);
        ipc::publish_vga_frame(region_, info, px);
        region_.control.frames_decoded.store(frames_decoded_, std::memory_order_relaxed);
        region_.control.frames_dropped.store(frames_dropped_, std::memory_order_relaxed);
        last_commit_ns_ = now_ns;
        has_committed_ = true;
        ++commits_;
    }

    void commit_ready(uint64_t now_ns) noexcept {
        publish(ready_info_, ready_.get(), now_ns);
        pending_ = false;
    }

    void commit_partial(uint64_t now_ns) noexcept {
        const auto info = make_info(region_.control.last_sync_sim_ps.load(std::memory_order_relaxed), rows_done_,
                                    ipc::kVgaFramePartial, frames_decoded_ + 1u);
        publish(info, back_.get(), now_ns);
        last_partial_rows_ = rows_done_;
    }

    ipc::VgaVisualRegion& region_;
    VgaCaptureConfig cfg_;
    std::unique_ptr<uint16_t[]> back_, ready_;
    std::array<uint32_t, ipc::kVgaMaxWidth> sample_clk_{};
    std::array<uint16_t, ipc::kVgaMaxWidth> sample_clk_u16_{};

    // Edge sampler.
    bool prev_clk_{false};
    uint32_t held_rgb_{0};
    uint8_t held_hs_{0}, held_vs_{0};

    // Raw history and polarity.
    bool prev_hs_raw_{false}, prev_vs_raw_{false};
    uint32_t prev_rgb_{0};
    uint8_t hs_idle_{1}, vs_idle_{1};
    uint32_t hs_transitions_{0}, vs_transitions_{0}, hs_run_{0}, vs_run_{0};
    std::array<uint32_t, 2> hs_last_run_{}, vs_last_run_{};
    uint32_t clks_since_hs_toggle_{0}, clks_since_vs_toggle_{0};
    ipc::VgaSignal signal_{ipc::VgaSignal::NoSignal};

    // Measurement.
    uint32_t clk_in_line_{UINT32_MAX};
    bool have_hs_lead_{false}, have_vs_lead_{false}, have_prev_tuple_{false};
    uint32_t hs_leads_since_vs_{0}, vs_lines_{0}, frame_l_min_{UINT32_MAX}, frame_l_max_{0}, cur_s_{0};
    Tuple prev_tuple_{};
    bool res_seen_{false};
    std::array<bool, 3> lat_ok_{true, true, true};
    std::array<uint32_t, 3> res_{};
    uint32_t raw_phase_{0};
    bool raw_phase_valid_{false};

    // Lock.
    bool locked_{false};
    bool is_bulk_eligible_{false};
    bool bulk_armed_{false};
    uint32_t bulk_start_clk_in_line_{0};
    uint32_t mismatch_{0}, s_mismatch_{0};
    bool frame_bad_{false};
    uint32_t width_{0}, height_{0}, cpp_q8_{0}, y_offset_{0}, timing_id_{0}, lock_flags_{0};
    uint32_t L_lock_{0}, S_lock_{0}, Vt_lock_{0}, VS_lock_{0};
    uint32_t h_total_px_{0}, h_sync_px_{0}, h_back_px_{0}, v_back_{0};

    // Raster position.
    int64_t line_k_{0}, y_{0};
    bool in_active_{false};
    uint32_t row_base_{0}, px_{0}, next_sample_{UINT32_MAX};
    uint32_t rows_done_{0}, last_partial_rows_{0};
    bool nonblack_{false}, row_nonblack_{false};

    // Commit.
    ipc::VgaFrameInfo ready_info_{};
    bool pending_{false}, has_committed_{false};
    uint64_t last_commit_ns_{0}, last_frame_t_ps_{0};
    uint64_t frames_decoded_{0}, frames_dropped_{0}, commits_{0};
};

// poll(2) timeout for an otherwise idle worker: -1 when no VGA frame is pending,
// else the milliseconds until it is due (rounded up, at least 0).
inline int vga_idle_timeout_ms(const VgaCapture& vga, uint64_t now_ns) noexcept {
    const uint64_t due = vga.pending_deadline_ns();
    if (due == 0u) return -1;
    if (due <= now_ns) return 0;
    const uint64_t ms = (due - now_ns + 999'999u) / 1'000'000u;
    return ms > 60'000u ? 60'000 : static_cast<int>(ms);
}

} // namespace vzlab::worker
