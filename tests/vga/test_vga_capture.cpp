// Phase 7 M4a unit tests: companion VGA region layout/seqlock and the
// VgaCapture decoder driven by a synthetic per-clock raster.

#include "bench/3d/vga_test_pattern.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"
#include "worker/vga_capture.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Allocation counter for vga.zero-alloc (replacement is program-wide but only
// counts while armed).
namespace {
std::atomic<bool> g_alloc_armed{false};
std::atomic<uint64_t> g_alloc_count{0};
void* counted_alloc(std::size_t n, std::size_t align) {
    if (g_alloc_armed.load(std::memory_order_relaxed)) g_alloc_count.fetch_add(1u, std::memory_order_relaxed);
    if (n == 0u) n = 1u;
    void* p = nullptr;
    if (align <= alignof(std::max_align_t)) {
        p = std::malloc(n);
    } else if (posix_memalign(&p, align, n) != 0) {
        p = nullptr;
    }
    if (p == nullptr) throw std::bad_alloc();
    return p;
}
} // namespace
void* operator new(std::size_t n) { return counted_alloc(n, alignof(std::max_align_t)); }
void* operator new[](std::size_t n) { return counted_alloc(n, alignof(std::max_align_t)); }
void* operator new(std::size_t n, std::align_val_t a) { return counted_alloc(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return counted_alloc(n, static_cast<std::size_t>(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

namespace {
using namespace vzlab;
using ipc::VgaFrameInfo;
using ipc::VgaVisualRegion;
namespace pat = vzlab::bench::vga;

void check(bool condition, const std::string& msg) {
    if (!condition) throw std::runtime_error("ASSERT FAILED: " + msg);
}

struct RegionBox {
    VgaVisualRegion* r{nullptr};
    explicit RegionBox(uint32_t gen = 7u) {
        void* mem = nullptr;
        if (posix_memalign(&mem, 64u, sizeof(VgaVisualRegion)) != 0) throw std::bad_alloc();
        r = ipc::init_vga_visual_region(mem, gen);
    }
    ~RegionBox() { std::free(r); }
    RegionBox(const RegionBox&) = delete;
    RegionBox& operator=(const RegionBox&) = delete;
};

using PatternFn = uint16_t (*)(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
uint16_t bars_fn(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { return pat::vga_bars_pixel(x, y, w, h); }
uint16_t black_fn(uint32_t, uint32_t, uint32_t, uint32_t) { return 0u; }

struct RasterSpec {
    uint32_t h_act, h_fp, h_sync, h_bp, v_act, v_fp, v_sync, v_bp;
    uint8_t cpp[4]{4, 0, 0, 0}; // clocks per pixel, cycling by pixel index
    uint32_t cpp_n{1};
    bool hpos{false}, vpos{false};
    uint32_t skew{0}; // extra RGB register stages vs sync
    PatternFn fn{bars_fn};

    uint32_t h_total() const { return h_act + h_fp + h_sync + h_bp; }
    uint32_t v_total() const { return v_act + v_fp + v_sync + v_bp; }
    uint64_t line_clocks() const {
        uint64_t n = 0;
        for (uint32_t p = 0; p < h_total(); ++p) n += cpp[p % cpp_n];
        return n;
    }
    uint64_t frame_clocks() const { return line_clocks() * v_total(); }
};

RasterSpec mode_spec(uint32_t id, uint32_t div) {
    const auto* m = ipc::find_vga_mode(id);
    RasterSpec s{m->h_act, m->h_fp, m->h_sync, m->h_bp, m->v_act, m->v_fp, m->v_sync, m->v_bp};
    s.cpp[0] = static_cast<uint8_t>(div);
    return s;
}

// Per-clock generator; hc==0 is the first active pixel and vc increments at the
// hc wrap (matches tests/vga/fixtures/vga_bars_core.v). Allocation-free.
class Raster {
public:
    explicit Raster(const RasterSpec& s) : s_(s) {}
    struct Out { uint32_t rgb; uint8_t hs, vs; };
    Out next() {
        const bool act = hc_ < s_.h_act && vc_ < s_.v_act;
        const uint32_t rgb_now = act ? s_.fn(hc_, vc_, s_.h_act, s_.v_act) : 0u;
        const bool hp = hc_ >= s_.h_act + s_.h_fp && hc_ < s_.h_act + s_.h_fp + s_.h_sync;
        const bool vp = vc_ >= s_.v_act + s_.v_fp && vc_ < s_.v_act + s_.v_fp + s_.v_sync;
        Out o{};
        o.hs = static_cast<uint8_t>(s_.hpos ? hp : !hp);
        o.vs = static_cast<uint8_t>(s_.vpos ? vp : !vp);
        delay_[wr_ & 7u] = rgb_now;
        o.rgb = delay_[(wr_ - s_.skew) & 7u];
        ++wr_;
        if (++sub_ >= s_.cpp[hc_ % s_.cpp_n]) {
            sub_ = 0;
            if (++hc_ >= s_.h_total()) {
                hc_ = 0;
                if (++vc_ >= s_.v_total()) vc_ = 0;
            }
        }
        return o;
    }
    void respec(const RasterSpec& s) { s_ = s; hc_ = vc_ = sub_ = 0; }

private:
    RasterSpec s_;
    uint32_t hc_{0}, vc_{0}, sub_{0};
    uint32_t delay_[8]{};
    uint32_t wr_{0};
};

struct Driver {
    worker::VgaCapture& cap;
    Raster& raster;
    uint64_t t_ps{0};
    void clocks(uint64_t n) {
        for (uint64_t i = 0; i < n; ++i) {
            const auto o = raster.next();
            cap.on_eval(true, o.rgb, o.hs, o.vs, t_ps);
            t_ps += 5000;
            cap.on_eval(false, o.rgb, o.hs, o.vs, t_ps);
            t_ps += 5000;
        }
    }
    void hold(uint64_t n, uint32_t rgb, uint8_t hs, uint8_t vs) {
        for (uint64_t i = 0; i < n; ++i) {
            cap.on_eval(true, rgb, hs, vs, t_ps);
            t_ps += 5000;
            cap.on_eval(false, rgb, hs, vs, t_ps);
            t_ps += 5000;
        }
    }
};

worker::VgaCaptureConfig every_frame() {
    worker::VgaCaptureConfig c{};
    c.min_commit_interval_ns = 0u;
    c.partial_after_ns = 0u;
    return c;
}

std::unique_ptr<uint16_t[]> g_frame;

VgaFrameInfo read_latest(const VgaVisualRegion& r) {
    if (!g_frame) g_frame = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    VgaFrameInfo info{};
    check(ipc::read_vga_frame(r, 0u, info, g_frame.get(), ipc::kVgaMaxPixels), "read_vga_frame returned no frame");
    check(info.content_fnv1a64 == ipc::vga_fnv1a64(g_frame.get(), std::size_t{info.width} * info.rows_valid),
          "published FNV matches pixels");
    return info;
}

// Decode `frames` frames of `spec` and return the last complete frame's info.
VgaFrameInfo decode(const RasterSpec& spec, uint32_t frames, worker::VgaCaptureConfig cfg = every_frame()) {
    RegionBox box;
    worker::VgaCapture cap(*box.r, cfg);
    Raster raster(spec);
    Driver d{cap, raster};
    d.clocks(spec.frame_clocks() * frames);
    check(cap.signal() == ipc::VgaSignal::Locked, "signal Locked");
    check(cap.frames_decoded() >= 1u, "decoded at least one frame");
    check(ipc::get_vga_live_signal(*box.r) == ipc::VgaSignal::Locked, "region live signal Locked");
    auto info = read_latest(*box.r);
    check((info.flags & ipc::kVgaFrameComplete) != 0u, "Complete flag");
    check(info.rows_valid == info.height, "full frame");
    return info;
}

void expect_pixels(const VgaFrameInfo& info, uint32_t w, uint32_t h, PatternFn fn, const char* what) {
    check(info.width == w && info.height == h,
          std::string(what) + ": dims " + std::to_string(info.width) + "x" + std::to_string(info.height));
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const uint16_t want = fn(x, y, w, h);
            const uint16_t got = g_frame[std::size_t{y} * w + x];
            if (want != got) {
                throw std::runtime_error(std::string("ASSERT FAILED: ") + what + ": pixel (" + std::to_string(x) + "," +
                                         std::to_string(y) + ") got " + std::to_string(got) + " want " +
                                         std::to_string(want));
            }
        }
    }
}

uint64_t reference_fnv(uint32_t w, uint32_t h) {
    auto ref = std::make_unique<uint16_t[]>(std::size_t{w} * h);
    pat::fill_vga_bars(w, h, ref.get());
    return ipc::vga_fnv1a64(ref.get(), std::size_t{w} * h);
}

// ---------------------------------------------------------------------------

void case_layout() {
    RegionBox box(42u);
    check(ipc::validate_vga_visual_header(box.r->header, 42u), "fresh header validates");
    check(!ipc::validate_vga_visual_header(box.r->header, 0u), "generation 0 rejected");
    check(!ipc::validate_vga_visual_header(box.r->header, 43u), "wrong generation rejected");
    auto bad = box.r->header;
    bad.magic_value ^= 1u;
    check(!ipc::validate_vga_visual_header(bad, 42u), "bad magic rejected");
    bad = box.r->header;
    bad.version = 2u;
    check(!ipc::validate_vga_visual_header(bad, 42u), "bad version rejected");
    bad = box.r->header;
    bad.region_bytes -= 64u;
    check(!ipc::validate_vga_visual_header(bad, 42u), "bad size rejected");
    bad = box.r->header;
    bad.slot_count = 2u;
    check(!ipc::validate_vga_visual_header(bad, 42u), "bad slot count rejected");
    check(ipc::get_vga_source_state(*box.r) == ipc::VgaSource::Unbound, "initial source Unbound");
    check(box.r->control.published_epoch.load() == 0u, "initial epoch 0");

    // memfd transport: worker RW map, client must be O_RDONLY.
    ipc::VgaMapping rw;
    std::string err;
    check(ipc::create_vga_visual_shared(9u, rw, err), "create_vga_visual_shared: " + err);
    check(rw.rw() != nullptr && rw.writable, "writable creator mapping");
    ipc::VgaMapping worker;
    check(ipc::map_vga_visual_fd(rw.fd, 9u, false, worker, err), "worker RW map: " + err);
    ipc::VgaMapping wrong;
    check(!ipc::map_vga_visual_fd(rw.fd, 10u, false, wrong, err), "stale generation rejected");
    ipc::Fd ro;
    check(ipc::reopen_vga_fd_readonly(rw.fd, ro, err), "reopen read-only: " + err);
    check((fcntl(ro.value, F_GETFL) & O_ACCMODE) == O_RDONLY, "reopened descriptor is O_RDONLY");
    // (a) Before seal_vga_visual_future_write, RO attach must reject the unsealed memfd.
    check(!ipc::map_vga_visual_fd(ro.value, 9u, true, wrong, err), "unsealed memfd rejected for read-only map");
    // Seal future writes + seals after RW mappings exist.
    check(ipc::seal_vga_visual_future_write(rw.fd, err), "seal_vga_visual_future_write: " + err);
    // (b) After seal_vga_visual_future_write, pre-existing RW mappings still write, RO attach succeeds,
    // and an O_RDWR descriptor is rejected by the O_ACCMODE == O_RDONLY check.
    check(!ipc::map_vga_visual_fd(rw.fd, 9u, true, wrong, err), "RW descriptor rejected for read-only map");
    ipc::VgaMapping client;
    check(ipc::map_vga_visual_fd(ro.value, 9u, true, client, err), "client RO map: " + err);
    check(client.rw() == nullptr && client.ro() != nullptr, "client mapping is read-only");
    check(!ipc::map_vga_visual_fd(ro.value, 9u, false, wrong, err), "RO descriptor rejected for RW map");
    ipc::set_vga_source_state(*worker.rw(), ipc::VgaSource::Live);
    check(ipc::get_vga_source_state(*client.ro()) == ipc::VgaSource::Live, "shared state visible to client");
    ipc::set_vga_source_state(*rw.rw(), ipc::VgaSource::Retired);
    check(ipc::get_vga_source_state(*client.ro()) == ipc::VgaSource::Retired, "creator RW mapping still writes after seal");
    // (c) Reopening ro_fd via /proc/self/fd/<ro_fd> with O_RDWR cannot mmap PROT_WRITE|MAP_SHARED or write().
    {
        char proc_path[64]{};
        std::snprintf(proc_path, sizeof(proc_path), "/proc/self/fd/%d", ro.value);
        ipc::Fd reopened_rw(::open(proc_path, O_RDWR | O_CLOEXEC));
        check(reopened_rw || errno == EACCES || errno == EPERM, "proc/self/fd O_RDWR open either succeeds or is denied");
        if (reopened_rw) {
            void* bad_map =
                ::mmap(nullptr, sizeof(VgaVisualRegion), PROT_READ | PROT_WRITE, MAP_SHARED, reopened_rw.value, 0);
            check(bad_map == MAP_FAILED && errno == EPERM,
                  "O_RDWR reopen mmap PROT_WRITE|MAP_SHARED rejected with EPERM");
            if (bad_map != MAP_FAILED) ::munmap(bad_map, sizeof(VgaVisualRegion));
            const uint8_t byte = 0u;
            const ssize_t wr = ::write(reopened_rw.value, &byte, 1u);
            check(wr == -1 && errno == EPERM, "O_RDWR reopen write() rejected with EPERM");
        }
    }
    // Not a memfd: a pipe end has no seals.
    int pfd[2];
    check(pipe(pfd) == 0, "pipe");
    check(!ipc::map_vga_visual_fd(pfd[0], 9u, true, wrong, err), "non-memfd rejected");
    ::close(pfd[0]);
    ::close(pfd[1]);
}

void case_seqlock() {
    RegionBox box;
    auto& r = *box.r;
    constexpr uint32_t w = 320u, h = 240u;
    auto a = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    auto b = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    for (uint32_t i = 0; i < w * h; ++i) {
        a[i] = 0x111u;
        b[i] = 0xEEEu;
    }
    const uint64_t fa = ipc::vga_fnv1a64(a.get(), w * h), fb = ipc::vga_fnv1a64(b.get(), w * h);
    std::atomic<bool> stop{false};
    std::thread writer([&] {
        uint64_t n = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            VgaFrameInfo info{};
            info.width = w;
            info.height = h;
            info.rows_valid = h;
            info.frame_seq = ++n;
            const bool odd = (n & 1u) != 0u;
            info.content_fnv1a64 = odd ? fa : fb;
            ipc::publish_vga_frame(r, info, odd ? a.get() : b.get());
        }
    });
    struct JoinGuard {
        std::atomic<bool>& stop;
        std::thread& t;
        ~JoinGuard() {
            stop = true;
            if (t.joinable()) t.join();
        }
    } join_guard{stop, writer};
    auto dst = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    uint32_t good = 0;
    uint64_t last_epoch = 0;
    // Bounded by time: an attempt that finds no new frame costs nanoseconds.
    const uint64_t deadline_ns = ipc::monotonic_ns() + 15'000'000'000ULL;
    while (good < 2000u && ipc::monotonic_ns() < deadline_ns) {
        VgaFrameInfo info{};
        if (!ipc::read_vga_frame(r, last_epoch, info, dst.get(), ipc::kVgaMaxPixels)) continue;
        check(info.width == w && info.rows_valid == h, "seqlock dims");
        const uint16_t v = dst[0];
        check(v == 0x111u || v == 0xEEEu, "seqlock value");
        for (uint32_t i = 0; i < w * h; ++i) {
            if (dst[i] != v) {
                throw std::runtime_error("ASSERT FAILED: torn seqlock frame at pixel " + std::to_string(i));
            }
        }
        check(info.content_fnv1a64 == (v == 0x111u ? fa : fb), "seqlock FNV matches content");
        check(info.epoch > last_epoch, "epoch monotonic");
        last_epoch = info.epoch;
        ++good;
    }
    stop = true;
    writer.join();
    check(good == 2000u, "2000 consistent reads (got " + std::to_string(good) + ")");
    VgaFrameInfo info{};
    const uint64_t pub = r.control.published_epoch.load();
    check(!ipc::read_vga_frame(r, pub, info, dst.get(), ipc::kVgaMaxPixels), "unchanged epoch -> false");
    check(!ipc::read_vga_frame(r, 0u, info, dst.get(), 6u), "capacity not multiple of 4 -> false");
}

void case_decode_standard() {
    const auto info = decode(mode_spec(1, 4), 5);
    check(info.timing_id == 1u, "timing_id 1");
    check(info.cpp_q8 == 1024u, "cpp_q8 1024");
    check(info.h_sync_px == 96u && info.h_total_px == 800u && info.h_back_px == 48u, "h timing");
    check(info.v_total_lines == 525u && info.v_sync_lines == 2u && info.v_back_lines == 33u, "v timing");
    check(info.line_clocks == 3200u, "line clocks");
    check((info.flags & ipc::kVgaFrameStandardTiming) != 0u, "Standard flag");
    check((info.flags & (ipc::kVgaFrameHsyncPositive | ipc::kVgaFrameVsyncPositive | ipc::kVgaFrameRawRaster |
                         ipc::kVgaFrameBlack)) == 0u, "no polarity/raw/black flags");
    check(info.signal == static_cast<uint32_t>(ipc::VgaSignal::Locked), "info signal Locked");
    expect_pixels(info, 640, 480, bars_fn, "640x480 div4");
    check(info.content_fnv1a64 == reference_fnv(640, 480), "FNV == reference");
}

void case_decode_oversample() {
    for (uint32_t id : {1u, 6u}) {
        uint64_t fnv0 = 0;
        for (uint32_t div : {1u, 2u, 4u}) {
            const auto info = decode(mode_spec(id, div), 5);
            const auto* m = ipc::find_vga_mode(id);
            check(info.timing_id == id && info.cpp_q8 == div * 256u, "oversample timing/cpp");
            expect_pixels(info, m->h_act, m->v_act, bars_fn, "oversample");
            if (fnv0 == 0) fnv0 = info.content_fnv1a64;
            check(info.content_fnv1a64 == fnv0, "identical image across DIV");
        }
    }
}

void case_decode_rational() {
    auto s = mode_spec(2, 3);
    s.cpp[0] = 3;
    s.cpp[1] = 2;
    s.cpp_n = 2;
    check(s.line_clocks() == 2640u, "2.5 clocks per pixel line");
    auto info = decode(s, 5);
    check(info.timing_id == 2u && info.cpp_q8 == 640u, "800x600@60 at cpp 2.5");
    expect_pixels(info, 800, 600, bars_fn, "800x600@60 cpp2.5");

    auto p = mode_spec(3, 2);
    p.hpos = true;
    p.vpos = true;
    info = decode(p, 6);
    check(info.timing_id == 3u && info.cpp_q8 == 512u, "800x600@72 div2");
    check((info.flags & (ipc::kVgaFrameHsyncPositive | ipc::kVgaFrameVsyncPositive)) ==
              (ipc::kVgaFrameHsyncPositive | ipc::kVgaFrameVsyncPositive), "+/+ polarity flags");
    expect_pixels(info, 800, 600, bars_fn, "800x600@72 div2");
}

void case_decode_fast_presets() {
    auto info = decode(mode_spec(5, 2), 5);
    check(info.timing_id == 5u, "320x240 timing_id 5");
    expect_pixels(info, 320, 240, bars_fn, "fast 320x240");
    info = decode(mode_spec(6, 4), 5);
    check(info.timing_id == 6u, "160x120 timing_id 6");
    expect_pixels(info, 160, 120, bars_fn, "fast 160x120");
}

RasterSpec custom_spec() {
    RasterSpec s{100, 6, 10, 14, 75, 2, 2, 3};
    s.cpp[0] = 4;
    return s;
}

uint16_t custom_window_fn(uint32_t x, uint32_t y, uint32_t, uint32_t) {
    // 120x80 raw raster: back porch (14 px) left, then 100x75 active at (14, 3).
    if (x < 14u || x >= 114u || y < 3u || y >= 78u) return 0u;
    return pat::vga_bars_pixel(x - 14u, y - 3u, 100u, 75u);
}

uint16_t coarse8_window_fn(uint32_t x, uint32_t y, uint32_t, uint32_t) {
    if (x < 14u || x >= 114u || y < 3u || y >= 78u) return 0u;
    return ((x / 2u) & 1u) != 0u ? 0xFFFu : 0x000u;
}

void check_raw_divider_revalidation() {
    // 1. All-black initial lock window: picks smallest divider (cpp=1 when width<=kVgaMaxWidth,
    //    cpp=2 when >kVgaMaxWidth) instead of blindly choosing cpp=8.
    {
        auto s = custom_spec();
        s.fn = black_fn;
        RegionBox box;
        worker::VgaCapture cap(*box.r, every_frame());
        Raster raster(s);
        Driver d{cap, raster};
        d.clocks(s.frame_clocks() * 5);
        check(cap.signal() == ipc::VgaSignal::Locked, "all-black raw raster locked");
        check(cap.locked_info().cpp_q8 == 256u, "all-black raw raster picks cpp=1 (not cpp=8)");

        raster.respec(custom_spec());
        d.clocks(custom_spec().frame_clocks() * 3);
        const auto info = read_latest(*box.r);
        check(info.width == 480u && info.height == 80u, "all-black cpp=1 captures full 4-cpp grid");
        for (uint32_t y = 0; y < 80u; ++y) {
            for (uint32_t x = 0; x < 480u; ++x) {
                const uint16_t want = custom_window_fn(x / 4u, y, 120u, 80u);
                check(g_frame[std::size_t{y} * 480u + x] == want, "all-black->live pixel at cpp=1");
            }
        }
    }
    // 2. Coarser divider (cpp=8) -> later transitions at cpp=4 -> relocks and captures 4-cpp grid.
    {
        auto coarse = custom_spec();
        coarse.fn = coarse8_window_fn;
        RegionBox box;
        worker::VgaCapture cap(*box.r, every_frame());
        Raster raster(coarse);
        Driver d{cap, raster};
        d.clocks(coarse.frame_clocks() * 5);
        check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().cpp_q8 == 2048u,
              "coarse pattern initially locks at cpp=8");

        raster.respec(custom_spec());
        d.clocks(custom_spec().frame_clocks() * 6);
        check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().cpp_q8 == 1024u,
              "finer cpp=4 transitions force relock to cpp=4");
        const auto info = read_latest(*box.r);
        expect_pixels(info, 120, 80, custom_window_fn, "relocked cpp=4 grid");
    }
}

void check_line_length_jitter_and_121() {
    auto drive_raw_lines = [](bool alternating) {
        RegionBox box;
        auto cfg = every_frame();
        cfg.cpp_override = 1u;
        worker::VgaCapture cap(*box.r, cfg);
        uint64_t t_ps = 0;
        auto clock_once = [&](uint32_t rgb, uint8_t hs, uint8_t vs) {
            cap.on_eval(true, rgb, hs, vs, t_ps);
            t_ps += 5000;
            cap.on_eval(false, rgb, hs, vs, t_ps);
            t_ps += 5000;
        };
        constexpr uint32_t hs_clks = 20u, vt = 18u, vs_lines = 2u;
        for (uint32_t frame = 0; frame < 6u; ++frame) {
            for (uint32_t line = 0; line < vt; ++line) {
                const uint32_t len = (alternating && (line & 1u) == 0u) ? 120u : 121u;
                const uint8_t vs = (line < vs_lines) ? 0u : 1u;
                for (uint32_t c = 0; c < len; ++c) {
                    const uint8_t hs = (c < hs_clks) ? 0u : 1u;
                    uint32_t rgb = 0u;
                    if (line >= vs_lines && c >= hs_clks) {
                        const uint32_t x = c - hs_clks;
                        const uint32_t y = line - vs_lines;
                        const uint32_t w = alternating ? 100u : 101u;
                        if (x < w) rgb = pat::vga_bars_pixel(x, y, w, vt - vs_lines);
                    }
                    clock_once(rgb, hs, vs);
                }
            }
        }
        check(cap.signal() == ipc::VgaSignal::Locked, "raw 120/121 raster locked");
        check(cap.frames_dropped() == 0u, "raw 120/121 raster zero drops");
        const auto info = read_latest(*box.r);
        check((info.flags & ipc::kVgaFrameComplete) != 0u, "raw 120/121 Complete");
        return std::pair{info, cap.frames_dropped()};
    };

    const auto [info121, drops121] = drive_raw_lines(false);
    check(info121.width == 101u && info121.height == 16u && drops121 == 0u, "constant 121-clock width == 101");
    expect_pixels(info121, 101u, 16u, bars_fn, "constant 121-clock raster");

    const auto [info_alt, drops_alt] = drive_raw_lines(true);
    check(info_alt.width == 100u && info_alt.height == 16u && drops_alt == 0u,
          "alternating 120/121-clock width == 100");
    expect_pixels(info_alt, 100u, 16u, bars_fn, "alternating 120/121-clock raster");
}

void check_midline_vs_lead_drop() {
    RegionBox box;
    auto cfg = every_frame();
    cfg.cpp_override = 1u;
    worker::VgaCapture cap(*box.r, cfg);
    uint64_t t_ps = 0;
    auto clock_once = [&](uint32_t rgb, uint8_t hs, uint8_t vs) {
        cap.on_eval(true, rgb, hs, vs, t_ps);
        t_ps += 5000;
        cap.on_eval(false, rgb, hs, vs, t_ps);
        t_ps += 5000;
    };
    constexpr uint32_t L = 100u, hs_clks = 10u, vt = 20u, vs_lines = 2u;
    // VS transitions at clock 70 (> mid 54, < last sample 99), placing VS lead mid-active-line.
    for (uint32_t frame = 0; frame < 6u; ++frame) {
        for (uint32_t line = 0; line < vt; ++line) {
            for (uint32_t c = 0; c < L; ++c) {
                const uint8_t hs = (c < hs_clks) ? 0u : 1u;
                const bool in_vs = (line == vt - 1u && c >= 70u) || (line < vs_lines - 1u) ||
                                   (line == vs_lines - 1u && c < 70u);
                const uint8_t vs = in_vs ? 0u : 1u;
                const uint32_t rgb = (c >= hs_clks) ? 0xA5Au : 0u;
                clock_once(rgb, hs, vs);
            }
        }
    }
    check(cap.signal() == ipc::VgaSignal::Locked, "mid-line VS raster locked");
    check(cap.frames_dropped() >= 2u, "mid-line VS lead increments frames_dropped");
    check(cap.frames_decoded() == 0u && cap.commits() == 0u,
          "mid-line VS lead never publishes Complete frame");
    VgaFrameInfo info{};
    auto buf = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    check(!ipc::read_vga_frame(*box.r, 0u, info, buf.get(), ipc::kVgaMaxPixels), "no published frame in region");
}

void case_decode_custom_raw() {
    const auto info = decode(custom_spec(), 6);
    check((info.flags & ipc::kVgaFrameRawRaster) != 0u && (info.flags & ipc::kVgaFrameStandardTiming) == 0u,
          "RawRaster flag");
    check(info.timing_id == 0u, "no table timing id");
    check(info.cpp_q8 == 1024u, "lattice cpp 4");
    check(info.h_total_px == 130u && info.h_sync_px == 10u && info.v_total_lines == 82u && info.v_sync_lines == 2u,
          "raw totals");
    expect_pixels(info, 120, 80, custom_window_fn, "custom raw");
    check_raw_divider_revalidation();
    check_line_length_jitter_and_121();
    check_midline_vs_lead_drop();
}

void case_decode_skew() {
    auto s = mode_spec(1, 4);
    s.skew = 1;
    auto info = decode(s, 5);
    check(info.timing_id == 1u, "skewed standard lock");
    expect_pixels(info, 640, 480, bars_fn, "640 div4 skew1");
    auto c = custom_spec();
    c.skew = 1;
    info = decode(c, 6);
    expect_pixels(info, 120, 80, custom_window_fn, "custom raw skew1");
    // cpp 2 with a +1 residue: the last raw sample must stay inside its line.
    c.cpp[0] = 2;
    info = decode(c, 6);
    check(info.cpp_q8 == 512u && info.width == 120u, "raw cpp2 skew1 geometry");
    expect_pixels(info, 120, 80, custom_window_fn, "custom raw cpp2 skew1");
}

void case_cpp_override() {
    auto cfg = every_frame();
    cfg.cpp_override = 2;
    auto info = decode(mode_spec(1, 2), 5, cfg);
    check((info.flags & (ipc::kVgaFrameCppOverride | ipc::kVgaFrameStandardTiming)) ==
              (ipc::kVgaFrameCppOverride | ipc::kVgaFrameStandardTiming), "CppOverride on a standard lock");
    expect_pixels(info, 640, 480, bars_fn, "override 2");
    cfg.cpp_override = 2;
    info = decode(custom_spec(), 6, cfg);
    check((info.flags & (ipc::kVgaFrameCppOverride | ipc::kVgaFrameRawRaster)) ==
              (ipc::kVgaFrameCppOverride | ipc::kVgaFrameRawRaster) && info.width == 240u && info.cpp_q8 == 512u,
          "override 2 on raw raster");

    // Environment parsing.
    ::setenv("VZLAB_VGA_COMMIT", "every-frame", 1);
    ::setenv("VZLAB_VGA_CLKS_PER_PIXEL", "16", 1);
    auto env = worker::VgaCaptureConfig::from_env();
    check(env.min_commit_interval_ns == 0u && env.cpp_override == 16u, "env parse");
    for (const char* bad : {"0", "17", "2x", "-1", " 2"}) {
        ::setenv("VZLAB_VGA_CLKS_PER_PIXEL", bad, 1);
        bool threw = false;
        try {
            (void)worker::VgaCaptureConfig::from_env();
        } catch (const ipc::Error&) {
            threw = true;
        }
        check(threw, std::string("invalid clocks-per-pixel rejected: ") + bad);
    }
    ::unsetenv("VZLAB_VGA_CLKS_PER_PIXEL");
    ::setenv("VZLAB_VGA_COMMIT", "sometimes", 1);
    bool threw = false;
    try {
        (void)worker::VgaCaptureConfig::from_env();
    } catch (const ipc::Error&) {
        threw = true;
    }
    check(threw, "invalid commit mode rejected");
    ::unsetenv("VZLAB_VGA_COMMIT");
    env = worker::VgaCaptureConfig::from_env();
    check(env.min_commit_interval_ns == 16'666'667u && env.cpp_override == 0u, "env defaults");
}

void case_signal_states() {
    RegionBox box;
    worker::VgaCapture cap(*box.r, every_frame());
    check(cap.signal() == ipc::VgaSignal::NoSignal, "initial NoSignal");
    auto s640 = mode_spec(1, 1);
    Raster raster(s640);
    Driver d{cap, raster};
    d.clocks(s640.frame_clocks() * 5);
    check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().width == 640u, "640 locked");
    const uint64_t seq1 = read_latest(*box.r).frame_seq;

    // Mode switch 640x480 -> 320x240 (DIV1): Locking, then relock.
    auto s320 = mode_spec(5, 1);
    raster.respec(s320);
    bool saw_locking = false;
    for (uint32_t i = 0; i < 4u * 400u; ++i) {
        d.clocks(1);
        if (cap.signal() == ipc::VgaSignal::Locking) saw_locking = true;
    }
    check(saw_locking, "mode switch -> Locking");
    d.clocks(s320.frame_clocks() * 5);
    check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().width == 320u &&
              cap.locked_info().timing_id == 5u, "relocked at 320x240");
    const auto info = read_latest(*box.r);
    check(info.width == 320u && info.frame_seq > seq1, "frame_seq monotonic across relock");
    expect_pixels(info, 320, 240, bars_fn, "after relock");

    // Same totals, wider hsync (24 -> 26 px, back porch 12 -> 10): must not stay on the stale lock.
    auto s160 = mode_spec(6, 1);
    raster.respec(s160);
    d.clocks(s160.frame_clocks() * 5);
    check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().timing_id == 6u, "160x120 locked");
    auto wide = s160;
    wide.h_sync = 26;
    wide.h_bp = 10;
    raster.respec(wide);
    d.clocks(wide.frame_clocks() * 6);
    check(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().hsync_clocks == 26u &&
              !cap.locked_info().standard, "hsync width change forces a relock (raw raster)");

    // Constant sync -> NoSignal.
    d.hold(worker::VgaCapture::kNoSignalClocks + 16u, 0u, 1u, 1u);
    check(cap.signal() == ipc::VgaSignal::NoSignal, "constant hsync -> NoSignal");
    check(ipc::get_vga_live_signal(*box.r) == ipc::VgaSignal::NoSignal, "region NoSignal");

    // Hsync toggling, vsync constant -> HsyncOnly.
    const uint64_t line = 800u;
    bool saw_locking_again = false;
    for (uint64_t c = 0; c < worker::VgaCapture::kHsyncOnlyClocks + 4u * line; c += line) {
        d.hold(96, 0u, 0u, 1u);
        d.hold(line - 96, 0u, 1u, 1u);
        if (cap.signal() == ipc::VgaSignal::Locking) saw_locking_again = true;
    }
    check(saw_locking_again, "hsync activity leaves NoSignal");
    check(cap.signal() == ipc::VgaSignal::HsyncOnly, "hsync only -> HsyncOnly");

    // Signal returns.
    raster.respec(s640);
    d.clocks(s640.frame_clocks() * 5);
    check(cap.signal() == ipc::VgaSignal::Locked, "relocked after HsyncOnly");
    check(read_latest(*box.r).frame_seq > info.frame_seq, "frame_seq still monotonic");
}

void case_black_frame() {
    auto s = mode_spec(6, 2);
    s.fn = black_fn;
    const auto info = decode(s, 5);
    check((info.flags & ipc::kVgaFrameBlack) != 0u, "Black flag");
    check(info.timing_id == 6u, "black frame still locks on timing");
    auto bars = decode(mode_spec(6, 2), 5);
    check((bars.flags & ipc::kVgaFrameBlack) == 0u, "non-black frame has no Black flag");
}

uint64_t g_fake_now = 0;
uint64_t fake_now() noexcept { return g_fake_now; }

void check_partial_truncated_row() {
    RegionBox box;
    worker::VgaCaptureConfig cfg{};
    cfg.min_commit_interval_ns = 1'000'000'000u;
    cfg.partial_after_ns = 250'000'000u;
    cfg.now_fn = fake_now;
    g_fake_now = 10'000'000'000u;
    worker::VgaCapture cap(*box.r, cfg);
    const auto s = mode_spec(6, 1); // 160x120: 200 clks/line, v_sync=2, v_bp=7, h_act+h_fp=164
    Raster raster(s);
    Driver d{cap, raster};
    uint64_t guard = 0;
    while (cap.commits() == 0u && guard++ < s.frame_clocks() * 8u) d.clocks(1);
    check(cap.commits() == 1u, "truncated partial: initial frame committed");
    // Advance to the start of active row 0 (hc=164 after 9 hsync leads), then complete 10 active rows (y=0..9).
    d.clocks(164u + 18u * s.line_clocks());
    // Truncate row 10 after 50 clocks (< 196 needed for 160 pixels), pulse hsync, then run 1 full line (row 11)
    // and drive its closing HS lead so we prove row 11 cannot advance rows_done_ past truncated row 10.
    d.hold(50u, 0xFFF, 1u, 1u);
    d.hold(24u, 0x000, 0u, 1u);
    d.hold(176u, 0xFFF, 1u, 1u);
    d.hold(24u, 0x000, 0u, 1u);
    d.hold(1u, 0xFFF, 1u, 1u);
    g_fake_now += 300'000'000u;
    cap.poll(g_fake_now);
    check(cap.commits() == 2u, "truncated partial: partial commit fired");
    const auto info = read_latest(*box.r);
    check((info.flags & ipc::kVgaFramePartial) != 0u && (info.flags & ipc::kVgaFrameComplete) == 0u,
          "truncated partial: Partial flag");
    check(info.rows_valid == 10u, "truncated partial: rows_valid stops before truncated row 10 (got " +
                                       std::to_string(info.rows_valid) + ")");
    for (uint32_t y = 0; y < 10u; ++y) {
        for (uint32_t x = 0; x < 160u; ++x) {
            check(g_frame[std::size_t{y} * 160u + x] == bars_fn(x, y, 160u, 120u),
                  "truncated partial: prefix pixel");
        }
    }

    // Black rows 0..9 + non-black pixels in truncated row 10 (and closed row 11) must keep kVgaFrameBlack set.
    {
        RegionBox blk_box;
        g_fake_now = 20'000'000'000u;
        worker::VgaCapture blk_cap(*blk_box.r, cfg);
        auto bs = mode_spec(6, 1);
        bs.fn = black_fn;
        Raster blk_raster(bs);
        Driver bd{blk_cap, blk_raster};
        uint64_t bguard = 0;
        while (blk_cap.commits() == 0u && bguard++ < bs.frame_clocks() * 8u) bd.clocks(1);
        check(blk_cap.commits() == 1u, "truncated black partial: initial frame committed");
        bd.clocks(164u + 18u * bs.line_clocks());
        bd.hold(50u, 0xF00u, 1u, 1u);
        bd.hold(24u, 0x000u, 0u, 1u);
        bd.hold(176u, 0xF00u, 1u, 1u);
        bd.hold(24u, 0x000u, 0u, 1u);
        bd.hold(1u, 0x000u, 1u, 1u);
        g_fake_now += 300'000'000u;
        blk_cap.poll(g_fake_now);
        check(blk_cap.commits() == 2u, "truncated black partial: partial commit fired");
        const auto binfo = read_latest(*blk_box.r);
        check(binfo.rows_valid == 10u, "truncated black partial: rows_valid == 10");
        check((binfo.flags & ipc::kVgaFrameBlack) != 0u,
              "truncated black partial: kVgaFrameBlack remains set for 10 black rows");
    }

    // Valid black rows 0..9 + in-progress non-black row 10 keeps kVgaFrameBlack until row 10 finishes.
    {
        RegionBox red_box;
        g_fake_now = 30'000'000'000u;
        worker::VgaCapture red_cap(*red_box.r, cfg);
        auto rs = mode_spec(6, 1);
        rs.fn = [](uint32_t, uint32_t y, uint32_t, uint32_t) -> uint16_t { return y >= 10u ? 0xF00u : 0x000u; };
        Raster red_raster(rs);
        Driver rd{red_cap, red_raster};
        uint64_t rguard = 0;
        while (red_cap.commits() == 0u && rguard++ < rs.frame_clocks() * 8u) rd.clocks(1);
        check(red_cap.commits() == 1u, "valid nonblack partial: initial frame committed");
        rd.clocks(164u + 18u * rs.line_clocks() + 100u); // mid-row 10 after sampling 0xF00u pixels
        g_fake_now += 300'000'000u;
        red_cap.poll(g_fake_now);
        check(red_cap.commits() == 2u, "valid nonblack partial: mid-row partial commit fired");
        auto rinfo = read_latest(*red_box.r);
        check(rinfo.rows_valid == 10u, "valid nonblack partial: mid-row rows_valid == 10");
        check((rinfo.flags & ipc::kVgaFrameBlack) != 0u,
              "valid nonblack partial: kVgaFrameBlack still set before row 10 completes");
        rd.clocks(rs.line_clocks() - 100u); // complete row 10 cleanly past closing HS lead
        g_fake_now += 300'000'000u;
        red_cap.poll(g_fake_now);
        check(red_cap.commits() == 3u, "valid nonblack partial: post-row partial commit fired");
        rinfo = read_latest(*red_box.r);
        check(rinfo.rows_valid == 11u, "valid nonblack partial: rows_valid == 11 after completed row 10");
        check((rinfo.flags & ipc::kVgaFrameBlack) == 0u,
              "valid nonblack partial: kVgaFrameBlack cleared after valid non-black row");
    }
}

void case_zero_alloc() {
    RegionBox box;
    auto cfg = every_frame();
    cfg.partial_after_ns = 1u;
    cfg.now_fn = fake_now;
    g_fake_now = 1'000'000'000u;
    worker::VgaCapture cap(*box.r, cfg);
    const auto s = mode_spec(1, 1);
    Raster raster(s);
    Driver d{cap, raster};
    g_alloc_count = 0;
    g_alloc_armed = true;
    for (uint32_t i = 0; i < 4u * 525u; ++i) { // 4 frames in line chunks, polling like the worker
        d.clocks(s.line_clocks());
        g_fake_now += 1'000'000u;
        cap.poll(g_fake_now);
    }
    g_alloc_armed = false;
    check(cap.frames_decoded() >= 1u && cap.commits() >= 2u, "frames decoded and committed while armed");
    check(g_alloc_count.load() == 0u, "zero heap allocations per tick/commit (got " +
                                          std::to_string(g_alloc_count.load()) + ")");
}

void case_bulk_parity() {
    auto run_mode_parity = [](uint32_t mode_id, uint32_t div, uint32_t frames) {
        const auto s = mode_spec(mode_id, div);
        const uint64_t total_clks = s.frame_clocks() * frames;

        RegionBox slow_box, bulk_box, handoff_box;
        worker::VgaCapture cap_slow(*slow_box.r, every_frame());
        worker::VgaCapture cap_bulk(*bulk_box.r, every_frame());
        worker::VgaCapture cap_handoff(*handoff_box.r, every_frame());

        Raster r_slow(s), r_bulk(s), r_handoff(s);
        Driver d_slow{cap_slow, r_slow};
        Driver d_handoff{cap_handoff, r_handoff};

        d_slow.clocks(total_clks);

        // Mode A: continuous bulk + handle_bulk_edge (matches worker fast-path), zero heap allocs.
        vzlab_vga_bulk_state bulk{};
        uint64_t t_bulk = 0u;
        uint64_t steady_total = 0u;
        g_alloc_count = 0;
        g_alloc_armed = true;
        cap_bulk.begin_bulk(bulk);
        for (uint64_t c = 0u; c < total_clks; ++c) {
            if (bulk.active != 0u &&
                bulk.held_hs == bulk.expected_hs &&
                bulk.held_vs == bulk.expected_vs &&
                bulk.clk_in_line < bulk.max_clk_in_line) {
                const auto o = r_bulk.next();
                ++bulk.clk_in_line;
                if (bulk.row_buf != nullptr && bulk.sample_clks != nullptr &&
                    bulk.px_idx < bulk.sample_count &&
                    bulk.clk_in_line == static_cast<uint32_t>(bulk.sample_clks[bulk.px_idx])) {
                    bulk.row_buf[bulk.px_idx] = static_cast<uint16_t>(bulk.held_rgb12);
                    if (bulk.held_rgb12 != 0u) bulk.row_nonblack = 1u;
                    ++bulk.px_idx;
                }
                bulk.prev_rgb12 = bulk.held_rgb12;
                bulk.held_rgb12 = o.rgb & 0xFFFu;
                bulk.held_hs = static_cast<uint8_t>(o.hs & 1u);
                bulk.held_vs = static_cast<uint8_t>(o.vs & 1u);
                ++steady_total;
            } else {
                const uint32_t edge_rgb = bulk.held_rgb12;
                const uint8_t edge_hs = bulk.held_hs;
                const uint8_t edge_vs = bulk.held_vs;
                const auto o = r_bulk.next();
                bulk.held_rgb12 = o.rgb & 0xFFFu;
                bulk.held_hs = static_cast<uint8_t>(o.hs & 1u);
                bulk.held_vs = static_cast<uint8_t>(o.vs & 1u);
                cap_bulk.handle_bulk_edge(bulk, t_bulk, edge_rgb, edge_hs, edge_vs);
            }
            t_bulk += 10000u;
            if ((c & 0xFFFFu) == 0xFFFFu) {
                cap_bulk.commit_bulk(bulk);
                cap_bulk.begin_bulk(bulk);
            }
        }
        cap_bulk.commit_bulk(bulk);
        g_alloc_armed = false;
        check(g_alloc_count.load() == 0u,
              "bulk-parity: zero heap allocations during bulk capture (got " +
                  std::to_string(g_alloc_count.load()) + ")");
        check(steady_total > total_clks / 2u, "bulk-parity: bulk steady loop handled majority of clocks");

        // Mode B: STOP_VGA_EDGE + mid-frame switching between bulk and slow on_eval.
        uint64_t rem = total_clks;
        while (rem > 0u) {
            const uint64_t fast_chunk = std::min<uint64_t>(rem, s.line_clocks() * 7u + 37u);
            vzlab_vga_bulk_state hb{};
            cap_handoff.begin_bulk(hb);
            bool hb_open = true;
            uint64_t done = 0u;
            while (done < fast_chunk) {
                if (hb.active != 0u &&
                    hb.held_hs == hb.expected_hs &&
                    hb.held_vs == hb.expected_vs &&
                    hb.clk_in_line < hb.max_clk_in_line) {
                    const auto o = r_handoff.next();
                    ++hb.clk_in_line;
                    if (hb.row_buf != nullptr && hb.sample_clks != nullptr &&
                        hb.px_idx < hb.sample_count &&
                        hb.clk_in_line == static_cast<uint32_t>(hb.sample_clks[hb.px_idx])) {
                        hb.row_buf[hb.px_idx] = static_cast<uint16_t>(hb.held_rgb12);
                        if (hb.held_rgb12 != 0u) hb.row_nonblack = 1u;
                        ++hb.px_idx;
                    }
                    hb.prev_rgb12 = hb.held_rgb12;
                    hb.held_rgb12 = o.rgb & 0xFFFu;
                    hb.held_hs = static_cast<uint8_t>(o.hs & 1u);
                    hb.held_vs = static_cast<uint8_t>(o.vs & 1u);
                    d_handoff.t_ps += 10000u;
                    ++done;
                } else {
                    // STOP_VGA_EDGE handoff: commit bulk and step edge through slow on_eval().
                    cap_handoff.commit_bulk(hb);
                    hb_open = false;
                    d_handoff.clocks(1u);
                    ++done;
                    if (done < fast_chunk) {
                        cap_handoff.begin_bulk(hb);
                        hb_open = true;
                    }
                }
            }
            if (hb_open) cap_handoff.commit_bulk(hb);
            rem -= fast_chunk;
            // Alternate with slow SystemC-like burst mid-scanline.
            const uint64_t slow_chunk = std::min<uint64_t>(rem, 19u);
            if (slow_chunk > 0u) {
                d_handoff.clocks(slow_chunk);
                rem -= slow_chunk;
            }
        }

        const auto slow_info = read_latest(*slow_box.r);
        const auto bulk_info = read_latest(*bulk_box.r);
        const auto handoff_info = read_latest(*handoff_box.r);

        check(cap_bulk.signal() == cap_slow.signal(), "bulk-parity: signal matches slow");
        check(cap_bulk.frames_decoded() == cap_slow.frames_decoded(), "bulk-parity: frames_decoded matches slow");
        check(bulk_info.content_fnv1a64 == slow_info.content_fnv1a64, "bulk-parity: FNV-1a64 matches slow");
        check(bulk_info.width == slow_info.width && bulk_info.height == slow_info.height &&
                  bulk_info.rows_valid == slow_info.rows_valid && bulk_info.flags == slow_info.flags &&
                  bulk_info.timing_id == slow_info.timing_id && bulk_info.cpp_q8 == slow_info.cpp_q8,
              "bulk-parity: frame metadata matches slow");

        check(cap_handoff.signal() == cap_slow.signal(), "bulk-handoff: signal matches slow");
        check(cap_handoff.frames_decoded() == cap_slow.frames_decoded(), "bulk-handoff: frames_decoded matches slow");
        check(handoff_info.content_fnv1a64 == slow_info.content_fnv1a64, "bulk-handoff: FNV-1a64 matches slow");
        check(handoff_info.width == slow_info.width && handoff_info.height == slow_info.height &&
                  handoff_info.rows_valid == slow_info.rows_valid && handoff_info.flags == slow_info.flags &&
                  handoff_info.timing_id == slow_info.timing_id && handoff_info.cpp_q8 == slow_info.cpp_q8,
              "bulk-handoff: frame metadata matches slow");
    };

    run_mode_parity(6u, 1u, 6u); // 160x120 div1
    run_mode_parity(1u, 4u, 5u); // 640x480 div4

    // NoSignal timeout boundary parity: holding sync flat mid-bulk must drop to NoSignal at exact kNoSignalClocks.
    {
        const auto s = mode_spec(6u, 1u);
        RegionBox sb, bb;
        worker::VgaCapture cs(*sb.r, every_frame());
        worker::VgaCapture cb(*bb.r, every_frame());
        Raster rs(s), rb(s);
        Driver ds{cs, rs};
        Driver db{cb, rb};
        const uint64_t lock_clks = s.frame_clocks() * 5u + 30u;
        ds.clocks(lock_clks);
        db.clocks(lock_clks);
        check(cs.signal() == ipc::VgaSignal::Locked && cb.signal() == ipc::VgaSignal::Locked,
              "bulk NoSignal: both locked");
        vzlab_vga_bulk_state bulk{};
        cb.begin_bulk(bulk);
        const uint64_t stall_clks = worker::VgaCapture::kNoSignalClocks + 5u;
        ds.hold(stall_clks, 0u, 1u, 1u);
        for (uint64_t c = 0u; c < stall_clks; ++c) {
            if (bulk.active != 0u && bulk.held_hs == bulk.expected_hs && bulk.held_vs == bulk.expected_vs &&
                bulk.clk_in_line < bulk.max_clk_in_line) {
                ++bulk.clk_in_line;
                bulk.prev_rgb12 = bulk.held_rgb12;
                bulk.held_rgb12 = 0u;
                bulk.held_hs = 1u;
                bulk.held_vs = 1u;
            } else {
                const uint32_t ergb = bulk.held_rgb12;
                const uint8_t ehs = bulk.held_hs;
                const uint8_t evs = bulk.held_vs;
                bulk.held_rgb12 = 0u;
                bulk.held_hs = 1u;
                bulk.held_vs = 1u;
                cb.handle_bulk_edge(bulk, db.t_ps, ergb, ehs, evs);
            }
            db.t_ps += 10000u;
        }
        cb.commit_bulk(bulk);
        check(cs.signal() == ipc::VgaSignal::NoSignal && cb.signal() == ipc::VgaSignal::NoSignal,
              "bulk NoSignal: both transitioned to NoSignal");
    }
}

void case_throttle() {
    RegionBox box;
    worker::VgaCaptureConfig cfg{};
    cfg.min_commit_interval_ns = 1'000'000'000u;
    cfg.partial_after_ns = 250'000'000u;
    cfg.now_fn = fake_now;
    g_fake_now = 5'000'000'000u;
    worker::VgaCapture cap(*box.r, cfg);
    const auto s = mode_spec(6, 1);
    Raster raster(s);
    Driver d{cap, raster};
    // A: run to the first (immediate) commit.
    uint64_t guard = 0;
    while (cap.commits() == 0u && guard++ < s.frame_clocks() * 8u) d.clocks(1);
    check(cap.commits() == 1u, "first frame committed immediately");
    // B: half a frame later, a partial "scanning" commit after 250 ms.
    d.clocks(s.frame_clocks() / 2u);
    g_fake_now += 100'000'000u;
    cap.poll(g_fake_now);
    check(cap.commits() == 1u, "no partial before 250 ms");
    g_fake_now += 200'000'000u;
    cap.poll(g_fake_now);
    check(cap.commits() == 2u, "partial commit after 250 ms");
    auto info = read_latest(*box.r);
    check((info.flags & ipc::kVgaFramePartial) != 0u && (info.flags & ipc::kVgaFrameComplete) == 0u, "Partial flag");
    check(info.rows_valid > 0u && info.rows_valid < info.height, "partial rows_valid < height");
    // C: frames keep completing within the 1 s interval: one pending, rest dropped.
    d.clocks(s.frame_clocks() * 4u);
    cap.poll(g_fake_now);
    check(cap.commits() == 2u, "throttled: no further publish");
    check(cap.pending_deadline_ns() == g_fake_now + 1'000'000'000u, "pending deadline");
    check(worker::vga_idle_timeout_ms(cap, g_fake_now + 300'000'000u) == 700, "idle wait bounded by pending frame");
    check(cap.frames_dropped() > 0u, "frames_dropped > 0");
    check(box.r->control.frames_dropped.load() == cap.frames_dropped(), "dropped counter published");
    // D: once the interval elapses, poll flushes the pending complete frame.
    g_fake_now += 1'000'000'000u;
    cap.poll(g_fake_now);
    check(cap.commits() == 3u, "pending frame flushed");
    info = read_latest(*box.r);
    check((info.flags & ipc::kVgaFrameComplete) != 0u && info.frame_seq == cap.frames_decoded(), "latest complete");
    expect_pixels(info, 160, 120, bars_fn, "throttled frame");
    check_partial_truncated_row();
}

void case_rgba_convert() {
    uint16_t px[4096];
    uint8_t rgba[4096 * 4];
    for (uint32_t i = 0; i < 4096u; ++i) px[i] = static_cast<uint16_t>(i);
    ipc::vga_rgb444_to_rgba8(px, 4096u, rgba);
    for (uint32_t i = 0; i < 4096u; ++i) {
        check(rgba[4 * i + 0] == ((i >> 8) & 15u) * 17u && rgba[4 * i + 1] == ((i >> 4) & 15u) * 17u &&
                  rgba[4 * i + 2] == (i & 15u) * 17u && rgba[4 * i + 3] == 255u,
              "rgba code " + std::to_string(i));
    }
    // FNV-1a reference vector: bytes 34 12 for 0x1234.
    const uint16_t one = 0x1234u;
    uint64_t h = 0xcbf29ce484222325ULL;
    h = (h ^ 0x34u) * 0x100000001b3ULL;
    h = (h ^ 0x12u) * 0x100000001b3ULL;
    check(ipc::vga_fnv1a64(&one, 1u) == h, "fnv1a64 byte order");
}

void case_test_pattern() {
    constexpr uint32_t w = 640u, h = 480u;
    auto px = std::make_unique<uint16_t[]>(w * h);
    pat::fill_colorbars8(w, h, px.get());
    for (uint32_t b = 0; b < 8u; ++b) {
        const uint32_t x0 = b * w / 8u, x1 = (b + 1u) * w / 8u - 1u;
        check(px[x0] == pat::kColorbars8[b] && px[std::size_t{h - 1u} * w + x1] == pat::kColorbars8[b],
              "colorbar " + std::to_string(b));
    }
    pat::fill_vga_bars(w, h, px.get());
    check(px[0] == 0xFFFu && px[w - 1u] == 0xFFFu && px[std::size_t{h - 1u} * w] == 0xFFFu, "border");
    check(px[std::size_t{h - 2u} * w + 2u] == pat::vga_bars_pixel(2u, h - 2u, w, h), "checker matches pixel fn");
    check(px[std::size_t{h - 2u} * w + 1u] == 0xFFFu && px[std::size_t{h - 2u} * w + 2u] == 0x000u, "checker phase");

    pat::fill_smpte(w, h, px.get());
    const uint32_t top = pat::smpte_top_end(h), mid = pat::smpte_mid_end(h);
    check(top == 320u && mid == 360u, "SMPTE band heights");
    for (uint32_t b = 0; b < 7u; ++b) {
        const uint32_t xc = (2u * b + 1u) * w / 14u;
        check(px[std::size_t{10u} * w + xc] == pat::kSmpteTop[b], "SMPTE top bar " + std::to_string(b));
        check(px[std::size_t{top + 5u} * w + xc] == pat::kSmpteMid[b], "SMPTE mid bar " + std::to_string(b));
    }
    const uint32_t split = w * 5u / 7u;
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint32_t xl = (2u * i + 1u) * split / 8u;
        const uint32_t xp = split + (2u * i + 1u) * (w - split) / 8u;
        check(px[std::size_t{h - 1u} * w + xl] == pat::kSmpteLow[i], "SMPTE low " + std::to_string(i));
        check(px[std::size_t{mid + 1u} * w + xp] == pat::kSmptePluge[i], "SMPTE PLUGE " + std::to_string(i));
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || std::string_view(argv[1]) != "--case") {
        std::cerr << "usage: vzlab-vga-tests --case <name>\n";
        return 2;
    }
    const std::string_view name = argv[2];
    struct Case { const char* name; void (*fn)(); };
    static constexpr Case cases[] = {
        {"layout", case_layout},
        {"seqlock", case_seqlock},
        {"decode-standard", case_decode_standard},
        {"decode-oversample", case_decode_oversample},
        {"decode-rational", case_decode_rational},
        {"decode-fast-presets", case_decode_fast_presets},
        {"decode-custom-raw", case_decode_custom_raw},
        {"decode-skew", case_decode_skew},
        {"cpp-override", case_cpp_override},
        {"signal-states", case_signal_states},
        {"black-frame", case_black_frame},
        {"zero-alloc", case_zero_alloc},
        {"bulk-parity", case_bulk_parity},
        {"throttle", case_throttle},
        {"rgba-convert", case_rgba_convert},
        {"test-pattern", case_test_pattern},
    };
    for (const auto& c : cases) {
        if (name == c.name) {
            try {
                c.fn();
            } catch (const std::exception& e) {
                std::cerr << "FAIL vga." << name << ": " << e.what() << '\n';
                return 1;
            }
            std::cout << "PASS vga." << name << '\n';
            return 0;
        }
    }
    std::cerr << "unknown case: " << name << '\n';
    return 2;
}
