#pragma once
// Phase 7 M4: SystemC-free VGA raster decoder shared by the PL and ARM workers.
//
// The worker calls on_eval() after every model evaluation. Exactly one sample is
// taken per rising clock edge, using the values held through the elapsed cycle,
// so delta re-evaluations and AXI-triggered evaluations never add samples.
// All buffers are allocated once in the constructor: on_eval(), poll(), and
// every commit are allocation-free.

#include "ipc/vga_visual.hpp"
#include "model/private_abi.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vzlab::worker {

struct VgaCaptureConfig {
    uint64_t min_commit_interval_ns{16'666'667}; // VZLAB_VGA_COMMIT=every-frame -> 0
    uint64_t partial_after_ns{250'000'000};      // progressive "scanning" commit for slow sims; 0 disables
    uint32_t cpp_override{0};                    // VZLAB_VGA_CLKS_PER_PIXEL=1..16
    uint64_t (*now_fn)() noexcept{nullptr};      // tests inject a fake monotonic clock

    static VgaCaptureConfig from_env();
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

    VgaCapture(ipc::VgaVisualRegion& region, VgaCaptureConfig cfg);
    VgaCapture(const VgaCapture&) = delete;
    VgaCapture& operator=(const VgaCapture&) = delete;

    // Called after every model evaluation; inline fast-check avoids call overhead on non-rising edges.
    void on_eval(bool clk, uint32_t rgb12, uint8_t hs, uint8_t vs, uint64_t t_ps) noexcept {
        if (clk && !prev_clk_) {
            tick(held_rgb_, held_hs_ != 0u, held_vs_ != 0u, t_ps);
        }
        prev_clk_ = clk;
        held_rgb_ = rgb12 & 0xFFFu;
        held_hs_ = static_cast<uint8_t>(hs & 1u);
        held_vs_ = static_cast<uint8_t>(vs & 1u);
    }

    // Export/commit/edge-handoff locked bulk-counter capture state for the C11 fast-batch ABI.
    void begin_bulk(vzlab_vga_bulk_state& bulk) noexcept;
    void commit_bulk(const vzlab_vga_bulk_state& bulk) noexcept;
    void handle_bulk_edge(vzlab_vga_bulk_state& bulk,
                          uint64_t rise_time_ps,
                          uint32_t edge_rgb12,
                          uint8_t edge_hs,
                          uint8_t edge_vs) noexcept;

    // Called from the worker publish path; O(1) unless a commit is due.
    void poll(uint64_t now_ns) noexcept {
        if (pending_) {
            if (!has_committed_ || now_ns - last_commit_ns_ >= cfg_.min_commit_interval_ns) {
                commit_ready(now_ns);
            }
            return;
        }
        if (locked_ && cfg_.partial_after_ns != 0u &&
            (!has_committed_ || now_ns - last_commit_ns_ >= cfg_.partial_after_ns) &&
            rows_done_ > last_partial_rows_) {
            commit_partial(now_ns);
        }
    }

    // Monotonic deadline (ns) at which a throttled complete frame becomes due, or 0 when none pending.
    uint64_t pending_deadline_ns() const noexcept {
        if (!pending_) return 0u;
        return has_committed_ ? last_commit_ns_ + cfg_.min_commit_interval_ns : 1u;
    }

    ipc::VgaSignal signal() const noexcept { return signal_; }
    uint64_t frames_decoded() const noexcept { return frames_decoded_; }
    uint64_t frames_dropped() const noexcept { return frames_dropped_; }
    uint64_t commits() const noexcept { return commits_; }
    LockInfo locked_info() const noexcept;

private:
    struct Tuple {
        uint32_t l_min{0}, l_max{0}, s{0}, vt{0}, vs{0};
        uint8_t hs_idle{1}, vs_idle{1};
        bool operator==(const Tuple&) const = default;
    };

    uint64_t now() const noexcept;
    void set_signal(ipc::VgaSignal s) noexcept;
    void reset_polarity() noexcept;
    void reset_measure() noexcept;
    static void track_run(bool raw, bool prev_raw, uint32_t& run, std::array<uint32_t, 2>& last_run,
                          uint32_t& transitions, uint8_t& idle, bool& changed) noexcept;
    void tick(uint32_t rgb, bool hs_raw, bool vs_raw, uint64_t t_ps) noexcept;
    void on_hs_lead(bool vs_act) noexcept;
    void relock() noexcept;
    void on_vs_lead(uint64_t t_ps) noexcept;
    void start_frame_measure() noexcept;
    void align_line() noexcept;
    void evaluate_lock(const Tuple& t) noexcept;
    void install_lock(const Tuple& t, uint32_t width, uint32_t height, uint32_t cpp_q8,
                      uint32_t active_start_q8, uint32_t y_offset, uint32_t timing_id,
                      uint32_t flags, uint32_t h_total_px, uint32_t h_sync_px,
                      uint32_t h_back_px, uint32_t v_back) noexcept;
    ipc::VgaFrameInfo make_info(uint64_t t_ps, uint32_t rows, uint32_t extra_flags, uint64_t seq) const noexcept;
    void frame_end(uint64_t t_ps) noexcept;
    void publish(const ipc::VgaFrameInfo& base, const uint16_t* px, uint64_t now_ns) noexcept;
    void commit_ready(uint64_t now_ns) noexcept;
    void commit_partial(uint64_t now_ns) noexcept;

    ipc::VgaVisualRegion& region_;
    VgaCaptureConfig cfg_;
    std::unique_ptr<uint16_t[]> back_, ready_;
    std::array<uint16_t, ipc::kVgaMaxWidth> sample_clk_{};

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
