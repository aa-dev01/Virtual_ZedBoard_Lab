#pragma once

// Hardware Deck faceplate geometry (SDL/ImGui-free so it can be unit tested headlessly).
//
// Left to right:
//   1. Row headers -- "LEDs" and "Switches", each with its bus value in hex (and decimal) directly
//      beside the row it describes, then the PIN / PORT legend.
//   2. Switch / LED bank -- eight columns, bit 7 on the left with a nibble gap, four rows:
//        LD (22 pt lamps) . bit number (16 pt) . SW (20 x 40 pt slide switches) . PIN / PORT (16 pt)
//   3. D-pad -- one plus-shaped plate (108 x 36 U 36 x 108) with a round BTNC.
//   4. JA | JB | JC | JD cards: port name, attached module and a live 6 x 2 header pictogram.
//
// compute_deck_zones() never scrolls. It degrades in a fixed order (decimal -> tight gaps -> hex ->
// 2 x 2 Pmod rack -> Pmod overflow trigger -> row headers) until every zone fits, else returns
// !valid. Switches, LEDs and the D-pad survive every supported workbench layout. Decks shorter
// than kTallRowsMinH fall back to a compact row stack.

#include "bench/3d/workbench_layout.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace vzlab::bench::d3d {

// The deck's one SW / LD readout format, identical in Bench, Scope and Video:
//   hex "0xA5" . binary "1010 0101" (nibble-grouped with a space, never '_') . decimal "165".
// An X / Z bit replaces its binary digit and its hex nibble (X wins over Z); the decimal becomes
// "?" when any bit is unknown.
struct DeckBusReadout {
    char hex[8]{};
    char bin[12]{};
    char dec[8]{};
};

inline DeckBusReadout format_deck_bus_readout(uint8_t val, uint8_t x_mask, uint8_t z_mask) noexcept {
    DeckBusReadout out{};
    std::size_t k = 0u;
    for (int bit = 7; bit >= 0; --bit) {
        if (bit == 3) {
            out.bin[k++] = ' ';
        }
        const unsigned m = 1u << static_cast<unsigned>(bit);
        out.bin[k++] = (x_mask & m) != 0u ? 'X' : ((z_mask & m) != 0u ? 'Z' : ((val & m) != 0u ? '1' : '0'));
    }
    out.bin[k] = '\0';
    static constexpr char kHex[] = "0123456789ABCDEF";
    out.hex[0] = '0';
    out.hex[1] = 'x';
    for (int nib = 1; nib >= 0; --nib) {
        const unsigned shift = static_cast<unsigned>(nib) * 4u;
        const unsigned mask = 0xFu << shift;
        char c = kHex[(static_cast<unsigned>(val) >> shift) & 0xFu];
        if ((x_mask & mask) != 0u) {
            c = 'X';
        } else if ((z_mask & mask) != 0u) {
            c = 'Z';
        }
        out.hex[static_cast<std::size_t>(3 - nib)] = c;
    }
    out.hex[4] = '\0';
    if ((x_mask | z_mask) != 0u) {
        out.dec[0] = '?';
        out.dec[1] = '\0';
    } else {
        unsigned v = val;
        char tmp[4]{};
        std::size_t n = 0u;
        do {
            tmp[n++] = static_cast<char>('0' + v % 10u);
            v /= 10u;
        } while (v != 0u && n < sizeof(tmp));
        for (std::size_t i = 0u; i < n; ++i) {
            out.dec[i] = tmp[n - 1u - i];
        }
        out.dec[n] = '\0';
    }
    return out;
}

namespace detail_deck {

// Logical-pt design constants.
struct RowSizes {
    float ld{22.0f};
    float ruler{16.0f};
    float sw{40.0f};
    float pin{16.0f};
    float switch_w{20.0f};
    float lamp_r{8.0f};
    constexpr float bare() const noexcept { return ld + ruler + sw + pin; }
};
inline constexpr RowSizes kTallRows{};                                         // 94 pt + gaps
inline constexpr RowSizes kShortRows{16.0f, 14.0f, 28.0f, 14.0f, 14.0f, 5.0f}; // 72 pt + gaps
inline constexpr float kRowGap = 6.0f;    // preferred; short decks tighten it towards kRowGapMin
inline constexpr float kRowGapMin = 2.0f;
inline constexpr float kPadYPref = 16.0f;
inline constexpr float kPadYMin = 4.0f;
inline constexpr float kTallRowsMinH = kTallRows.bare() + 3.0f * 3.0f + kPadYMin * 2.0f; // 111

inline constexpr float kPadXWide = 20.0f;
inline constexpr float kPadXTight = 12.0f;
inline constexpr float kHeaderFullW = 104.0f; // "0xA5" @20 mono, "165" @13 mono, 16 pt gutter
inline constexpr float kHeaderHexW = 72.0f;   // "Switches" @13 / "0xA5" @20
inline constexpr float kHeaderNameW = 40.0f;  // "LD" / "SW" / "PORT"
inline constexpr float kColMin = 28.0f;
inline constexpr float kColMinCompact = 22.0f;
inline constexpr float kColPref = 46.0f;
inline constexpr float kNibbleMin = 8.0f;
inline constexpr float kNibbleMinCompact = 6.0f;
inline constexpr float kNibblePref = 18.0f;

// D-pad plate.
inline constexpr float kDpadLobe = 36.0f;
inline constexpr float kDpadLobeMin = 28.0f;
inline constexpr float kDpadCenterFrac = 0.78f; // BTNC diameter / lobe

// Pmod cards (single row).
inline constexpr float kPinPitchMin = 7.0f;
inline constexpr float kPinPitchPref = 13.0f;
inline constexpr float kHousingPad = 3.0f;
inline constexpr float kBayPad = 8.0f;
inline constexpr float kBayGapMin = 6.0f;
inline constexpr float kBayGapPref = 10.0f;
inline constexpr float kBayLabelH = 18.0f;
inline constexpr float kBayInnerGap = 6.0f;

// Compact 2 x 2 Pmod rack: JA JB / JC JD, each bay = name (+ occupant) over the header.
inline constexpr float kGridPitch = 8.0f;
inline constexpr float kGridBayW = 72.0f;
inline constexpr float kGridGapX = 8.0f;
inline constexpr float kGridGapY = 4.0f;
inline constexpr float kGridLabelH = 14.0f;
inline constexpr float kGridInnerGap = 2.0f;

// Overflow trigger: one control (2 x 2 bay pips + chevron) that opens the JA..JD menu.
inline constexpr float kOverflowW = 40.0f;

inline constexpr float kZoneGapMax = 80.0f;

} // namespace detail_deck

// What the row headers carry, in drop order.
enum class DeckReadout : int {
    Hidden = 0, // short row names only
    Hex = 1,    // decimal dropped
    HexDec = 2, // the full format
};

// Pmod rack arrangements, in drop order. Switches, LEDs and the D-pad survive every tier.
enum class DeckRack : int {
    Overflow = 0,  // < ~500 pt: one compact trigger opens a JA..JD attach / detach menu
    Grid = 1,      // 2 x 2 bays (JA JB / JC JD)
    Row = 2,       // JA | JB | JC | JD cards
};

// D-pad hit-target directions (match the button bit order).
inline constexpr int kDpadCenter = 0;

struct DeckZoneRects {
    // Zone rects in deck-local pixels (origin = deck top-left).
    Rect bits{};       // switch / LED bank incl. the row header column
    Rect dpad{};       // the plus-shaped plate's bounding square
    Rect pmod_rack{};  // Row / Grid: all four bays. Overflow: the trigger control.

    // Bank rows (full bank width, deck-local pixels).
    Rect row_ld{};
    Rect row_ruler{};
    Rect row_sw{};
    Rect row_pin{};

    // Zone 1 internals (pixels).
    float row_gap{0.0f};
    float bit_legend_w{0.0f}; // row header column; 0 when dropped (narrowest tier)
    float bit_col_w{0.0f};
    float nibble_gap{0.0f};
    float switch_w{0.0f};
    float lamp_r{0.0f};
    DeckReadout readout{DeckReadout::Hidden};

    // Zone 3 internals (pixels).
    float dpad_lobe{0.0f};
    float dpad_center_d{0.0f};

    // Zone 4 internals (pixels).
    DeckRack rack{DeckRack::Row};
    float rack_gap{0.0f};  // horizontal gap between bays
    float rack_gap_y{0.0f}; // Grid only: gap between the two bay rows
    float pin_pitch{0.0f};
    float housing_pad{0.0f};
    float bay_label_h{0.0f};
    float bay_inner_gap{0.0f};
    float bay_pad{0.0f}; // Row only: padding inside the card

    float pad_x{0.0f};
    float pad_y{0.0f};
    bool valid{false};

    bool readout_visible() const noexcept { return readout != DeckReadout::Hidden; }
    bool readout_decimal() const noexcept { return readout == DeckReadout::HexDec; }
    bool legend_visible() const noexcept { return bit_legend_w > 0.0f; }
    bool rack_bays_visible() const noexcept { return rack != DeckRack::Overflow; }

    // Bit column i (0 = leftmost = bit 7) spanning the bank height, deck-local pixels.
    Rect bit_column(int i) const noexcept {
        const int c = std::clamp(i, 0, 7);
        const float x = bits.x + bit_legend_w + static_cast<float>(c) * bit_col_w + (c >= 4 ? nibble_gap : 0.0f);
        return {x, bits.y, bit_col_w, bits.h};
    }

    // Visible D-pad shapes. dir: 0 = centre (BTNC), 1 = down, 2 = left, 3 = right, 4 = up
    // (matches the button bit order). The centre rect is the round disc's bounding square.
    Rect dpad_key(int dir) const noexcept {
        if (dir == kDpadCenter) {
            const float d = dpad_center_d;
            return {dpad.x + (dpad.w - d) * 0.5f, dpad.y + (dpad.h - d) * 0.5f, d, d};
        }
        return dpad_hit(dir);
    }

    // Interactive D-pad hit cells: five square cells that tile the plus shape exactly (BTNC owns
    // the whole centre cell, so there is no dead strip between the disc and the lobes). Built
    // from shared edge coordinates so neighbouring cells meet bit-exactly at any DPI.
    Rect dpad_hit(int dir) const noexcept {
        const float l = dpad_lobe;
        const float x0 = dpad.x;
        const float x1 = dpad.x + l;
        const float x2 = dpad.x + 2.0f * l;
        const float x3 = dpad.x + 3.0f * l;
        const float y0 = dpad.y;
        const float y1 = dpad.y + l;
        const float y2 = dpad.y + 2.0f * l;
        const float y3 = dpad.y + 3.0f * l;
        switch (dir) {
        case 4: return {x1, y0, x2 - x1, y1 - y0};
        case 1: return {x1, y2, x2 - x1, y3 - y2};
        case 2: return {x0, y1, x1 - x0, y2 - y1};
        case 3: return {x2, y1, x3 - x2, y2 - y1};
        default: return {x1, y1, x2 - x1, y2 - y1};
        }
    }

    // Pmod bay b (0 = JA .. 3 = JD) in deck-local pixels. Row: one row of four. Grid: JA JB on
    // top, JC JD below. Overflow: every bay maps onto the trigger control.
    Rect rack_bay(int b) const noexcept {
        const int idx = std::clamp(b, 0, 3);
        switch (rack) {
        case DeckRack::Row: {
            const float bw = (pmod_rack.w - rack_gap * 3.0f) / 4.0f;
            return {pmod_rack.x + static_cast<float>(idx) * (bw + rack_gap), pmod_rack.y, bw, pmod_rack.h};
        }
        case DeckRack::Grid: {
            const float bw = (pmod_rack.w - rack_gap) * 0.5f;
            const float bh = (pmod_rack.h - rack_gap_y) * 0.5f;
            const float col = static_cast<float>(idx % 2);
            const float row = static_cast<float>(idx / 2);
            return {pmod_rack.x + col * (bw + rack_gap), pmod_rack.y + row * (bh + rack_gap_y), bw, bh};
        }
        case DeckRack::Overflow: break;
        }
        return pmod_rack;
    }

    // 6 x 2 header housing inside bay b (deck-local pixels); empty for the Overflow trigger.
    Rect bay_header(int b) const noexcept {
        if (rack == DeckRack::Overflow) {
            return {};
        }
        const Rect bay = rack_bay(b);
        const float hw = pin_pitch * 6.0f + housing_pad * 2.0f;
        const float hh = pin_pitch * 2.0f + housing_pad * 2.0f;
        return {bay.x + (bay.w - hw) * 0.5f, bay.y + bay_pad + bay_label_h + bay_inner_gap, hw, hh};
    }
};

inline DeckZoneRects compute_deck_zones(float deck_w, float deck_h, float ui_scale) noexcept {
    using namespace detail_deck;
    DeckZoneRects z{};
    const float s = (std::isfinite(ui_scale) && ui_scale > 0.0f) ? std::clamp(ui_scale, 0.5f, 4.0f) : 1.0f;
    const float W = (std::isfinite(deck_w) ? std::max(0.0f, deck_w) : 0.0f) / s;
    const float H = (std::isfinite(deck_h) ? std::max(0.0f, deck_h) : 0.0f) / s;

    const bool tall = H >= kTallRowsMinH;
    const RowSizes rows = tall ? kTallRows : kShortRows;
    const float lobe_pref = tall ? std::clamp(std::floor((H - kPadYMin) / 3.0f), kDpadLobeMin, kDpadLobe) : kDpadLobeMin;
    // Row gap: 6 pt when there is room, tightening to 2 pt on short (compact / cramped) decks.
    const float row_gap = std::clamp(std::floor((H - kPadYMin * 2.0f - rows.bare()) / 3.0f), kRowGapMin, kRowGap);
    const float rows_h = rows.bare() + row_gap * 3.0f;
    const float pad_y = std::min(kPadYPref, std::floor((H - rows_h) * 0.5f));
    if (pad_y < kPadYMin || H < kDpadLobeMin * 3.0f || W < 240.0f) {
        return z;
    }
    const float rows_y = std::floor((H - rows_h) * 0.5f);
    // Card height decides how tall the header pictogram may get on compact decks.
    const float pitch_cap = std::floor((H - 2.0f * kPadYMin - kBayPad * 2.0f - kBayLabelH - kBayInnerGap - kHousingPad * 2.0f) * 0.5f);
    const float pitch_pref = std::clamp(pitch_cap, kPinPitchMin, kPinPitchPref);

    auto bay_w = [](float pitch) noexcept { return pitch * 6.0f + kHousingPad * 2.0f + kBayPad * 2.0f; };
    auto rack_min_of = [&](DeckRack r) noexcept {
        switch (r) {
        case DeckRack::Row: return bay_w(kPinPitchMin) * 4.0f + kBayGapMin * 3.0f;
        case DeckRack::Grid: return kGridBayW * 2.0f + kGridGapX;
        case DeckRack::Overflow: break;
        }
        return kOverflowW;
    };
    const float row_rack_pref = bay_w(pitch_pref) * 4.0f + kBayGapPref * 3.0f;

    struct Plan {
        DeckReadout readout{DeckReadout::HexDec};
        DeckRack rack{DeckRack::Row};
        float pad_x{kPadXWide};
        float zone_gap{28.0f}; // bank -> D-pad -> rack
        float header_w{kHeaderFullW};
        float col_min{kColMin};
        float nibble_min{kNibbleMin};
        // The overflow tiers are short of width, so they take the small D-pad on every deck height.
        constexpr bool small_dpad() const noexcept { return rack == DeckRack::Overflow; }
    };
    auto lobe_of = [&](const Plan& p) noexcept { return p.small_dpad() ? kDpadLobeMin : lobe_pref; };
    static constexpr std::array<Plan, 7> kPlans{{
        {DeckReadout::HexDec, DeckRack::Row, kPadXWide, 28.0f, kHeaderFullW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Row, kPadXWide, 24.0f, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Row, kPadXTight, 16.0f, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Grid, kPadXTight, 16.0f, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Grid, 10.0f, 12.0f, kHeaderNameW, kColMin, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow, 8.0f, 8.0f, kHeaderNameW, kColMinCompact, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow, 4.0f, 4.0f, 0.0f, kColMinCompact - 2.0f, kNibbleMinCompact},
    }};

    auto bank_min_of = [](const Plan& p) noexcept { return p.header_w + p.col_min * 8.0f + p.nibble_min; };
    auto need_of = [&](const Plan& p) noexcept {
        // pad | bank | gap | dpad | gap | rack | pad
        return p.pad_x * 2.0f + bank_min_of(p) + p.zone_gap * 2.0f + lobe_of(p) * 3.0f + rack_min_of(p.rack);
    };

    const Plan* chosen = nullptr;
    float need_min = 0.0f;
    for (const Plan& p : kPlans) {
        const float need = need_of(p);
        if (need <= W + 0.01f) {
            chosen = &p;
            need_min = need;
            break;
        }
    }
    if (chosen == nullptr) {
        return z;
    }

    const float lobe = lobe_of(*chosen);
    const float plate = lobe * 3.0f;

    // Grow towards preferred sizes: bank columns first, then the rack, then the zone gaps;
    // anything left over centres the whole faceplate cluster.
    const float bank_min = bank_min_of(*chosen);
    const float bank_pref = chosen->header_w + kColPref * 8.0f + kNibblePref;
    const float rack_min = rack_min_of(chosen->rack);
    const float rack_pref = chosen->rack == DeckRack::Row ? row_rack_pref : rack_min;
    float extra = W - need_min;
    const float bank_grow = std::min(extra, bank_pref - bank_min);
    extra -= bank_grow;
    const float rack_grow = std::min(extra, rack_pref - rack_min);
    extra -= rack_grow;
    const float gap_grow = std::max(0.0f, std::min(extra * 0.5f, kZoneGapMax - chosen->zone_gap));
    extra -= gap_grow * 2.0f;
    const float margin = std::max(0.0f, std::floor(extra * 0.5f));

    const float bank_t = (bank_pref - bank_min) > 0.0f ? bank_grow / (bank_pref - bank_min) : 0.0f;
    const float col_w = chosen->col_min + (kColPref - chosen->col_min) * bank_t;
    const float nibble = chosen->nibble_min + (kNibblePref - chosen->nibble_min) * bank_t;
    const float bank_w = chosen->header_w + col_w * 8.0f + nibble;
    const float rack_t = (rack_pref - rack_min) > 0.0f ? rack_grow / (rack_pref - rack_min) : 0.0f;
    const float rack_w = rack_min + rack_grow;
    const float zone_gap = chosen->zone_gap + gap_grow;

    const float pad_x = chosen->pad_x + margin;
    float x = pad_x;
    const float y = rows_y;
    z.bits = {x * s, y * s, bank_w * s, rows_h * s};
    float ry = y;
    z.row_ld = {x * s, ry * s, bank_w * s, rows.ld * s};
    ry += rows.ld + row_gap;
    z.row_ruler = {x * s, ry * s, bank_w * s, rows.ruler * s};
    ry += rows.ruler + row_gap;
    z.row_sw = {x * s, ry * s, bank_w * s, rows.sw * s};
    ry += rows.sw + row_gap;
    z.row_pin = {x * s, ry * s, bank_w * s, rows.pin * s};
    x += bank_w + zone_gap;
    z.readout = chosen->readout;
    z.switch_w = rows.switch_w * s;
    z.lamp_r = rows.lamp_r * s;

    const float plate_y = std::floor((H - plate) * 0.5f);
    z.dpad = {x * s, plate_y * s, plate * s, plate * s};
    z.dpad_lobe = lobe * s;
    z.dpad_center_d = std::round(lobe * kDpadCenterFrac) * s;
    x += plate + zone_gap;

    z.rack = chosen->rack;
    z.housing_pad = kHousingPad * s;
    switch (chosen->rack) {
    case DeckRack::Row: {
        const float pitch = std::floor(kPinPitchMin + (pitch_pref - kPinPitchMin) * rack_t);
        const float bay_gap = kBayGapMin + (kBayGapPref - kBayGapMin) * rack_t;
        const float rack_h = kBayPad * 2.0f + kBayLabelH + kBayInnerGap + pitch * 2.0f + kHousingPad * 2.0f;
        const float rack_y = std::floor((H - rack_h) * 0.5f);
        z.pmod_rack = {x * s, rack_y * s, rack_w * s, rack_h * s};
        z.rack_gap = bay_gap * s;
        z.pin_pitch = pitch * s;
        z.bay_label_h = kBayLabelH * s;
        z.bay_pad = kBayPad * s;
        z.bay_inner_gap = kBayInnerGap * s;
        break;
    }
    case DeckRack::Grid: {
        const float bay_h = kGridLabelH + kGridInnerGap + kGridPitch * 2.0f + kHousingPad * 2.0f;
        const float rack_h = bay_h * 2.0f + kGridGapY;
        const float rack_y = std::floor((H - rack_h) * 0.5f);
        z.pmod_rack = {x * s, rack_y * s, rack_w * s, rack_h * s};
        z.rack_gap = kGridGapX * s;
        z.rack_gap_y = kGridGapY * s;
        z.pin_pitch = kGridPitch * s;
        z.bay_label_h = kGridLabelH * s;
        z.bay_inner_gap = kGridInnerGap * s;
        break;
    }
    case DeckRack::Overflow:
        z.pmod_rack = {x * s, plate_y * s, kOverflowW * s, plate * s};
        break;
    }

    z.row_gap = row_gap * s;
    z.bit_legend_w = chosen->header_w * s;
    z.bit_col_w = col_w * s;
    z.nibble_gap = nibble * s;
    z.pad_x = pad_x * s;
    z.pad_y = pad_y * s;
    z.valid = true;
    return z;
}

// ---- Pmod header pin encoding (one visual channel per fact, grayscale-safe) ----
//   body  = electrical level: High = solid bright, Low = solid dim, Z = hollow outline, X = warn
//           with a punched centre; Idle = no visual data (attached-card tint or neutral).
//   rim   = transient activity (activity_q8 > 0), a separate fading ring outside the body.
//   fault = an injected fault: a distinct diagonal fault mark over the pin.
// The board's power state is applied upstream (apply_board_power clears has_pmod_visual).
enum class DeckPinBody : uint8_t { Idle = 0, Low, High, X, Z };

struct DeckPinStyle {
    DeckPinBody body{DeckPinBody::Idle};
    float rim{0.0f}; // 0..1 activity rim opacity
    bool fault{false};
};

inline DeckPinStyle deck_pmod_pin_style(const ipc::PmodPinVisual& pv, bool has_visual) noexcept {
    DeckPinStyle st{};
    if (!has_visual) {
        return st;
    }
    switch (pv.level) {
    case ipc::PmodPinLevel::kHigh: st.body = DeckPinBody::High; break;
    case ipc::PmodPinLevel::kX: st.body = DeckPinBody::X; break;
    case ipc::PmodPinLevel::kZ: st.body = DeckPinBody::Z; break;
    default: st.body = DeckPinBody::Low; break;
    }
    st.rim = static_cast<float>(pv.activity_q8) / 255.0f;
    st.fault = pv.fault != ipc::PmodPinFault::kNone;
    return st;
}

} // namespace vzlab::bench::d3d
