#pragma once

#include "bench/3d/scene.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"

#include <array>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace vzlab::bench3d_app {

inline constexpr const char* kCanonicalNetItems[] = {
    "clk", "reset_n", "rom_data", "external_ff", "stimulus", "pull_low", "sda", "addr", "comb", "captured",
    "i2c_scl", "i2c_sda", "irq", "sync_count", "skew_clk", "loop", "SW[7:0]", "BTN[4:0]", "LD[7:0]",
    "seg_lo", "seg_hi", "spi_sclk", "spi_cs_n", "spi_mosi", "spi_miso", "spi_reset_n", "i2c_reset_n",
    "JA1", "JA2", "JA3", "JA4", "JA7", "JA8", "JA9", "JA10",
    "JB1", "JB2", "JB3", "JB4", "JB7", "JB8", "JB9", "JB10",
    "JC1", "JC2", "JC3", "JC4", "JC7", "JC8", "JC9", "JC10",
    "JD1", "JD2", "JD3", "JD4", "JD7", "JD8", "JD9", "JD10"
};
static_assert(std::size(kCanonicalNetItems) == 59, "all 59 canonical nets selectable");

constexpr unsigned canonical_net_width(int net_id) noexcept {
    switch (net_id) {
    case 2: case 7: case 8: case 9: case 13: case 16: case 18: return 8u;
    case 17: return 5u;
    case 19: case 20: return 7u;
    default: return 1u;
    }
}

struct PmodPinMeta {
    uint32_t net_id;
    const char* name;
    const char* header;
    uint8_t pin_number;
    const char* ball;
    const char* role;
};

inline constexpr std::array<PmodPinMeta, 32> kPmodPinMeta{{
    {27u, "JA1",  "JA",  1u, "Y11",  "LD0 (PL Out)"}, {28u, "JA2",  "JA",  2u, "AA11", "LD1 (PL Out)"},
    {29u, "JA3",  "JA",  3u, "Y10",  "LD2 (PL Out)"}, {30u, "JA4",  "JA",  4u, "AA9",  "LD3 (PL Out)"},
    {31u, "JA7",  "JA",  7u, "AB11", "LD4 (PL Out)"}, {32u, "JA8",  "JA",  8u, "AB10", "LD5 (PL Out)"},
    {33u, "JA9",  "JA",  9u, "AB9",  "LD6 (PL Out)"}, {34u, "JA10", "JA", 10u, "AA8",  "LD7 (PL Out)"},
    {35u, "JB1",  "JB",  1u, "W12",  "SPI_CS_N"},     {36u, "JB2",  "JB",  2u, "W11",  "SPI_MOSI"},
    {37u, "JB3",  "JB",  3u, "V10",  "SPI_MISO"},     {38u, "JB4",  "JB",  4u, "W8",   "SPI_SCLK"},
    {39u, "JB7",  "JB",  7u, "V12",  "BTN0 (BTNC)"},  {40u, "JB8",  "JB",  8u, "W10",  "BTN1 (BTND)"},
    {41u, "JB9",  "JB",  9u, "V9",   "BTN2 (BTNL)"},  {42u, "JB10", "JB", 10u, "V8",   "BTN3 (BTNR)"},
    {43u, "JC1",  "JC",  1u, "AB7",  "I2C_SCL (OD)"}, {44u, "JC2",  "JC",  2u, "AB6",  "I2C_SDA (OD)"},
    {45u, "JC3",  "JC",  3u, "AA4",  "GPIO / Hi-Z"},  {46u, "JC4",  "JC",  4u, "Y4",   "GPIO / Hi-Z"},
    {47u, "JC7",  "JC",  7u, "R6",   "GPIO / Hi-Z"},  {48u, "JC8",  "JC",  8u, "T6",   "GPIO / Hi-Z"},
    {49u, "JC9",  "JC",  9u, "U4",   "GPIO / Hi-Z"},  {50u, "JC10", "JC", 10u, "T4",   "GPIO / Hi-Z"},
    {51u, "JD1",  "JD",  1u, "V7",   "GPIO / Hi-Z"},  {52u, "JD2",  "JD",  2u, "W7",   "GPIO / Hi-Z"},
    {53u, "JD3",  "JD",  3u, "V5",   "GPIO / Hi-Z"},  {54u, "JD4",  "JD",  4u, "V4",   "GPIO / Hi-Z"},
    {55u, "JD7",  "JD",  7u, "W6",   "GPIO / Hi-Z"},  {56u, "JD8",  "JD",  8u, "W5",   "GPIO / Hi-Z"},
    {57u, "JD9",  "JD",  9u, "U6",   "GPIO / Hi-Z"},  {58u, "JD10", "JD", 10u, "U5",   "GPIO / Hi-Z"},
}};

constexpr const PmodPinMeta* find_pmod_pin_meta(uint32_t net_id) noexcept {
    return (net_id >= ipc::kPmodBaseNetId && net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount)
        ? &kPmodPinMeta[net_id - ipc::kPmodBaseNetId] : nullptr;
}

constexpr const char* pmod_level_label(uint8_t lv) noexcept {
    constexpr std::array<const char*, 4> k{"LOW", "HIGH", "X", "Z"};
    return lv < k.size() ? k[lv] : "?";
}
constexpr const char* pmod_level_short(uint8_t lv) noexcept {
    constexpr std::array<const char*, 4> k{"0", "1", "X", "Z"};
    return lv < k.size() ? k[lv] : "?";
}
constexpr const char* pmod_dir_label(uint8_t d) noexcept {
    constexpr std::array<const char*, 4> k{"Hi-Z", "Out", "OD", "Conflict"};
    return d < k.size() ? k[d] : "?";
}
constexpr const char* pmod_fault_label(uint8_t f) noexcept {
    constexpr std::array<const char*, 6> k{"None", "Stuck at 0", "Stuck at 1", "Not connected", "Unknown (X)", "Inverted"};
    return f < k.size() ? k[f] : "Fault";
}
constexpr uint8_t pmod_pin_fault_from_kind(ipc::FaultKind kind) noexcept {
    switch (kind) {
    case ipc::FaultKind::stuck_0: return ipc::PmodPinFault::kStuck0;
    case ipc::FaultKind::stuck_1: return ipc::PmodPinFault::kStuck1;
    case ipc::FaultKind::open_z:  return ipc::PmodPinFault::kOpen;
    case ipc::FaultKind::force_x: return ipc::PmodPinFault::kStuckX;
    case ipc::FaultKind::invert:  return ipc::PmodPinFault::kInvert;
    default:                      return ipc::PmodPinFault::kNone;
    }
}
constexpr const char* pmod_port_name(int port) noexcept {
    constexpr std::array<const char*, 4> k{"JA", "JB", "JC", "JD"};
    return (port >= 0 && port < 4) ? k[static_cast<std::size_t>(port)] : "Detached";
}

std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept;
std::string format_time_ps(uint64_t ps);
std::string format_clock_ps(uint64_t ps);
uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept;
bool is_actionable_hover(const std::optional<bench::d3d::PickHit>& hit) noexcept;

} // namespace vzlab::bench3d_app
