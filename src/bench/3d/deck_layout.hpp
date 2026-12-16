#pragma once

// Hardware Deck geometry (SDL/ImGui-free so it can be unit tested headlessly).
//
// The deck is the tactile strip under the 3D board. It is split into four horizontal zones,
// left to right:
//   1. Bit columns   -- LD7..LD0 lamps, live 1/0 digits, SW7..SW0 slide switches, [1]..[8]
//                       keycaps and M15..F22 silkscreen, with a nibble gap between bit 4 and 3.
//   2. Bus readouts  -- recessed SW / LD wells (full "0b.. · 0x.. · dec" or compact format).
//   3. D-pad         -- 5-way momentary/latching cross (U / L C R / D).
//   4. Pmod rack     -- JA | JB | JC | JD socket tiles (one row, or 2x2 on narrow decks).
//
// compute_deck_zones() never scrolls: it degrades (compact readout -> 2x2 rack -> tighter
// gaps -> hidden readout) until every visible zone fits inside deck_w x deck_h.

#include "bench/3d/workbench_layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace vzlab::bench::d3d {

// Deck widths (logical pt) at or above this show the long readout format.
inline constexpr float kDeckReadoutFullMinPt = 1360.0f;

struct DeckZoneRects {
    // Zone rects in deck-local pixels (origin = deck top-left).
    Rect bits{};
    Rect readouts{};
    Rect dpad{};
    Rect pmod_rack{};

    // Zone 1 internals (pixels).
    float bit_legend_w{0.0f};
    float bit_col_w{0.0f};
    float nibble_gap{0.0f};
    // Zone 3 internals (pixels).
    float dpad_key{0.0f};
    float dpad_gap{0.0f};
    // Zone 4 internals.
    int rack_cols{4};
    int rack_rows{1};
    float rack_gap{0.0f};

    float pad_x{0.0f};
    float pad_y{0.0f};
    bool readout_visible{false};
    bool readout_full{false};
    bool valid{false};

    // Bit column i (0 = leftmost = bit 7) in deck-local pixels.
    Rect bit_column(int i) const noexcept {
        const int c = std::clamp(i, 0, 7);
        const float x = bits.x + bit_legend_w + static_cast<float>(c) * bit_col_w + (c >= 4 ? nibble_gap : 0.0f);
        return {x, bits.y, bit_col_w, bits.h};
    }

    // Pmod bay b (0 = JA .. 3 = JD) in deck-local pixels.
    Rect rack_bay(int b) const noexcept {
        const int idx = std::clamp(b, 0, 3);
        const int cols = std::max(1, rack_cols);
        const int rows = std::max(1, rack_rows);
        const int col = idx % cols;
        const int row = idx / cols;
        const float bw = (pmod_rack.w - rack_gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        const float bh = (pmod_rack.h - rack_gap * static_cast<float>(rows - 1)) / static_cast<float>(rows);
        return {
            pmod_rack.x + static_cast<float>(col) * (bw + rack_gap),
            pmod_rack.y + static_cast<float>(row) * (bh + rack_gap),
            bw,
            bh,
        };
    }
};

namespace detail_deck {

// Logical-pt design constants.
inline constexpr float kPadX = 12.0f;
inline constexpr float kLegendW = 26.0f;
inline constexpr float kColMin = 30.0f;
inline constexpr float kColPref = 46.0f;
inline constexpr float kNibbleMin = 10.0f;
inline constexpr float kNibblePref = 18.0f;
inline constexpr float kReadoutFullW = 262.0f;
inline constexpr float kReadoutCompactW = 184.0f;
inline constexpr float kDpadGap = 3.0f;
inline constexpr float kRackGap = 6.0f;
inline constexpr float kBayMin4 = 62.0f;
inline constexpr float kBayPref4 = 104.0f;
inline constexpr float kBayMin2 = 78.0f;
inline constexpr float kBayPref2 = 112.0f;
inline constexpr float kZoneGapMax = 64.0f;

} // namespace detail_deck

inline DeckZoneRects compute_deck_zones(float deck_w, float deck_h, float ui_scale) noexcept {
    using namespace detail_deck;
    DeckZoneRects z{};
    const float s = (std::isfinite(ui_scale) && ui_scale > 0.0f) ? std::clamp(ui_scale, 0.5f, 4.0f) : 1.0f;
    const float W = (std::isfinite(deck_w) ? std::max(0.0f, deck_w) : 0.0f) / s;
    const float H = (std::isfinite(deck_h) ? std::max(0.0f, deck_h) : 0.0f) / s;

    const float pad_y = (H >= 118.0f) ? 8.0f : 6.0f;
    const float inner_h = H - pad_y * 2.0f;
    if (inner_h < 64.0f || W < 240.0f) {
        return z;
    }

    // D-pad cross sized from the available height.
    const float key = std::clamp(std::floor((inner_h - kDpadGap * 2.0f) / 3.0f), 20.0f, 30.0f);
    const float dpad_w = key * 3.0f + kDpadGap * 2.0f;

    const float bits_min = kLegendW + kColMin * 8.0f + kNibbleMin;
    const float bits_pref = kLegendW + kColPref * 8.0f + kNibblePref;

    struct Plan {
        bool readout{false};
        bool full{false};
        int rack_cols{4};
        float zone_gap{16.0f};
    };
    // Preference order: long readout (wide decks) -> compact readout -> 2x2 rack -> tight gaps
    // -> readout hidden (only on very narrow decks, e.g. the Video split at small windows).
    std::array<Plan, 12> plans{};
    std::size_t n_plans = 0u;
    const bool wide = W >= kDeckReadoutFullMinPt - 0.5f;
    for (const bool full : {true, false}) {
        if (full && !wide) {
            continue;
        }
        for (const int cols : {4, 2}) {
            for (const float gap : {16.0f, 12.0f}) {
                plans[n_plans++] = Plan{true, full, cols, gap};
            }
        }
    }
    for (const int cols : {4, 2}) {
        for (const float gap : {16.0f, 12.0f}) {
            if (n_plans < plans.size()) {
                plans[n_plans++] = Plan{false, false, cols, gap};
            }
        }
    }

    auto rack_min = [](int cols) noexcept {
        return cols == 4 ? (kBayMin4 * 4.0f + kRackGap * 3.0f) : (kBayMin2 * 2.0f + kRackGap);
    };
    auto rack_pref = [](int cols) noexcept {
        return cols == 4 ? (kBayPref4 * 4.0f + kRackGap * 3.0f) : (kBayPref2 * 2.0f + kRackGap);
    };

    const Plan* chosen = nullptr;
    float need_min = 0.0f;
    for (std::size_t i = 0u; i < n_plans; ++i) {
        const Plan& p = plans[i];
        const float readout_w = p.readout ? (p.full ? kReadoutFullW : kReadoutCompactW) : 0.0f;
        const int zones = p.readout ? 4 : 3;
        const float need = kPadX * 2.0f + bits_min + readout_w + dpad_w + rack_min(p.rack_cols) +
                           p.zone_gap * static_cast<float>(zones - 1);
        if (need <= W + 0.01f) {
            chosen = &p;
            need_min = need;
            break;
        }
    }
    if (chosen == nullptr) {
        return z;
    }

    // Grow towards preferred sizes: bit columns first, then the rack, then the zone gaps;
    // anything left over centres the whole cluster.
    float extra = W - need_min;
    const float bits_grow = std::min(extra, bits_pref - bits_min);
    extra -= bits_grow;
    const float rack_grow = std::min(extra, rack_pref(chosen->rack_cols) - rack_min(chosen->rack_cols));
    extra -= rack_grow;
    const int zones = chosen->readout ? 4 : 3;
    const float gap_grow = std::min(extra / static_cast<float>(zones - 1), kZoneGapMax - chosen->zone_gap);
    extra -= gap_grow * static_cast<float>(zones - 1);
    const float margin = std::max(0.0f, extra * 0.5f);

    const float bits_t = (bits_pref - bits_min) > 0.0f ? bits_grow / (bits_pref - bits_min) : 0.0f;
    const float col_w = kColMin + (kColPref - kColMin) * bits_t;
    const float nibble = kNibbleMin + (kNibblePref - kNibbleMin) * bits_t;
    const float bits_w = kLegendW + col_w * 8.0f + nibble;
    const float rack_w = rack_min(chosen->rack_cols) + rack_grow;
    const float readout_w = chosen->readout ? (chosen->full ? kReadoutFullW : kReadoutCompactW) : 0.0f;
    const float gap = chosen->zone_gap + gap_grow;

    float x = kPadX + margin;
    const float y = pad_y;
    z.bits = {x * s, y * s, bits_w * s, inner_h * s};
    x += bits_w + gap;
    if (chosen->readout) {
        z.readouts = {x * s, y * s, readout_w * s, inner_h * s};
        x += readout_w + gap;
    }
    z.dpad = {x * s, y * s, dpad_w * s, inner_h * s};
    x += dpad_w + gap;
    z.pmod_rack = {x * s, y * s, rack_w * s, inner_h * s};

    z.bit_legend_w = kLegendW * s;
    z.bit_col_w = col_w * s;
    z.nibble_gap = nibble * s;
    z.dpad_key = key * s;
    z.dpad_gap = kDpadGap * s;
    z.rack_cols = chosen->rack_cols;
    z.rack_rows = (chosen->rack_cols == 4) ? 1 : 2;
    z.rack_gap = kRackGap * s;
    z.pad_x = (kPadX + margin) * s;
    z.pad_y = pad_y * s;
    z.readout_visible = chosen->readout;
    z.readout_full = chosen->readout && chosen->full;
    z.valid = true;
    return z;
}

} // namespace vzlab::bench::d3d
