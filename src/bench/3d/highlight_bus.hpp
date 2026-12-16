#pragma once

// Tri-surface HighlightBus (SDL/ImGui-free so it is unit tested headlessly).
//
// One HighlightTarget names the same physical thing on all three surfaces:
//   3D board part range (board_model.hpp PartId)  <->  Hardware Deck control  <->  Analyzer net.
//
//   SW7..SW0  (deck bit 7..0)  <->  PartId 8 - bit  (1..8)    <->  net 16
//   LD7..LD0  (deck bit 7..0)  <->  PartId 16 - bit (9..16)   <->  net 18
//   BTNC/D/L/R/U (bit 0..4)    <->  PartId 18 + bit (18..22)  <->  net 17
//   JA..JD    (bay 0..3)       <->  PartId 28 + bay (28..31)  <->  nets 27+8*bay .. 34+8*bay

#include <cstdint>

namespace vzlab::bench::d3d {

enum class HighlightSource : uint8_t { None = 0, Board3d, Deck, Analyzer, ArLabel };

inline constexpr uint32_t kHlNetSwitches = 16u;
inline constexpr uint32_t kHlNetButtons = 17u;
inline constexpr uint32_t kHlNetLeds = 18u;
inline constexpr uint32_t kHlNetPmodBase = 27u;
inline constexpr uint32_t kHlPartSw0 = 8u;   // SW7..SW0 = parts 1..8
inline constexpr uint32_t kHlPartLd0 = 16u;  // LD7..LD0 = parts 9..16
inline constexpr uint32_t kHlPartBtnC = 18u; // BTNC/D/L/R/U = parts 18..22
inline constexpr uint32_t kHlPartJa = 28u;   // JA..JD = parts 28..31
inline constexpr uint32_t kHlPartVga = 47u;
inline constexpr uint32_t kHlPartZynq = 50u;

inline constexpr int pmod_bay_for_net(uint32_t net) noexcept {
    if (net >= kHlNetPmodBase && net < kHlNetPmodBase + 32u) {
        return static_cast<int>((net - kHlNetPmodBase) / 8u);
    }
    if (net >= 21u && net <= 25u) {
        return 1; // SPI -> JB
    }
    if (net == 10u || net == 11u || net == 26u) {
        return 2; // I2C -> JC
    }
    return -1;
}

struct HighlightTarget {
    HighlightSource source{HighlightSource::None};
    uint16_t part_min{0xFFFFu}; // empty when part_min > part_max
    uint16_t part_max{0u};
    uint32_t net_min{0xFFFFFFFFu}; // empty when net_min > net_max
    uint32_t net_max{0u};
    uint8_t sw_mask{0u};   // Hardware Deck switch columns (bit = SW index)
    uint8_t led_mask{0u};  // Hardware Deck lamp columns (bit = LD index)
    uint8_t btn_mask{0u};  // D-pad keys (bit 0 = BTNC .. 4 = BTNU)
    uint8_t pmod_mask{0u}; // Pmod bays (bit 0 = JA .. 3 = JD)

    bool has_parts() const noexcept { return part_min <= part_max; }
    bool has_nets() const noexcept { return net_min <= net_max; }
    bool valid() const noexcept { return has_parts() || has_nets(); }
    bool lights_part(uint32_t id) const noexcept { return has_parts() && id >= part_min && id <= part_max; }
    bool lights_net(uint32_t net) const noexcept {
        if (has_nets() && net >= net_min && net <= net_max) {
            return true;
        }
        if (source != HighlightSource::Analyzer && pmod_mask != 0u) {
            const int bay = pmod_bay_for_net(net);
            return bay >= 0 && ((pmod_mask >> bay) & 1u) != 0u;
        }
        return false;
    }
    bool lights_sw(int bit) const noexcept { return bit >= 0 && bit < 8 && ((sw_mask >> bit) & 1u) != 0u; }
    bool lights_led(int bit) const noexcept { return bit >= 0 && bit < 8 && ((led_mask >> bit) & 1u) != 0u; }
    bool lights_btn(int bit) const noexcept { return bit >= 0 && bit < 5 && ((btn_mask >> bit) & 1u) != 0u; }
    bool lights_pmod_bay(int bay) const noexcept { return bay >= 0 && bay < 4 && ((pmod_mask >> bay) & 1u) != 0u; }

    bool operator==(const HighlightTarget&) const noexcept = default;
};

namespace detail_hl {

inline HighlightTarget make(HighlightSource src, uint32_t p0, uint32_t p1, uint32_t n0, uint32_t n1) noexcept {
    HighlightTarget t{};
    t.source = src;
    t.part_min = static_cast<uint16_t>(p0);
    t.part_max = static_cast<uint16_t>(p1);
    t.net_min = n0;
    t.net_max = n1;
    return t;
}

} // namespace detail_hl

inline HighlightTarget highlight_from_deck_sw(int bit, HighlightSource src = HighlightSource::Deck) noexcept {
    if (bit < 0 || bit > 7) {
        return {};
    }
    const auto b = static_cast<uint32_t>(bit);
    HighlightTarget t = detail_hl::make(src, kHlPartSw0 - b, kHlPartSw0 - b, kHlNetSwitches, kHlNetSwitches);
    t.sw_mask = static_cast<uint8_t>(1u << b);
    return t;
}

inline HighlightTarget highlight_from_deck_led(int bit, HighlightSource src = HighlightSource::Deck) noexcept {
    if (bit < 0 || bit > 7) {
        return {};
    }
    const auto b = static_cast<uint32_t>(bit);
    HighlightTarget t = detail_hl::make(src, kHlPartLd0 - b, kHlPartLd0 - b, kHlNetLeds, kHlNetLeds);
    t.led_mask = static_cast<uint8_t>(1u << b);
    return t;
}

inline HighlightTarget highlight_from_deck_btn(int bit, HighlightSource src = HighlightSource::Deck) noexcept {
    if (bit < 0 || bit > 4) {
        return {};
    }
    const auto b = static_cast<uint32_t>(bit);
    HighlightTarget t = detail_hl::make(src, kHlPartBtnC + b, kHlPartBtnC + b, kHlNetButtons, kHlNetButtons);
    t.btn_mask = static_cast<uint8_t>(1u << b);
    return t;
}

inline HighlightTarget highlight_from_deck_pmod(int bay, HighlightSource src = HighlightSource::Deck) noexcept {
    if (bay < 0 || bay > 3) {
        return {};
    }
    const auto b = static_cast<uint32_t>(bay);
    HighlightTarget t = detail_hl::make(
        src, kHlPartJa + b, kHlPartJa + b, kHlNetPmodBase + 8u * b, kHlNetPmodBase + 8u * b + 7u);
    t.pmod_mask = static_cast<uint8_t>(1u << b);
    return t;
}

inline HighlightTarget highlight_from_part(uint32_t part_id, HighlightSource src = HighlightSource::Board3d) noexcept {
    if (part_id >= 1u && part_id <= kHlPartSw0) {
        return highlight_from_deck_sw(static_cast<int>(kHlPartSw0 - part_id), src);
    }
    if (part_id >= 9u && part_id <= kHlPartLd0) {
        return highlight_from_deck_led(static_cast<int>(kHlPartLd0 - part_id), src);
    }
    if (part_id >= kHlPartBtnC && part_id <= kHlPartBtnC + 4u) {
        return highlight_from_deck_btn(static_cast<int>(part_id - kHlPartBtnC), src);
    }
    if (part_id >= kHlPartJa && part_id <= kHlPartJa + 3u) {
        return highlight_from_deck_pmod(static_cast<int>(part_id - kHlPartJa), src);
    }
    if (part_id == kHlPartZynq) {
        return detail_hl::make(src, part_id, part_id, 0u, 0u); // clk lane
    }
    if (part_id == 0u || part_id > 0xFFFEu) {
        return {};
    }
    HighlightTarget t = detail_hl::make(src, part_id, part_id, 1u, 0u); // part only (no net)
    return t;
}

// Analyzer lane / Pmod pin net -> board parts + deck controls. Mirrors BenchScene's
// cross_highlight_net mapping (SPI -> JB, I2C -> JC).
inline HighlightTarget highlight_from_net(uint32_t net, HighlightSource src = HighlightSource::Analyzer) noexcept {
    HighlightTarget t{};
    if (net == kHlNetSwitches) {
        t = detail_hl::make(src, 1u, kHlPartSw0, net, net);
        t.sw_mask = 0xFFu;
    } else if (net == kHlNetLeds) {
        t = detail_hl::make(src, 9u, kHlPartLd0, net, net);
        t.led_mask = 0xFFu;
    } else if (net == kHlNetButtons) {
        t = detail_hl::make(src, kHlPartBtnC, kHlPartBtnC + 4u, net, net);
        t.btn_mask = 0x1Fu;
    } else if (net == 0u) {
        t = detail_hl::make(src, kHlPartZynq, kHlPartZynq, net, net);
    } else if (const int bay = pmod_bay_for_net(net); bay >= 0) {
        const auto b = static_cast<uint32_t>(bay);
        t = detail_hl::make(src, kHlPartJa + b, kHlPartJa + b, net, net);
        t.pmod_mask = static_cast<uint8_t>(1u << b);
    }
    return t;
}

} // namespace vzlab::bench::d3d
