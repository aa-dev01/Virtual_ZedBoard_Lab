#pragma once

#include "bench/3d/workbench_layout.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>
#include <cstdint>

namespace vzlab::bench::d3d {

struct DeckBusReadout {
    char hex[8]{};
    char bin[12]{};
    char dec[8]{};
};

DeckBusReadout format_deck_bus_readout(uint8_t val, uint8_t x_mask, uint8_t z_mask) noexcept;

namespace detail_deck {
struct RowSizes {
    float ld{22.0f}, ruler{16.0f}, sw{40.0f}, pin{16.0f}, switch_w{20.0f}, lamp_r{8.0f};
    constexpr float bare() const noexcept { return ld + ruler + sw + pin; }
};
inline constexpr RowSizes kTallRows{};
inline constexpr RowSizes kShortRows{16.0f, 14.0f, 28.0f, 14.0f, 14.0f, 5.0f};
inline constexpr float kRowGap = 6.0f, kRowGapMin = 2.0f, kPadYPref = 16.0f, kPadYMin = 4.0f;
inline constexpr float kTallRowsMinH = kTallRows.bare() + 3.0f * 3.0f + kPadYMin * 2.0f;
inline constexpr float kPadXWide = 20.0f, kPadXTight = 12.0f;
inline constexpr float kHeaderFullW = 104.0f, kHeaderHexW = 72.0f, kHeaderNameW = 40.0f;
inline constexpr float kColMin = 28.0f, kColMinCompact = 22.0f, kColPref = 46.0f;
inline constexpr float kNibbleMin = 8.0f, kNibbleMinCompact = 6.0f, kNibblePref = 18.0f;
inline constexpr float kDpadLobe = 36.0f, kDpadLobeMin = 28.0f, kDpadCenterFrac = 0.78f;
inline constexpr float kPinPitchMin = 7.0f, kPinPitchPref = 13.0f, kHousingPad = 3.0f, kBayPad = 8.0f;
inline constexpr float kBayGapMin = 6.0f, kBayGapPref = 10.0f, kBayLabelH = 18.0f, kBayInnerGap = 6.0f;
inline constexpr float kGridPitch = 8.0f, kGridBayW = 72.0f, kGridGapX = 8.0f, kGridGapY = 4.0f;
inline constexpr float kGridLabelH = 14.0f, kGridInnerGap = 2.0f, kOverflowW = 40.0f, kZoneGapMax = 80.0f;
} // namespace detail_deck

enum class DeckReadout : int { Hidden = 0, Hex = 1, HexDec = 2 };
enum class DeckRack : int { Overflow = 0, Grid = 1, Row = 2 };
inline constexpr int kDpadCenter = 0;

struct DeckZoneRects {
    Rect bits{}, dpad{}, pmod_rack{};
    Rect row_ld{}, row_ruler{}, row_sw{}, row_pin{};
    float row_gap{0.0f}, bit_legend_w{0.0f}, bit_col_w{0.0f}, nibble_gap{0.0f}, switch_w{0.0f}, lamp_r{0.0f};
    DeckReadout readout{DeckReadout::Hidden};
    float dpad_lobe{0.0f}, dpad_center_d{0.0f};
    DeckRack rack{DeckRack::Row};
    float rack_gap{0.0f}, rack_gap_y{0.0f}, pin_pitch{0.0f}, housing_pad{0.0f};
    float bay_label_h{0.0f}, bay_inner_gap{0.0f}, bay_pad{0.0f}, pad_x{0.0f}, pad_y{0.0f};
    bool valid{false};

    bool readout_visible() const noexcept { return readout != DeckReadout::Hidden; }
    bool readout_decimal() const noexcept { return readout == DeckReadout::HexDec; }
    bool legend_visible() const noexcept { return bit_legend_w > 0.0f; }
    bool rack_bays_visible() const noexcept { return rack != DeckRack::Overflow; }
    Rect bit_column(int i) const noexcept;
    Rect dpad_key(int dir) const noexcept;
    Rect dpad_hit(int dir) const noexcept;
    Rect rack_bay(int b) const noexcept;
    Rect bay_header(int b) const noexcept;
};

DeckZoneRects compute_deck_zones(float deck_w, float deck_h, float ui_scale) noexcept;

enum class DeckPinBody : uint8_t { Idle = 0, Low, High, X, Z };
struct DeckPinStyle { DeckPinBody body{DeckPinBody::Idle}; float rim{0.0f}; bool fault{false}; };
DeckPinStyle deck_pmod_pin_style(const ipc::PmodPinVisual& pv, bool has_visual) noexcept;

} // namespace vzlab::bench::d3d
