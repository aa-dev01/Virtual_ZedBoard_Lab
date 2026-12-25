#include "bench/3d/deck_layout.hpp"

#include <array>
#include <cmath>
#include <cstddef>

namespace vzlab::bench::d3d {

DeckBusReadout format_deck_bus_readout(uint8_t val, uint8_t x_mask, uint8_t z_mask) noexcept {
    DeckBusReadout out{};
    std::size_t k = 0u;
    for (int bit = 7; bit >= 0; --bit) {
        if (bit == 3) out.bin[k++] = ' ';
        const unsigned m = 1u << static_cast<unsigned>(bit);
        out.bin[k++] = (x_mask & m) ? 'X' : ((z_mask & m) ? 'Z' : ((val & m) ? '1' : '0'));
    }
    out.bin[k] = '\0';
    static constexpr char kHex[] = "0123456789ABCDEF";
    out.hex[0] = '0'; out.hex[1] = 'x';
    for (int nib = 1; nib >= 0; --nib) {
        const unsigned shift = static_cast<unsigned>(nib) * 4u, mask = 0xFu << shift;
        out.hex[static_cast<std::size_t>(3 - nib)] = (x_mask & mask) ? 'X' : ((z_mask & mask) ? 'Z' : kHex[(val >> shift) & 0xFu]);
    }
    out.hex[4] = '\0';
    if ((x_mask | z_mask) != 0u) {
        out.dec[0] = '?'; out.dec[1] = '\0';
    } else {
        unsigned v = val; char tmp[4]{}; std::size_t n = 0u;
        do { tmp[n++] = static_cast<char>('0' + v % 10u); v /= 10u; } while (v != 0u && n < sizeof(tmp));
        for (std::size_t i = 0u; i < n; ++i) out.dec[i] = tmp[n - 1u - i];
        out.dec[n] = '\0';
    }
    return out;
}

Rect DeckZoneRects::bit_column(int i) const noexcept {
    const int c = std::clamp(i, 0, 7);
    return {bits.x + bit_legend_w + static_cast<float>(c) * bit_col_w + (c >= 4 ? nibble_gap : 0.0f), bits.y, bit_col_w, bits.h};
}

Rect DeckZoneRects::dpad_key(int dir) const noexcept {
    if (dir == kDpadCenter) return {dpad.x + (dpad.w - dpad_center_d) * 0.5f, dpad.y + (dpad.h - dpad_center_d) * 0.5f, dpad_center_d, dpad_center_d};
    return dpad_hit(dir);
}

Rect DeckZoneRects::dpad_hit(int dir) const noexcept {
    const float l = dpad_lobe;
    const float x0 = dpad.x, x1 = dpad.x + l, x2 = dpad.x + 2.0f * l, x3 = dpad.x + 3.0f * l;
    const float y0 = dpad.y, y1 = dpad.y + l, y2 = dpad.y + 2.0f * l, y3 = dpad.y + 3.0f * l;
    switch (dir) {
    case 4: return {x1, y0, x2 - x1, y1 - y0};
    case 1: return {x1, y2, x2 - x1, y3 - y2};
    case 2: return {x0, y1, x1 - x0, y2 - y1};
    case 3: return {x2, y1, x3 - x2, y2 - y1};
    default: return {x1, y1, x2 - x1, y2 - y1};
    }
}

Rect DeckZoneRects::rack_bay(int b) const noexcept {
    const int idx = std::clamp(b, 0, 3);
    if (rack == DeckRack::Row) {
        const float bw = (pmod_rack.w - rack_gap * 3.0f) / 4.0f;
        return {pmod_rack.x + static_cast<float>(idx) * (bw + rack_gap), pmod_rack.y, bw, pmod_rack.h};
    }
    if (rack == DeckRack::Grid) {
        const float bw = (pmod_rack.w - rack_gap) * 0.5f, bh = (pmod_rack.h - rack_gap_y) * 0.5f;
        return {pmod_rack.x + static_cast<float>(idx % 2) * (bw + rack_gap),
                pmod_rack.y + static_cast<float>(idx / 2) * (bh + rack_gap_y), bw, bh};
    }
    return pmod_rack;
}

Rect DeckZoneRects::bay_header(int b) const noexcept {
    if (rack == DeckRack::Overflow) return {};
    const Rect bay = rack_bay(b);
    const float hw = pin_pitch * 6.0f + housing_pad * 2.0f, hh = pin_pitch * 2.0f + housing_pad * 2.0f;
    return {bay.x + (bay.w - hw) * 0.5f, bay.y + bay_pad + bay_label_h + bay_inner_gap, hw, hh};
}

DeckZoneRects compute_deck_zones(float deck_w, float deck_h, float ui_scale) noexcept {
    using namespace detail_deck;
    DeckZoneRects z{};
    const float s = (std::isfinite(ui_scale) && ui_scale > 0.0f) ? std::clamp(ui_scale, 0.5f, 4.0f) : 1.0f;
    const float W = (std::isfinite(deck_w) ? std::max(0.0f, deck_w) : 0.0f) / s;
    const float H = (std::isfinite(deck_h) ? std::max(0.0f, deck_h) : 0.0f) / s;

    const bool tall = H >= kTallRowsMinH;
    const RowSizes rows = tall ? kTallRows : kShortRows;
    const float lobe_pref = tall ? std::clamp(std::floor((H - kPadYMin) / 3.0f), kDpadLobeMin, kDpadLobe) : kDpadLobeMin;
    const float row_gap = std::clamp(std::floor((H - kPadYMin * 2.0f - rows.bare()) / 3.0f), kRowGapMin, kRowGap);
    const float rows_h = rows.bare() + row_gap * 3.0f;
    const float pad_y = std::min(kPadYPref, std::floor((H - rows_h) * 0.5f));
    if (pad_y < kPadYMin || H < kDpadLobeMin * 3.0f || W < 240.0f) return z;

    const float rows_y = std::floor((H - rows_h) * 0.5f);
    const float pitch_pref = std::clamp(
        std::floor((H - 2.0f * kPadYMin - kBayPad * 2.0f - kBayLabelH - kBayInnerGap - kHousingPad * 2.0f) * 0.5f),
        kPinPitchMin, kPinPitchPref);
    auto bay_w = [](float p) noexcept { return p * 6.0f + kHousingPad * 2.0f + kBayPad * 2.0f; };
    auto rack_min_of = [&](DeckRack r) noexcept {
        return r == DeckRack::Row ? (bay_w(kPinPitchMin) * 4.0f + kBayGapMin * 3.0f)
                                  : (r == DeckRack::Grid ? (kGridBayW * 2.0f + kGridGapX) : kOverflowW);
    };
    const float row_rack_pref = bay_w(pitch_pref) * 4.0f + kBayGapPref * 3.0f;

    struct Plan { DeckReadout ro; DeckRack rk; float px, zg, hw, cm, nm; };
    static constexpr std::array<Plan, 7> kPlans{{
        {DeckReadout::HexDec, DeckRack::Row,      kPadXWide,  28.f, kHeaderFullW, kColMin,             kNibbleMin},
        {DeckReadout::Hex,    DeckRack::Row,      kPadXWide,  24.f, kHeaderHexW,  kColMin,             kNibbleMin},
        {DeckReadout::Hex,    DeckRack::Row,      kPadXTight, 16.f, kHeaderHexW,  kColMin,             kNibbleMin},
        {DeckReadout::Hex,    DeckRack::Grid,     kPadXTight, 16.f, kHeaderHexW,  kColMin,             kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Grid,     10.f,       12.f, kHeaderNameW, kColMin,             kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow,  8.f,        8.f, kHeaderNameW, kColMinCompact,      kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow,  4.f,        4.f, 0.f,          kColMinCompact - 2.f, kNibbleMinCompact},
    }};
    auto lobe_of = [&](const Plan& p) noexcept { return p.rk == DeckRack::Overflow ? kDpadLobeMin : lobe_pref; };
    auto bank_min_of = [](const Plan& p) noexcept { return p.hw + p.cm * 8.0f + p.nm; };

    const Plan* chosen = nullptr;
    float need_min = 0.0f;
    for (const Plan& p : kPlans) {
        const float need = p.px * 2.0f + bank_min_of(p) + p.zg * 2.0f + lobe_of(p) * 3.0f + rack_min_of(p.rk);
        if (need <= W + 0.01f) { chosen = &p; need_min = need; break; }
    }
    if (!chosen) return z;

    const float lobe = lobe_of(*chosen), plate = lobe * 3.0f;
    const float bmin = bank_min_of(*chosen), bpref = chosen->hw + kColPref * 8.0f + kNibblePref;
    const float rmin = rack_min_of(chosen->rk), rpref = (chosen->rk == DeckRack::Row) ? row_rack_pref : rmin;
    float extra = W - need_min;
    const float bgrow = std::min(extra, bpref - bmin); extra -= bgrow;
    const float rgrow = std::min(extra, rpref - rmin); extra -= rgrow;
    const float ggrow = std::max(0.0f, std::min(extra * 0.5f, kZoneGapMax - chosen->zg)); extra -= ggrow * 2.0f;
    const float margin = std::max(0.0f, std::floor(extra * 0.5f));

    const float bt = (bpref - bmin) > 0.0f ? bgrow / (bpref - bmin) : 0.0f;
    const float col_w = chosen->cm + (kColPref - chosen->cm) * bt;
    const float nibble = chosen->nm + (kNibblePref - chosen->nm) * bt;
    const float bank_w = chosen->hw + col_w * 8.0f + nibble;
    const float rt = (rpref - rmin) > 0.0f ? rgrow / (rpref - rmin) : 0.0f;
    const float rack_w = rmin + rgrow, zgap = chosen->zg + ggrow, pad_x = chosen->px + margin;

    float x = pad_x, ry = rows_y;
    z.bits = {x * s, ry * s, bank_w * s, rows_h * s};
    z.row_ld = {x * s, ry * s, bank_w * s, rows.ld * s};       ry += rows.ld + row_gap;
    z.row_ruler = {x * s, ry * s, bank_w * s, rows.ruler * s}; ry += rows.ruler + row_gap;
    z.row_sw = {x * s, ry * s, bank_w * s, rows.sw * s};       ry += rows.sw + row_gap;
    z.row_pin = {x * s, ry * s, bank_w * s, rows.pin * s};
    x += bank_w + zgap;
    z.readout = chosen->ro; z.switch_w = rows.switch_w * s; z.lamp_r = rows.lamp_r * s;

    const float plate_y = std::floor((H - plate) * 0.5f);
    z.dpad = {x * s, plate_y * s, plate * s, plate * s};
    z.dpad_lobe = lobe * s; z.dpad_center_d = std::round(lobe * kDpadCenterFrac) * s;
    x += plate + zgap;

    z.rack = chosen->rk; z.housing_pad = kHousingPad * s;
    if (chosen->rk == DeckRack::Row) {
        const float pitch = std::floor(kPinPitchMin + (pitch_pref - kPinPitchMin) * rt);
        const float rh = kBayPad * 2.0f + kBayLabelH + kBayInnerGap + pitch * 2.0f + kHousingPad * 2.0f;
        z.pmod_rack = {x * s, std::floor((H - rh) * 0.5f) * s, rack_w * s, rh * s};
        z.rack_gap = (kBayGapMin + (kBayGapPref - kBayGapMin) * rt) * s;
        z.pin_pitch = pitch * s; z.bay_label_h = kBayLabelH * s; z.bay_pad = kBayPad * s; z.bay_inner_gap = kBayInnerGap * s;
    } else if (chosen->rk == DeckRack::Grid) {
        const float rh = (kGridLabelH + kGridInnerGap + kGridPitch * 2.0f + kHousingPad * 2.0f) * 2.0f + kGridGapY;
        z.pmod_rack = {x * s, std::floor((H - rh) * 0.5f) * s, rack_w * s, rh * s};
        z.rack_gap = kGridGapX * s; z.rack_gap_y = kGridGapY * s; z.pin_pitch = kGridPitch * s;
        z.bay_label_h = kGridLabelH * s; z.bay_inner_gap = kGridInnerGap * s;
    } else {
        z.pmod_rack = {x * s, plate_y * s, kOverflowW * s, plate * s};
    }
    z.row_gap = row_gap * s; z.bit_legend_w = chosen->hw * s; z.bit_col_w = col_w * s;
    z.nibble_gap = nibble * s; z.pad_x = pad_x * s; z.pad_y = pad_y * s; z.valid = true;
    return z;
}

DeckPinStyle deck_pmod_pin_style(const ipc::PmodPinVisual& pv, bool has_visual) noexcept {
    if (!has_visual) return {};
    DeckPinBody body = DeckPinBody::Low;
    if (pv.level == ipc::PmodPinLevel::kHigh) body = DeckPinBody::High;
    else if (pv.level == ipc::PmodPinLevel::kX) body = DeckPinBody::X;
    else if (pv.level == ipc::PmodPinLevel::kZ) body = DeckPinBody::Z;
    return {body, static_cast<float>(pv.activity_q8) / 255.0f, pv.fault != ipc::PmodPinFault::kNone};
}

} // namespace vzlab::bench::d3d
