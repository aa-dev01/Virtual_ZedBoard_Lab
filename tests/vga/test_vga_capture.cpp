// Phase 7 M4a unit tests: companion VGA region layout/seqlock and VgaCapture decoder.
#include "bench/3d/vga_test_pattern.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"
#include "worker/vga_capture.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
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

namespace {
std::atomic<bool> g_alloc_armed{false};
std::atomic<uint64_t> g_alloc_count{0};
void* counted_alloc(std::size_t n, std::size_t align) {
    if (g_alloc_armed.load(std::memory_order_relaxed)) g_alloc_count.fetch_add(1u, std::memory_order_relaxed);
    if (n == 0u) n = 1u;
    void* p = nullptr;
    if (align <= alignof(std::max_align_t)) p = std::malloc(n);
    else if (posix_memalign(&p, align, n) != 0) p = nullptr;
    if (!p) throw std::bad_alloc();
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

void chk(bool ok, std::string_view msg) {
    if (!ok) throw std::runtime_error("ASSERT FAILED: " + std::string(msg));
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

using PatternFn = uint16_t (*)(uint32_t, uint32_t, uint32_t, uint32_t);
uint16_t bars_fn(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { return pat::vga_bars_pixel(x, y, w, h); }
uint16_t black_fn(uint32_t, uint32_t, uint32_t, uint32_t) { return 0u; }
uint16_t custom_win(uint32_t x, uint32_t y, uint32_t, uint32_t) {
    return (x < 14u || x >= 114u || y < 3u || y >= 78u) ? 0u : pat::vga_bars_pixel(x - 14u, y - 3u, 100u, 75u);
}
uint16_t coarse8_win(uint32_t x, uint32_t y, uint32_t, uint32_t) {
    return (x < 14u || x >= 114u || y < 3u || y >= 78u) ? 0u : (((x / 2u) & 1u) ? 0xFFFu : 0u);
}

struct RasterSpec {
    uint32_t h_act, h_fp, h_sync, h_bp, v_act, v_fp, v_sync, v_bp;
    uint8_t cpp[4]{4, 0, 0, 0};
    uint32_t cpp_n{1};
    bool hpos{false}, vpos{false};
    uint32_t skew{0};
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
RasterSpec custom_spec() { return RasterSpec{100, 6, 10, 14, 75, 2, 2, 3}; }

struct Raster {
    struct Out { uint32_t rgb; uint8_t hs, vs; };
    RasterSpec s;
    uint32_t hc{0}, vc{0}, sub{0}, wr{0}, delay[8]{};
    explicit Raster(const RasterSpec& sp) : s(sp) {}
    Out next() {
        const bool act = hc < s.h_act && vc < s.v_act;
        const bool hp = hc >= s.h_act + s.h_fp && hc < s.h_act + s.h_fp + s.h_sync;
        const bool vp = vc >= s.v_act + s.v_fp && vc < s.v_act + s.v_fp + s.v_sync;
        delay[wr & 7u] = act ? s.fn(hc, vc, s.h_act, s.v_act) : 0u;
        Out o{delay[(wr - s.skew) & 7u], static_cast<uint8_t>(s.hpos ? hp : !hp), static_cast<uint8_t>(s.vpos ? vp : !vp)};
        ++wr;
        if (++sub >= s.cpp[hc % s.cpp_n]) {
            sub = 0;
            if (++hc >= s.h_total()) { hc = 0; if (++vc >= s.v_total()) vc = 0; }
        }
        return o;
    }
    void respec(const RasterSpec& sp) { s = sp; hc = vc = sub = 0; }
};

struct Driver {
    worker::VgaCapture& cap;
    Raster& raster;
    uint64_t t_ps{0};
    void step(uint32_t rgb, uint8_t hs, uint8_t vs) {
        cap.on_eval(true, rgb, hs, vs, t_ps); t_ps += 5000;
        cap.on_eval(false, rgb, hs, vs, t_ps); t_ps += 5000;
    }
    void clocks(uint64_t n) { for (uint64_t i = 0; i < n; ++i) { auto o = raster.next(); step(o.rgb, o.hs, o.vs); } }
    void hold(uint64_t n, uint32_t rgb, uint8_t hs, uint8_t vs) { for (uint64_t i = 0; i < n; ++i) step(rgb, hs, vs); }
};

worker::VgaCaptureConfig every_frame() {
    worker::VgaCaptureConfig c{};
    c.min_commit_interval_ns = 0u;
    c.partial_after_ns = 0u;
    return c;
}

std::unique_ptr<uint16_t[]> g_frame;
uint64_t g_fake_now = 0;
uint64_t fake_now() noexcept { return g_fake_now; }

VgaFrameInfo read_latest(const VgaVisualRegion& r) {
    if (!g_frame) g_frame = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    VgaFrameInfo info{};
    chk(ipc::read_vga_frame(r, 0u, info, g_frame.get(), ipc::kVgaMaxPixels), "read_vga_frame returned no frame");
    chk(info.content_fnv1a64 == ipc::vga_fnv1a64(g_frame.get(), std::size_t{info.width} * info.rows_valid), "FNV mismatch");
    return info;
}

VgaFrameInfo decode(const RasterSpec& spec, uint32_t frames, worker::VgaCaptureConfig cfg = every_frame()) {
    RegionBox box;
    worker::VgaCapture cap(*box.r, cfg);
    Raster raster(spec);
    Driver{cap, raster}.clocks(spec.frame_clocks() * frames);
    chk(cap.signal() == ipc::VgaSignal::Locked && cap.frames_decoded() >= 1u &&
            ipc::get_vga_live_signal(*box.r) == ipc::VgaSignal::Locked, "decode locked");
    auto info = read_latest(*box.r);
    chk((info.flags & ipc::kVgaFrameComplete) != 0u && info.rows_valid == info.height, "complete frame");
    return info;
}

void expect_px(const VgaFrameInfo& info, uint32_t w, uint32_t h, PatternFn fn, const char* what) {
    chk(info.width == w && info.height == h, std::string(what) + " dims");
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            if (g_frame[std::size_t{y} * w + x] != fn(x, y, w, h))
                chk(false, std::string(what) + " pixel (" + std::to_string(x) + "," + std::to_string(y) + ")");
}

void bulk_steady_step(vzlab_vga_bulk_state& b, Raster::Out o) {
    ++b.clk_in_line;
    if (b.row_buf && b.sample_clks && b.px_idx < b.sample_count &&
        b.clk_in_line == static_cast<uint32_t>(b.sample_clks[b.px_idx])) {
        b.row_buf[b.px_idx++] = static_cast<uint16_t>(b.held_rgb12);
        if (b.held_rgb12 != 0u) b.row_nonblack = 1u;
    }
    b.prev_rgb12 = b.held_rgb12;
    b.held_rgb12 = o.rgb & 0xFFFu;
    b.held_hs = static_cast<uint8_t>(o.hs & 1u);
    b.held_vs = static_cast<uint8_t>(o.vs & 1u);
}

bool bulk_can_steady(const vzlab_vga_bulk_state& b) {
    return b.active && b.held_hs == b.expected_hs && b.held_vs == b.expected_vs && b.clk_in_line < b.max_clk_in_line;
}

// ---------------------------------------------------------------------------
void case_layout() {
    RegionBox box(42u);
    const auto h0 = box.r->header;
    chk(ipc::validate_vga_visual_header(h0, 42u), "fresh header");
    chk(!ipc::validate_vga_visual_header(h0, 0u) && !ipc::validate_vga_visual_header(h0, 43u), "bad gen");
    auto bad = h0; bad.magic_value ^= 1u; chk(!ipc::validate_vga_visual_header(bad, 42u), "bad magic");
    bad = h0; bad.version = 2u; chk(!ipc::validate_vga_visual_header(bad, 42u), "bad ver");
    bad = h0; bad.region_bytes -= 64u; chk(!ipc::validate_vga_visual_header(bad, 42u), "bad size");
    bad = h0; bad.slot_count = 2u; chk(!ipc::validate_vga_visual_header(bad, 42u), "bad slots");
    chk(ipc::get_vga_source_state(*box.r) == ipc::VgaSource::Unbound && box.r->control.published_epoch.load() == 0u, "init");

    ipc::VgaMapping rw, worker, wrong, client;
    ipc::Fd ro;
    std::string err;
    chk(ipc::create_vga_visual_shared(9u, rw, err) && rw.rw() && rw.writable, "create shared: " + err);
    chk(ipc::map_vga_visual_fd(rw.fd, 9u, false, worker, err), "worker RW: " + err);
    chk(!ipc::map_vga_visual_fd(rw.fd, 10u, false, wrong, err), "stale gen");
    chk(ipc::reopen_vga_fd_readonly(rw.fd, ro, err) && (fcntl(ro.value, F_GETFL) & O_ACCMODE) == O_RDONLY, "reopen RO");
    chk(!ipc::map_vga_visual_fd(ro.value, 9u, true, wrong, err), "unsealed RO rejected");
    chk(ipc::seal_vga_visual_future_write(rw.fd, err), "seal future write: " + err);
    chk(!ipc::map_vga_visual_fd(rw.fd, 9u, true, wrong, err), "RW fd rejected for RO");
    chk(ipc::map_vga_visual_fd(ro.value, 9u, true, client, err) && !client.rw() && client.ro(), "client RO");
    chk(!ipc::map_vga_visual_fd(ro.value, 9u, false, wrong, err), "RO fd rejected for RW");
    ipc::set_vga_source_state(*worker.rw(), ipc::VgaSource::Live);
    chk(ipc::get_vga_source_state(*client.ro()) == ipc::VgaSource::Live, "Live visible");
    ipc::set_vga_source_state(*rw.rw(), ipc::VgaSource::Retired);
    chk(ipc::get_vga_source_state(*client.ro()) == ipc::VgaSource::Retired, "Retired visible");

    char proc_path[64]{};
    std::snprintf(proc_path, sizeof(proc_path), "/proc/self/fd/%d", ro.value);
    if (ipc::Fd reopened_rw(::open(proc_path, O_RDWR | O_CLOEXEC)); reopened_rw) {
        void* m = ::mmap(nullptr, sizeof(VgaVisualRegion), PROT_READ | PROT_WRITE, MAP_SHARED, reopened_rw.value, 0);
        chk(m == MAP_FAILED && errno == EPERM, "reopen mmap EPERM");
        if (m != MAP_FAILED) ::munmap(m, sizeof(VgaVisualRegion));
        const uint8_t b = 0u;
        chk(::write(reopened_rw.value, &b, 1u) == -1 && errno == EPERM, "reopen write EPERM");
    } else {
        chk(errno == EACCES || errno == EPERM, "proc reopen denied");
    }
    int pfd[2];
    chk(pipe(pfd) == 0, "pipe");
    chk(!ipc::map_vga_visual_fd(pfd[0], 9u, true, wrong, err), "non-memfd rejected");
    ::close(pfd[0]); ::close(pfd[1]);
}

void case_seqlock() {
    RegionBox box;
    auto& r = *box.r;
    constexpr uint32_t w = 320u, h = 240u;
    // Regression: publish_vga_frame rejects non-empty pixel count with nullptr buffer.
    {
        VgaFrameInfo bad{};
        bad.width = w; bad.height = h; bad.rows_valid = h;
        chk(!ipc::publish_vga_frame(r, bad, nullptr), "publish_vga_frame rejects npx > 0 && px == nullptr");
        chk(r.control.published_epoch.load() == 0u, "rejected null publish leaves epoch 0");
    }
    auto a = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    auto b = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    std::fill_n(a.get(), w * h, uint16_t{0x111u});
    std::fill_n(b.get(), w * h, uint16_t{0xEEEu});
    const uint64_t fa = ipc::vga_fnv1a64(a.get(), w * h), fb = ipc::vga_fnv1a64(b.get(), w * h);
    std::atomic<bool> stop{false};
    std::thread writer([&] {
        for (uint64_t n = 1; !stop.load(std::memory_order_relaxed); ++n) {
            VgaFrameInfo info{};
            info.width = w; info.height = h; info.rows_valid = h; info.frame_seq = n;
            const bool odd = (n & 1u) != 0u;
            info.content_fnv1a64 = odd ? fa : fb;
            chk(ipc::publish_vga_frame(r, info, odd ? a.get() : b.get()), "publish");
            if ((n & 31u) == 0u) std::this_thread::yield();
        }
    });
    struct Join { std::atomic<bool>& s; std::thread& t; ~Join() { s = true; if (t.joinable()) t.join(); } } jg{stop, writer};
    auto dst = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    uint32_t good = 0;
    uint64_t last_epoch = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (good < 2000u && std::chrono::steady_clock::now() < deadline) {
        VgaFrameInfo info{};
        if (!ipc::read_vga_frame(r, last_epoch, info, dst.get(), ipc::kVgaMaxPixels)) {
            std::this_thread::yield();
            continue;
        }
        chk(info.width == w && info.rows_valid == h, "seqlock dims");
        const uint16_t v = dst[0];
        chk(v == 0x111u || v == 0xEEEu, "seqlock value");
        const uint16_t* const ref = (v == 0x111u) ? a.get() : b.get();
        if (std::memcmp(dst.get(), ref, std::size_t{w} * h * sizeof(uint16_t)) != 0) {
            for (uint32_t i = 0; i < w * h; ++i)
                if (dst[i] != v) chk(false, "torn seqlock frame at pixel " + std::to_string(i));
            chk(false, "torn seqlock frame");
        }
        chk(info.content_fnv1a64 == (v == 0x111u ? fa : fb) && info.epoch > last_epoch, "seqlock FNV/epoch");
        last_epoch = info.epoch;
        ++good;
    }
    stop = true;
    writer.join();
    chk(good == 2000u, "2000 consistent reads (got " + std::to_string(good) + ")");
    VgaFrameInfo info{};
    chk(!ipc::read_vga_frame(r, r.control.published_epoch.load(), info, dst.get(), ipc::kVgaMaxPixels), "unchanged epoch");
    chk(!ipc::read_vga_frame(r, 0u, info, dst.get(), 6u), "capacity not multiple of 4");
}

void case_decode_standard() {
    const auto info = decode(mode_spec(1, 4), 5);
    chk(info.timing_id == 1u && info.cpp_q8 == 1024u && info.h_sync_px == 96u && info.h_total_px == 800u &&
            info.h_back_px == 48u && info.v_total_lines == 525u && info.v_sync_lines == 2u && info.v_back_lines == 33u &&
            info.line_clocks == 3200u && (info.flags & ipc::kVgaFrameStandardTiming) != 0u &&
            (info.flags & (ipc::kVgaFrameHsyncPositive | ipc::kVgaFrameVsyncPositive | ipc::kVgaFrameRawRaster |
                           ipc::kVgaFrameBlack)) == 0u &&
            info.signal == static_cast<uint32_t>(ipc::VgaSignal::Locked), "640x480 metadata");
    expect_px(info, 640, 480, bars_fn, "640x480 div4");
    auto ref = std::make_unique<uint16_t[]>(640u * 480u);
    pat::fill_vga_bars(640, 480, ref.get());
    chk(info.content_fnv1a64 == ipc::vga_fnv1a64(ref.get(), 640u * 480u), "FNV == reference");
}

void case_decode_oversample() {
    for (uint32_t id : {1u, 6u}) {
        uint64_t fnv0 = 0;
        const auto* m = ipc::find_vga_mode(id);
        for (uint32_t div : {1u, 2u, 4u}) {
            const auto info = decode(mode_spec(id, div), 5);
            chk(info.timing_id == id && info.cpp_q8 == div * 256u, "oversample timing/cpp");
            expect_px(info, m->h_act, m->v_act, bars_fn, "oversample");
            if (!fnv0) fnv0 = info.content_fnv1a64;
            chk(info.content_fnv1a64 == fnv0, "identical image across DIV");
        }
    }
}

void case_decode_rational() {
    auto s = mode_spec(2, 3); s.cpp[1] = 2; s.cpp_n = 2;
    chk(s.line_clocks() == 2640u, "2.5 cpp line");
    auto info = decode(s, 5);
    chk(info.timing_id == 2u && info.cpp_q8 == 640u, "800x600@60 cpp2.5");
    expect_px(info, 800, 600, bars_fn, "800x600@60");

    auto p = mode_spec(3, 2); p.hpos = p.vpos = true;
    info = decode(p, 6);
    constexpr uint32_t kPos = ipc::kVgaFrameHsyncPositive | ipc::kVgaFrameVsyncPositive;
    chk(info.timing_id == 3u && info.cpp_q8 == 512u && (info.flags & kPos) == kPos, "800x600@72 +/+");
    expect_px(info, 800, 600, bars_fn, "800x600@72");
}

void case_decode_fast_presets() {
    for (auto [id, div, w, h] : std::initializer_list<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>>{
             {5u, 2u, 320u, 240u}, {6u, 4u, 160u, 120u}}) {
        const auto info = decode(mode_spec(id, div), 5);
        chk(info.timing_id == id, "fast preset id");
        expect_px(info, w, h, bars_fn, "fast preset");
    }
}

void case_decode_custom_raw() {
    const auto info = decode(custom_spec(), 6);
    chk((info.flags & ipc::kVgaFrameRawRaster) != 0u && (info.flags & ipc::kVgaFrameStandardTiming) == 0u &&
            info.timing_id == 0u && info.cpp_q8 == 1024u && info.h_total_px == 130u && info.h_sync_px == 10u &&
            info.v_total_lines == 82u && info.v_sync_lines == 2u, "custom raw meta");
    expect_px(info, 120, 80, custom_win, "custom raw");

    // 1. All-black raw raster picks cpp=1, then captures 4-cpp grid on live switch.
    {
        auto s = custom_spec(); s.fn = black_fn;
        RegionBox box; worker::VgaCapture cap(*box.r, every_frame()); Raster r(s); Driver d{cap, r};
        d.clocks(s.frame_clocks() * 5);
        chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().cpp_q8 == 256u, "black raw cpp=1");
        r.respec(custom_spec()); d.clocks(custom_spec().frame_clocks() * 3);
        const auto li = read_latest(*box.r);
        chk(li.width == 480u && li.height == 80u, "480x80");
        for (uint32_t y = 0; y < 80u; ++y)
            for (uint32_t x = 0; x < 480u; ++x)
                chk(g_frame[std::size_t{y} * 480u + x] == custom_win(x / 4u, y, 120u, 80u), "black->live px");
    }
    // 2. Coarse cpp=8 relocks to cpp=4 when finer transitions appear.
    {
        auto s = custom_spec(); s.fn = coarse8_win;
        RegionBox box; worker::VgaCapture cap(*box.r, every_frame()); Raster r(s); Driver d{cap, r};
        d.clocks(s.frame_clocks() * 5);
        chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().cpp_q8 == 2048u, "coarse cpp=8");
        r.respec(custom_spec()); d.clocks(custom_spec().frame_clocks() * 6);
        chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().cpp_q8 == 1024u, "relock cpp=4");
        expect_px(read_latest(*box.r), 120, 80, custom_win, "relocked cpp=4");
    }
    // 3. Constant 121-clock & alternating 120/121-clock raw rasters (zero drops).
    for (bool alt : {false, true}) {
        RegionBox box; auto cfg = every_frame(); cfg.cpp_override = 1u;
        worker::VgaCapture cap(*box.r, cfg); Raster dummy(custom_spec()); Driver d{cap, dummy};
        const uint32_t w = alt ? 100u : 101u;
        for (uint32_t f = 0; f < 6u; ++f)
            for (uint32_t l = 0; l < 18u; ++l)
                for (uint32_t c = 0, len = (alt && (l & 1u) == 0u) ? 120u : 121u; c < len; ++c) {
                    const uint32_t rgb = (l >= 2u && c >= 20u && c - 20u < w) ? bars_fn(c - 20u, l - 2u, w, 16u) : 0u;
                    d.step(rgb, c < 20u ? 0u : 1u, l < 2u ? 0u : 1u);
                }
        chk(cap.signal() == ipc::VgaSignal::Locked && cap.frames_dropped() == 0u, "120/121 locked");
        const auto li = read_latest(*box.r);
        chk((li.flags & ipc::kVgaFrameComplete) != 0u && li.width == w && li.height == 16u, "120/121 dims");
        expect_px(li, w, 16u, bars_fn, alt ? "alt 120/121" : "const 121");
    }
    // 4. Mid-line VS lead drops frames and never publishes Complete.
    {
        RegionBox box; auto cfg = every_frame(); cfg.cpp_override = 1u;
        worker::VgaCapture cap(*box.r, cfg); Raster dummy(custom_spec()); Driver d{cap, dummy};
        for (uint32_t f = 0; f < 6u; ++f)
            for (uint32_t l = 0; l < 20u; ++l)
                for (uint32_t c = 0; c < 100u; ++c) {
                    const bool in_vs = (l == 19u && c >= 70u) || l < 1u || (l == 1u && c < 70u);
                    d.step(c >= 10u ? 0xA5Au : 0u, c < 10u ? 0u : 1u, in_vs ? 0u : 1u);
                }
        chk(cap.signal() == ipc::VgaSignal::Locked && cap.frames_dropped() >= 2u &&
                cap.frames_decoded() == 0u && cap.commits() == 0u, "mid-line VS drops");
        VgaFrameInfo dummy_info{};
        auto buf = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
        chk(!ipc::read_vga_frame(*box.r, 0u, dummy_info, buf.get(), ipc::kVgaMaxPixels), "no published frame");
    }
}

void case_decode_skew() {
    auto s = mode_spec(1, 4); s.skew = 1;
    auto info = decode(s, 5);
    chk(info.timing_id == 1u, "skew std");
    expect_px(info, 640, 480, bars_fn, "640 skew1");
    auto c = custom_spec(); c.skew = 1;
    expect_px(decode(c, 6), 120, 80, custom_win, "raw cpp4 skew1");
    c.cpp[0] = 2;
    info = decode(c, 6);
    chk(info.cpp_q8 == 512u && info.width == 120u, "raw cpp2 skew1");
    expect_px(info, 120, 80, custom_win, "raw cpp2 skew1");
}

void case_cpp_override() {
    auto cfg = every_frame(); cfg.cpp_override = 2;
    auto info = decode(mode_spec(1, 2), 5, cfg);
    chk((info.flags & (ipc::kVgaFrameCppOverride | ipc::kVgaFrameStandardTiming)) ==
            (ipc::kVgaFrameCppOverride | ipc::kVgaFrameStandardTiming), "override std");
    expect_px(info, 640, 480, bars_fn, "override 2");
    info = decode(custom_spec(), 6, cfg);
    chk((info.flags & (ipc::kVgaFrameCppOverride | ipc::kVgaFrameRawRaster)) ==
            (ipc::kVgaFrameCppOverride | ipc::kVgaFrameRawRaster) && info.width == 240u && info.cpp_q8 == 512u, "override raw");

    ::setenv("VZLAB_VGA_COMMIT", "every-frame", 1);
    ::setenv("VZLAB_VGA_CLKS_PER_PIXEL", "16", 1);
    auto env = worker::VgaCaptureConfig::from_env();
    chk(env.min_commit_interval_ns == 0u && env.cpp_override == 16u, "env parse");
    for (const char* bad : {"0", "17", "2x", "-1", " 2"}) {
        ::setenv("VZLAB_VGA_CLKS_PER_PIXEL", bad, 1);
        bool threw = false;
        try { (void)worker::VgaCaptureConfig::from_env(); } catch (const ipc::Error&) { threw = true; }
        chk(threw, std::string("bad cpp rejected: ") + bad);
    }
    ::unsetenv("VZLAB_VGA_CLKS_PER_PIXEL");
    ::setenv("VZLAB_VGA_COMMIT", "sometimes", 1);
    bool threw = false;
    try { (void)worker::VgaCaptureConfig::from_env(); } catch (const ipc::Error&) { threw = true; }
    chk(threw, "bad commit rejected");
    ::unsetenv("VZLAB_VGA_COMMIT");
    env = worker::VgaCaptureConfig::from_env();
    chk(env.min_commit_interval_ns == 16'666'667u && env.cpp_override == 0u, "env defaults");
}

void case_signal_states() {
    RegionBox box; worker::VgaCapture cap(*box.r, every_frame());
    chk(cap.signal() == ipc::VgaSignal::NoSignal, "init NoSignal");
    auto s640 = mode_spec(1, 1), s320 = mode_spec(5, 1), s160 = mode_spec(6, 1);
    Raster r(s640); Driver d{cap, r};
    d.clocks(s640.frame_clocks() * 5);
    chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().width == 640u, "640 locked");
    const uint64_t seq1 = read_latest(*box.r).frame_seq;

    r.respec(s320);
    bool saw_locking = false;
    for (uint32_t i = 0; i < 1600u; ++i) { d.clocks(1); if (cap.signal() == ipc::VgaSignal::Locking) saw_locking = true; }
    chk(saw_locking, "switch -> Locking");
    d.clocks(s320.frame_clocks() * 5);
    chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().width == 320u && cap.locked_info().timing_id == 5u, "relock 320");
    const auto info = read_latest(*box.r);
    chk(info.width == 320u && info.frame_seq > seq1, "seq monotonic");
    expect_px(info, 320, 240, bars_fn, "relock 320");

    r.respec(s160); d.clocks(s160.frame_clocks() * 5);
    chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().timing_id == 6u, "160 locked");
    auto wide = s160; wide.h_sync = 26; wide.h_bp = 10;
    r.respec(wide); d.clocks(wide.frame_clocks() * 6);
    chk(cap.signal() == ipc::VgaSignal::Locked && cap.locked_info().hsync_clocks == 26u && !cap.locked_info().standard, "wide hsync relock");

    d.hold(worker::VgaCapture::kNoSignalClocks + 16u, 0u, 1u, 1u);
    chk(cap.signal() == ipc::VgaSignal::NoSignal && ipc::get_vga_live_signal(*box.r) == ipc::VgaSignal::NoSignal, "NoSignal");

    bool saw_again = false;
    for (uint64_t c = 0; c < worker::VgaCapture::kHsyncOnlyClocks + 3200u; c += 800u) {
        d.hold(96, 0u, 0u, 1u); d.hold(704, 0u, 1u, 1u);
        if (cap.signal() == ipc::VgaSignal::Locking) saw_again = true;
    }
    chk(saw_again && cap.signal() == ipc::VgaSignal::HsyncOnly, "HsyncOnly");

    r.respec(s640); d.clocks(s640.frame_clocks() * 5);
    chk(cap.signal() == ipc::VgaSignal::Locked && read_latest(*box.r).frame_seq > info.frame_seq, "relock after HsyncOnly");
}

void case_black_frame() {
    auto s = mode_spec(6, 2); s.fn = black_fn;
    const auto blk = decode(s, 5), bars = decode(mode_spec(6, 2), 5);
    chk((blk.flags & ipc::kVgaFrameBlack) != 0u && blk.timing_id == 6u && (bars.flags & ipc::kVgaFrameBlack) == 0u, "black flag");
}

void case_zero_alloc() {
    RegionBox box; auto cfg = every_frame(); cfg.partial_after_ns = 1u; cfg.now_fn = fake_now; g_fake_now = 1'000'000'000u;
    worker::VgaCapture cap(*box.r, cfg); const auto s = mode_spec(1, 1); Raster r(s); Driver d{cap, r};
    g_alloc_count = 0; g_alloc_armed = true;
    for (uint32_t i = 0; i < 4u * 525u; ++i) { d.clocks(s.line_clocks()); g_fake_now += 1'000'000u; cap.poll(g_fake_now); }
    g_alloc_armed = false;
    chk(cap.frames_decoded() >= 1u && cap.commits() >= 2u && g_alloc_count.load() == 0u, "zero alloc");
}

void case_bulk_parity() {
    auto cmp_meta = [](const VgaFrameInfo& a, const VgaFrameInfo& b, const char* tag) {
        chk(a.content_fnv1a64 == b.content_fnv1a64 && a.width == b.width && a.height == b.height &&
                a.rows_valid == b.rows_valid && a.flags == b.flags && a.timing_id == b.timing_id && a.cpp_q8 == b.cpp_q8, tag);
    };
    for (auto [id, div, frames] : std::initializer_list<std::tuple<uint32_t, uint32_t, uint32_t>>{{6u, 1u, 6u}, {1u, 4u, 5u}}) {
        const auto s = mode_spec(id, div);
        const uint64_t total = s.frame_clocks() * frames;
        RegionBox sb, bb, hb;
        worker::VgaCapture cs(*sb.r, every_frame()), cb(*bb.r, every_frame()), ch(*hb.r, every_frame());
        Raster rs(s), rb(s), rh(s);
        Driver ds{cs, rs}, dh{ch, rh};
        ds.clocks(total);

        // Mode A: continuous bulk + handle_bulk_edge, zero allocs.
        vzlab_vga_bulk_state bulk{};
        uint64_t tb = 0u, steady = 0u;
        g_alloc_count = 0; g_alloc_armed = true;
        cb.begin_bulk(bulk);
        for (uint64_t c = 0; c < total; ++c) {
            const auto o = rb.next();
            if (bulk_can_steady(bulk)) { bulk_steady_step(bulk, o); ++steady; }
            else {
                const uint32_t er = bulk.held_rgb12; const uint8_t eh = bulk.held_hs, ev = bulk.held_vs;
                bulk.held_rgb12 = o.rgb & 0xFFFu; bulk.held_hs = o.hs & 1u; bulk.held_vs = o.vs & 1u;
                cb.handle_bulk_edge(bulk, tb, er, eh, ev);
            }
            tb += 10000u;
            if ((c & 0xFFFFu) == 0xFFFFu) { cb.commit_bulk(bulk); cb.begin_bulk(bulk); }
        }
        cb.commit_bulk(bulk);
        g_alloc_armed = false;
        chk(g_alloc_count.load() == 0u && steady > total / 2u, "bulk steady/zero-alloc");

        // Mode B: STOP_VGA_EDGE handoff alternating with slow on_eval.
        for (uint64_t rem = total; rem > 0;) {
            const uint64_t fc = std::min<uint64_t>(rem, s.line_clocks() * 7u + 37u);
            vzlab_vga_bulk_state st{};
            ch.begin_bulk(st);
            bool open = true;
            for (uint64_t done = 0; done < fc; ++done) {
                if (bulk_can_steady(st)) { bulk_steady_step(st, rh.next()); dh.t_ps += 10000u; }
                else {
                    ch.commit_bulk(st); open = false; dh.clocks(1u);
                    if (done + 1 < fc) { ch.begin_bulk(st); open = true; }
                }
            }
            if (open) ch.commit_bulk(st);
            rem -= fc;
            const uint64_t sc = std::min<uint64_t>(rem, 19u);
            if (sc) { dh.clocks(sc); rem -= sc; }
        }
        const auto si = read_latest(*sb.r), bi = read_latest(*bb.r), hi = read_latest(*hb.r);
        chk(cb.signal() == cs.signal() && cb.frames_decoded() == cs.frames_decoded(), "bulk stats");
        chk(ch.signal() == cs.signal() && ch.frames_decoded() == cs.frames_decoded(), "handoff stats");
        cmp_meta(bi, si, "bulk meta"); cmp_meta(hi, si, "handoff meta");
    }
    // NoSignal boundary parity in bulk.
    const auto s = mode_spec(6u, 1u);
    RegionBox sb, bb; worker::VgaCapture cs(*sb.r, every_frame()), cb(*bb.r, every_frame());
    Raster rs(s), rb(s); Driver ds{cs, rs}, db{cb, rb};
    ds.clocks(s.frame_clocks() * 5u + 30u); db.clocks(s.frame_clocks() * 5u + 30u);
    chk(cs.signal() == ipc::VgaSignal::Locked && cb.signal() == ipc::VgaSignal::Locked, "both locked");
    vzlab_vga_bulk_state bulk{}; cb.begin_bulk(bulk);
    const uint64_t stall = worker::VgaCapture::kNoSignalClocks + 5u;
    ds.hold(stall, 0u, 1u, 1u);
    for (uint64_t c = 0; c < stall; ++c) {
        if (bulk_can_steady(bulk)) { ++bulk.clk_in_line; bulk.prev_rgb12 = bulk.held_rgb12; bulk.held_rgb12 = 0u; bulk.held_hs = bulk.held_vs = 1u; }
        else { const uint32_t er = bulk.held_rgb12; const uint8_t eh = bulk.held_hs, ev = bulk.held_vs; bulk.held_rgb12 = 0u; bulk.held_hs = bulk.held_vs = 1u; cb.handle_bulk_edge(bulk, db.t_ps, er, eh, ev); }
        db.t_ps += 10000u;
    }
    cb.commit_bulk(bulk);
    chk(cs.signal() == ipc::VgaSignal::NoSignal && cb.signal() == ipc::VgaSignal::NoSignal, "bulk NoSignal parity");
}

void case_throttle() {
    auto mk_cfg = []() {
        worker::VgaCaptureConfig c{};
        c.min_commit_interval_ns = 1'000'000'000u; c.partial_after_ns = 250'000'000u; c.now_fn = fake_now;
        return c;
    };
    auto lock_first = [](worker::VgaCapture& cap, Driver& d, const RasterSpec& s) {
        uint64_t g = 0;
        while (cap.commits() == 0u && g++ < s.frame_clocks() * 8u) d.clocks(1);
        chk(cap.commits() == 1u, "first frame committed");
    };
    const auto s = mode_spec(6, 1);
    {
        RegionBox box; g_fake_now = 5'000'000'000u;
        worker::VgaCapture cap(*box.r, mk_cfg()); Raster r(s); Driver d{cap, r};
        lock_first(cap, d, s);
        d.clocks(s.frame_clocks() / 2u);
        g_fake_now += 100'000'000u; cap.poll(g_fake_now); chk(cap.commits() == 1u, "no partial <250ms");
        g_fake_now += 200'000'000u; cap.poll(g_fake_now); chk(cap.commits() == 2u, "partial >=250ms");
        auto info = read_latest(*box.r);
        chk((info.flags & ipc::kVgaFramePartial) && !(info.flags & ipc::kVgaFrameComplete) &&
                info.rows_valid > 0u && info.rows_valid < info.height, "partial info");
        d.clocks(s.frame_clocks() * 4u); cap.poll(g_fake_now);
        chk(cap.commits() == 2u && cap.pending_deadline_ns() == g_fake_now + 1'000'000'000u &&
                worker::vga_idle_timeout_ms(cap, g_fake_now + 300'000'000u) == 700 &&
                cap.frames_dropped() > 0u && box.r->control.frames_dropped.load() == cap.frames_dropped(), "throttled");
        g_fake_now += 1'000'000'000u; cap.poll(g_fake_now); chk(cap.commits() == 3u, "flushed");
        info = read_latest(*box.r);
        chk((info.flags & ipc::kVgaFrameComplete) && info.frame_seq == cap.frames_decoded(), "flushed complete");
        expect_px(info, 160, 120, bars_fn, "throttled frame");
    }
    // Truncated row 10 partial checks (bars + black prefix with non-black truncated row).
    for (bool blk : {false, true}) {
        RegionBox box; g_fake_now = blk ? 20'000'000'000u : 10'000'000'000u;
        worker::VgaCapture cap(*box.r, mk_cfg());
        auto sp = s; if (blk) sp.fn = black_fn;
        Raster r(sp); Driver d{cap, r};
        lock_first(cap, d, sp);
        d.clocks(164u + 18u * sp.line_clocks());
        const uint32_t hi = blk ? 0xF00u : 0xFFFu;
        d.hold(50u, hi, 1u, 1u); d.hold(24u, 0u, 0u, 1u); d.hold(176u, hi, 1u, 1u); d.hold(24u, 0u, 0u, 1u); d.hold(1u, blk ? 0u : hi, 1u, 1u);
        g_fake_now += 300'000'000u; cap.poll(g_fake_now);
        chk(cap.commits() == 2u, "truncated partial fired");
        const auto info = read_latest(*box.r);
        chk((info.flags & ipc::kVgaFramePartial) && !(info.flags & ipc::kVgaFrameComplete) && info.rows_valid == 10u, "rows_valid==10");
        if (blk) chk((info.flags & ipc::kVgaFrameBlack) != 0u, "truncated black flag kept");
        else for (uint32_t y = 0; y < 10u; ++y)
                 for (uint32_t x = 0; x < 160u; ++x) chk(g_frame[std::size_t{y} * 160u + x] == bars_fn(x, y, 160u, 120u), "prefix px");
    }
    // Black rows 0..9 + in-progress non-black row 10 keeps kVgaFrameBlack until row 10 completes.
    {
        RegionBox box; g_fake_now = 30'000'000'000u;
        worker::VgaCapture cap(*box.r, mk_cfg());
        auto sp = s; sp.fn = [](uint32_t, uint32_t y, uint32_t, uint32_t) -> uint16_t { return y >= 10u ? 0xF00u : 0u; };
        Raster r(sp); Driver d{cap, r};
        lock_first(cap, d, sp);
        d.clocks(164u + 18u * sp.line_clocks() + 100u);
        g_fake_now += 300'000'000u; cap.poll(g_fake_now);
        auto info = read_latest(*box.r);
        chk(cap.commits() == 2u && info.rows_valid == 10u && (info.flags & ipc::kVgaFrameBlack) != 0u, "mid-row black kept");
        d.clocks(sp.line_clocks() - 100u);
        g_fake_now += 300'000'000u; cap.poll(g_fake_now);
        info = read_latest(*box.r);
        chk(cap.commits() == 3u && info.rows_valid == 11u && (info.flags & ipc::kVgaFrameBlack) == 0u, "post-row black cleared");
    }
}

void case_rgba_convert() {
    uint16_t px[4096]; uint8_t rgba[4096 * 4];
    for (uint32_t i = 0; i < 4096u; ++i) px[i] = static_cast<uint16_t>(i);
    ipc::vga_rgb444_to_rgba8(px, 4096u, rgba);
    for (uint32_t i = 0; i < 4096u; ++i)
        chk(rgba[4 * i] == ((i >> 8) & 15u) * 17u && rgba[4 * i + 1] == ((i >> 4) & 15u) * 17u &&
                rgba[4 * i + 2] == (i & 15u) * 17u && rgba[4 * i + 3] == 255u, "rgba");
    const uint16_t one = 0x1234u;
    uint64_t h = ((0xcbf29ce484222325ULL ^ 0x34u) * 0x100000001b3ULL ^ 0x12u) * 0x100000001b3ULL;
    chk(ipc::vga_fnv1a64(&one, 1u) == h, "fnv1a64");
}

void case_test_pattern() {
    constexpr uint32_t w = 640u, h = 480u;
    auto px = std::make_unique<uint16_t[]>(w * h);
    pat::fill_colorbars8(w, h, px.get());
    for (uint32_t b = 0; b < 8u; ++b)
        chk(px[b * w / 8u] == pat::kColorbars8[b] && px[std::size_t{h - 1u} * w + (b + 1u) * w / 8u - 1u] == pat::kColorbars8[b], "cb8");
    pat::fill_vga_bars(w, h, px.get());
    chk(px[0] == 0xFFFu && px[w - 1u] == 0xFFFu && px[std::size_t{h - 1u} * w] == 0xFFFu &&
            px[std::size_t{h - 2u} * w + 1u] == 0xFFFu && px[std::size_t{h - 2u} * w + 2u] == 0u &&
            px[std::size_t{h - 2u} * w + 2u] == pat::vga_bars_pixel(2u, h - 2u, w, h), "vga_bars");
    pat::fill_smpte(w, h, px.get());
    const uint32_t top = pat::smpte_top_end(h), mid = pat::smpte_mid_end(h), split = w * 5u / 7u;
    chk(top == 320u && mid == 360u, "smpte bands");
    for (uint32_t b = 0; b < 7u; ++b) {
        const uint32_t xc = (2u * b + 1u) * w / 14u;
        chk(px[std::size_t{10u} * w + xc] == pat::kSmpteTop[b] && px[std::size_t{top + 5u} * w + xc] == pat::kSmpteMid[b], "smpte top/mid");
    }
    for (uint32_t i = 0; i < 4u; ++i)
        chk(px[std::size_t{h - 1u} * w + (2u * i + 1u) * split / 8u] == pat::kSmpteLow[i] &&
                px[std::size_t{mid + 1u} * w + split + (2u * i + 1u) * (w - split) / 8u] == pat::kSmptePluge[i], "smpte low/pluge");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || std::string_view(argv[1]) != "--case") {
        std::cerr << "usage: vzlab-vga-tests --case <name>\n";
        return 2;
    }
    const std::string_view name = argv[2];
    static constexpr struct { const char* name; void (*fn)(); } cases[] = {
        {"layout", case_layout}, {"seqlock", case_seqlock}, {"decode-standard", case_decode_standard},
        {"decode-oversample", case_decode_oversample}, {"decode-rational", case_decode_rational},
        {"decode-fast-presets", case_decode_fast_presets}, {"decode-custom-raw", case_decode_custom_raw},
        {"decode-skew", case_decode_skew}, {"cpp-override", case_cpp_override}, {"signal-states", case_signal_states},
        {"black-frame", case_black_frame}, {"zero-alloc", case_zero_alloc}, {"bulk-parity", case_bulk_parity},
        {"throttle", case_throttle}, {"rgba-convert", case_rgba_convert}, {"test-pattern", case_test_pattern},
    };
    for (const auto& c : cases) {
        if (name == c.name) {
            try { c.fn(); } catch (const std::exception& e) {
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
