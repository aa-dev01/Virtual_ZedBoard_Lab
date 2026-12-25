#pragma once
// Phase 7 M4 companion shared memory for the Live Virtual VGA Monitor.
//
// This region is additive and independent from BoardVisualRegion: it has its
// own magic, version and attach handshake so kBoardVisualVersion stays at 13.
// The worker owns the only writable mapping. The supervisor hands clients a
// read-only reopen of the same memfd, so a frame is never copied per peer.

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

namespace vzlab::ipc {

static_assert(sizeof(void*) == 8, "RO-mapped atomic loads require 64-bit native loads (no cmpxchg8b)");
static_assert(std::endian::native == std::endian::little, "VGA pixel words are packed little-endian");

inline constexpr uint64_t kVgaVisualMagic = 0x565a4c4142564741ULL; // "VZLABVGA"
inline constexpr uint64_t kVgaAttachMagic = 0x565a4c4142564754ULL; // "VZLABVGT"
inline constexpr uint32_t kVgaVisualVersion = 1u;
// Carried in BoardVisualAttachReply::reserved on a successful board visual attach.
inline constexpr uint32_t kBoardVisualAttachCapVga = 1u << 0u;
inline constexpr uint32_t kVgaMaxWidth = 1024u;
inline constexpr uint32_t kVgaMaxHeight = 768u;
inline constexpr uint32_t kVgaMaxPixels = kVgaMaxWidth * kVgaMaxHeight;      // 786432
inline constexpr std::size_t kVgaFrameWords = kVgaMaxPixels / 4u;            // 196608 (4x RGB444 u16 per u64, LE)
inline constexpr uint32_t kVgaSlotCount = 3u;
inline constexpr uint32_t kVgaPixelRgb444 = 1u;                              // u16 0x0RGB, R = bits 11:8
inline constexpr uint64_t kVgaSimClockHz = 100'000'000ULL;

enum class VgaSource : uint32_t { Unbound = 0, NoVgaPorts = 1, Live = 2, Retired = 3 };
enum class VgaSignal : uint32_t { NoSignal = 0, HsyncOnly = 1, Locking = 2, Locked = 3, OutOfRange = 4 };

inline constexpr uint32_t kVgaFrameComplete = 1u << 0u;
inline constexpr uint32_t kVgaFramePartial = 1u << 1u;
inline constexpr uint32_t kVgaFrameHsyncPositive = 1u << 2u;
inline constexpr uint32_t kVgaFrameVsyncPositive = 1u << 3u;
inline constexpr uint32_t kVgaFrameStandardTiming = 1u << 4u;
inline constexpr uint32_t kVgaFrameRawRaster = 1u << 5u;
inline constexpr uint32_t kVgaFrameBlack = 1u << 6u;
inline constexpr uint32_t kVgaFrameCppOverride = 1u << 7u;

struct VgaFrameInfo { // 88 B, no padding, copied as 11 atomic words
    uint64_t epoch{0}, frame_seq{0}, sim_time_ps{0}, content_fnv1a64{0};
    uint32_t width{0}, height{0}, rows_valid{0}, flags{0};
    uint32_t h_total_px{0}, v_total_lines{0}, h_sync_px{0}, v_sync_lines{0}, h_back_px{0}, v_back_lines{0};
    uint32_t line_clocks{0}, cpp_q8{0}, timing_id{0}, signal{0};
};
inline constexpr std::size_t kVgaInfoWords = sizeof(VgaFrameInfo) / 8u; // 11

struct alignas(64) VgaVisualHeader { // 64 B
    uint64_t magic_value{kVgaVisualMagic};
    uint32_t version{kVgaVisualVersion}, generation{0}, max_width{kVgaMaxWidth}, max_height{kVgaMaxHeight};
    uint32_t slot_count{kVgaSlotCount}, pixel_format{kVgaPixelRgb444};
    uint32_t frame_words{static_cast<uint32_t>(kVgaFrameWords)}, region_bytes{0};
    uint32_t reserved[6]{};
};
struct alignas(64) VgaVisualControl { // 64 B
    std::atomic<uint32_t> source_state{0}, signal{0}, active_slot{0}, reserved0{0};
    std::atomic<uint64_t> published_epoch{0}, frames_decoded{0}, frames_dropped{0}, last_sync_sim_ps{0};
    uint8_t pad[16]{};
};
struct alignas(64) VgaFrameSlot {
    std::atomic<uint64_t> seq{0};
    uint8_t pad0[56]{};
    std::atomic<uint64_t> info[kVgaInfoWords]{};
    uint8_t pad1[40]{};
    std::atomic<uint64_t> pixels[kVgaFrameWords]{};
};
struct alignas(64) VgaVisualRegion {
    VgaVisualHeader header{};
    VgaVisualControl control{};
    VgaFrameSlot slots[kVgaSlotCount]{};
};

struct VgaVisualAttachRequest {
    uint64_t magic_value{kVgaAttachMagic};
    uint32_t version{kVgaVisualVersion};
    uint32_t generation{0};
};
struct VgaVisualAttachReply {
    uint64_t magic_value{kVgaAttachMagic};
    uint32_t version{kVgaVisualVersion};
    uint32_t generation{0};
    uint32_t status{0};
    uint32_t flags{0};
};

static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free);
static_assert(sizeof(std::atomic<uint64_t>) == 8u && sizeof(std::atomic<uint32_t>) == 4u);
static_assert(sizeof(VgaFrameInfo) == 88u && std::is_trivially_copyable_v<VgaFrameInfo>);
static_assert(kVgaInfoWords == 11u);
static_assert(sizeof(VgaVisualHeader) == 64u && sizeof(VgaVisualControl) == 64u);
static_assert(std::is_standard_layout_v<VgaFrameSlot> && std::is_standard_layout_v<VgaVisualRegion>);
static_assert(offsetof(VgaFrameSlot, info) == 64u && offsetof(VgaFrameSlot, pixels) == 192u &&
              sizeof(VgaFrameSlot) == 1573056u);
static_assert(offsetof(VgaVisualRegion, control) == 64u && offsetof(VgaVisualRegion, slots) == 128u);
static_assert(sizeof(VgaVisualRegion) == 4719296u && alignof(VgaVisualRegion) == 64u);
static_assert(sizeof(VgaVisualAttachRequest) == 16u && sizeof(VgaVisualAttachReply) == 24u);

inline VgaVisualRegion* init_vga_visual_region(void* mem, uint32_t generation) noexcept {
    if (mem == nullptr) {
        return nullptr;
    }
    std::memset(mem, 0, sizeof(VgaVisualRegion));
    auto* region = new (mem) VgaVisualRegion;
    region->header = VgaVisualHeader{};
    region->header.generation = generation;
    region->header.region_bytes = static_cast<uint32_t>(sizeof(VgaVisualRegion));
    return region;
}

inline bool validate_vga_visual_header(const VgaVisualHeader& hdr, uint32_t expected_generation) noexcept {
    return hdr.magic_value == kVgaVisualMagic &&
           hdr.version == kVgaVisualVersion &&
           expected_generation != 0u &&
           hdr.generation == expected_generation &&
           hdr.max_width == kVgaMaxWidth &&
           hdr.max_height == kVgaMaxHeight &&
           hdr.slot_count == kVgaSlotCount &&
           hdr.pixel_format == kVgaPixelRgb444 &&
           hdr.frame_words == static_cast<uint32_t>(kVgaFrameWords) &&
           hdr.region_bytes == static_cast<uint32_t>(sizeof(VgaVisualRegion));
}

inline uint64_t vga_fnv1a64(const uint16_t* px, std::size_t n) noexcept {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (std::size_t i = 0u; i < n; ++i) {
        h ^= static_cast<uint64_t>(px[i] & 0xFFu);
        h *= 0x100000001b3ULL;
        h ^= static_cast<uint64_t>((px[i] >> 8u) & 0xFFu);
        h *= 0x100000001b3ULL;
    }
    return h;
}

inline void vga_rgb444_to_rgba8(const uint16_t* px, std::size_t n, uint8_t* rgba) noexcept {
    for (std::size_t i = 0u; i < n; ++i) {
        const uint32_t p = px[i];
        rgba[4u * i + 0u] = static_cast<uint8_t>(((p >> 8u) & 15u) * 17u);
        rgba[4u * i + 1u] = static_cast<uint8_t>(((p >> 4u) & 15u) * 17u);
        rgba[4u * i + 2u] = static_cast<uint8_t>((p & 15u) * 17u);
        rgba[4u * i + 3u] = 255u;
    }
}

// Writer side (single writer: the worker). Never allocates.
inline bool publish_vga_frame(VgaVisualRegion& region, VgaFrameInfo info, const uint16_t* px) noexcept {
    if (info.width > kVgaMaxWidth) info.width = kVgaMaxWidth;
    if (info.height > kVgaMaxHeight) info.height = kVgaMaxHeight;
    if (info.rows_valid > info.height) info.rows_valid = info.height;
    const std::size_t npx = static_cast<std::size_t>(info.width) * info.rows_valid;
    if (npx > 0u && px == nullptr) {
        return false;
    }
    auto& ctl = region.control;
    const uint64_t cur_epoch = ctl.published_epoch.load(std::memory_order_relaxed);
    const uint32_t cur_slot = ctl.active_slot.load(std::memory_order_relaxed) % kVgaSlotCount;
    const uint32_t next_slot = (cur_epoch == 0u) ? 0u : ((cur_slot + 1u) % kVgaSlotCount);
    info.epoch = cur_epoch + 1u;
    const std::size_t full_words = npx / 4u;
    const std::size_t tail_px = npx % 4u;

    uint64_t info_words[kVgaInfoWords];
    std::memcpy(info_words, &info, sizeof(info));

    auto& slot = region.slots[next_slot];
    const uint64_t odd_seq = (slot.seq.load(std::memory_order_relaxed) + 1u) | 1ULL;
    slot.seq.store(odd_seq, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    for (std::size_t i = 0u; i < kVgaInfoWords; ++i) {
        slot.info[i].store(info_words[i], std::memory_order_relaxed);
    }
    for (std::size_t i = 0u; i < full_words; ++i) {
        uint64_t w = 0u;
        std::memcpy(&w, px + 4u * i, sizeof(w));
        slot.pixels[i].store(w, std::memory_order_relaxed);
    }
    if (tail_px != 0u) {
        uint64_t w = 0u;
        std::memcpy(&w, px + 4u * full_words, tail_px * sizeof(uint16_t));
        slot.pixels[full_words].store(w, std::memory_order_relaxed);
    }
    std::atomic_thread_fence(std::memory_order_release);
    slot.seq.store(odd_seq + 1u, std::memory_order_release);
    ctl.active_slot.store(next_slot, std::memory_order_release);
    ctl.published_epoch.store(info.epoch, std::memory_order_release);
    return true;
}

// Reader side; works on a PROT_READ mapping. `dst_cap_px` must be a multiple of
// 4 (kVgaMaxPixels is). Returns false when nothing newer than `last_epoch` is
// available or no consistent snapshot was obtained within the retry budget.
inline bool read_vga_frame(const VgaVisualRegion& region, uint64_t last_epoch, VgaFrameInfo& out,
                           uint16_t* dst, std::size_t dst_cap_px) noexcept {
    const auto& ctl = region.control;
    const uint64_t pub0 = ctl.published_epoch.load(std::memory_order_acquire);
    if (pub0 == 0u || pub0 == last_epoch || dst == nullptr || (dst_cap_px % 4u) != 0u) {
        return false;
    }
    for (unsigned attempt = 0u; attempt < 4u; ++attempt) {
        const uint32_t idx = ctl.active_slot.load(std::memory_order_acquire) % kVgaSlotCount;
        const auto& slot = region.slots[idx];
        const uint64_t s1 = slot.seq.load(std::memory_order_acquire);
        if (s1 == 0u || (s1 & 1ULL) != 0u) {
            continue;
        }
        uint64_t info_words[kVgaInfoWords]{};
        for (std::size_t i = 0u; i < kVgaInfoWords; ++i) {
            info_words[i] = slot.info[i].load(std::memory_order_relaxed);
        }
        VgaFrameInfo info{};
        std::memcpy(&info, info_words, sizeof(info));
        if (info.width > kVgaMaxWidth || info.height > kVgaMaxHeight || info.rows_valid > info.height) {
            continue;
        }
        const std::size_t npx = static_cast<std::size_t>(info.width) * info.rows_valid;
        if (npx > dst_cap_px) {
            continue;
        }
        const std::size_t words = (npx + 3u) / 4u;
        for (std::size_t i = 0u; i < words; ++i) {
            const uint64_t w = slot.pixels[i].load(std::memory_order_relaxed);
            std::memcpy(dst + 4u * i, &w, sizeof(w));
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (slot.seq.load(std::memory_order_acquire) != s1) {
            continue;
        }
        if (info.epoch == 0u || info.epoch > ctl.published_epoch.load(std::memory_order_acquire)) {
            continue;
        }
        out = info;
        return true;
    }
    return false;
}

inline void set_vga_source_state(VgaVisualRegion& region, VgaSource s) noexcept {
    const auto v = static_cast<uint32_t>(s);
    if (region.control.source_state.load(std::memory_order_relaxed) != v) {
        region.control.source_state.store(v, std::memory_order_release);
    }
}
inline VgaSource get_vga_source_state(const VgaVisualRegion& region) noexcept {
    const uint32_t v = region.control.source_state.load(std::memory_order_acquire);
    return v <= static_cast<uint32_t>(VgaSource::Retired) ? static_cast<VgaSource>(v) : VgaSource::Unbound;
}
inline void set_vga_live_signal(VgaVisualRegion& region, VgaSignal s) noexcept {
    const auto v = static_cast<uint32_t>(s);
    if (region.control.signal.load(std::memory_order_relaxed) != v) {
        region.control.signal.store(v, std::memory_order_release);
    }
}
inline VgaSignal get_vga_live_signal(const VgaVisualRegion& region) noexcept {
    const uint32_t v = region.control.signal.load(std::memory_order_acquire);
    return v <= static_cast<uint32_t>(VgaSignal::OutOfRange) ? static_cast<VgaSignal>(v) : VgaSignal::NoSignal;
}

struct VgaModeSpec {
    uint32_t id;
    const char* name;
    uint16_t h_act, h_fp, h_sync, h_bp, v_act, v_fp, v_sync, v_bp;
    constexpr uint32_t h_total() const noexcept { return uint32_t{h_act} + h_fp + h_sync + h_bp; }
    constexpr uint32_t v_total() const noexcept { return uint32_t{v_act} + v_fp + v_sync + v_bp; }
};
inline constexpr std::array<VgaModeSpec, 6> kVgaModes{{
    {1u, "VESA 640x480@60", 640, 16, 96, 48, 480, 10, 2, 33},
    {2u, "VESA 800x600@60", 800, 40, 128, 88, 600, 1, 4, 23},
    {3u, "VESA 800x600@72", 800, 56, 120, 64, 600, 37, 6, 23},
    {4u, "VESA 1024x768@60", 1024, 24, 136, 160, 768, 3, 6, 29},
    {5u, "VZLab fast 320x240", 320, 8, 48, 24, 240, 5, 2, 16},
    {6u, "VZLab fast 160x120", 160, 4, 24, 12, 120, 3, 2, 7},
}};
static_assert(kVgaModes[0].h_total() == 800u && kVgaModes[0].v_total() == 525u);
static_assert(kVgaModes[1].h_total() == 1056u && kVgaModes[1].v_total() == 628u);
static_assert(kVgaModes[2].h_total() == 1040u && kVgaModes[2].v_total() == 666u);
static_assert(kVgaModes[3].h_total() == 1344u && kVgaModes[3].v_total() == 806u);
static_assert(kVgaModes[4].h_total() == 400u && kVgaModes[4].v_total() == 263u);
static_assert(kVgaModes[5].h_total() == 200u && kVgaModes[5].v_total() == 132u);

inline const VgaModeSpec* find_vga_mode(uint32_t id) noexcept {
    for (const auto& m : kVgaModes) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

} // namespace vzlab::ipc
