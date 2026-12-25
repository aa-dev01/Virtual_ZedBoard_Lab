#pragma once

#include <cstdint>

namespace vzlab::bench::d3d {

enum class HighlightSource : uint8_t { None = 0, Board3d, Deck, Analyzer, ArLabel };

inline constexpr uint32_t kHlNetSwitches = 16u;
inline constexpr uint32_t kHlNetButtons = 17u;
inline constexpr uint32_t kHlNetLeds = 18u;
inline constexpr uint32_t kHlNetPmodBase = 27u;
inline constexpr uint32_t kHlPartSw0 = 8u;
inline constexpr uint32_t kHlPartLd0 = 16u;
inline constexpr uint32_t kHlPartBtnC = 18u;
inline constexpr uint32_t kHlPartJa = 28u;
inline constexpr uint32_t kHlPartVga = 47u;
inline constexpr uint32_t kHlPartZynq = 50u;

inline constexpr int pmod_bay_for_net(uint32_t net) noexcept {
    if (net >= kHlNetPmodBase && net < kHlNetPmodBase + 32u) return static_cast<int>((net - kHlNetPmodBase) / 8u);
    if (net >= 21u && net <= 25u) return 1;
    if (net == 10u || net == 11u || net == 26u) return 2;
    return -1;
}

struct HighlightTarget {
    HighlightSource source{HighlightSource::None};
    uint16_t part_min{0xFFFFu}, part_max{0u};
    uint32_t net_min{0xFFFFFFFFu}, net_max{0u};
    uint8_t sw_mask{0u}, led_mask{0u}, btn_mask{0u}, pmod_mask{0u};

    bool has_parts() const noexcept { return part_min <= part_max; }
    bool has_nets() const noexcept { return net_min <= net_max; }
    bool valid() const noexcept { return has_parts() || has_nets(); }
    bool lights_part(uint32_t id) const noexcept { return has_parts() && id >= part_min && id <= part_max; }
    bool lights_net(uint32_t net) const noexcept {
        if (has_nets() && net >= net_min && net <= net_max) return true;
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

HighlightTarget highlight_from_deck_sw(int bit, HighlightSource src = HighlightSource::Deck) noexcept;
HighlightTarget highlight_from_deck_led(int bit, HighlightSource src = HighlightSource::Deck) noexcept;
HighlightTarget highlight_from_deck_btn(int bit, HighlightSource src = HighlightSource::Deck) noexcept;
HighlightTarget highlight_from_deck_pmod(int bay, HighlightSource src = HighlightSource::Deck) noexcept;
HighlightTarget highlight_from_part(uint32_t part_id, HighlightSource src = HighlightSource::Board3d) noexcept;
HighlightTarget highlight_from_net(uint32_t net, HighlightSource src = HighlightSource::Analyzer) noexcept;

} // namespace vzlab::bench::d3d
