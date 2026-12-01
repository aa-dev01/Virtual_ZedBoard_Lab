#pragma once
// Header-only RGB444 (u16 0x0RGB) VGA test patterns shared by tests/vga and the
// bench3d demo mode. No dependencies beyond <cstdint>.

#include <cstddef>
#include <cstdint>

namespace vzlab::bench::vga {

inline constexpr uint16_t kColorbars8[8] = {0xFFFu, 0xFF0u, 0x0FFu, 0x0F0u, 0xF0Fu, 0xF00u, 0x00Fu, 0x000u};

// Eight full-height vertical bars: white, yellow, cyan, green, magenta, red, blue, black.
inline constexpr uint16_t colorbars8_pixel(uint32_t x, uint32_t w) noexcept {
    return w == 0u ? 0u : kColorbars8[(static_cast<uint64_t>(x) * 8u / w) & 7u];
}

inline void fill_colorbars8(uint32_t w, uint32_t h, uint16_t* px) noexcept {
    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            px[static_cast<std::size_t>(y) * w + x] = colorbars8_pixel(x, w);
        }
    }
}

// 1-px white border (catches cropping).
inline void overlay_border(uint32_t w, uint32_t h, uint16_t* px) noexcept {
    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            if (x == 0u || y == 0u || x + 1u == w || y + 1u == h) {
                px[static_cast<std::size_t>(y) * w + x] = 0xFFFu;
            }
        }
    }
}

// 1-px checkerboard over the bottom eighth, inside the border (catches smearing).
inline void overlay_checker_bottom(uint32_t w, uint32_t h, uint16_t* px) noexcept {
    for (uint32_t y = h - h / 8u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            if (x == 0u || y == 0u || x + 1u == w || y + 1u == h) continue;
            px[static_cast<std::size_t>(y) * w + x] = ((x ^ y) & 1u) != 0u ? 0xFFFu : 0x000u;
        }
    }
}

// The tests/vga/fixtures/vga_bars_core.v pattern for one active pixel.
inline constexpr uint16_t vga_bars_pixel(uint32_t x, uint32_t y, uint32_t w, uint32_t h) noexcept {
    if (x == 0u || y == 0u || x + 1u == w || y + 1u == h) return 0xFFFu;
    if (y >= h - h / 8u) return ((x ^ y) & 1u) != 0u ? 0xFFFu : 0x000u;
    return colorbars8_pixel(x, w);
}

// fill_colorbars8 + overlay_border + overlay_checker_bottom.
inline void fill_vga_bars(uint32_t w, uint32_t h, uint16_t* px) noexcept {
    fill_colorbars8(w, h, px);
    overlay_checker_bottom(w, h, px);
    overlay_border(w, h, px);
}

// SMPTE-style colour bars (75% amplitude, RGB444):
//  top 2/3: seven bars BBB BB0 0BB 0B0 B0B B00 00B
//  next 1/12: reverse castellations 00B 111 B0B 111 0BB 111 BBB
//  bottom: -I, white, +Q, black across 5/7 width, then PLUGE 000 111 222 111.
inline constexpr uint16_t kSmpteTop[7] = {0xBBBu, 0xBB0u, 0x0BBu, 0x0B0u, 0xB0Bu, 0xB00u, 0x00Bu};
inline constexpr uint16_t kSmpteMid[7] = {0x00Bu, 0x111u, 0xB0Bu, 0x111u, 0x0BBu, 0x111u, 0xBBBu};
inline constexpr uint16_t kSmpteLow[4] = {0x024u, 0xFFFu, 0x306u, 0x111u};
inline constexpr uint16_t kSmptePluge[4] = {0x000u, 0x111u, 0x222u, 0x111u};

inline constexpr uint32_t smpte_top_end(uint32_t h) noexcept { return h * 2u / 3u; }
inline constexpr uint32_t smpte_mid_end(uint32_t h) noexcept { return smpte_top_end(h) + h / 12u; }

inline constexpr uint16_t smpte_pixel(uint32_t x, uint32_t y, uint32_t w, uint32_t h) noexcept {
    if (w == 0u || h == 0u) return 0u;
    const auto bar = static_cast<uint32_t>(static_cast<uint64_t>(x) * 7u / w);
    if (y < smpte_top_end(h)) return kSmpteTop[bar];
    if (y < smpte_mid_end(h)) return kSmpteMid[bar];
    const uint64_t split = static_cast<uint64_t>(w) * 5u / 7u; // first five bar widths
    if (x < split) return kSmpteLow[static_cast<uint64_t>(x) * 4u / split];
    const uint64_t rest = w - split;
    return kSmptePluge[(static_cast<uint64_t>(x) - split) * 4u / rest];
}

inline void fill_smpte(uint32_t w, uint32_t h, uint16_t* px) noexcept {
    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            px[static_cast<std::size_t>(y) * w + x] = smpte_pixel(x, y, w, h);
        }
    }
}

} // namespace vzlab::bench::vga
