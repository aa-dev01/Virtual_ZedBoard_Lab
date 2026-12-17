#pragma once

#include "bench/3d/math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vzlab::bench::d3d {

inline constexpr float kBoardWidthMm = 160.0f;
inline constexpr float kBoardDepthMm = 134.6f;
inline constexpr float kBoardThicknessMm = 1.6f;
inline constexpr float kBoardStandoffHeightMm = 3.6f;

// SW8 / PWR_SW: the board's real power slide switch. It is deliberately *not* `interactive`
// (that flag means "user slide switch on net 16"); the viewport handles this id explicitly.
inline constexpr uint32_t kPartIdPowerSwitch = 34u;

constexpr Vec3 mm_from_tl(
    float x_tl,
    float z_tl,
    float y_base = kBoardThicknessMm,
    float height = 0.0f) noexcept {
    return {
        x_tl - kBoardWidthMm * 0.5f,
        y_base + height * 0.5f,
        z_tl - kBoardDepthMm * 0.5f,
    };
}

enum class PartKind : uint8_t {
    PcbSlab = 0,
    SlideSwitch,
    TactButton,
    LedSmd,
    OledModule,
    PmodHeader2x6,
    Heatsink,
    IcPackage,
    Rj45Jack,
    HdmiPort,
    VgaPort,
    AudioJack,
    FmcConnector,
    XadcHeader,
    JumperBank,
    BarrelJack,
    MicroUsb,
    JtagHeader,
    MountingHole,
    Inductor,
    TantalumCap,
};

enum EmissiveIdx : int8_t {
    kEmissiveNone = -1,
    kEmissiveLd0 = 0,
    kEmissiveLd1 = 1,
    kEmissiveLd2 = 2,
    kEmissiveLd3 = 3,
    kEmissiveLd4 = 4,
    kEmissiveLd5 = 5,
    kEmissiveLd6 = 6,
    kEmissiveLd7 = 7,
    kEmissivePower = 8,
    kEmissiveDone = 9,
    kEmissiveEthLink = 10,
    kEmissiveEthAct = 11,
};

struct PartSpec {
    uint32_t id{};
    PartKind kind{PartKind::PcbSlab};
    std::string_view name{};
    std::string_view silkscreen{};
    std::string_view pin_label{};
    Vec3 center_mm{};
    Vec3 size_mm{};
    float yaw_deg{};
    Vec3 color_rgb{};
    int32_t signal_net_id{-1};
    int8_t bit_index{-1};
    bool interactive{false};
    int8_t emissive_index{kEmissiveNone};
    uint8_t variant{0};
};

inline constexpr std::array<PartSpec, 67> kBoardParts{{
    // 0: Main Digilent ZedBoard Zynq-7000 Rev D PCB (PB200-248 REV D)
    {0u, PartKind::PcbSlab, "PCB", "ZedBoard", "",
     mm_from_tl(80.0f, 67.3f, 0.0f, kBoardThicknessMm),
     {kBoardWidthMm, kBoardThicknessMm, kBoardDepthMm}, 0.0f,
     {0.055f, 0.302f, 0.212f}, -1, -1, false, kEmissiveNone, 0u},

    // 1..8: User Slide Switches SW7 (leftmost) .. SW0 (rightmost) overhanging +Z bottom edge -> Net 16 bits 7..0
    {1u, PartKind::SlideSwitch, "SW7", "SW7", "M15",
     mm_from_tl(54.0f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 7, true, kEmissiveNone, 0u},
    {2u, PartKind::SlideSwitch, "SW6", "SW6", "H17",
     mm_from_tl(61.8f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 6, true, kEmissiveNone, 0u},
    {3u, PartKind::SlideSwitch, "SW5", "SW5", "H18",
     mm_from_tl(69.6f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 5, true, kEmissiveNone, 0u},
    {4u, PartKind::SlideSwitch, "SW4", "SW4", "H19",
     mm_from_tl(77.4f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 4, true, kEmissiveNone, 0u},
    {5u, PartKind::SlideSwitch, "SW3", "SW3", "F21",
     mm_from_tl(85.2f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 3, true, kEmissiveNone, 0u},
    {6u, PartKind::SlideSwitch, "SW2", "SW2", "H22",
     mm_from_tl(93.0f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 2, true, kEmissiveNone, 0u},
    {7u, PartKind::SlideSwitch, "SW1", "SW1", "G22",
     mm_from_tl(100.8f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 1, true, kEmissiveNone, 0u},
    {8u, PartKind::SlideSwitch, "SW0", "SW0", "F22",
     mm_from_tl(108.6f, 129.3f, kBoardThicknessMm, 4.4f),
     {5.4f, 4.4f, 11.8f}, 0.0f, {0.13f, 0.14f, 0.16f}, 16, 0, true, kEmissiveNone, 0u},

    // 9..16: User SMD LEDs LD7..LD0 directly above SW7..SW0 -> Net 18 bits 7..0
    {9u, PartKind::LedSmd, "LD7", "LD7", "U14",
     mm_from_tl(54.0f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 7, false, kEmissiveLd7, 0u},
    {10u, PartKind::LedSmd, "LD6", "LD6", "U19",
     mm_from_tl(61.8f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 6, false, kEmissiveLd6, 0u},
    {11u, PartKind::LedSmd, "LD5", "LD5", "W22",
     mm_from_tl(69.6f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 5, false, kEmissiveLd5, 0u},
    {12u, PartKind::LedSmd, "LD4", "LD4", "V22",
     mm_from_tl(77.4f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 4, false, kEmissiveLd4, 0u},
    {13u, PartKind::LedSmd, "LD3", "LD3", "U21",
     mm_from_tl(85.2f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 3, false, kEmissiveLd3, 0u},
    {14u, PartKind::LedSmd, "LD2", "LD2", "U22",
     mm_from_tl(93.0f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 2, false, kEmissiveLd2, 0u},
    {15u, PartKind::LedSmd, "LD1", "LD1", "T21",
     mm_from_tl(100.8f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 1, false, kEmissiveLd1, 0u},
    {16u, PartKind::LedSmd, "LD0", "LD0", "T22",
     mm_from_tl(108.6f, 114.2f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.44f, 0.24f}, 18, 0, false, kEmissiveLd0, 0u},

    // 17: DISP1 rimless smoked-glass 128x32 OLED module with left Kapton flex ribbon
    {17u, PartKind::OledModule, "DISP1", "DISP1", "OLED",
     mm_from_tl(67.5f, 105.0f, kBoardThicknessMm, 3.6f),
     {33.0f, 3.6f, 11.4f}, 0.0f, {0.05f, 0.06f, 0.08f}, -1, -1, true, kEmissiveNone, 0u},

    // 18..22: 5-way D-pad pushbuttons -> Net 17 bits 0..4
    {18u, PartKind::TactButton, "BTNC", "BTNC", "P16",
     mm_from_tl(136.0f, 119.3f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.13f, 0.14f, 0.16f}, 17, 0, true, kEmissiveNone, 0u},
    {19u, PartKind::TactButton, "BTND", "BTND", "R16",
     mm_from_tl(136.0f, 129.2f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.13f, 0.14f, 0.16f}, 17, 1, true, kEmissiveNone, 0u},
    {20u, PartKind::TactButton, "BTNL", "BTNL", "N15",
     mm_from_tl(125.5f, 119.3f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.13f, 0.14f, 0.16f}, 17, 2, true, kEmissiveNone, 0u},
    {21u, PartKind::TactButton, "BTNR", "BTNR", "R18",
     mm_from_tl(146.5f, 119.3f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.13f, 0.14f, 0.16f}, 17, 3, true, kEmissiveNone, 0u},
    {22u, PartKind::TactButton, "BTNU", "BTNU", "T18",
     mm_from_tl(136.0f, 109.4f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.13f, 0.14f, 0.16f}, 17, 4, true, kEmissiveNone, 0u},

    // 23..26: Auxiliary tact pushbuttons (PB1/PB2 matte-black; PROG/PS-RST safety-orange)
    {23u, PartKind::TactButton, "PB1", "BTN8", "MIO50",
     mm_from_tl(97.5f, 106.0f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.14f, 0.15f, 0.17f}, -1, 5, true, kEmissiveNone, 2u},
    {24u, PartKind::TactButton, "PB2", "BTN9", "MIO51",
     mm_from_tl(107.5f, 106.0f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.14f, 0.15f, 0.17f}, -1, 6, true, kEmissiveNone, 2u},
    {25u, PartKind::TactButton, "PROG", "BTN6", "PROG_B",
     mm_from_tl(25.5f, 107.0f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.90f, 0.34f, 0.11f}, -1, 7, true, kEmissiveNone, 1u},
    {26u, PartKind::TactButton, "PS-RST", "BTN7", "PS_POR_B",
     mm_from_tl(35.5f, 107.0f, kBoardThicknessMm, 3.8f),
     {6.4f, 3.8f, 6.4f}, 0.0f, {0.90f, 0.34f, 0.11f}, -1, 8, true, kEmissiveNone, 1u},

    // 27: LD12 DONE LED cleanly between PS-RST and DISP1
    {27u, PartKind::LedSmd, "LD12", "DONE", "DONE",
     mm_from_tl(44.5f, 107.5f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.36f, 0.56f}, -1, -1, false, kEmissiveDone, 0u},

    // 28..32: Right-angle overhanging 2x6 Pmod headers JA..JE (JA/JB bottom edge, JC/JD/JE left edge)
    {28u, PartKind::PmodHeader2x6, "JA", "JA1", "Nets 27..34",
     mm_from_tl(40.5f, 129.5f, kBoardThicknessMm, 5.6f),
     {16.6f, 5.6f, 14.5f}, 0.0f, {0.10f, 0.11f, 0.13f}, 27, -1, true, kEmissiveNone, 0u},
    {29u, PartKind::PmodHeader2x6, "JB", "JB1", "Nets 35..42",
     mm_from_tl(20.5f, 129.5f, kBoardThicknessMm, 5.6f),
     {16.6f, 5.6f, 14.5f}, 0.0f, {0.10f, 0.11f, 0.13f}, 35, -1, true, kEmissiveNone, 0u},
    {30u, PartKind::PmodHeader2x6, "JC", "JC1", "Nets 43..50",
     mm_from_tl(5.1f, 111.5f, kBoardThicknessMm, 5.6f),
     {16.6f, 5.6f, 14.5f}, -90.0f, {0.10f, 0.11f, 0.13f}, 43, -1, true, kEmissiveNone, 0u},
    {31u, PartKind::PmodHeader2x6, "JD", "JD1", "Nets 51..58",
     mm_from_tl(5.1f, 90.0f, kBoardThicknessMm, 5.6f),
     {16.6f, 5.6f, 14.5f}, -90.0f, {0.10f, 0.11f, 0.13f}, 51, -1, true, kEmissiveNone, 0u},
    {32u, PartKind::PmodHeader2x6, "JE", "JE1", "MIO",
     mm_from_tl(5.1f, 68.5f, kBoardThicknessMm, 5.6f),
     {16.6f, 5.6f, 14.5f}, -90.0f, {0.10f, 0.11f, 0.13f}, -1, -1, false, kEmissiveNone, 0u},

    // 33..38: Top-left power & micro-USB cluster
    {33u, PartKind::BarrelJack, "J20", "12V", "VIN",
     mm_from_tl(15.5f, 6.5f, kBoardThicknessMm, 11.0f),
     {9.2f, 11.0f, 14.5f}, 0.0f, {0.10f, 0.11f, 0.12f}, -1, -1, false, kEmissiveNone, 0u},
    {34u, PartKind::SlideSwitch, "SW8", "POWER", "PWR_SW",
     mm_from_tl(16.5f, 23.5f, kBoardThicknessMm, 4.4f),
     {11.8f, 4.4f, 5.6f}, 0.0f, {0.74f, 0.76f, 0.79f}, -1, -1, false, kEmissiveNone, 1u},
    {35u, PartKind::LedSmd, "LD13", "POWER", "3V3_PG",
     mm_from_tl(25.0f, 60.0f, kBoardThicknessMm, 1.0f),
     {2.2f, 1.0f, 1.4f}, 0.0f, {0.18f, 0.45f, 0.22f}, -1, -1, false, kEmissivePower, 0u},
    {36u, PartKind::MicroUsb, "J17", "PROG", "USB-JTAG",
     mm_from_tl(28.0f, 3.2f, kBoardThicknessMm, 3.1f),
     {7.6f, 3.1f, 5.8f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {37u, PartKind::MicroUsb, "J14", "UART", "USB-UART",
     mm_from_tl(3.2f, 35.0f, kBoardThicknessMm, 3.1f),
     {7.6f, 3.1f, 5.8f}, -90.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {38u, PartKind::MicroUsb, "J13", "USB OTG", "USB-OTG",
     mm_from_tl(3.2f, 50.5f, kBoardThicknessMm, 3.1f),
     {7.6f, 3.1f, 5.8f}, -90.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},

    // 39..42: 4 Pastel 3.5 mm Audio Jacks along top edge (-Z overhang)
    {39u, PartKind::AudioJack, "J6", "LINE IN", "BLUE",
     mm_from_tl(41.5f, 6.8f, kBoardThicknessMm, 5.6f),
     {6.2f, 5.6f, 12.2f}, 0.0f, {0.50f, 0.68f, 0.90f}, -1, -1, false, kEmissiveNone, 0u},
    {40u, PartKind::AudioJack, "J7", "MIC", "PINK",
     mm_from_tl(50.2f, 6.8f, kBoardThicknessMm, 5.6f),
     {6.2f, 5.6f, 12.2f}, 0.0f, {0.92f, 0.58f, 0.64f}, -1, -1, false, kEmissiveNone, 1u},
    {41u, PartKind::AudioJack, "J5", "LINE OUT", "GREEN",
     mm_from_tl(59.0f, 6.8f, kBoardThicknessMm, 5.6f),
     {6.2f, 5.6f, 12.2f}, 0.0f, {0.56f, 0.86f, 0.58f}, -1, -1, false, kEmissiveNone, 2u},
    {42u, PartKind::AudioJack, "J4", "HPH OUT", "BLACK",
     mm_from_tl(67.8f, 6.8f, kBoardThicknessMm, 5.6f),
     {6.2f, 5.6f, 12.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, -1, -1, false, kEmissiveNone, 3u},

    // 43..45: RJ-45 MagJack + PHY Link/Activity LED lenses
    {43u, PartKind::Rj45Jack, "J11", "ETH", "GEM0",
     mm_from_tl(82.5f, 10.5f, kBoardThicknessMm, 13.5f),
     {16.2f, 13.5f, 21.5f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, true, kEmissiveNone, 0u},
    {44u, PartKind::LedSmd, "ETH_LINK", "LINK", "ETH_LINK",
     mm_from_tl(77.2f, 19.6f, kBoardThicknessMm + 12.5f, 1.1f),
     {2.1f, 1.1f, 1.5f}, 0.0f, {0.18f, 0.48f, 0.24f}, -1, -1, false, kEmissiveEthLink, 1u},
    {45u, PartKind::LedSmd, "ETH_ACT", "ACT", "ETH_ACT",
     mm_from_tl(87.8f, 19.6f, kBoardThicknessMm + 12.5f, 1.1f),
     {2.1f, 1.1f, 1.5f}, 0.0f, {0.54f, 0.40f, 0.14f}, -1, -1, false, kEmissiveEthAct, 1u},

    // 46..49: Top-right HDMI, DE-15 VGA, XADC Header, 5 Royal-Blue MIO Boot Jumpers
    {46u, PartKind::HdmiPort, "J9", "HDMI OUT", "HDMI",
     mm_from_tl(104.5f, 5.5f, kBoardThicknessMm, 6.2f),
     {15.2f, 6.2f, 11.4f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {47u, PartKind::VgaPort, "J10", "VGA", "VGA",
     mm_from_tl(132.0f, 7.0f, kBoardThicknessMm, 12.6f),
     {31.0f, 12.6f, 13.0f}, 0.0f, {0.16f, 0.18f, 0.21f}, -1, -1, false, kEmissiveNone, 0u},
    {48u, PartKind::XadcHeader, "J2", "XADC HEADER", "XADC_2x10",
     mm_from_tl(138.0f, 28.0f, kBoardThicknessMm, 8.6f),
     {29.5f, 8.6f, 8.2f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {49u, PartKind::JumperBank, "JP7-11", "MIO", "BOOT_MODE",
     mm_from_tl(121.0f, 41.5f, kBoardThicknessMm, 6.4f),
     {14.6f, 6.4f, 7.8f}, 0.0f, {0.11f, 0.34f, 0.72f}, -1, -1, false, kEmissiveNone, 0u},

    // 50..53: Zynq-7000 7x7 Pin-Fin Heatsink, Twin Micron DDR3 BGAs, Matte-Black FMC-LPC
    {50u, PartKind::Heatsink, "ZYNQ", "XC7Z020", "CLG484",
     mm_from_tl(79.0f, 69.0f, kBoardThicknessMm, 10.6f),
     {19.6f, 10.6f, 19.6f}, 0.0f, {0.09f, 0.10f, 0.115f}, -1, -1, true, kEmissiveNone, 0u},
    {51u, PartKind::IcPackage, "IC25", "DDR3", "MT41K128M16",
     mm_from_tl(45.0f, 61.5f, kBoardThicknessMm, 1.35f),
     {13.5f, 1.35f, 9.5f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {52u, PartKind::IcPackage, "IC26", "DDR3", "MT41K128M16",
     mm_from_tl(45.0f, 75.5f, kBoardThicknessMm, 1.35f),
     {13.5f, 1.35f, 9.5f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {53u, PartKind::FmcConnector, "J1", "FMC-LPC", "LPC_160",
     mm_from_tl(148.5f, 69.5f, kBoardThicknessMm, 8.8f),
     {10.8f, 8.8f, 56.0f}, 0.0f, {0.10f, 0.11f, 0.13f}, -1, -1, true, kEmissiveNone, 0u},

    // 54..57: 4 Corner ENIG Mounting Holes + Brushed-Brass/Steel Hex Standoffs
    {54u, PartKind::MountingHole, "MH1", "MH1", "",
     mm_from_tl(5.0f, 5.0f, kBoardThicknessMm, 0.6f),
     {6.0f, 0.6f, 6.0f}, 0.0f, {0.82f, 0.84f, 0.87f}, -1, -1, false, kEmissiveNone, 0u},
    {55u, PartKind::MountingHole, "MH2", "MH2", "",
     mm_from_tl(155.0f, 5.0f, kBoardThicknessMm, 0.6f),
     {6.0f, 0.6f, 6.0f}, 0.0f, {0.82f, 0.84f, 0.87f}, -1, -1, false, kEmissiveNone, 0u},
    {56u, PartKind::MountingHole, "MH3", "MH3", "",
     mm_from_tl(5.0f, 129.6f, kBoardThicknessMm, 0.6f),
     {6.0f, 0.6f, 6.0f}, 0.0f, {0.82f, 0.84f, 0.87f}, -1, -1, false, kEmissiveNone, 0u},
    {57u, PartKind::MountingHole, "MH4", "MH4", "",
     mm_from_tl(155.0f, 129.6f, kBoardThicknessMm, 0.6f),
     {6.0f, 0.6f, 6.0f}, 0.0f, {0.82f, 0.84f, 0.87f}, -1, -1, false, kEmissiveNone, 0u},

    // 58..66: Rev D Authentic Silicon, Power Regulation & Debug Landmarks
    {58u, PartKind::JtagHeader, "JTAG", "JTAG", "JTAG_2x7",
     mm_from_tl(5.2f, 19.5f, kBoardThicknessMm, 8.6f),
     {5.8f, 8.6f, 17.6f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {59u, PartKind::IcPackage, "IC6", "ADV7511", "HDMI_TX",
     mm_from_tl(104.5f, 26.5f, kBoardThicknessMm, 1.45f),
     {10.0f, 1.45f, 10.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, -1, -1, false, kEmissiveNone, 1u},
    {60u, PartKind::IcPackage, "IC7", "88E1518", "RGMII_PHY",
     mm_from_tl(84.0f, 35.0f, kBoardThicknessMm, 1.15f),
     {7.5f, 1.15f, 7.5f}, 0.0f, {0.12f, 0.13f, 0.15f}, -1, -1, false, kEmissiveNone, 2u},
    {61u, PartKind::IcPackage, "IC29", "FT2232H", "USB_JTAG",
     mm_from_tl(28.5f, 15.5f, kBoardThicknessMm, 1.15f),
     {8.0f, 1.15f, 8.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, -1, -1, false, kEmissiveNone, 2u},
    {62u, PartKind::Inductor, "L6", "1R0", "PWR_1R0",
     mm_from_tl(44.0f, 39.2f, kBoardThicknessMm, 4.2f),
     {8.2f, 4.2f, 8.2f}, 0.0f, {0.36f, 0.37f, 0.39f}, -1, -1, false, kEmissiveNone, 0u},
    {63u, PartKind::Inductor, "L7", "2R2", "PWR_2R2",
     mm_from_tl(22.8f, 36.2f, kBoardThicknessMm, 3.0f),
     {5.8f, 3.0f, 5.8f}, 0.0f, {0.42f, 0.43f, 0.45f}, -1, -1, false, kEmissiveNone, 1u},
    {64u, PartKind::TantalumCap, "C365", "C365", "100uF",
     mm_from_tl(51.6f, 37.2f, kBoardThicknessMm, 2.2f),
     {4.2f, 2.2f, 2.8f}, 0.0f, {0.90f, 0.72f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {65u, PartKind::TantalumCap, "C366", "C366", "100uF",
     mm_from_tl(51.6f, 41.2f, kBoardThicknessMm, 2.2f),
     {4.2f, 2.2f, 2.8f}, 0.0f, {0.90f, 0.72f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {66u, PartKind::JumperBank, "J18", "VADJ", "VADJ_SEL",
     mm_from_tl(121.5f, 105.5f, kBoardThicknessMm, 6.2f),
     {5.2f, 6.2f, 7.6f}, 0.0f, {0.11f, 0.34f, 0.72f}, -1, -1, false, kEmissiveNone, 1u},
}};

constexpr const PartSpec* find_part_by_id(uint32_t id) noexcept {
    for (const auto& part : kBoardParts) {
        if (part.id == id) {
            return &part;
        }
    }
    return nullptr;
}

constexpr const PartSpec* find_part_by_name(std::string_view name) noexcept {
    for (const auto& part : kBoardParts) {
        if (part.name == name) {
            return &part;
        }
    }
    return nullptr;
}

inline uint64_t board_layout_hash() noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_float(kBoardWidthMm, h);
    h = fnv1a64_float(kBoardDepthMm, h);
    h = fnv1a64_float(kBoardThicknessMm, h);
    h = fnv1a64_float(kBoardStandoffHeightMm, h);
    for (const auto& p : kBoardParts) {
        h = fnv1a64_val(p.id, h);
        const auto kind_u8 = static_cast<uint8_t>(p.kind);
        h = fnv1a64_val(kind_u8, h);
        h = fnv1a64_bytes(p.name.data(), p.name.size(), h);
        h = fnv1a64_bytes(p.silkscreen.data(), p.silkscreen.size(), h);
        h = fnv1a64_float(p.center_mm.x, h);
        h = fnv1a64_float(p.center_mm.y, h);
        h = fnv1a64_float(p.center_mm.z, h);
        h = fnv1a64_float(p.size_mm.x, h);
        h = fnv1a64_float(p.size_mm.y, h);
        h = fnv1a64_float(p.size_mm.z, h);
        h = fnv1a64_float(p.yaw_deg, h);
        h = fnv1a64_val(p.signal_net_id, h);
        h = fnv1a64_val(p.bit_index, h);
        h = fnv1a64_val(p.emissive_index, h);
        h = fnv1a64_val(p.variant, h);
    }
    return h;
}

struct PmodPinSpec {
    uint32_t net_id{};
    std::string_view port_name{};
    uint8_t pin_number{};
    OBB obb{};
    Vec3 pin_tip_mm{};
};

inline std::array<PmodPinSpec, 32> pmod_pin_specs() noexcept {
    std::array<PmodPinSpec, 32> out{};
    constexpr std::array<std::string_view, 4> kPortNames{"JA", "JB", "JC", "JD"};
    constexpr std::array<uint32_t, 4> kBaseNets{27u, 35u, 43u, 51u};
    constexpr std::array<uint8_t, 8> kPinNums{1u, 2u, 3u, 4u, 7u, 8u, 9u, 10u};

    std::size_t idx = 0u;
    for (std::size_t p = 0; p < kPortNames.size(); ++p) {
        const PartSpec* hdr = find_part_by_name(kPortNames[p]);
        if (hdr == nullptr) {
            continue;
        }
        const float rad = hdr->yaw_deg * kDegToRad;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        const float pin_y = kBoardThicknessMm + 2.6f;

        // Exposed vertical gold posts enter the PCB inboard of the overhanging black right-angle shroud.
        // Columns 5..2 correspond to signal pins 1..4 (upper row) and 7..10 (lower row); cols 1..0 are GND/VCC.
        for (std::size_t row = 0; row < 2u; ++row) {
            const float lz = (row == 0u) ? -4.30f : -1.76f;
            for (std::size_t col = 0; col < 4u; ++col) {
                const int phys_col = 5 - static_cast<int>(col);
                const float lx = (static_cast<float>(phys_col) - 2.5f) * 2.54f;
                const float wx = hdr->center_mm.x + lx * c + lz * s;
                const float wz = hdr->center_mm.z - lx * s + lz * c;
                const std::size_t local_sig = row * 4u + col;
                out[idx++] = PmodPinSpec{
                    kBaseNets[p] + static_cast<uint32_t>(local_sig),
                    kPortNames[p],
                    kPinNums[local_sig],
                    OBB::from_center_size_yaw({wx, pin_y, wz}, {2.0f, 5.0f, 2.0f}, hdr->yaw_deg),
                    {wx, kBoardThicknessMm + ((row == 0u) ? 4.8f : 2.3f), wz},
                };
            }
        }
    }
    return out;
}

} // namespace vzlab::bench::d3d
