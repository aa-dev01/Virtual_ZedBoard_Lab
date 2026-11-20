#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace vzlab::bench::d3d {

struct PcbTextureSet {
    uint32_t width{};
    uint32_t height{};
    std::vector<uint8_t> albedo_ao_rgba;
    std::vector<uint8_t> material_normal_rgba;

    uint64_t hash() const noexcept {
        uint64_t h = 14695981039346656037ULL;
        h = fnv1a64_val(width, h);
        h = fnv1a64_val(height, h);
        h = fnv1a64_bytes(albedo_ao_rgba.data(), albedo_ao_rgba.size(), h);
        h = fnv1a64_bytes(material_normal_rgba.data(), material_normal_rgba.size(), h);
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

/// Compact 5x7 bitmap font (5 columns wide, 7 rows tall; bit 0 = top row, bit 6 = bottom row).
inline std::array<uint8_t, 5> glyph_5x7(char c) noexcept {
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    switch (c) {
    case '0': return {0x3E, 0x51, 0x49, 0x45, 0x3E};
    case '1': return {0x00, 0x42, 0x7F, 0x40, 0x00};
    case '2': return {0x42, 0x61, 0x51, 0x49, 0x46};
    case '3': return {0x21, 0x41, 0x45, 0x4B, 0x31};
    case '4': return {0x18, 0x14, 0x12, 0x7F, 0x10};
    case '5': return {0x27, 0x45, 0x45, 0x45, 0x39};
    case '6': return {0x3C, 0x4A, 0x49, 0x49, 0x30};
    case '7': return {0x01, 0x71, 0x09, 0x05, 0x03};
    case '8': return {0x36, 0x49, 0x49, 0x49, 0x36};
    case '9': return {0x06, 0x49, 0x49, 0x29, 0x1E};
    case 'A': return {0x7E, 0x11, 0x11, 0x11, 0x7E};
    case 'B': return {0x7F, 0x49, 0x49, 0x49, 0x36};
    case 'C': return {0x3E, 0x41, 0x41, 0x41, 0x22};
    case 'D': return {0x7F, 0x41, 0x41, 0x22, 0x1C};
    case 'E': return {0x7F, 0x49, 0x49, 0x49, 0x41};
    case 'F': return {0x7F, 0x09, 0x09, 0x09, 0x01};
    case 'G': return {0x3E, 0x41, 0x49, 0x49, 0x7A};
    case 'H': return {0x7F, 0x08, 0x08, 0x08, 0x7F};
    case 'I': return {0x00, 0x41, 0x7F, 0x41, 0x00};
    case 'J': return {0x20, 0x40, 0x41, 0x3F, 0x01};
    case 'K': return {0x7F, 0x08, 0x14, 0x22, 0x41};
    case 'L': return {0x7F, 0x40, 0x40, 0x40, 0x40};
    case 'M': return {0x7F, 0x02, 0x0C, 0x02, 0x7F};
    case 'N': return {0x7F, 0x04, 0x08, 0x10, 0x7F};
    case 'O': return {0x3E, 0x41, 0x41, 0x41, 0x3E};
    case 'P': return {0x7F, 0x09, 0x09, 0x09, 0x06};
    case 'Q': return {0x3E, 0x41, 0x51, 0x21, 0x5E};
    case 'R': return {0x7F, 0x09, 0x19, 0x29, 0x46};
    case 'S': return {0x46, 0x49, 0x49, 0x49, 0x31};
    case 'T': return {0x01, 0x01, 0x7F, 0x01, 0x01};
    case 'U': return {0x3F, 0x40, 0x40, 0x40, 0x3F};
    case 'V': return {0x1F, 0x20, 0x40, 0x20, 0x1F};
    case 'W': return {0x3F, 0x40, 0x38, 0x40, 0x3F};
    case 'X': return {0x63, 0x14, 0x08, 0x14, 0x63};
    case 'Y': return {0x07, 0x08, 0x70, 0x08, 0x07};
    case 'Z': return {0x61, 0x51, 0x49, 0x45, 0x43};
    case '-': return {0x08, 0x08, 0x08, 0x08, 0x08};
    case '.': return {0x00, 0x60, 0x60, 0x00, 0x00};
    case '/': return {0x20, 0x10, 0x08, 0x04, 0x02};
    case '_': return {0x40, 0x40, 0x40, 0x40, 0x40};
    default:  return {0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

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
        float h_um) noexcept {
        const int x0 = std::max(0, static_cast<int>(std::floor(mm_to_px_x(std::min(x0_tl, x1_tl)))));
        const int x1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(mm_to_px_x(std::max(x0_tl, x1_tl)))));
        const int y0 = std::max(0, static_cast<int>(std::floor(mm_to_px_y(std::min(z0_tl, z1_tl)))));
        const int y1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(mm_to_px_y(std::max(z0_tl, z1_tl)))));
        for (int py = y0; py <= y1; ++py) {
            for (int px = x0; px <= x1; ++px) {
                set_pixel(px, py, r, g, b, rough_u8, metal_u8, h_um);
            }
        }
    }

    void stroke_rect_mm(
        float cx_tl,
        float cz_tl,
        float w_mm,
        float d_mm,
        float line_mm,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t rough_u8,
        uint8_t metal_u8,
        float h_um) noexcept {
        const float x0 = cx_tl - w_mm * 0.5f;
        const float x1 = cx_tl + w_mm * 0.5f;
        const float z0 = cz_tl - d_mm * 0.5f;
        const float z1 = cz_tl + d_mm * 0.5f;
        fill_rect_mm(x0, z0, x1, z0 + line_mm, r, g, b, rough_u8, metal_u8, h_um);
        fill_rect_mm(x0, z1 - line_mm, x1, z1, r, g, b, rough_u8, metal_u8, h_um);
        fill_rect_mm(x0, z0, x0 + line_mm, z1, r, g, b, rough_u8, metal_u8, h_um);
        fill_rect_mm(x1 - line_mm, z0, x1, z1, r, g, b, rough_u8, metal_u8, h_um);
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
        float h_um) noexcept {
        const float rx_px = mm_to_px_x(cx_tl + radius_mm) - mm_to_px_x(cx_tl);
        const float ry_px = mm_to_px_y(cz_tl + radius_mm) - mm_to_px_y(cz_tl);
        const float cx_px = mm_to_px_x(cx_tl);
        const float cy_px = mm_to_px_y(cz_tl);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx_px - rx_px)));
        const int x1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cx_px + rx_px)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy_px - ry_px)));
        const int y1 = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(cy_px + ry_px)));
        const float inv_rx2 = 1.0f / std::max(1e-4f, rx_px * rx_px);
        const float inv_ry2 = 1.0f / std::max(1e-4f, ry_px * ry_px);
        for (int py = y0; py <= y1; ++py) {
            const float dy = static_cast<float>(py) + 0.5f - cy_px;
            for (int px = x0; px <= x1; ++px) {
                const float dx = static_cast<float>(px) + 0.5f - cx_px;
                if (dx * dx * inv_rx2 + dy * dy * inv_ry2 <= 1.0f) {
                    set_pixel(px, py, r, g, b, rough_u8, metal_u8, h_um);
                }
            }
        }
    }

    void draw_trace_mm(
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
        const float rad_px = std::max(0.75f, 0.5f * (mm_to_px_x(width_mm)));
        const float rad2 = rad_px * rad_px;

        const int min_x = std::max(0, static_cast<int>(std::floor(std::min(p0x, p1x) - rad_px)));
        const int max_x = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(std::max(p0x, p1x) + rad_px)));
        const int min_y = std::max(0, static_cast<int>(std::floor(std::min(p0y, p1y) - rad_px)));
        const int max_y = std::min(static_cast<int>(size) - 1, static_cast<int>(std::ceil(std::max(p0y, p1y) + rad_px)));

        const float vx = p1x - p0x;
        const float vy = p1y - p0y;
        const float len2 = vx * vx + vy * vy;

        for (int py = min_y; py <= max_y; ++py) {
            const float y = static_cast<float>(py) + 0.5f;
            for (int px = min_x; px <= max_x; ++px) {
                const float x = static_cast<float>(px) + 0.5f;
                float t = 0.0f;
                if (len2 > 1e-6f) {
                    t = std::clamp(((x - p0x) * vx + (y - p0y) * vy) / len2, 0.0f, 1.0f);
                }
                const float dx = x - (p0x + t * vx);
                const float dy = y - (p0y + t * vy);
                if (dx * dx + dy * dy <= rad2) {
                    set_pixel(px, py, r, g, b, rough_u8, metal_u8, h_um);
                }
            }
        }
    }

    void draw_text_mm(
        float x_tl,
        float z_tl,
        std::string_view text,
        float char_height_mm,
        bool centered = true) noexcept {
        const float scale_px = std::max(1.0f, (char_height_mm / kBoardDepthMm) * static_cast<float>(size) / 7.0f);
        const int step_px = std::max(1, static_cast<int>(std::round(scale_px)));
        const int char_w = 5 * step_px;
        const int gap = std::max(1, step_px);
        const int total_w = static_cast<int>(text.size()) * (char_w + gap) - gap;
        const int char_h = 7 * step_px;

        int start_x = static_cast<int>(std::round(mm_to_px_x(x_tl)));
        int start_y = static_cast<int>(std::round(mm_to_px_y(z_tl)));
        if (centered) {
            start_x -= total_w / 2;
            start_y -= char_h / 2;
        }

        for (std::size_t ci = 0; ci < text.size(); ++ci) {
            const auto cols = glyph_5x7(text[ci]);
            const int cx = start_x + static_cast<int>(ci) * (char_w + gap);
            for (int col = 0; col < 5; ++col) {
                const uint8_t bits = cols[static_cast<std::size_t>(col)];
                for (int row = 0; row < 7; ++row) {
                    if (((bits >> static_cast<unsigned>(row)) & 1u) == 0u) {
                        continue;
                    }
                    const int px0 = cx + col * step_px;
                    const int py0 = start_y + row * step_px;
                    for (int sy = 0; sy < step_px; ++sy) {
                        for (int sx = 0; sx < step_px; ++sx) {
                            set_pixel(px0 + sx, py0 + sy, 238u, 240u, 236u, 198u, 0u, 42.0f);
                        }
                    }
                }
            }
        }
    }
};

} // namespace detail

inline PcbTextureSet bake_pcb_textures(uint32_t size = 2048u) {
    const uint32_t s = detail::normalize_tex_size(size);
    detail::PcbCanvas canvas(s);

    // 1. Emerald solder mask (#0B4C30) with subtle woven FR-4 micro-variation
    for (uint32_t py = 0u; py < s; ++py) {
        const bool weave_y = ((py / 2u) & 1u) != 0u;
        for (uint32_t px = 0u; px < s; ++px) {
            const bool weave_x = ((px / 2u) & 1u) != 0u;
            const int delta = (weave_x ^ weave_y) ? 2 : -1;
            const std::size_t p = static_cast<std::size_t>(py) * s + px;
            const std::size_t idx = p * 4u;
            canvas.albedo_ao[idx + 0u] = static_cast<uint8_t>(11 + delta);
            canvas.albedo_ao[idx + 1u] = static_cast<uint8_t>(76 + delta);
            canvas.albedo_ao[idx + 2u] = static_cast<uint8_t>(48 + delta);
            canvas.albedo_ao[idx + 3u] = 255u;
            canvas.mat_norm[idx + 0u] = 108u; // roughness ~0.42
            canvas.mat_norm[idx + 1u] = 0u;   // dielectric
        }
    }

    // 2. Copper pours & Zynq->DDR3 differential serpentine buses + I/O traces (35 um copper under mask)
    constexpr uint8_t kCuR = 18u, kCuG = 104u, kCuB = 65u;
    constexpr uint8_t kCuRough = 86u, kCuMetal = 25u;
    constexpr float kCuHeightUm = 35.0f;

    // Power copper pour zones near J20 and top-left
    canvas.fill_rect_mm(12.0f, 13.0f, 36.0f, 29.0f, 14u, 90u, 56u, 92u, 15u, 22.0f);

    // Zynq (80, 65) -> DDR3 IC25 (46, 59) & IC26 (46, 75) serpentine matched traces
    for (int i = 0; i < 10; ++i) {
        const float z_bus = 55.0f + static_cast<float>(i) * 2.2f;
        const float zig = (i % 2 == 0) ? 1.1f : -1.1f;
        canvas.draw_trace_mm(71.0f, z_bus, 63.0f, z_bus, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(63.0f, z_bus, 60.5f, z_bus + zig, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(60.5f, z_bus + zig, 58.0f, z_bus, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(58.0f, z_bus, 52.5f, z_bus, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
    }

    // Zynq -> FMC-LPC (148, 66) bus
    for (int i = 0; i < 12; ++i) {
        const float z_fmc = 44.0f + static_cast<float>(i) * 4.0f;
        canvas.draw_trace_mm(90.0f, 58.0f + static_cast<float>(i) * 1.2f, 114.0f, z_fmc, 0.30f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(114.0f, z_fmc, 142.0f, z_fmc, 0.30f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
    }

    // Zynq -> SW/LD bus & Pmod JA..JD buses
    for (int i = 0; i < 8; ++i) {
        const float x_sw = 53.0f + static_cast<float>(i) * 8.5f;
        canvas.draw_trace_mm(74.0f + static_cast<float>(i) * 1.6f, 75.0f, x_sw, 93.0f, 0.30f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(x_sw, 112.0f, x_sw, 121.0f, 0.32f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
    }
    for (int i = 0; i < 6; ++i) {
        const float off = static_cast<float>(i) * 1.8f;
        canvas.draw_trace_mm(71.0f, 71.0f + off, 17.0f + off * 2.0f, 99.0f, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_trace_mm(71.0f, 61.0f + off, 17.0f, 72.0f + off * 1.3f, 0.28f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
    }

    // Via stitch grid around Zynq, DDR3, and board perimeter
    for (int i = 0; i < 16; ++i) {
        const float vx = 55.0f + static_cast<float>(i % 4) * 16.0f;
        const float vz = 40.0f + static_cast<float>(i / 4) * 16.0f;
        canvas.draw_disk_mm(vx, vz, 0.42f, kCuR, kCuG, kCuB, kCuRough, kCuMetal, kCuHeightUm);
        canvas.draw_disk_mm(vx, vz, 0.18f, 6u, 32u, 22u, 150u, 0u, 0.0f);
    }

    // 3. Exposed gold/ENIG pads for mounting holes, LEDs, switches, and Pmod pins
    constexpr uint8_t kAuR = 216u, kAuG = 178u, kAuB = 76u;
    for (const auto& part : kBoardParts) {
        const float x_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float z_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        if (part.kind == PartKind::MountingHole) {
            canvas.draw_disk_mm(x_tl, z_tl, 2.9f, 206u, 208u, 212u, 58u, 235u, 38.0f);
            canvas.draw_disk_mm(x_tl, z_tl, 1.6f, 20u, 24u, 22u, 180u, 0u, 0.0f);
        } else if (part.kind == PartKind::LedSmd && part.center_mm.y < kBoardThicknessMm + 2.0f) {
            canvas.fill_rect_mm(x_tl - 1.6f, z_tl - 0.65f, x_tl - 0.8f, z_tl + 0.65f, kAuR, kAuG, kAuB, 56u, 230u, 38.0f);
            canvas.fill_rect_mm(x_tl + 0.8f, z_tl - 0.65f, x_tl + 1.6f, z_tl + 0.65f, kAuR, kAuG, kAuB, 56u, 230u, 38.0f);
        } else if (part.kind == PartKind::PmodHeader2x6) {
            const float rad = part.yaw_deg * kDegToRad;
            const float c = std::cos(rad);
            const float sn = std::sin(rad);
            for (int row = 0; row < 2; ++row) {
                const float lz = (row == 0) ? -1.27f : 1.27f;
                for (int col = 0; col < 6; ++col) {
                    const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                    const float px_tl = x_tl + lx * c + lz * sn;
                    const float pz_tl = z_tl - lx * sn + lz * c;
                    canvas.draw_disk_mm(px_tl, pz_tl, 0.85f, kAuR, kAuG, kAuB, 58u, 228u, 38.0f);
                }
            }
        }
    }

    // 4. White Silkscreen outlines + 5x7 typography
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.center_mm.y > kBoardThicknessMm + 10.0f) {
            continue;
        }
        const float x_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float z_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        const float w = (part.yaw_deg == 90.0f) ? part.size_mm.z : part.size_mm.x;
        const float d = (part.yaw_deg == 90.0f) ? part.size_mm.x : part.size_mm.z;
        canvas.stroke_rect_mm(x_tl, z_tl, w + 0.6f, d + 0.6f, 0.22f, 238u, 240u, 236u, 198u, 0u, 42.0f);
    }

    // Iconic ZedBoard Rev D silkscreen labels
    canvas.draw_text_mm(80.0f, 82.0f, "ZedBoard", 3.4f);
    canvas.draw_text_mm(80.0f, 86.5f, "www.zedboard.org", 1.8f);
    canvas.draw_text_mm(32.0f, 41.0f, "DIGILENT", 2.2f);
    canvas.draw_text_mm(32.0f, 45.0f, "AVNET", 2.2f);
    canvas.draw_text_mm(80.0f, 51.0f, "ZYNQ", 2.0f);

    for (int i = 0; i < 8; ++i) {
        const float x_tl = 53.0f + static_cast<float>(i) * 8.5f;
        const char digit = static_cast<char>('0' + (7 - i));
        const std::array<char, 3> sw_lbl{'S', 'W', digit};
        const std::array<char, 3> ld_lbl{'L', 'D', digit};
        canvas.draw_text_mm(x_tl, 130.5f, std::string_view(sw_lbl.data(), 3u), 1.9f);
        canvas.draw_text_mm(x_tl, 108.5f, std::string_view(ld_lbl.data(), 3u), 1.8f);
    }

    canvas.draw_text_mm(66.0f, 92.5f, "DISP1", 2.0f);
    canvas.draw_text_mm(41.0f, 118.5f, "JA1", 2.0f);
    canvas.draw_text_mm(23.0f, 118.5f, "JB1", 2.0f);
    canvas.draw_text_mm(17.0f, 99.0f, "JC1", 2.0f);
    canvas.draw_text_mm(17.0f, 76.0f, "JD1", 2.0f);
    canvas.draw_text_mm(17.0f, 54.0f, "JE1", 2.0f);
    canvas.draw_text_mm(140.0f, 36.0f, "XADC", 2.0f);
    canvas.draw_text_mm(134.0f, 66.0f, "FMC-LPC", 2.0f);
    canvas.draw_text_mm(14.0f, 29.0f, "POWER", 1.8f);
    canvas.draw_text_mm(48.0f, 107.0f, "DONE", 1.8f);
    canvas.draw_text_mm(140.0f, 103.5f, "BTNU", 1.6f);
    canvas.draw_text_mm(140.0f, 130.5f, "BTND", 1.6f);

    // 5. Contact Ambient Occlusion around every non-PCB PartSpec footprint (stored in albedo_ao alpha)
    constexpr float kAoMarginMm = 2.6f;
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.center_mm.y > kBoardThicknessMm + 10.0f) {
            continue;
        }
        const float cx_tl = part.center_mm.x + kBoardWidthMm * 0.5f;
        const float cz_tl = part.center_mm.z + kBoardDepthMm * 0.5f;
        const bool rot90 = std::abs(part.yaw_deg - 90.0f) < 1.0f || std::abs(part.yaw_deg + 90.0f) < 1.0f;
        const float hx = (rot90 ? part.size_mm.z : part.size_mm.x) * 0.5f;
        const float hz = (rot90 ? part.size_mm.x : part.size_mm.z) * 0.5f;

        const int min_px = std::max(0, static_cast<int>(std::floor(canvas.mm_to_px_x(cx_tl - hx - kAoMarginMm))));
        const int max_px = std::min(static_cast<int>(s) - 1, static_cast<int>(std::ceil(canvas.mm_to_px_x(cx_tl + hx + kAoMarginMm))));
        const int min_py = std::max(0, static_cast<int>(std::floor(canvas.mm_to_px_y(cz_tl - hz - kAoMarginMm))));
        const int max_py = std::min(static_cast<int>(s) - 1, static_cast<int>(std::ceil(canvas.mm_to_px_y(cz_tl + hz + kAoMarginMm))));

        const float scale_x = kBoardWidthMm / static_cast<float>(s);
        const float scale_z = kBoardDepthMm / static_cast<float>(s);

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
                const float ao = 0.34f + 0.66f * smooth;
                const uint8_t ao_u8 = static_cast<uint8_t>(std::clamp(std::round(ao * 255.0f), 0.0f, 255.0f));
                const std::size_t idx = (static_cast<std::size_t>(py) * s + static_cast<std::size_t>(px)) * 4u;
                canvas.albedo_ao[idx + 3u] = std::min(canvas.albedo_ao[idx + 3u], ao_u8);
            }
        }
    }

    // 6. Derive normal map (B, A) from 35 um height field via central differences
    const float dx_um = (kBoardWidthMm * 1000.0f) / static_cast<float>(s);
    const float dz_um = (kBoardDepthMm * 1000.0f) / static_cast<float>(s);
    constexpr float kBumpGain = 3.2f;

    for (uint32_t py = 0u; py < s; ++py) {
        const uint32_t pym = (py > 0u) ? (py - 1u) : 0u;
        const uint32_t pyp = (py + 1u < s) ? (py + 1u) : (s - 1u);
        for (uint32_t px = 0u; px < s; ++px) {
            const uint32_t pxm = (px > 0u) ? (px - 1u) : 0u;
            const uint32_t pxp = (px + 1u < s) ? (px + 1u) : (s - 1u);

            const float hl = canvas.height_um[static_cast<std::size_t>(py) * s + pxm];
            const float hr = canvas.height_um[static_cast<std::size_t>(py) * s + pxp];
            const float hu = canvas.height_um[static_cast<std::size_t>(pym) * s + px];
            const float hd = canvas.height_um[static_cast<std::size_t>(pyp) * s + px];

            const float dh_dx = ((hr - hl) / (2.0f * dx_um)) * kBumpGain;
            const float dh_dz = ((hd - hu) / (2.0f * dz_um)) * kBumpGain;
            const Vec3 n = normalized({-dh_dx, 1.0f, -dh_dz});

            const std::size_t idx = (static_cast<std::size_t>(py) * s + px) * 4u;
            canvas.mat_norm[idx + 2u] = static_cast<uint8_t>(std::clamp(std::round((n.x * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
            canvas.mat_norm[idx + 3u] = static_cast<uint8_t>(std::clamp(std::round((n.z * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
        }
    }

    return PcbTextureSet{
        s,
        s,
        std::move(canvas.albedo_ao),
        std::move(canvas.mat_norm),
    };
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
    return base_dir / ("zedboard_pcb_" + std::to_string(s) + ".vzp");
}

namespace detail {

inline bool verify_safe_cache_parent(const std::filesystem::path& parent, bool create_missing) {
    if (parent.empty() || !parent.is_absolute()) {
        return false;
    }
    const uid_t self_uid = ::geteuid();
    struct stat st{};
    if (::lstat(parent.c_str(), &st) == 0) {
        return S_ISDIR(st.st_mode) && st.st_uid == self_uid;
    }
    if (!create_missing || errno != ENOENT) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    if (ec) {
        return false;
    }
    if (::lstat(parent.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != self_uid) {
        return false;
    }
    std::filesystem::permissions(
        parent,
        std::filesystem::perms::owner_all,
        std::filesystem::perm_options::replace,
        ec);
    return !ec;
}

inline bool verify_safe_cache_file(const std::filesystem::path& path, bool must_exist) {
    if (path.empty() || !path.is_absolute()) {
        return false;
    }
    const uid_t self_uid = ::geteuid();
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) {
        return S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode) && st.st_uid == self_uid;
    }
    return !must_exist && errno == ENOENT;
}

struct PcbCacheHeader {
    uint64_t magic{0x565A504342303031ULL};
    uint32_t version{1u};
    uint32_t size{0u};
    uint64_t layout_hash{0u};
    uint64_t payload_hash{0u};
    uint64_t byte_len{0u};
};

} // namespace detail

inline bool save_pcb_cache(const PcbTextureSet& tex, const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute()) {
        return false;
    }
    const std::size_t expected_bytes = static_cast<std::size_t>(tex.width) * tex.height * 4u;
    if (tex.width == 0u || tex.width != tex.height ||
        tex.albedo_ao_rgba.size() != expected_bytes ||
        tex.material_normal_rgba.size() != expected_bytes) {
        return false;
    }

    if (path.has_parent_path() && !detail::verify_safe_cache_parent(path.parent_path(), true)) {
        return false;
    }
    if (!detail::verify_safe_cache_file(path, false)) {
        return false;
    }

    detail::PcbCacheHeader hdr{};
    hdr.size = tex.width;
    hdr.layout_hash = board_layout_hash();
    hdr.payload_hash = tex.hash();
    hdr.byte_len = static_cast<uint64_t>(expected_bytes);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
    out.write(reinterpret_cast<const char*>(tex.albedo_ao_rgba.data()), static_cast<std::streamsize>(expected_bytes));
    out.write(reinterpret_cast<const char*>(tex.material_normal_rgba.data()), static_cast<std::streamsize>(expected_bytes));
    out.flush();
    if (!out.good()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::permissions(
        path,
        std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::replace,
        ec);
    return !ec;
}

inline std::optional<PcbTextureSet> load_pcb_cache(const std::filesystem::path& path, uint32_t expected_size) {
    if (path.empty() || !path.is_absolute()) {
        return std::nullopt;
    }
    if (path.has_parent_path() && !detail::verify_safe_cache_parent(path.parent_path(), false)) {
        return std::nullopt;
    }
    if (!detail::verify_safe_cache_file(path, true)) {
        return std::nullopt;
    }

    const uint32_t s = detail::normalize_tex_size(expected_size);
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return std::nullopt;
    }
    detail::PcbCacheHeader hdr{};
    in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
    if (!in.good()) {
        return std::nullopt;
    }
    const std::size_t expected_bytes = static_cast<std::size_t>(s) * s * 4u;
    if (hdr.magic != 0x565A504342303031ULL ||
        hdr.version != 1u ||
        hdr.size != s ||
        hdr.layout_hash != board_layout_hash() ||
        hdr.byte_len != static_cast<uint64_t>(expected_bytes)) {
        return std::nullopt;
    }

    PcbTextureSet tex;
    tex.width = s;
    tex.height = s;
    tex.albedo_ao_rgba.resize(expected_bytes);
    tex.material_normal_rgba.resize(expected_bytes);
    in.read(reinterpret_cast<char*>(tex.albedo_ao_rgba.data()), static_cast<std::streamsize>(expected_bytes));
    in.read(reinterpret_cast<char*>(tex.material_normal_rgba.data()), static_cast<std::streamsize>(expected_bytes));
    if (!in.good()) {
        return std::nullopt;
    }
    if (tex.hash() != hdr.payload_hash) {
        return std::nullopt;
    }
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
