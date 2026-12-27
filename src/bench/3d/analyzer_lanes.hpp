#pragma once

#include <cstdint>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint32_t kLaneNetClk = 0u;
inline constexpr uint32_t kLaneNetI2cScl = 10u;
inline constexpr uint32_t kLaneNetI2cSda = 11u;
inline constexpr uint32_t kLaneNetSwitches = 16u;
inline constexpr uint32_t kLaneNetButtons = 17u;
inline constexpr uint32_t kLaneNetLeds = 18u;
inline constexpr uint32_t kLaneNetSpiSclk = 21u;
inline constexpr uint32_t kLaneNetSpiCsN = 22u;
inline constexpr uint32_t kLaneNetSpiMosi = 23u;

std::vector<uint32_t> select_default_analyzer_lanes(
    bool demo_mode, bool has_oled_pmod, bool has_acl_pmod, uint32_t session_mode);

} // namespace vzlab::bench::d3d
