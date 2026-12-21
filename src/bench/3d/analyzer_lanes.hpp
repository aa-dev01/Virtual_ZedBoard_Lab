#pragma once

// Smart Logic Analyzer default lanes (SDL/ImGui-free so it can be unit tested headlessly).
//
// Students should only see lanes that can carry activity for the board they actually built:
// clock, switches and LEDs always; SPI only with a Pmod OLED (or a live PS / co-sim session
// that may drive the SPI bridge); I2C only with a Pmod ACL (or a live PS / co-sim session).
// User-probed Pmod pin nets are appended separately by the caller and are never touched here.

#include <cstdint>
#include <vector>

namespace vzlab::bench::d3d {

// Canonical analyzer net ids (see kCanonicalNetItems in the app).
inline constexpr uint32_t kLaneNetClk = 0u;
inline constexpr uint32_t kLaneNetI2cScl = 10u;
inline constexpr uint32_t kLaneNetI2cSda = 11u;
inline constexpr uint32_t kLaneNetSwitches = 16u;
inline constexpr uint32_t kLaneNetButtons = 17u;
inline constexpr uint32_t kLaneNetLeds = 18u;
inline constexpr uint32_t kLaneNetSpiSclk = 21u;
inline constexpr uint32_t kLaneNetSpiCsN = 22u;
inline constexpr uint32_t kLaneNetSpiMosi = 23u;

// session_mode follows ipc::Snapshot::mode (0 = PL-only simulation, non-zero = PS/co-sim).
inline std::vector<uint32_t> select_default_analyzer_lanes(
    bool demo_mode,
    bool has_oled_pmod,
    bool has_acl_pmod,
    uint32_t session_mode) {
    std::vector<uint32_t> lanes{kLaneNetClk, kLaneNetSwitches, kLaneNetLeds, kLaneNetButtons};
    const bool live_ps = !demo_mode && session_mode != 0u;
    if (has_oled_pmod || live_ps) {
        lanes.push_back(kLaneNetSpiSclk);
        lanes.push_back(kLaneNetSpiCsN);
        lanes.push_back(kLaneNetSpiMosi);
    }
    if (has_acl_pmod || live_ps) {
        lanes.push_back(kLaneNetI2cScl);
        lanes.push_back(kLaneNetI2cSda);
    }
    return lanes;
}

} // namespace vzlab::bench::d3d
