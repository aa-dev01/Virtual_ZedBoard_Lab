#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint64_t kPcbCacheMagicV2 = 0x565A503250434232ULL; // "VZP2PCB2"
inline constexpr uint32_t kPcbCacheVersionV2 = 2u;
inline constexpr uint32_t kPcbAtlasGeneratorVersion = 201u;

struct PcbMipLevel {
    uint32_t width{};
    uint32_t height{};
    std::vector<uint8_t> rgba;
};

struct PcbTextureSet {
    uint32_t width{};
    uint32_t height{};
    std::vector<uint8_t> albedo_ao_rgba;
    std::vector<uint8_t> material_normal_rgba;
    std::vector<PcbMipLevel> albedo_ao_mips;
    std::vector<PcbMipLevel> material_normal_mips;

    uint64_t hash() const noexcept {
        uint64_t h = 14695981039346656037ULL;
        h = fnv1a64_val(width, h);
        h = fnv1a64_val(height, h);
        h = fnv1a64_bytes(albedo_ao_rgba.data(), albedo_ao_rgba.size(), h);
        h = fnv1a64_bytes(material_normal_rgba.data(), material_normal_rgba.size(), h);
        const auto mip_n = static_cast<uint64_t>(albedo_ao_mips.size());
        h = fnv1a64_val(mip_n, h);
        for (const auto& m : albedo_ao_mips) {
            h = fnv1a64_val(m.width, h);
            h = fnv1a64_val(m.height, h);
            h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), h);
        }
        for (const auto& m : material_normal_mips) {
            h = fnv1a64_val(m.width, h);
            h = fnv1a64_val(m.height, h);
            h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), h);
        }
        return h;
    }
};

namespace detail {

inline uint32_t normalize_tex_size(uint32_t size) noexcept {
    uint32_t s = std::max(size, 256u);
    s = std::min(s, 4096u);
    uint32_t pot = 256u;
    while (pot < s && pot < 4096u) {
        pot <<= 1u;
    }
    return pot;
}

inline uint64_t pcb_cache_key_hash(uint32_t size) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(kPcbAtlasGeneratorVersion, h);
    const uint32_t norm_s = normalize_tex_size(size);
    h = fnv1a64_val(norm_s, h);
    const uint64_t layout_h = board_layout_hash();
    h = fnv1a64_val(layout_h, h);
    return h;
}

// ============================================================================
// Pure C++20 Gerber / Altium Vector Stroke Font (Rounded-Cap AA Capsule SDF)
// Coordinates in [0..10] X by [0..14] Y (cap top = 2, x-height = 6, base = 12, descender = 14)
// ============================================================================

struct StrokeSeg {
    uint8_t x0{};
    uint8_t y0{};
    uint8_t x1{};
    uint8_t y1{};
};

struct VectorGlyph {
    uint8_t advance{10u};
    uint8_t count{0u};
    std::array<StrokeSeg, 10> segs{};
};

constexpr VectorGlyph make_glyph(uint8_t adv, std::initializer_list<StrokeSeg> list) noexcept {
    VectorGlyph g{};
    g.advance = adv;
    std::size_t i = 0u;
    for (const auto& s : list) {
        if (i < g.segs.size()) {
            g.segs[i++] = s;
        }
    }
    g.count = static_cast<uint8_t>(i);
    return g;
}

constexpr VectorGlyph vector_glyph(char c) noexcept {
    switch (c) {
    case ' ': return make_glyph(6u, {});
    case '.': return make_glyph(4u, {{2, 12, 2, 12}});
    case ',': return make_glyph(4u, {{2, 12, 1, 14}});
    case '-': return make_glyph(7u, {{1, 7, 6, 7}});
    case '_': return make_glyph(8u, {{0, 13, 8, 13}});
    case '/': return make_glyph(8u, {{1, 12, 7, 2}});
    case ':': return make_glyph(4u, {{2, 6, 2, 6}, {2, 11, 2, 11}});
    case '+': return make_glyph(8u, {{1, 7, 7, 7}, {4, 4, 4, 10}});
    case '(': return make_glyph(6u, {{4, 1, 2, 4}, {2, 4, 2, 10}, {2, 10, 4, 13}});
    case ')': return make_glyph(6u, {{2, 1, 4, 4}, {4, 4, 4, 10}, {4, 10, 2, 13}});

    // Numerals 0..9
    case '0': return make_glyph(10u, {{2, 2, 7, 2}, {7, 2, 8, 4}, {8, 4, 8, 10}, {8, 10, 7, 12}, {7, 12, 2, 12}, {2, 12, 1, 10}, {1, 10, 1, 4}, {1, 4, 2, 2}, {2, 10, 7, 4}});
    case '1': return make_glyph(8u, {{2, 4, 4, 2}, {4, 2, 4, 12}, {2, 12, 6, 12}});
    case '2': return make_glyph(10u, {{1, 4, 3, 2}, {3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 6}, {8, 6, 1, 12}, {1, 12, 8, 12}});
    case '3': return make_glyph(10u, {{1, 3, 3, 2}, {3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 6, 7}, {4, 7, 6, 7}, {6, 7, 8, 9}, {8, 9, 8, 10}, {8, 10, 6, 12}, {6, 12, 3, 12}, {3, 12, 1, 11}});
    case '4': return make_glyph(10u, {{6, 12, 6, 2}, {6, 2, 1, 9}, {1, 9, 8, 9}});
    case '5': return make_glyph(10u, {{8, 2, 2, 2}, {2, 2, 1, 6}, {1, 6, 6, 6}, {6, 6, 8, 8}, {8, 8, 8, 10}, {8, 10, 6, 12}, {6, 12, 2, 12}, {2, 12, 1, 11}});
    case '6': return make_glyph(10u, {{7, 2, 3, 2}, {3, 2, 1, 5}, {1, 5, 1, 10}, {1, 10, 3, 12}, {3, 12, 6, 12}, {6, 12, 8, 10}, {8, 10, 8, 8}, {8, 8, 6, 6}, {6, 6, 1, 6}});
    case '7': return make_glyph(10u, {{1, 2, 8, 2}, {8, 2, 3, 12}});
    case '8': return make_glyph(10u, {{3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 6, 7}, {6, 7, 3, 7}, {3, 7, 1, 4}, {1, 4, 3, 2}, {3, 7, 1, 10}, {1, 10, 3, 12}, {3, 12, 6, 12}, {6, 12, 8, 10}});
    case '9': return make_glyph(10u, {{8, 6, 3, 6}, {3, 6, 1, 4}, {1, 4, 3, 2}, {3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 10}, {8, 10, 6, 12}, {6, 12, 2, 12}});

    // Uppercase A..Z
    case 'A': return make_glyph(10u, {{1, 12, 4, 2}, {4, 2, 5, 2}, {5, 2, 8, 12}, {2, 9, 7, 9}});
    case 'B': return make_glyph(10u, {{1, 2, 1, 12}, {1, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 6, 7}, {1, 7, 6, 7}, {6, 7, 8, 9}, {8, 9, 6, 12}, {6, 12, 1, 12}});
    case 'C': return make_glyph(10u, {{8, 4, 6, 2}, {6, 2, 3, 2}, {3, 2, 1, 4}, {1, 4, 1, 10}, {1, 10, 3, 12}, {3, 12, 6, 12}, {6, 12, 8, 10}});
    case 'D': return make_glyph(10u, {{1, 2, 1, 12}, {1, 2, 5, 2}, {5, 2, 8, 5}, {8, 5, 8, 9}, {8, 9, 5, 12}, {5, 12, 1, 12}});
    case 'E': return make_glyph(9u, {{1, 2, 1, 12}, {1, 2, 7, 2}, {1, 7, 6, 7}, {1, 12, 7, 12}});
    case 'F': return make_glyph(9u, {{1, 2, 1, 12}, {1, 2, 7, 2}, {1, 7, 6, 7}});
    case 'G': return make_glyph(10u, {{8, 4, 6, 2}, {6, 2, 3, 2}, {3, 2, 1, 4}, {1, 4, 1, 10}, {1, 10, 3, 12}, {3, 12, 7, 12}, {7, 12, 8, 10}, {8, 10, 8, 7}, {8, 7, 5, 7}});
    case 'H': return make_glyph(10u, {{1, 2, 1, 12}, {8, 2, 8, 12}, {1, 7, 8, 7}});
    case 'I': return make_glyph(6u, {{1, 2, 5, 2}, {3, 2, 3, 12}, {1, 12, 5, 12}});
    case 'J': return make_glyph(9u, {{2, 2, 7, 2}, {6, 2, 6, 10}, {6, 10, 4, 12}, {4, 12, 2, 12}, {2, 12, 1, 10}});
    case 'K': return make_glyph(10u, {{1, 2, 1, 12}, {8, 2, 1, 8}, {4, 6, 8, 12}});
    case 'L': return make_glyph(9u, {{1, 2, 1, 12}, {1, 12, 7, 12}});
    case 'M': return make_glyph(11u, {{1, 12, 1, 2}, {1, 2, 5, 8}, {5, 8, 9, 2}, {9, 2, 9, 12}});
    case 'N': return make_glyph(10u, {{1, 12, 1, 2}, {1, 2, 8, 12}, {8, 12, 8, 2}});
    case 'O': return make_glyph(10u, {{3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 10}, {8, 10, 6, 12}, {6, 12, 3, 12}, {3, 12, 1, 10}, {1, 10, 1, 4}, {1, 4, 3, 2}});
    case 'P': return make_glyph(10u, {{1, 12, 1, 2}, {1, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 5}, {8, 5, 6, 7}, {6, 7, 1, 7}});
    case 'Q': return make_glyph(10u, {{3, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 10}, {8, 10, 6, 12}, {6, 12, 3, 12}, {3, 12, 1, 10}, {1, 10, 1, 4}, {1, 4, 3, 2}, {5, 9, 8, 13}});
    case 'R': return make_glyph(10u, {{1, 12, 1, 2}, {1, 2, 6, 2}, {6, 2, 8, 4}, {8, 4, 8, 5}, {8, 5, 6, 7}, {6, 7, 1, 7}, {5, 7, 8, 12}});
    case 'S': return make_glyph(10u, {{8, 3, 6, 2}, {6, 2, 3, 2}, {3, 2, 1, 4}, {1, 4, 3, 7}, {3, 7, 6, 7}, {6, 7, 8, 9}, {8, 9, 6, 12}, {6, 12, 3, 12}, {3, 12, 1, 11}});
    case 'T': return make_glyph(10u, {{1, 2, 9, 2}, {5, 2, 5, 12}});
    case 'U': return make_glyph(10u, {{1, 2, 1, 10}, {1, 10, 3, 12}, {3, 12, 6, 12}, {6, 12, 8, 10}, {8, 10, 8, 2}});
    case 'V': return make_glyph(10u, {{1, 2, 5, 12}, {5, 12, 9, 2}});
    case 'W': return make_glyph(12u, {{1, 2, 3, 12}, {3, 12, 6, 6}, {6, 6, 9, 12}, {9, 12, 11, 2}});
    case 'X': return make_glyph(10u, {{1, 2, 8, 12}, {8, 2, 1, 12}});
    case 'Y': return make_glyph(10u, {{1, 2, 5, 7}, {9, 2, 5, 7}, {5, 7, 5, 12}});
    case 'Z': return make_glyph(10u, {{1, 2, 8, 2}, {8, 2, 1, 12}, {1, 12, 8, 12}});

    // Lowercase a..z (authentic mixed-case Rev D branding: ZedBoard, www.zedboard.org, Copyright)
    case 'a': return make_glyph(9u, {{2, 6, 6, 6}, {6, 6, 7, 8}, {7, 8, 7, 12}, {7, 9, 2, 9}, {2, 9, 1, 10}, {1, 10, 2, 12}, {2, 12, 7, 12}});
    case 'b': return make_glyph(9u, {{1, 2, 1, 12}, {1, 7, 3, 6}, {3, 6, 6, 6}, {6, 6, 7, 8}, {7, 8, 7, 10}, {7, 10, 6, 12}, {6, 12, 1, 12}});
    case 'c': return make_glyph(8u, {{7, 7, 5, 6}, {5, 6, 3, 6}, {3, 6, 1, 8}, {1, 8, 1, 10}, {1, 10, 3, 12}, {3, 12, 5, 12}, {5, 12, 7, 11}});
    case 'd': return make_glyph(9u, {{7, 2, 7, 12}, {7, 7, 5, 6}, {5, 6, 3, 6}, {3, 6, 1, 8}, {1, 8, 1, 10}, {1, 10, 3, 12}, {3, 12, 7, 12}});
    case 'e': return make_glyph(9u, {{1, 9, 7, 9}, {7, 9, 7, 7}, {7, 7, 5, 6}, {5, 6, 3, 6}, {3, 6, 1, 8}, {1, 8, 1, 10}, {1, 10, 3, 12}, {3, 12, 7, 12}});
    case 'f': return make_glyph(7u, {{6, 2, 4, 2}, {4, 2, 3, 3}, {3, 3, 3, 12}, {1, 6, 6, 6}});
    case 'g': return make_glyph(9u, {{7, 6, 7, 13}, {7, 13, 5, 14}, {5, 14, 2, 14}, {7, 7, 5, 6}, {5, 6, 3, 6}, {3, 6, 1, 8}, {1, 8, 1, 10}, {1, 10, 3, 12}, {3, 12, 7, 12}});
    case 'h': return make_glyph(9u, {{1, 2, 1, 12}, {1, 7, 3, 6}, {3, 6, 6, 6}, {6, 6, 7, 8}, {7, 8, 7, 12}});
    case 'i': return make_glyph(4u, {{2, 3, 2, 3}, {2, 6, 2, 12}});
    case 'j': return make_glyph(5u, {{3, 3, 3, 3}, {3, 6, 3, 13}, {3, 13, 1, 14}});
    case 'k': return make_glyph(8u, {{1, 2, 1, 12}, {7, 6, 1, 9}, {3, 8, 7, 12}});
    case 'l': return make_glyph(4u, {{2, 2, 2, 12}});
    case 'm': return make_glyph(11u, {{1, 6, 1, 12}, {1, 7, 3, 6}, {3, 6, 5, 7}, {5, 7, 5, 12}, {5, 7, 7, 6}, {7, 6, 9, 7}, {9, 7, 9, 12}});
    case 'n': return make_glyph(9u, {{1, 6, 1, 12}, {1, 7, 3, 6}, {3, 6, 6, 6}, {6, 6, 7, 8}, {7, 8, 7, 12}});
    case 'o': return make_glyph(9u, {{3, 6, 5, 6}, {5, 6, 7, 8}, {7, 8, 7, 10}, {7, 10, 5, 12}, {5, 12, 3, 12}, {3, 12, 1, 10}, {1, 10, 1, 8}, {1, 8, 3, 6}});
    case 'p': return make_glyph(9u, {{1, 6, 1, 14}, {1, 7, 3, 6}, {3, 6, 5, 6}, {5, 6, 7, 8}, {7, 8, 7, 10}, {7, 10, 5, 12}, {5, 12, 1, 12}});
    case 'q': return make_glyph(9u, {{7, 6, 7, 14}, {7, 7, 5, 6}, {5, 6, 3, 6}, {3, 6, 1, 8}, {1, 8, 1, 10}, {1, 10, 3, 12}, {3, 12, 7, 12}});
    case 'r': return make_glyph(7u, {{1, 6, 1, 12}, {1, 8, 3, 6}, {3, 6, 6, 6}});
    case 's': return make_glyph(8u, {{7, 7, 5, 6}, {5, 6, 2, 6}, {2, 6, 1, 7}, {1, 7, 2, 9}, {2, 9, 6, 9}, {6, 9, 7, 10}, {7, 10, 6, 12}, {6, 12, 2, 12}, {2, 12, 1, 11}});
    case 't': return make_glyph(7u, {{3, 3, 3, 11}, {3, 11, 5, 12}, {5, 12, 6, 12}, {1, 6, 6, 6}});
    case 'u': return make_glyph(9u, {{1, 6, 1, 10}, {1, 10, 3, 12}, {3, 12, 6, 12}, {6, 12, 7, 10}, {7, 6, 7, 12}});
    case 'v': return make_glyph(8u, {{1, 6, 4, 12}, {4, 12, 7, 6}});
    case 'w': return make_glyph(11u, {{1, 6, 3, 12}, {3, 12, 5, 8}, {5, 8, 7, 12}, {7, 12, 9, 6}});
    case 'x': return make_glyph(8u, {{1, 6, 7, 12}, {7, 6, 1, 12}});
    case 'y': return make_glyph(9u, {{1, 6, 4, 12}, {7, 6, 2, 14}});
    case 'z': return make_glyph(8u, {{1, 6, 7, 6}, {7, 6, 1, 12}, {1, 12, 7, 12}});

    default:  return make_glyph(6u, {});
    }
}

inline float smoothstep_f(float edge0, float edge1, float x) noexcept {
    if (std::abs(edge1 - edge0) < 1e-6f) {
        return (x >= edge1) ? 1.0f : 0.0f;
    }
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float dist_to_segment(float px, float py, float x0, float y0, float x1, float y1) noexcept {
    const float vx = x1 - x0;
    const float vy = y1 - y0;
    const float len2 = vx * vx + vy * vy;
    float t = 0.0f;
    if (len2 > 1e-6f) {
        t = std::clamp(((px - x0) * vx + (py - y0) * vy) / len2, 0.0f, 1.0f);
    }
    const float dx = px - (x0 + t * vx);
    const float dy = py - (y0 + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}

struct InkStyle {
    uint8_t r{240u};
    uint8_t g{242u};
    uint8_t b{238u};
    uint8_t rough{148u}; // ~0.58 matte silkscreen ink
    uint8_t metal{0u};
    float height_um{44.0f};
};

inline constexpr InkStyle kSilkWhite{240u, 242u, 238u, 148u, 0u, 44.0f};
inline constexpr InkStyle kSilkEmerald{16u, 92u, 62u, 138u, 0u, 45.0f};
inline constexpr InkStyle kSilkDark{22u, 25u, 30u, 168u, 0u, 56.0f};

struct PcbCanvas {
    uint32_t size;
    std::vector<uint8_t> albedo_ao;
    std::vector<uint8_t> mat_norm;
    std::vector<float> height_um;

    explicit PcbCanvas(uint32_t s)
        : size(s)
        , albedo_ao(static_cast<std::size_t>(s) * s * 4u, 255u)
        , mat_norm(static_cast<std::size_t>(s) * s * 4u, 128u)
        , height_um(static_cast<std::size_t>(s) * s, 0.0f) {}

    float mm_to_px_x(float x_tl) const noexcept {
        return (x_tl / kBoardWidthMm) * static_cast<float>(size);
    }

    float mm_to_px_y(float z_tl) const noexcept {
        return (z_tl / kBoardDepthMm) * static_cast<float>(size);
    }

    float scale_px_per_mm_x() const noexcept {
        return static_cast<float>(size) / kBoardWidthMm;
    }

    float scale_px_per_mm_y() const noexcept {
        return static_cast<float>(size) / kBoardDepthMm;
    }

    void set_pixel(
        int px,
        int py,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um) noexcept {
        if (px < 0 || py < 0 || px >= static_cast<int>(size) || py >= static_cast<int>(size)) {
            return;
        }
        const std::size_t p = static_cast<std::size_t>(py) * size + static_cast<std::size_t>(px);
        const std::size_t idx = p * 4u;
        albedo_ao[idx + 0u] = r;
        albedo_ao[idx + 1u] = g;
        albedo_ao[idx + 2u] = b;
        mat_norm[idx + 0u] = rough_u8;
        mat_norm[idx + 1u] = metal_u8;
        height_um[p] = std::max(height_um[p], h_um);
    }

    void blend_pixel(
        int px,
        int py,
        float cov,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um,
        bool override_height = false) noexcept {
        if (cov <= 0.004f || px < 0 || py < 0 || px >= static_cast<int>(size) || py >= static_cast<int>(size)) {
            return;
        }
        const std::size_t p = static_cast<std::size_t>(py) * size + static_cast<std::size_t>(px);
        const std::size_t idx = p * 4u;
        if (cov >= 0.996f) {
            albedo_ao[idx + 0u] = r;
            albedo_ao[idx + 1u] = g;
            albedo_ao[idx + 2u] = b;
            mat_norm[idx + 0u] = rough_u8;
            mat_norm[idx + 1u] = metal_u8;
            height_um[p] = override_height ? h_um : std::max(height_um[p], h_um);
            return;
        }
        const float inv = 1.0f - cov;
        auto mix_u8 = [&](uint8_t dst, uint8_t src) noexcept -> uint8_t {
            return static_cast<uint8_t>(std::clamp(std::round(static_cast<float>(dst) * inv + static_cast<float>(src) * cov), 0.0f, 255.0f));
        };
        albedo_ao[idx + 0u] = mix_u8(albedo_ao[idx + 0u], r);
        albedo_ao[idx + 1u] = mix_u8(albedo_ao[idx + 1u], g);
        albedo_ao[idx + 2u] = mix_u8(albedo_ao[idx + 2u], b);
        mat_norm[idx + 0u] = mix_u8(mat_norm[idx + 0u], rough_u8);
        mat_norm[idx + 1u] = mix_u8(mat_norm[idx + 1u], metal_u8);
        const float blended_h = height_um[p] * inv + h_um * cov;
        height_um[p] = override_height ? blended_h : std::max(height_um[p], blended_h);
    }

    void fill_rect_mm(
        float x0_tl,
        float z0_tl,
        float x1_tl,
        float z1_tl,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um,
        bool override_height = false) noexcept {
        const float fx0 = mm_to_px_x(std::min(x0_tl, x1_tl));
        const float fx1 = mm_to_px_x(std::max(x0_tl, x1_tl));
        const float fy0 = mm_to_px_y(std::min(z0_tl, z1_tl));
        const float fy1 = mm_to_px_y(std::max(z0_tl, z1_tl));
        const int x0 = std::max(0, static_cast<int>(std::floor(fx0)));
        const int x1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(fx1)));
        const int y0 = std::max(0, static_cast<int>(std::floor(fy0)));
        const int y1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(fy1)));
        for (int py = y0; py <= y1; ++py) {
            const float cy = static_cast<float>(py) + 0.5f;
            const float cy_cov = std::clamp(std::min(cy - fy0, fy1 - cy) + 0.5f, 0.0f, 1.0f);
            for (int px = x0; px <= x1; ++px) {
                const float cx = static_cast<float>(px) + 0.5f;
                const float cx_cov = std::clamp(std::min(cx - fx0, fx1 - cx) + 0.5f, 0.0f, 1.0f);
                blend_pixel(px, py, cx_cov * cy_cov, r, g, b, rough_u8, metal_u8, h_um, override_height);
            }
        }
    }

    void stroke_rect_mm(
        float cx_tl,
        float cz_tl,
        float w_mm,
        float d_mm,
        float line_mm,
        const InkStyle& ink = kSilkWhite) noexcept {
        const float x0 = cx_tl - w_mm * 0.5f;
        const float x1 = cx_tl + w_mm * 0.5f;
        const float z0 = cz_tl - d_mm * 0.5f;
        const float z1 = cz_tl + d_mm * 0.5f;
        draw_capsule_mm(x0, z0, x1, z0, line_mm, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
        draw_capsule_mm(x0, z1, x1, z1, line_mm, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
        draw_capsule_mm(x0, z0, x0, z1, line_mm, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
        draw_capsule_mm(x1, z0, x1, z1, line_mm, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
    }

    void draw_disk_mm(
        float cx_tl,
        float cz_tl,
        float radius_mm,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um,
        bool override_height = false) noexcept {
        const float rx_px = radius_mm * scale_px_per_mm_x();
        const float ry_px = radius_mm * scale_px_per_mm_y();
        const float cx_px = mm_to_px_x(cx_tl);
        const float cy_px = mm_to_px_y(cz_tl);
        const float aa = 0.85f;
        const int x0 = std::max(0, static_cast<int>(std::floor(cx_px - rx_px - aa)));
        const int x1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cx_px + rx_px + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy_px - ry_px - aa)));
        const int y1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cy_px + ry_px + aa)));
        const float inv_rx = 1.0f / std::max(0.5f, rx_px);
        const float inv_ry = 1.0f / std::max(0.5f, ry_px);
        const float avg_r = 0.5f * (rx_px + ry_px);
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy_px) * inv_ry;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx_px) * inv_rx;
                const float dist_px = (std::sqrt(dx * dx + dy * dy) - 1.0f) * avg_r;
                const float cov = 1.0f - smoothstep_f(-aa, aa, dist_px);
                blend_pixel(px, py, cov, r, g, b, rough_u8, metal_u8, h_um, override_height);
            }
        }
    }

    void draw_ring_mm(
        float cx_tl,
        float cz_tl,
        float radius_mm,
        float stroke_mm,
        const InkStyle& ink) noexcept {
        const float rx_px = radius_mm * scale_px_per_mm_x();
        const float ry_px = radius_mm * scale_px_per_mm_y();
        const float cx_px = mm_to_px_x(cx_tl);
        const float cy_px = mm_to_px_y(cz_tl);
        const float half_w = std::max(0.6f, 0.5f * stroke_mm * scale_px_per_mm_x());
        const float aa = 0.85f;
        const int x0 = std::max(0, static_cast<int>(std::floor(cx_px - rx_px - half_w - aa)));
        const int x1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cx_px + rx_px + half_w + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy_px - ry_px - half_w - aa)));
        const int y1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cy_px + ry_px + half_w + aa)));
        const float inv_rx = 1.0f / std::max(0.5f, rx_px);
        const float inv_ry = 1.0f / std::max(0.5f, ry_px);
        const float avg_r = 0.5f * (rx_px + ry_px);
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy_px) * inv_ry;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx_px) * inv_rx;
                const float dist_px = std::abs(std::sqrt(dx * dx + dy * dy) - 1.0f) * avg_r;
                const float cov = 1.0f - smoothstep_f(half_w - aa, half_w + aa, dist_px);
                blend_pixel(px, py, cov, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
            }
        }
    }

    void draw_capsule_mm(
        float x0_tl,
        float z0_tl,
        float x1_tl,
        float z1_tl,
        float width_mm,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um) noexcept {
        const float p0x = mm_to_px_x(x0_tl);
        const float p0y = mm_to_px_y(z0_tl);
        const float p1x = mm_to_px_x(x1_tl);
        const float p1y = mm_to_px_y(z1_tl);
        const float rad_px = std::max(0.55f, 0.5f * width_mm * scale_px_per_mm_x());
        const float aa = 0.85f;
        const float pad = rad_px + aa;

        const int min_x = std::max(0, static_cast<int>(std::floor(std::min(p0x, p1x) - pad)));
        const int max_x = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(std::max(p0x, p1x) + pad)));
        const int min_y = std::max(0, static_cast<int>(std::floor(std::min(p0y, p1y) - pad)));
        const int max_y = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(std::max(p0y, p1y) + pad)));

        for (int py = min_y; py <= max_y; ++py) {
            const float y = static_cast<float>(py) + 0.5f;
            for (int px = min_x; px <= max_x; ++px) {
                const float x = static_cast<float>(px) + 0.5f;
                const float d = dist_to_segment(x, y, p0x, p0y, p1x, p1y);
                const float cov = 1.0f - smoothstep_f(rad_px - aa, rad_px + aa, d);
                blend_pixel(px, py, cov, r, g, b, rough_u8, metal_u8, h_um);
            }
        }
    }

    /// 45-degree chamfered copper trace helper (35 um relief, #176649 lighter emerald over copper)
    void draw_cu_polyline(std::initializer_list<Vec2> pts_mm, float width_mm = 0.24f) noexcept {
        constexpr uint8_t kCuR = 23u, kCuG = 102u, kCuB = 73u;
        constexpr uint8_t kCuRough = 61u, kCuMetal = 18u;
        constexpr float kCuHeight = 35.0f;
        const Vec2* prev = nullptr;
        for (const auto& pt : pts_mm) {
            if (prev != nullptr) {
                draw_capsule_mm(prev->x, prev->y, pt.x, pt.y, width_mm, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeight);
            }
            prev = &pt;
        }
    }

    void draw_via_mm(float x_tl, float z_tl, bool gold_enig) noexcept {
        if (gold_enig) {
            draw_disk_mm(x_tl, z_tl, 0.42f, 218u, 180u, 78u, 42u, 236u, 38.0f);
            draw_disk_mm(x_tl, z_tl, 0.17f, 12u, 24u, 20u, 165u, 0u, 2.0f, true);
        } else {
            draw_disk_mm(x_tl, z_tl, 0.34f, 23u, 102u, 73u, 64u, 16u, 34.0f);
            draw_disk_mm(x_tl, z_tl, 0.14f, 8u, 44u, 30u, 130u, 0u, 4.0f, true);
        }
    }

    /// Dense painted 0402 / 0603 SMD passive footprint (ceramic cap or dark resistor with twin silver solder fillets)
    void draw_smd_passive_mm(
        float cx_tl,
        float cz_tl,
        float len_mm,
        float wid_mm,
        bool vertical,
        bool is_resistor) noexcept {
        const float half_l = len_mm * 0.5f;
        const float half_w = wid_mm * 0.5f;
        const float pad_l = len_mm * 0.30f;
        const uint8_t br = is_resistor ? 30u : 178u;
        const uint8_t bg = is_resistor ? 33u : 146u;
        const uint8_t bb = is_resistor ? 38u : 94u;
        const uint8_t brough = is_resistor ? 145u : 104u;

        if (!vertical) {
            // Left & right silver solder fillets + center body
            fill_rect_mm(cx_tl - half_l, cz_tl - half_w, cx_tl - half_l + pad_l, cz_tl + half_w,
                         208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx_tl + half_l - pad_l, cz_tl - half_w, cx_tl + half_l, cz_tl + half_w,
                         208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx_tl - half_l + pad_l * 0.85f, cz_tl - half_w * 0.88f,
                         cx_tl + half_l - pad_l * 0.85f, cz_tl + half_w * 0.88f,
                         br, bg, bb, brough, 8u, 48.0f);
        } else {
            fill_rect_mm(cx_tl - half_w, cz_tl - half_l, cx_tl + half_w, cz_tl - half_l + pad_l,
                         208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx_tl - half_w, cz_tl + half_l - pad_l, cx_tl + half_w, cz_tl + half_l,
                         208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx_tl - half_w * 0.88f, cz_tl - half_l + pad_l * 0.85f,
                         cx_tl + half_w * 0.88f, cz_tl + half_l - pad_l * 0.85f,
                         br, bg, bb, brough, 8u, 48.0f);
        }
    }

    /// Anti-aliased rounded-cap vector stroke text (Gerber / Altium PCB silkscreen)
    void draw_text_mm(
        float x_tl,
        float z_tl,
        std::string_view text,
        float cap_height_mm,
        bool centered = true,
        bool vertical_ccw = false,
        float stroke_ratio = 0.135f,
        const InkStyle& ink = kSilkWhite) noexcept {
        if (text.empty()) {
            return;
        }
        // Unit grid: cap height spans y = [2..12] => 10 grid units = cap_height_mm
        const float mm_per_unit = cap_height_mm / 10.0f;
        float total_units = 0.0f;
        for (char c : text) {
            total_units += static_cast<float>(vector_glyph(c).advance);
        }
        if (total_units <= 0.0f) {
            return;
        }

        const float total_w_mm = total_units * mm_per_unit;
        const float start_u_mm = centered ? (-total_w_mm * 0.5f) : 0.0f;
        const float start_v_mm = -7.0f * mm_per_unit; // centers cap height [2..12] around 0

        const float rad_px = std::max(0.55f, 0.5f * cap_height_mm * stroke_ratio * scale_px_per_mm_x());
        const float aa = 0.85f;

        float cursor_mm = start_u_mm;
        for (char c : text) {
            const VectorGlyph g = vector_glyph(c);
            if (g.count > 0u) {
                // Transform all segments of this glyph to pixel space and compute tight glyph bbox
                std::array<float, 10> sx0{}, sy0{}, sx1{}, sy1{};
                float min_x = 1e9f, min_y = 1e9f, max_x = -1e9f, max_y = -1e9f;

                for (uint8_t si = 0u; si < g.count; ++si) {
                    const auto& seg = g.segs[si];
                    const float u0 = cursor_mm + static_cast<float>(seg.x0) * mm_per_unit;
                    const float v0 = start_v_mm + static_cast<float>(seg.y0) * mm_per_unit;
                    const float u1 = cursor_mm + static_cast<float>(seg.x1) * mm_per_unit;
                    const float v1 = start_v_mm + static_cast<float>(seg.y1) * mm_per_unit;

                    const float wx0 = vertical_ccw ? (x_tl + v0) : (x_tl + u0);
                    const float wz0 = vertical_ccw ? (z_tl - u0) : (z_tl + v0);
                    const float wx1 = vertical_ccw ? (x_tl + v1) : (x_tl + u1);
                    const float wz1 = vertical_ccw ? (z_tl - u1) : (z_tl + v1);

                    sx0[si] = mm_to_px_x(wx0);
                    sy0[si] = mm_to_px_y(wz0);
                    sx1[si] = mm_to_px_x(wx1);
                    sy1[si] = mm_to_px_y(wz1);

                    min_x = std::min({min_x, sx0[si], sx1[si]});
                    max_x = std::max({max_x, sx0[si], sx1[si]});
                    min_y = std::min({min_y, sy0[si], sy1[si]});
                    max_y = std::max({max_y, sy0[si], sy1[si]});
                }

                const float pad = rad_px + aa;
                const int ix0 = std::max(0, static_cast<int>(std::floor(min_x - pad)));
                const int ix1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(max_x + pad)));
                const int iy0 = std::max(0, static_cast<int>(std::floor(min_y - pad)));
                const int iy1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(max_y + pad)));

                // Evaluate min SDF across all segments of the glyph -> clean union with ZERO double-blend seams
                for (int py = iy0; py <= iy1; ++py) {
                    const float fy = static_cast<float>(py) + 0.5f;
                    for (int px = ix0; px <= ix1; ++px) {
                        const float fx = static_cast<float>(px) + 0.5f;
                        float min_d = 1e9f;
                        for (uint8_t si = 0u; si < g.count; ++si) {
                            min_d = std::min(min_d, dist_to_segment(fx, fy, sx0[si], sy0[si], sx1[si], sy1[si]));
                        }
                        if (min_d < pad) {
                            const float cov = 1.0f - smoothstep_f(rad_px - aa, rad_px + aa, min_d);
                            blend_pixel(px, py, cov, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
                        }
                    }
                }
            }
            cursor_mm += static_cast<float>(g.advance) * mm_per_unit;
        }
    }

    /// Draw smooth anti-aliased Bezier ribbon (for ZedBoard Z swirl logo)
    void draw_cubic_ribbon_mm(
        Vec2 p0,
        Vec2 p1,
        Vec2 p2,
        Vec2 p3,
        float w0_mm,
        float w1_mm,
        int steps,
        const InkStyle& ink) noexcept {
        Vec2 prev = p0;
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float it = 1.0f - t;
            const Vec2 cur{
                it * it * it * p0.x + 3.0f * it * it * t * p1.x + 3.0f * it * t * t * p2.x + t * t * t * p3.x,
                it * it * it * p0.y + 3.0f * it * it * t * p1.y + 3.0f * it * t * t * p2.y + t * t * t * p3.y,
            };
            const float w = w0_mm + (w1_mm - w0_mm) * t;
            draw_capsule_mm(prev.x, prev.y, cur.x, cur.y, w, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.height_um);
            prev = cur;
        }
    }
};

// ============================================================================
// Deterministic CPU Box-Filter Mipmap Pyramid (Gamma-Correct sRGB + Renormalized Normals)
// ============================================================================

inline const std::array<float, 256>& srgb_to_linear_lut() noexcept {
    static const std::array<float, 256> lut = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) {
            const float s = static_cast<float>(i) / 255.0f;
            t[i] = (s <= 0.04045f) ? (s / 12.92f) : std::pow((s + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    return lut;
}

inline const std::array<uint8_t, 4096>& linear_to_srgb_lut() noexcept {
    static const std::array<uint8_t, 4096> lut = []() {
        std::array<uint8_t, 4096> t{};
        for (std::size_t i = 0; i < 4096u; ++i) {
            const float lin = static_cast<float>(i) / 4095.0f;
            const float s = (lin <= 0.0031308f) ? (lin * 12.92f) : (1.055f * std::pow(lin, 1.0f / 2.4f) - 0.055f);
            t[i] = static_cast<uint8_t>(std::clamp(std::round(s * 255.0f), 0.0f, 255.0f));
        }
        return t;
    }();
    return lut;
}

inline void populate_mip_pyramid(PcbTextureSet& tex) {
    tex.albedo_ao_mips.clear();
    tex.material_normal_mips.clear();

    const auto& s2l = srgb_to_linear_lut();
    const auto& l2s = linear_to_srgb_lut();

    const uint8_t* src_alb = tex.albedo_ao_rgba.data();
    const uint8_t* src_mat = tex.material_normal_rgba.data();
    uint32_t sw = tex.width;
    uint32_t sh = tex.height;

    while (sw > 1u || sh > 1u) {
        const uint32_t dw = std::max(1u, sw >> 1u);
        const uint32_t dh = std::max(1u, sh >> 1u);

        PcbMipLevel alb_mip{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};
        PcbMipLevel mat_mip{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};

        for (uint32_t y = 0u; y < dh; ++y) {
            const uint32_t sy0 = std::min(y * 2u, sh - 1u);
            const uint32_t sy1 = std::min(y * 2u + 1u, sh - 1u);
            const std::size_t row0 = static_cast<std::size_t>(sy0) * sw;
            const std::size_t row1 = static_cast<std::size_t>(sy1) * sw;
            const std::size_t drow = static_cast<std::size_t>(y) * dw;

            for (uint32_t x = 0u; x < dw; ++x) {
                const uint32_t sx0 = std::min(x * 2u, sw - 1u);
                const uint32_t sx1 = std::min(x * 2u + 1u, sw - 1u);

                const std::size_t i00 = (row0 + sx0) * 4u;
                const std::size_t i10 = (row0 + sx1) * 4u;
                const std::size_t i01 = (row1 + sx0) * 4u;
                const std::size_t i11 = (row1 + sx1) * 4u;
                const std::size_t di = (drow + x) * 4u;

                // 1. sRGB-correct linear box downsample for Albedo RGB + linear average for AO
                const float lr = 0.25f * (s2l[src_alb[i00]] + s2l[src_alb[i10]] + s2l[src_alb[i01]] + s2l[src_alb[i11]]);
                const float lg = 0.25f * (s2l[src_alb[i00 + 1u]] + s2l[src_alb[i10 + 1u]] + s2l[src_alb[i01 + 1u]] + s2l[src_alb[i11 + 1u]]);
                const float lb = 0.25f * (s2l[src_alb[i00 + 2u]] + s2l[src_alb[i10 + 2u]] + s2l[src_alb[i01 + 2u]] + s2l[src_alb[i11 + 2u]]);
                alb_mip.rgba[di + 0u] = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lr * 4095.0f)), 0, 4095))];
                alb_mip.rgba[di + 1u] = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lg * 4095.0f)), 0, 4095))];
                alb_mip.rgba[di + 2u] = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lb * 4095.0f)), 0, 4095))];
                alb_mip.rgba[di + 3u] = static_cast<uint8_t>((
                    static_cast<uint32_t>(src_alb[i00 + 3u]) +
                    static_cast<uint32_t>(src_alb[i10 + 3u]) +
                    static_cast<uint32_t>(src_alb[i01 + 3u]) +
                    static_cast<uint32_t>(src_alb[i11 + 3u]) + 2u) >> 2u);

                // 2. Roughness/metallic linear box average + 3D normal renormalization
                mat_mip.rgba[di + 0u] = static_cast<uint8_t>((
                    static_cast<uint32_t>(src_mat[i00 + 0u]) +
                    static_cast<uint32_t>(src_mat[i10 + 0u]) +
                    static_cast<uint32_t>(src_mat[i01 + 0u]) +
                    static_cast<uint32_t>(src_mat[i11 + 0u]) + 2u) >> 2u);
                mat_mip.rgba[di + 1u] = static_cast<uint8_t>((
                    static_cast<uint32_t>(src_mat[i00 + 1u]) +
                    static_cast<uint32_t>(src_mat[i10 + 1u]) +
                    static_cast<uint32_t>(src_mat[i01 + 1u]) +
                    static_cast<uint32_t>(src_mat[i11 + 1u]) + 2u) >> 2u);

                float snx = 0.0f, sny = 0.0f, snz = 0.0f;
                const std::array<std::size_t, 4> offs{i00, i10, i01, i11};
                for (std::size_t o : offs) {
                    const float nx = (static_cast<float>(src_mat[o + 2u]) / 255.0f) * 2.0f - 1.0f;
                    const float nz = (static_cast<float>(src_mat[o + 3u]) / 255.0f) * 2.0f - 1.0f;
                    const float ny = std::sqrt(std::max(0.0f, 1.0f - nx * nx - nz * nz));
                    snx += nx;
                    sny += ny;
                    snz += nz;
                }
                const float inv_len = 1.0f / std::max(1e-5f, std::sqrt(snx * snx + sny * sny + snz * snz));
                const float nx_n = snx * inv_len;
                const float nz_n = snz * inv_len;
                mat_mip.rgba[di + 2u] = static_cast<uint8_t>(std::clamp(std::round((nx_n * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
                mat_mip.rgba[di + 3u] = static_cast<uint8_t>(std::clamp(std::round((nz_n * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
            }
        }

        tex.albedo_ao_mips.push_back(std::move(alb_mip));
        tex.material_normal_mips.push_back(std::move(mat_mip));
        src_alb = tex.albedo_ao_mips.back().rgba.data();
        src_mat = tex.material_normal_mips.back().rgba.data();
        sw = dw;
        sh = dh;
    }
}

} // namespace detail

inline PcbTextureSet bake_pcb_textures(uint32_t size = 2048u) {
    const uint32_t s = detail::normalize_tex_size(size);
    detail::PcbCanvas canvas(s);

    // 1. Deep Satin Emerald-Teal Solder Mask (#0E4D36) with woven FR-4 fiberglass micro-fabric
    // Precompute 8x8 woven glass-cloth tile (subtle sinusoidal warp/weft modulation, zero XOR artifacts)
    std::array<std::array<float, 8>, 8> weave_h{};
    std::array<std::array<int, 8>, 8> weave_d{};
    for (int y = 0; y < 8; ++y) {
        const float wy = std::sin(static_cast<float>(y) * (kPi * 0.25f));
        for (int x = 0; x < 8; ++x) {
            const float wx = std::sin(static_cast<float>(x) * (kPi * 0.25f));
            const float w = 0.55f * wx * wx + 0.45f * wy * wy - 0.50f;
            weave_h[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] = 1.6f * w;
            weave_d[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] = static_cast<int>(std::round(w * 4.5f));
        }
    }

    for (uint32_t py = 0u; py < s; ++py) {
        const std::size_t ty = static_cast<std::size_t>(py & 7u);
        const std::size_t row = static_cast<std::size_t>(py) * s;
        for (uint32_t px = 0u; px < s; ++px) {
            const std::size_t tx = static_cast<std::size_t>(px & 7u);
            const int delta = weave_d[ty][tx];
            const std::size_t p = row + px;
            const std::size_t idx = p * 4u;
            canvas.albedo_ao[idx + 0u] = static_cast<uint8_t>(std::clamp(14 + delta, 0, 255));
            canvas.albedo_ao[idx + 1u] = static_cast<uint8_t>(std::clamp(77 + delta * 2, 0, 255));
            canvas.albedo_ao[idx + 2u] = static_cast<uint8_t>(std::clamp(54 + delta, 0, 255));
            canvas.albedo_ao[idx + 3u] = 255u;
            canvas.mat_norm[idx + 0u] = 87u; // ~0.34 satin solder mask
            canvas.mat_norm[idx + 1u] = 0u;  // dielectric
            canvas.height_um[p] = 2.0f + weave_h[ty][tx];
        }
    }

    // 2. Dark Copper Ground-Plane Pours (#0A3C2A) & Brighter Keepout Zones (matching Rev D photo)
    // Large dark ground plane regions across upper-left, center, and right
    canvas.fill_rect_mm(10.0f, 12.0f, 58.0f, 48.0f, 10u, 60u, 42u, 78u, 10u, 14.0f);
    canvas.fill_rect_mm(60.0f, 16.0f, 140.0f, 48.0f, 10u, 60u, 42u, 78u, 10u, 14.0f);
    canvas.fill_rect_mm(16.0f, 48.0f, 138.0f, 108.0f, 11u, 62u, 44u, 80u, 8u, 12.0f);
    canvas.fill_rect_mm(50.0f, 109.0f, 120.0f, 132.0f, 10u, 58u, 41u, 80u, 8u, 12.0f);
    // Iconic brighter bare-mask keepout patch under AVNET (matches photo right below AVNET logo!)
    canvas.fill_rect_mm(106.0f, 92.0f, 136.0f, 101.0f, 18u, 96u, 66u, 92u, 0u, 4.0f, true);
    canvas.fill_rect_mm(16.0f, 84.0f, 58.0f, 99.0f, 16u, 88u, 61u, 90u, 0u, 5.0f, true);

    // 3. Dense 45-Degree Chamfered Copper Bus Traces & Serpentine Length-Matched DDR3 / FMC Routing
    // 3a. Zynq (79, 69) <-> DDR3 IC25 (45, 61.5) & IC26 (45, 75.5) serpentine matched buses
    for (int i = 0; i < 12; ++i) {
        const float z_bus = 56.8f + static_cast<float>(i) * 2.1f;
        const float zig = ((i & 1) == 0) ? 0.95f : -0.95f;
        canvas.draw_cu_polyline({
            {69.5f, z_bus}, {64.2f, z_bus}, {62.6f, z_bus + zig}, {61.0f, z_bus - zig},
            {59.4f, z_bus + zig}, {57.8f, z_bus}, {52.0f, z_bus}
        }, 0.24f);
    }

    // 3b. Zynq <-> FMC-LPC (148.5, 69.5) high-speed differential bus + serpentine length match squiggles
    for (int i = 0; i < 16; ++i) {
        const float z_src = 59.5f + static_cast<float>(i) * 1.25f;
        const float z_dst = 43.0f + static_cast<float>(i) * 3.45f;
        const float bend_x = 95.0f + static_cast<float>(i % 5) * 2.2f;
        const float mid_x = bend_x + std::abs(z_dst - z_src) * 0.65f;
        canvas.draw_cu_polyline({
            {88.5f, z_src}, {bend_x, z_src}, {std::min(mid_x, 134.0f), z_dst}, {143.0f, z_dst}
        }, 0.24f);
    }
    // Iconic serpentine tuning meanders right beside FMC-LPC (visible in Rev D photo!)
    for (int m = 0; m < 4; ++m) {
        const float mz = 62.0f + static_cast<float>(m) * 4.8f;
        canvas.draw_cu_polyline({
            {134.0f, mz}, {135.2f, mz}, {135.2f, mz - 1.4f}, {136.4f, mz - 1.4f},
            {136.4f, mz + 1.4f}, {137.6f, mz + 1.4f}, {137.6f, mz - 1.4f},
            {138.8f, mz - 1.4f}, {138.8f, mz}, {143.0f, mz}
        }, 0.22f);
    }

    // 3c. Zynq <-> RJ-45 / IC7 PHY & IC6 ADV7511 / HDMI / VGA / XADC / MIO jumpers
    for (int i = 0; i < 8; ++i) {
        const float off = static_cast<float>(i) * 1.15f;
        canvas.draw_cu_polyline({
            {75.0f + off, 59.0f}, {75.0f + off, 46.0f}, {80.5f + off * 0.9f, 40.0f}, {80.5f + off * 0.9f, 20.5f}
        }, 0.24f);
        canvas.draw_cu_polyline({
            {84.0f + off * 0.8f, 59.0f}, {84.0f + off * 0.8f, 50.0f}, {100.5f + off, 34.0f}, {100.5f + off, 11.5f}
        }, 0.24f);
    }
    // ADV7511 -> VGA / XADC / MIO jumper routing
    for (int i = 0; i < 6; ++i) {
        const float dz = static_cast<float>(i) * 1.3f;
        canvas.draw_cu_polyline({{109.5f, 23.0f + dz}, {116.0f, 23.0f + dz}, {122.0f, 17.0f + dz}, {128.0f, 17.0f + dz}}, 0.24f);
        canvas.draw_cu_polyline({{88.5f, 58.0f + dz}, {104.0f, 58.0f + dz}, {116.0f + dz * 1.1f, 46.0f}}, 0.22f);
    }

    // 3d. Zynq <-> SW7..SW0, LD7..LD0, DISP1, D-pad, PB1/PB2
    for (int i = 0; i < 8; ++i) {
        const float x_sw = 54.0f + static_cast<float>(i) * 7.8f;
        const float x_src = 73.0f + static_cast<float>(i) * 1.65f;
        canvas.draw_cu_polyline({
            {x_src, 79.0f}, {x_src, 89.5f}, {x_sw, 96.5f}, {x_sw, 122.5f}
        }, 0.26f);
    }
    for (int i = 0; i < 5; ++i) {
        const float off = static_cast<float>(i) * 1.4f;
        canvas.draw_cu_polyline({
            {88.5f, 75.0f + off}, {101.0f, 87.5f + off}, {126.0f + off * 2.2f, 112.0f}
        }, 0.24f);
    }

    // 3e. Zynq <-> Left Pmods (JE1, JD1, JC1) & Bottom Pmods (JA1, JB1) + Power Bus
    for (int i = 0; i < 6; ++i) {
        const float off = static_cast<float>(i) * 1.9f;
        canvas.draw_cu_polyline({{69.0f, 76.0f + off}, {58.0f, 87.0f + off}, {38.0f + off * 0.9f, 107.0f}, {38.0f + off * 0.9f, 124.5f}}, 0.24f);
        canvas.draw_cu_polyline({{38.0f, 62.0f + off}, {24.0f, 62.0f + off}, {12.5f, 66.0f + off}}, 0.24f);
        canvas.draw_cu_polyline({{38.0f, 75.0f + off}, {26.0f, 85.0f + off}, {12.5f, 85.0f + off}}, 0.24f);
    }
    // Power routing traces from J20 -> L6/L7 -> DDR3/Zynq
    for (int i = 0; i < 4; ++i) {
        const float off = static_cast<float>(i) * 1.3f;
        canvas.draw_cu_polyline({{19.0f, 15.0f + off}, {22.8f, 34.0f + off}, {44.0f, 38.0f + off}, {66.0f, 52.0f + off}}, 0.36f);
    }

    // 4. Hundreds of Tented & Gold ENIG Micro-Vias & Test Pads
    // 4a. Perimeter ground-stitching via fence + interior bus stitch vias
    for (int i = 0; i < 24; ++i) {
        const float x = 12.0f + static_cast<float>(i) * 5.9f;
        canvas.draw_via_mm(x, 14.5f, (i % 5 == 0));
        canvas.draw_via_mm(x, 132.2f, (i % 6 == 0));
    }
    for (int i = 0; i < 18; ++i) {
        const float z = 18.0f + static_cast<float>(i) * 6.0f;
        canvas.draw_via_mm(14.5f, z, (i % 4 == 0));
        canvas.draw_via_mm(156.5f, z, (i % 5 == 0));
    }
    // 4b. Dense deterministic micro-via grid across Zynq fanout, DDR3, FMC, Audio, Ethernet, Power
    for (int row = 0; row < 12; ++row) {
        for (int col = 0; col < 14; ++col) {
            const float vx = 21.0f + static_cast<float>(col) * 9.4f + static_cast<float>((row * 7 + col * 3) % 5) * 0.7f;
            const float vz = 22.0f + static_cast<float>(row) * 8.4f + static_cast<float>((row * 5 + col * 11) % 5) * 0.6f;
            // Keep branding areas & barcode sticker spotless
            if ((vx > 102.0f && vx < 136.0f && vz > 49.0f && vz < 96.0f) ||
                (vx > 15.0f && vx < 60.0f && vz > 83.0f && vz < 100.0f) ||
                (vx > 50.0f && vx < 85.0f && vz > 98.0f && vz < 112.0f)) {
                continue;
            }
            const bool gold = ((row * 13 + col * 7) % 5) == 0;
            canvas.draw_via_mm(vx, vz, gold);
        }
    }
    // Exposed ENIG test pads (BATT/GND, JP1..JP5, MIO0, TP13, etc. visible in Rev D photo!)
    for (const Vec2& tp : std::array<Vec2, 12>{{
             {66.5f, 38.0f}, {69.0f, 38.0f}, // J16 BATT/GND
             {56.0f, 21.5f}, {58.5f, 21.5f}, // JP1
             {14.0f, 44.0f}, {14.0f, 57.0f}, // JP3, JP2
             {148.0f, 102.5f}, {152.5f, 102.5f}, // JP5 PUDC_B, JP4 CFGBVS
             {147.0f, 18.0f}, {149.5f, 18.0f}, // J19 5V/AGND
             {24.0f, 24.5f}, {39.5f, 44.5f}, // TP13, J21
         }}) {
        canvas.draw_disk_mm(tp.x, tp.y, 0.92f, 222u, 184u, 80u, 40u, 238u, 40.0f);
        canvas.draw_disk_mm(tp.x, tp.y, 0.42f, 10u, 18u, 14u, 170u, 0u, 2.0f, true);
    }

    // 5. Dense Painted 0402 / 0603 SMD Passives (ceramic caps & resistors with silver solder fillets)
    // 5a. Vertical column of DDR3 decoupling caps C280..C314 directly left of IC25/IC26
    for (int i = 0; i < 20; ++i) {
        const float z_c = 55.6f + static_cast<float>(i) * 1.32f;
        canvas.draw_smd_passive_mm(35.8f, z_c, 1.55f, 0.78f, false, (i % 7 == 0));
    }
    // 5b. Horizontal cap rows directly left/right/above/below Zynq (C153..C226)
    for (int i = 0; i < 9; ++i) {
        canvas.draw_smd_passive_mm(56.5f + static_cast<float>(i) * 1.32f, 67.5f, 1.45f, 0.76f, true, false);
        canvas.draw_smd_passive_mm(91.5f + static_cast<float>(i) * 1.32f, 67.5f, 1.45f, 0.76f, true, false);
    }
    for (int i = 0; i < 5; ++i) {
        canvas.draw_smd_passive_mm(79.0f, 52.0f + static_cast<float>(i) * 1.25f, 1.45f, 0.76f, false, false);
        canvas.draw_smd_passive_mm(79.0f, 81.2f + static_cast<float>(i) * 1.25f, 1.45f, 0.76f, false, false);
    }
    // 5c. Power regulation, audio, HDMI & Ethernet dense 0402/0603 passive arrays
    for (int i = 0; i < 10; ++i) {
        canvas.draw_smd_passive_mm(42.0f + static_cast<float>(i) * 1.5f, 30.5f, 1.35f, 0.72f, true, (i % 2 == 0));
        canvas.draw_smd_passive_mm(92.0f + static_cast<float>(i) * 1.4f, 17.5f, 1.35f, 0.72f, true, (i % 3 == 0));
    }
    for (int i = 0; i < 8; ++i) {
        canvas.draw_smd_passive_mm(113.5f, 20.5f + static_cast<float>(i) * 1.45f, 1.40f, 0.72f, false, (i % 2 == 1));
        canvas.draw_smd_passive_mm(74.5f, 29.0f + static_cast<float>(i) * 1.45f, 1.40f, 0.72f, false, (i % 3 == 1));
        canvas.draw_smd_passive_mm(22.0f + static_cast<float>(i) * 1.55f, 29.0f, 1.35f, 0.72f, true, (i % 2 == 0));
    }

    // 6. Exposed Gold / ENIG Pads for Mounting Holes, SMD LEDs & Right-Angle Pmod Pins
    constexpr uint8_t kAuR = 220u, kAuG = 182u, kAuB = 78u;
    for (const auto& part : kBoardParts) {
        const float x_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float z_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        if (part.kind == PartKind::MountingHole) {
            canvas.draw_disk_mm(x_tl, z_tl, 3.25f, 212u, 215u, 220u, 42u, 238u, 38.0f);
            canvas.draw_disk_mm(x_tl, z_tl, 1.65f, 14u, 20u, 18u, 175u, 0u, 0.0f, true);
        } else if (part.kind == PartKind::LedSmd && part.variant == 0u) {
            canvas.fill_rect_mm(x_tl - 1.55f, z_tl - 0.70f, x_tl - 0.72f, z_tl + 0.70f, kAuR, kAuG, kAuB, 42u, 235u, 38.0f);
            canvas.fill_rect_mm(x_tl + 0.72f, z_tl - 0.70f, x_tl + 1.55f, z_tl + 0.70f, kAuR, kAuG, kAuB, 42u, 235u, 38.0f);
        } else if (part.kind == PartKind::PmodHeader2x6) {
            const float rad = part.yaw_deg * kDegToRad;
            const float c = std::cos(rad);
            const float sn = std::sin(rad);
            for (int row = 0; row < 2; ++row) {
                const float lz = (row == 0) ? -4.30f : -1.76f;
                for (int col = 0; col < 6; ++col) {
                    const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                    const float px_tl = x_tl + lx * c + lz * sn;
                    const float pz_tl = z_tl - lx * sn + lz * c;
                    canvas.draw_disk_mm(px_tl, pz_tl, 0.88f, kAuR, kAuG, kAuB, 42u, 236u, 38.0f);
                }
            }
        }
    }

    // 7. Crisp Silkscreen Component Outlines (selective, authentic Rev D density)
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.kind == PartKind::PmodHeader2x6 ||
            part.kind == PartKind::AudioJack || part.kind == PartKind::VgaPort ||
            part.kind == PartKind::MicroUsb || part.center_mm.y > kBoardThicknessMm + 10.0f) {
            continue;
        }
        const float x_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float z_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        const bool rot90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        const float w = rot90 ? part.size_mm.z : part.size_mm.x;
        const float d = rot90 ? part.size_mm.x : part.size_mm.z;
        canvas.stroke_rect_mm(x_tl, z_tl, w + 0.55f, d + 0.55f, 0.16f, detail::kSilkWhite);
    }

    // 8. Authentic Rev D Branding, Logos & Stickers (Matching Reference Photograph!)
    // 8a. Bottom-left: Iconic Curved White "Z" Ribbon Swirl + Bold "ZedBoard" + "www.zedboard.org"
    {
        // Upper loop & sweep of the curved Z ribbon
        canvas.draw_cubic_ribbon_mm({21.0f, 88.2f}, {16.2f, 86.2f}, {19.5f, 84.4f}, {25.5f, 87.2f}, 0.85f, 1.15f, 12, detail::kSilkWhite);
        canvas.draw_cubic_ribbon_mm({25.5f, 87.2f}, {31.8f, 89.2f}, {33.5f, 86.4f}, {28.5f, 89.2f}, 1.15f, 1.05f, 12, detail::kSilkWhite);
        // Diagonal ribbon across the Z core
        canvas.draw_cubic_ribbon_mm({28.5f, 89.2f}, {23.2f, 91.2f}, {19.5f, 91.8f}, {17.8f, 93.4f}, 1.05f, 1.15f, 12, detail::kSilkWhite);
        // Lower loop & sweeping bottom tail
        canvas.draw_cubic_ribbon_mm({17.8f, 93.4f}, {16.2f, 95.8f}, {22.5f, 94.6f}, {26.8f, 96.4f}, 1.15f, 1.05f, 12, detail::kSilkWhite);
        canvas.draw_cubic_ribbon_mm({26.8f, 96.4f}, {31.8f, 98.4f}, {34.2f, 95.8f}, {29.6f, 93.4f}, 1.05f, 0.85f, 12, detail::kSilkWhite);

        canvas.draw_text_mm(47.2f, 90.2f, "ZedBoard", 3.5f, true, false, 0.165f, detail::kSilkWhite);
        canvas.draw_text_mm(47.2f, 95.8f, "www.zedboard.org", 1.75f, true, false, 0.13f, detail::kSilkWhite);
    }

    // 8b. Right-center: DIGILENT white box + triangle-wave emblem + www.digilentinc.com / Copyright 2012
    {
        canvas.fill_rect_mm(104.2f, 51.0f, 131.6f, 56.4f, 240u, 242u, 238u, 152u, 0u, 44.0f);
        // Iconic triangle-wave logo inside left side of white DIGILENT box
        canvas.draw_capsule_mm(105.6f, 55.4f, 108.4f, 51.8f, 0.42f, 14u, 78u, 54u, 132u, 0u, 45.0f);
        canvas.draw_capsule_mm(108.4f, 51.8f, 111.2f, 55.4f, 0.42f, 14u, 78u, 54u, 132u, 0u, 45.0f);
        canvas.draw_capsule_mm(105.6f, 55.4f, 111.2f, 55.4f, 0.38f, 14u, 78u, 54u, 132u, 0u, 45.0f);
        canvas.draw_capsule_mm(107.1f, 54.4f, 108.4f, 52.8f, 0.30f, 14u, 78u, 54u, 132u, 0u, 45.0f);
        canvas.draw_capsule_mm(108.4f, 52.8f, 109.7f, 54.4f, 0.30f, 14u, 78u, 54u, 132u, 0u, 45.0f);

        canvas.draw_text_mm(121.4f, 53.7f, "DIGILENT", 2.35f, true, false, 0.165f, detail::kSilkEmerald);
        canvas.draw_text_mm(118.2f, 58.1f, "www.digilentinc.com", 1.18f, true, false, 0.13f, detail::kSilkWhite);
        canvas.draw_text_mm(104.4f, 60.2f, "Copyright 2012", 1.05f, false, false, 0.125f, detail::kSilkWhite);
    }

    // 8c. White Serial Barcode Sticker "D651025" + "PB200-248" & "REV D"
    {
        // Matte off-white paper adhesive sticker
        canvas.fill_rect_mm(105.4f, 63.5f, 132.8f, 70.4f, 236u, 238u, 234u, 174u, 0u, 55.0f);
        // Crisp deterministic vertical Code-128 style barcode bars
        constexpr uint32_t kBarPattern = 0xB6AD35CAu;
        constexpr uint32_t kBarPattern2 = 0x5AD6B34Du;
        float bx = 110.2f;
        for (int i = 0; i < 42; ++i) {
            const uint32_t bits = (i < 24) ? kBarPattern : kBarPattern2;
            const bool bar = ((bits >> static_cast<unsigned>(i % 24)) & 1u) != 0u;
            const float bw = ((i % 5) == 0 || (i % 7) == 0) ? 0.56f : 0.28f;
            if (bar) {
                canvas.fill_rect_mm(bx, 64.4f, bx + bw, 68.2f, 22u, 25u, 28u, 180u, 0u, 56.0f);
            }
            bx += bw + 0.14f;
            if (bx > 127.8f) {
                break;
            }
        }
        canvas.draw_text_mm(119.1f, 69.3f, "D651025", 1.18f, true, false, 0.13f, detail::kSilkDark);
        canvas.draw_text_mm(105.6f, 72.3f, "PB200-248", 1.38f, false, false, 0.14f, detail::kSilkWhite);
        canvas.draw_text_mm(126.2f, 72.3f, "REV D", 1.38f, false, false, 0.14f, detail::kSilkWhite);
    }

    // 8d. Round Green/White "QC.OK 15" Quality Badge
    {
        canvas.draw_disk_mm(119.2f, 80.2f, 4.15f, 240u, 243u, 239u, 160u, 0u, 52.0f);
        canvas.draw_ring_mm(119.2f, 80.2f, 3.72f, 0.26f, detail::kSilkEmerald);
        canvas.draw_text_mm(119.2f, 78.9f, "QC.OK", 1.35f, true, false, 0.15f, detail::kSilkEmerald);
        canvas.draw_text_mm(119.2f, 81.6f, "15", 1.80f, true, false, 0.16f, detail::kSilkEmerald);
    }

    // 8e. Striped AVNET Emblem & Wordmark
    {
        // 7 staggered horizontal white bars forming the iconic slanted AVNET chevron emblem
        for (int s_idx = 0; s_idx < 7; ++s_idx) {
            const float sz = 86.2f + static_cast<float>(s_idx) * 0.80f;
            const float x_left = 105.6f + std::abs(static_cast<float>(s_idx) - 3.0f) * 0.42f;
            const float x_right = 113.8f + (static_cast<float>(s_idx) - 3.0f) * 0.35f;
            canvas.fill_rect_mm(x_left, sz, x_right, sz + 0.46f, 240u, 242u, 238u, 148u, 0u, 44.0f);
        }
        canvas.draw_text_mm(124.2f, 88.8f, "AVNET", 2.95f, true, false, 0.175f, detail::kSilkWhite);
    }

    // 9. Zero-Collision Crisp Silkscreen Labels Across the Entire Rev D Board
    // 9a. Bottom row: SW7 (M15)..SW0 (F22) and LD7 (U14)..LD0 (T22) with ample front-angle breathing room
    constexpr std::array<std::string_view, 8> kSwLabels{
        "SW7(M15)", "SW6(H17)", "SW5(H18)", "SW4(H19)", "SW3(F21)", "SW2(H22)", "SW1(G22)", "SW0(F22)"
    };
    constexpr std::array<std::string_view, 8> kLdLabels{
        "LD7(U14)", "LD6(U19)", "LD5(W22)", "LD4(V22)", "LD3(U21)", "LD2(U22)", "LD1(T21)", "LD0(T22)"
    };
    for (int i = 0; i < 8; ++i) {
        const float x_tl = 54.0f + static_cast<float>(i) * 7.8f;
        canvas.draw_text_mm(x_tl, 119.3f, kSwLabels[static_cast<std::size_t>(i)], 0.94f, true, false, 0.14f);
        canvas.draw_text_mm(x_tl, 116.8f, kLdLabels[static_cast<std::size_t>(i)], 0.94f, true, false, 0.14f);
    }

    // 9b. 5-Way D-Pad Labels (zero collision in both TopDown & grazing I/O close-up!)
    canvas.draw_text_mm(136.0f, 103.2f, "BTNU (T18)", 1.04f);
    canvas.draw_text_mm(125.5f, 113.8f, "BTNL (N15)", 0.96f);
    canvas.draw_text_mm(136.0f, 113.8f, "BTNC (P16)", 0.96f);
    canvas.draw_text_mm(146.5f, 113.8f, "BTNR (R18)", 0.96f);
    canvas.draw_text_mm(136.0f, 123.7f, "BTND (R16)", 0.96f);

    // 9c. Auxiliary Buttons, DONE LED, OLED DISP1, VADJ SELECT, STM-5 94V-0
    canvas.draw_text_mm(97.5f, 99.5f, "BTN8", 1.12f);
    canvas.draw_text_mm(97.5f, 110.8f, "PB1 MIO50", 1.02f);
    canvas.draw_text_mm(107.5f, 99.5f, "BTN9", 1.12f);
    canvas.draw_text_mm(107.5f, 110.8f, "PB2 MIO51", 1.02f);
    canvas.draw_text_mm(25.5f, 101.4f, "BTN6", 1.12f);
    canvas.draw_text_mm(25.5f, 111.8f, "PROG", 1.18f);
    canvas.draw_text_mm(35.5f, 101.4f, "BTN7", 1.12f);
    canvas.draw_text_mm(35.5f, 111.8f, "PS-RST", 1.18f);

    // LD12 DONE shifted cleanly left of DISP1 (zero collision with DISP1 at x >= 51.0!)
    canvas.draw_text_mm(44.5f, 104.2f, "DONE", 1.15f);
    canvas.draw_text_mm(44.5f, 110.6f, "LD12", 1.10f);
    canvas.draw_text_mm(67.5f, 97.6f, "DISP1", 1.45f);

    canvas.draw_text_mm(114.8f, 103.8f, "VADJ", 1.12f);
    canvas.draw_text_mm(114.8f, 105.6f, "SELECT", 1.12f);
    canvas.draw_text_mm(126.4f, 105.5f, "J18", 1.15f);
    canvas.draw_text_mm(117.5f, 126.6f, "STM-5", 1.45f);
    canvas.draw_text_mm(117.5f, 129.6f, "94V-0", 1.45f);

    // 9d. Top Ports, XADC, MIO Boot Jumpers, FMC-LPC
    canvas.draw_text_mm(41.5f, 15.6f, "LINE IN", 1.12f);
    canvas.draw_text_mm(50.2f, 15.6f, "MIC", 1.12f);
    canvas.draw_text_mm(59.0f, 15.6f, "LINE OUT", 1.10f);
    canvas.draw_text_mm(67.8f, 15.6f, "HPH OUT", 1.10f);
    canvas.draw_text_mm(104.5f, 13.6f, "HDMI OUT", 1.15f);
    canvas.draw_text_mm(132.0f, 15.8f, "VGA", 1.35f);
    canvas.draw_text_mm(138.0f, 34.0f, "XADC HEADER", 1.25f);
    canvas.draw_text_mm(139.2f, 69.5f, "FMC-LPC", 1.45f, true, true);

    constexpr std::array<std::string_view, 5> kMioNames{"MIO6", "MIO5", "MIO4", "MIO3", "MIO2"};
    constexpr std::array<std::string_view, 5> kJpNames{"JP11", "JP10", "JP9", "JP8", "JP7"};
    for (int i = 0; i < 5; ++i) {
        const float px = 121.0f + (static_cast<float>(i) - 2.0f) * 2.54f;
        canvas.draw_text_mm(px, 47.7f, kMioNames[static_cast<std::size_t>(i)], 1.05f, true, true);
        canvas.draw_text_mm(px, 35.6f, kJpNames[static_cast<std::size_t>(i)], 0.95f, true, true);
    }

    // 9e. Top-Left Power, Debug, USB, Inductors & DDR3 Reference Designators
    canvas.draw_text_mm(22.2f, 4.5f, "J20", 1.15f);
    canvas.draw_text_mm(34.2f, 4.5f, "PROG", 1.18f);
    canvas.draw_text_mm(5.2f, 29.8f, "JTAG", 1.25f);
    canvas.draw_text_mm(24.0f, 23.5f, "POWER", 1.10f, true, true);
    canvas.draw_text_mm(12.2f, 27.7f, "ON", 1.05f);
    canvas.draw_text_mm(16.5f, 27.7f, "SW8", 1.05f);
    canvas.draw_text_mm(20.8f, 27.7f, "OFF", 1.05f);
    canvas.draw_text_mm(9.2f, 35.0f, "UART", 1.18f, true, true);
    canvas.draw_text_mm(9.2f, 50.5f, "USB OTG", 1.18f, true, true);
    canvas.draw_text_mm(25.0f, 57.5f, "LD13", 1.08f);
    canvas.draw_text_mm(25.0f, 62.5f, "POWER", 1.18f);

    canvas.draw_text_mm(44.0f, 44.8f, "L6", 1.15f);
    canvas.draw_text_mm(22.8f, 31.8f, "L7", 1.15f);
    canvas.draw_text_mm(56.2f, 37.2f, "C365", 1.00f);
    canvas.draw_text_mm(56.2f, 41.2f, "C366", 1.00f);
    canvas.draw_text_mm(40.5f, 67.6f, "IC25", 1.04f);
    canvas.draw_text_mm(40.5f, 81.2f, "IC26", 1.04f);
    canvas.draw_text_mm(104.5f, 33.4f, "IC6", 1.12f);
    canvas.draw_text_mm(28.5f, 21.4f, "IC29", 1.08f);

    // 9f. Pmod Header Pin Labels (JA1..JE1: VCC/GND/Pin1..4)
    constexpr std::array<std::string_view, 6> kJaPins{"VCC", "GND", "JA4", "JA3", "JA2", "JA1"};
    constexpr std::array<std::string_view, 6> kJbPins{"VCC", "GND", "JB4", "JB3", "JB2", "JB1"};
    constexpr std::array<std::string_view, 6> kJcPins{"VCC", "GND", "JC4", "JC3", "JC2", "JC1"};
    constexpr std::array<std::string_view, 6> kJdPins{"VCC", "GND", "JD4", "JD3", "JD2", "JD1"};
    constexpr std::array<std::string_view, 6> kJePins{"VCC", "GND", "JE4", "JE3", "JE2", "JE1"};

    for (int col = 0; col < 6; ++col) {
        const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
        canvas.draw_text_mm(40.5f + lx, 121.6f, kJaPins[static_cast<std::size_t>(col)], 0.98f, true, true);
        canvas.draw_text_mm(20.5f + lx, 121.6f, kJbPins[static_cast<std::size_t>(col)], 0.98f, true, true);
        canvas.draw_text_mm(13.8f, 111.5f + lx, kJcPins[static_cast<std::size_t>(col)], 0.98f, false, false);
        canvas.draw_text_mm(13.8f, 90.0f + lx, kJdPins[static_cast<std::size_t>(col)], 0.98f, false, false);
        canvas.draw_text_mm(13.8f, 68.5f + lx, kJePins[static_cast<std::size_t>(col)], 0.98f, false, false);
    }
    canvas.draw_text_mm(49.2f, 129.0f, "JA1", 1.15f);
    canvas.draw_text_mm(29.8f, 129.0f, "JB1", 1.15f);
    canvas.draw_text_mm(8.8f, 121.4f, "JC1", 1.15f);
    canvas.draw_text_mm(8.8f, 99.8f, "JD1", 1.15f);
    canvas.draw_text_mm(8.8f, 78.3f, "JE1", 1.15f);

    // 10. Soft 2D Baked Contact Ambient Occlusion under every component footprint (albedo_ao.a)
    constexpr float kAoMarginMm = 2.8f;
    const float scale_x = kBoardWidthMm / static_cast<float>(s);
    const float scale_z = kBoardDepthMm / static_cast<float>(s);

    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.center_mm.y > kBoardThicknessMm + 10.0f) {
            continue;
        }
        const float cx_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float cz_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        const bool rot90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        const float hx = (rot90 ? part.size_mm.z : part.size_mm.x) * 0.5f;
        const float hz = (rot90 ? part.size_mm.x : part.size_mm.z) * 0.5f;

        // Tall connectors cast deeper contact AO than low-profile ICs / SMD LEDs
        const float ao_floor = std::clamp(0.62f - part.size_mm.y * 0.032f, 0.28f, 0.58f);

        const int min_px = std::max(0, static_cast<int>(std::floor(canvas.mm_to_px_x(cx_tl - hx - kAoMarginMm))));
        const int max_px = std::min(static_cast<int>(s) - 1, static_cast<int>(std::ceil(canvas.mm_to_px_x(cx_tl + hx + kAoMarginMm))));
        const int min_py = std::max(0, static_cast<int>(std::floor(canvas.mm_to_px_y(cz_tl - hz - kAoMarginMm))));
        const int max_py = std::min(static_cast<int>(s) - 1, static_cast<int>(std::ceil(canvas.mm_to_px_y(cz_tl + hz + kAoMarginMm))));

        for (int py = min_py; py <= max_py; ++py) {
            const float z_mm = (static_cast<float>(py) + 0.5f) * scale_z;
            const float dz = std::max(0.0f, std::abs(z_mm - cz_tl) - hz);
            for (int px = min_px; px <= max_px; ++px) {
                const float x_mm = (static_cast<float>(px) + 0.5f) * scale_x;
                const float dx = std::max(0.0f, std::abs(x_mm - cx_tl) - hx);
                const float dist = std::sqrt(dx * dx + dz * dz);
                if (dist >= kAoMarginMm) {
                    continue;
                }
                const float t = dist / kAoMarginMm;
                const float smooth = t * t * (3.0f - 2.0f * t);
                const float ao = ao_floor + (1.0f - ao_floor) * smooth;
                const uint8_t ao_u8 = static_cast<uint8_t>(std::clamp(std::round(ao * 255.0f), 0.0f, 255.0f));
                const std::size_t idx = (static_cast<std::size_t>(py) * s + static_cast<std::size_t>(px)) * 4u;
                canvas.albedo_ao[idx + 3u] = std::min(canvas.albedo_ao[idx + 3u], ao_u8);
            }
        }
    }

    // 11. Derive Normal Map (B, A) from Unified Height Field via 3x3 Sobel Filter
    const float dx_um = (kBoardWidthMm * 1000.0f) / static_cast<float>(s);
    const float dz_um = (kBoardDepthMm * 1000.0f) / static_cast<float>(s);
    const float inv_sobel_x = 1.0f / (8.0f * dx_um);
    const float inv_sobel_z = 1.0f / (8.0f * dz_um);
    constexpr float kBumpGain = 3.4f;

    for (uint32_t py = 0u; py < s; ++py) {
        const std::size_t rm = static_cast<std::size_t>((py > 0u) ? (py - 1u) : 0u) * s;
        const std::size_t r0 = static_cast<std::size_t>(py) * s;
        const std::size_t rp = static_cast<std::size_t>((py + 1u < s) ? (py + 1u) : (s - 1u)) * s;

        for (uint32_t px = 0u; px < s; ++px) {
            const uint32_t xm = (px > 0u) ? (px - 1u) : 0u;
            const uint32_t xp = (px + 1u < s) ? (px + 1u) : (s - 1u);

            const float htl = canvas.height_um[rm + xm];
            const float ht  = canvas.height_um[rm + px];
            const float htr = canvas.height_um[rm + xp];
            const float hl  = canvas.height_um[r0 + xm];
            const float hr  = canvas.height_um[r0 + xp];
            const float hbl = canvas.height_um[rp + xm];
            const float hb  = canvas.height_um[rp + px];
            const float hbr = canvas.height_um[rp + xp];

            const float dh_dx = ((htr + 2.0f * hr + hbr) - (htl + 2.0f * hl + hbl)) * inv_sobel_x * kBumpGain;
            const float dh_dz = ((hbl + 2.0f * hb + hbr) - (htl + 2.0f * ht + htr)) * inv_sobel_z * kBumpGain;
            const Vec3 n = normalized({-dh_dx, 1.0f, -dh_dz});

            const std::size_t idx = (r0 + px) * 4u;
            canvas.mat_norm[idx + 2u] = static_cast<uint8_t>(std::clamp(std::round((n.x * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
            canvas.mat_norm[idx + 3u] = static_cast<uint8_t>(std::clamp(std::round((n.z * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
        }
    }

    PcbTextureSet out{
        s,
        s,
        std::move(canvas.albedo_ao),
        std::move(canvas.mat_norm),
        {},
        {},
    };
    detail::populate_mip_pyramid(out);
    return out;
}

inline std::filesystem::path cache_file_path(
    uint32_t size,
    const std::filesystem::path& override_dir = {}) {
    std::filesystem::path base_dir;
    if (!override_dir.empty()) {
        if (!override_dir.is_absolute()) {
            return {};
        }
        base_dir = override_dir;
    } else if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path xdg_dir(xdg);
        if (!xdg_dir.is_absolute()) {
            return {};
        }
        base_dir = xdg_dir / "vzlab";
    } else if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        const std::filesystem::path home_dir(home);
        if (!home_dir.is_absolute()) {
            return {};
        }
        base_dir = home_dir / ".cache" / "vzlab";
    } else {
        return {};
    }
    const uint32_t s = detail::normalize_tex_size(size);
    return base_dir / ("zedboard_pcb_v2_" + std::to_string(s) + ".vzp");
}

namespace detail {

class UniqueFd {
public:
    UniqueFd() noexcept = default;
    explicit UniqueFd(int fd) noexcept : fd_(fd) {}
    ~UniqueFd() { reset(); }
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd& operator=(UniqueFd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }

    int get() const noexcept { return fd_; }
    explicit operator bool() const noexcept { return fd_ >= 0; }
    int release() noexcept { return std::exchange(fd_, -1); }
    void reset(int fd = -1) noexcept {
        if (fd_ >= 0) {
            (void)::close(fd_);
        }
        fd_ = fd;
    }

private:
    int fd_{-1};
};

inline bool write_all_fd(int fd, const void* buf, std::size_t len) noexcept {
    const auto* ptr = static_cast<const uint8_t*>(buf);
    std::size_t rem = len;
    while (rem > 0u) {
        const ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        ptr += static_cast<std::size_t>(n);
        rem -= static_cast<std::size_t>(n);
    }
    return true;
}

inline bool read_exact_fd(int fd, void* buf, std::size_t len) noexcept {
    auto* ptr = static_cast<uint8_t*>(buf);
    std::size_t rem = len;
    while (rem > 0u) {
        const ssize_t n = ::read(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        ptr += static_cast<std::size_t>(n);
        rem -= static_cast<std::size_t>(n);
    }
    return true;
}

inline bool is_safe_cache_filename(const std::string& name) noexcept {
    return !name.empty() && name != "." && name != ".." && name.find('/') == std::string::npos;
}

inline UniqueFd open_verified_cache_dir(const std::filesystem::path& dir, bool create_missing) {
    if (dir.empty() || !dir.is_absolute()) {
        return {};
    }
    const uid_t self_uid = ::geteuid();
    auto open_dir_once = [&]() -> UniqueFd {
        return UniqueFd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    };

    UniqueFd dir_fd = open_dir_once();
    if (!dir_fd) {
        if (!create_missing || errno != ENOENT) {
            return {};
        }
        if (dir.has_parent_path() && dir.parent_path() != dir) {
            std::error_code ec;
            std::filesystem::create_directories(dir.parent_path(), ec);
            if (ec) {
                return {};
            }
        }
        if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) {
            return {};
        }
        dir_fd = open_dir_once();
        if (!dir_fd) {
            return {};
        }
    }

    struct stat st{};
    if (::fstat(dir_fd.get(), &st) != 0 ||
        !S_ISDIR(st.st_mode) ||
        st.st_uid != self_uid ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u) {
        return {};
    }
    return dir_fd;
}

struct PcbCacheHeaderV2 {
    uint64_t magic{kPcbCacheMagicV2};
    uint32_t version{kPcbCacheVersionV2};
    uint32_t size{0u};
    uint64_t cache_key_hash{0u};
    uint64_t payload_hash{0u};
    uint64_t byte_len{0u};
};

inline uint64_t pcb_base_payload_hash(
    uint32_t width,
    uint32_t height,
    const std::vector<uint8_t>& albedo_ao_rgba,
    const std::vector<uint8_t>& material_normal_rgba) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(width, h);
    h = fnv1a64_val(height, h);
    h = fnv1a64_bytes(albedo_ao_rgba.data(), albedo_ao_rgba.size(), h);
    h = fnv1a64_bytes(material_normal_rgba.data(), material_normal_rgba.size(), h);
    return h;
}

} // namespace detail

inline bool save_pcb_cache(const PcbTextureSet& tex, const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) {
        return false;
    }
    const std::string filename = path.filename().string();
    if (!detail::is_safe_cache_filename(filename)) {
        return false;
    }
    const std::size_t expected_bytes = static_cast<std::size_t>(tex.width) * tex.height * 4u;
    if (tex.width == 0u || tex.width != tex.height ||
        tex.albedo_ao_rgba.size() != expected_bytes ||
        tex.material_normal_rgba.size() != expected_bytes) {
        return false;
    }

    detail::UniqueFd dir_fd = detail::open_verified_cache_dir(path.parent_path(), true);
    if (!dir_fd) {
        return false;
    }

    detail::PcbCacheHeaderV2 hdr{};
    hdr.size = tex.width;
    hdr.cache_key_hash = detail::pcb_cache_key_hash(tex.width);
    hdr.payload_hash = detail::pcb_base_payload_hash(
        tex.width, tex.height, tex.albedo_ao_rgba, tex.material_normal_rgba);
    hdr.byte_len = static_cast<uint64_t>(expected_bytes);

    static std::atomic<uint64_t> tmp_seq{0u};
    std::string tmp_name;
    detail::UniqueFd tmp_fd;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const uint64_t seq = tmp_seq.fetch_add(1u, std::memory_order_relaxed);
        tmp_name = "." + filename + ".tmp." + std::to_string(static_cast<long long>(::getpid())) + "." + std::to_string(seq);
        const int fd = ::openat(
            dir_fd.get(),
            tmp_name.c_str(),
            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
            0600);
        if (fd >= 0) {
            tmp_fd.reset(fd);
            break;
        }
        if (errno != EEXIST) {
            return false;
        }
    }
    if (!tmp_fd) {
        return false;
    }

    const bool write_ok =
        detail::write_all_fd(tmp_fd.get(), &hdr, sizeof(hdr)) &&
        detail::write_all_fd(tmp_fd.get(), tex.albedo_ao_rgba.data(), expected_bytes) &&
        detail::write_all_fd(tmp_fd.get(), tex.material_normal_rgba.data(), expected_bytes);
    const int raw_fd = tmp_fd.release();
    const bool close_ok = (::close(raw_fd) == 0);
    if (!write_ok || !close_ok) {
        (void)::unlinkat(dir_fd.get(), tmp_name.c_str(), 0);
        return false;
    }

    if (::renameat(dir_fd.get(), tmp_name.c_str(), dir_fd.get(), filename.c_str()) != 0) {
        (void)::unlinkat(dir_fd.get(), tmp_name.c_str(), 0);
        return false;
    }
    return true;
}

inline std::optional<PcbTextureSet> load_pcb_cache(const std::filesystem::path& path, uint32_t expected_size) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) {
        return std::nullopt;
    }
    const std::string filename = path.filename().string();
    if (!detail::is_safe_cache_filename(filename)) {
        return std::nullopt;
    }

    detail::UniqueFd dir_fd = detail::open_verified_cache_dir(path.parent_path(), false);
    if (!dir_fd) {
        return std::nullopt;
    }

    detail::UniqueFd file_fd(::openat(dir_fd.get(), filename.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    if (!file_fd) {
        return std::nullopt;
    }
    struct stat st{};
    if (::fstat(file_fd.get(), &st) != 0 ||
        !S_ISREG(st.st_mode) ||
        st.st_uid != ::geteuid() ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u) {
        return std::nullopt;
    }

    const uint32_t s = detail::normalize_tex_size(expected_size);
    const std::size_t expected_bytes = static_cast<std::size_t>(s) * s * 4u;
    const std::size_t expected_total = sizeof(detail::PcbCacheHeaderV2) + expected_bytes * 2u;
    if (st.st_size < 0 || static_cast<std::size_t>(st.st_size) != expected_total) {
        return std::nullopt;
    }

    detail::PcbCacheHeaderV2 hdr{};
    if (!detail::read_exact_fd(file_fd.get(), &hdr, sizeof(hdr))) {
        return std::nullopt;
    }
    if (hdr.magic != kPcbCacheMagicV2 ||
        hdr.version != kPcbCacheVersionV2 ||
        hdr.size != s ||
        hdr.cache_key_hash != detail::pcb_cache_key_hash(s) ||
        hdr.byte_len != static_cast<uint64_t>(expected_bytes)) {
        return std::nullopt;
    }

    PcbTextureSet tex;
    tex.width = s;
    tex.height = s;
    tex.albedo_ao_rgba.resize(expected_bytes);
    tex.material_normal_rgba.resize(expected_bytes);
    if (!detail::read_exact_fd(file_fd.get(), tex.albedo_ao_rgba.data(), expected_bytes) ||
        !detail::read_exact_fd(file_fd.get(), tex.material_normal_rgba.data(), expected_bytes)) {
        return std::nullopt;
    }
    if (detail::pcb_base_payload_hash(tex.width, tex.height, tex.albedo_ao_rgba, tex.material_normal_rgba) !=
        hdr.payload_hash) {
        return std::nullopt;
    }
    detail::populate_mip_pyramid(tex);
    return tex;
}

inline PcbTextureSet load_or_bake_pcb_textures(
    uint32_t size = 2048u,
    const std::filesystem::path& override_dir = {}) {
    const uint32_t s = detail::normalize_tex_size(size);
    const std::filesystem::path path = cache_file_path(s, override_dir);
    if (!path.empty()) {
        if (auto cached = load_pcb_cache(path, s)) {
            return *cached;
        }
    }
    PcbTextureSet baked = bake_pcb_textures(s);
    if (!path.empty()) {
        (void)save_pcb_cache(baked, path);
    }
    return baked;
}

} // namespace vzlab::bench::d3d
