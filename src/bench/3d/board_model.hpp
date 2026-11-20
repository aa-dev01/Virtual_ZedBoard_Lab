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

inline constexpr std::array<PartSpec, 58> kBoardParts{{
    // 0: Main ZedBoard Rev D PCB
    {0u, PartKind::PcbSlab, "PCB", "ZedBoard", "",
     mm_from_tl(80.0f, 67.3f, 0.0f, kBoardThicknessMm),
     {kBoardWidthMm, kBoardThicknessMm, kBoardDepthMm}, 0.0f,
     {0.043f, 0.298f, 0.188f}, -1, -1, false, kEmissiveNone, 0u},

    // 1..8: User Slide Switches SW7 (leftmost) .. SW0 (rightmost) -> Net 16 bits 7..0
    {1u, PartKind::SlideSwitch, "SW7", "SW7", "M15",
     mm_from_tl(53.0f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 7, true, kEmissiveNone, 0u},
    {2u, PartKind::SlideSwitch, "SW6", "SW6", "H17",
     mm_from_tl(61.5f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 6, true, kEmissiveNone, 0u},
    {3u, PartKind::SlideSwitch, "SW5", "SW5", "H18",
     mm_from_tl(70.0f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 5, true, kEmissiveNone, 0u},
    {4u, PartKind::SlideSwitch, "SW4", "SW4", "H19",
     mm_from_tl(78.5f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 4, true, kEmissiveNone, 0u},
    {5u, PartKind::SlideSwitch, "SW3", "SW3", "F21",
     mm_from_tl(87.0f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 3, true, kEmissiveNone, 0u},
    {6u, PartKind::SlideSwitch, "SW2", "SW2", "H22",
     mm_from_tl(95.5f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 2, true, kEmissiveNone, 0u},
    {7u, PartKind::SlideSwitch, "SW1", "SW1", "G22",
     mm_from_tl(104.0f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 1, true, kEmissiveNone, 0u},
    {8u, PartKind::SlideSwitch, "SW0", "SW0", "F22",
     mm_from_tl(112.5f, 123.5f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 16, 0, true, kEmissiveNone, 0u},

    // 9..16: User SMD LEDs LD7..LD0 directly above SW7..SW0 -> Net 18 bits 7..0
    {9u, PartKind::LedSmd, "LD7", "LD7", "U14",
     mm_from_tl(53.0f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 7, false, kEmissiveLd7, 0u},
    {10u, PartKind::LedSmd, "LD6", "LD6", "U19",
     mm_from_tl(61.5f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 6, false, kEmissiveLd6, 0u},
    {11u, PartKind::LedSmd, "LD5", "LD5", "W22",
     mm_from_tl(70.0f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 5, false, kEmissiveLd5, 0u},
    {12u, PartKind::LedSmd, "LD4", "LD4", "V22",
     mm_from_tl(78.5f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 4, false, kEmissiveLd4, 0u},
    {13u, PartKind::LedSmd, "LD3", "LD3", "U21",
     mm_from_tl(87.0f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 3, false, kEmissiveLd3, 0u},
    {14u, PartKind::LedSmd, "LD2", "LD2", "U22",
     mm_from_tl(95.5f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 2, false, kEmissiveLd2, 0u},
    {15u, PartKind::LedSmd, "LD1", "LD1", "T21",
     mm_from_tl(104.0f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 1, false, kEmissiveLd1, 0u},
    {16u, PartKind::LedSmd, "LD0", "LD0", "T22",
     mm_from_tl(112.5f, 111.5f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.42f, 0.22f}, 18, 0, false, kEmissiveLd0, 0u},

    // 17: DISP1 128x32 OLED module
    {17u, PartKind::OledModule, "DISP1", "DISP1", "OLED",
     mm_from_tl(66.0f, 101.0f, kBoardThicknessMm, 4.5f),
     {35.0f, 4.5f, 12.0f}, 0.0f, {0.06f, 0.07f, 0.09f}, -1, -1, true, kEmissiveNone, 0u},

    // 18..22: 5-way D-pad pushbuttons -> Net 17 bits 0..4
    {18u, PartKind::TactButton, "BTNC", "BTNC", "P16",
     mm_from_tl(140.0f, 117.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, 17, 0, true, kEmissiveNone, 0u},
    {19u, PartKind::TactButton, "BTND", "BTND", "R16",
     mm_from_tl(140.0f, 125.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, 17, 1, true, kEmissiveNone, 0u},
    {20u, PartKind::TactButton, "BTNL", "BTNL", "N15",
     mm_from_tl(132.0f, 117.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, 17, 2, true, kEmissiveNone, 0u},
    {21u, PartKind::TactButton, "BTNR", "BTNR", "R18",
     mm_from_tl(148.0f, 117.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, 17, 3, true, kEmissiveNone, 0u},
    {22u, PartKind::TactButton, "BTNU", "BTNU", "T18",
     mm_from_tl(140.0f, 109.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.12f, 0.13f, 0.15f}, 17, 4, true, kEmissiveNone, 0u},

    // 23..26: Auxiliary tact pushbuttons (PB1, PB2, PROG, PS-RST)
    {23u, PartKind::TactButton, "PB1", "BTN8", "PS_PB1",
     mm_from_tl(97.0f, 98.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.16f, 0.17f, 0.19f}, -1, 5, true, kEmissiveNone, 2u},
    {24u, PartKind::TactButton, "PB2", "BTN9", "PS_PB2",
     mm_from_tl(108.0f, 98.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.16f, 0.17f, 0.19f}, -1, 6, true, kEmissiveNone, 2u},
    {25u, PartKind::TactButton, "PROG", "BTN6", "PROG_B",
     mm_from_tl(31.0f, 103.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.88f, 0.36f, 0.08f}, -1, 7, true, kEmissiveNone, 1u},
    {26u, PartKind::TactButton, "PS-RST", "BTN7", "PS_POR_B",
     mm_from_tl(41.0f, 103.0f, kBoardThicknessMm, 3.6f),
     {6.0f, 3.6f, 6.0f}, 0.0f, {0.88f, 0.36f, 0.08f}, -1, 8, true, kEmissiveNone, 1u},

    // 27: LD12 DONE LED next to PS-RST
    {27u, PartKind::LedSmd, "LD12", "DONE", "DONE",
     mm_from_tl(48.0f, 103.0f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.32f, 0.50f}, -1, -1, false, kEmissiveDone, 0u},

    // 28..32: Pmod 2x6 Headers JA..JE
    {28u, PartKind::PmodHeader2x6, "JA", "JA1", "Nets 27..34",
     mm_from_tl(41.0f, 126.0f, kBoardThicknessMm, 8.5f),
     {17.8f, 8.5f, 8.8f}, 0.0f, {0.10f, 0.11f, 0.13f}, 27, -1, true, kEmissiveNone, 0u},
    {29u, PartKind::PmodHeader2x6, "JB", "JB1", "Nets 35..42",
     mm_from_tl(23.0f, 126.0f, kBoardThicknessMm, 8.5f),
     {17.8f, 8.5f, 8.8f}, 0.0f, {0.10f, 0.11f, 0.13f}, 35, -1, true, kEmissiveNone, 0u},
    {30u, PartKind::PmodHeader2x6, "JC", "JC1", "Nets 43..50",
     mm_from_tl(8.0f, 99.0f, kBoardThicknessMm, 8.5f),
     {17.8f, 8.5f, 8.8f}, 90.0f, {0.10f, 0.11f, 0.13f}, 43, -1, true, kEmissiveNone, 0u},
    {31u, PartKind::PmodHeader2x6, "JD", "JD1", "Nets 51..58",
     mm_from_tl(8.0f, 76.0f, kBoardThicknessMm, 8.5f),
     {17.8f, 8.5f, 8.8f}, 90.0f, {0.10f, 0.11f, 0.13f}, 51, -1, true, kEmissiveNone, 0u},
    {32u, PartKind::PmodHeader2x6, "JE", "JE1", "MIO",
     mm_from_tl(8.0f, 54.0f, kBoardThicknessMm, 8.5f),
     {17.8f, 8.5f, 8.8f}, 90.0f, {0.10f, 0.11f, 0.13f}, -1, -1, false, kEmissiveNone, 0u},

    // 33..38: Top-left power & programming cluster
    {33u, PartKind::BarrelJack, "J20", "12V", "VIN",
     mm_from_tl(19.0f, 8.0f, kBoardThicknessMm, 11.0f),
     {9.0f, 11.0f, 14.4f}, 0.0f, {0.10f, 0.10f, 0.11f}, -1, -1, false, kEmissiveNone, 0u},
    {34u, PartKind::SlideSwitch, "SW8", "POWER", "PWR_SW",
     mm_from_tl(11.0f, 22.0f, kBoardThicknessMm, 4.2f),
     {4.8f, 4.2f, 9.2f}, 0.0f, {0.72f, 0.12f, 0.12f}, -1, -1, false, kEmissiveNone, 1u},
    {35u, PartKind::LedSmd, "LD13", "POWER", "3V3_PG",
     mm_from_tl(17.0f, 22.0f, kBoardThicknessMm, 0.9f),
     {2.2f, 0.9f, 1.4f}, 0.0f, {0.18f, 0.45f, 0.22f}, -1, -1, false, kEmissivePower, 0u},
    {36u, PartKind::JtagHeader, "J17", "JTAG", "JTAG",
     mm_from_tl(32.0f, 24.0f, kBoardThicknessMm, 8.5f),
     {18.0f, 8.5f, 5.2f}, 0.0f, {0.12f, 0.13f, 0.15f}, -1, -1, false, kEmissiveNone, 0u},
    {37u, PartKind::MicroUsb, "J14", "UART", "USB-UART",
     mm_from_tl(28.0f, 8.0f, kBoardThicknessMm, 3.2f),
     {7.5f, 3.2f, 5.5f}, 0.0f, {0.74f, 0.76f, 0.79f}, -1, -1, false, kEmissiveNone, 0u},
    {38u, PartKind::MicroUsb, "J13", "OTG", "USB-OTG",
     mm_from_tl(37.0f, 8.0f, kBoardThicknessMm, 3.2f),
     {7.5f, 3.2f, 5.5f}, 0.0f, {0.74f, 0.76f, 0.79f}, -1, -1, false, kEmissiveNone, 0u},

    // 39..42: 4 Audio Jacks along top edge
    {39u, PartKind::AudioJack, "J6", "LINE IN", "BLUE",
     mm_from_tl(45.0f, 7.5f, kBoardThicknessMm, 5.5f),
     {6.0f, 5.5f, 12.0f}, 0.0f, {0.14f, 0.42f, 0.80f}, -1, -1, false, kEmissiveNone, 0u},
    {40u, PartKind::AudioJack, "J7", "MIC", "PINK",
     mm_from_tl(53.0f, 7.5f, kBoardThicknessMm, 5.5f),
     {6.0f, 5.5f, 12.0f}, 0.0f, {0.86f, 0.44f, 0.62f}, -1, -1, false, kEmissiveNone, 1u},
    {41u, PartKind::AudioJack, "J5", "LINE OUT", "GREEN",
     mm_from_tl(61.0f, 7.5f, kBoardThicknessMm, 5.5f),
     {6.0f, 5.5f, 12.0f}, 0.0f, {0.20f, 0.72f, 0.34f}, -1, -1, false, kEmissiveNone, 2u},
    {42u, PartKind::AudioJack, "J4", "HPH OUT", "BLACK",
     mm_from_tl(69.0f, 7.5f, kBoardThicknessMm, 5.5f),
     {6.0f, 5.5f, 12.0f}, 0.0f, {0.13f, 0.14f, 0.16f}, -1, -1, false, kEmissiveNone, 3u},

    // 43..45: RJ-45 Ethernet + Link/Activity LEDs
    {43u, PartKind::Rj45Jack, "J11", "ETH", "GEM0",
     mm_from_tl(84.0f, 11.0f, kBoardThicknessMm, 13.5f),
     {16.0f, 13.5f, 21.0f}, 0.0f, {0.72f, 0.74f, 0.77f}, -1, -1, true, kEmissiveNone, 0u},
    {44u, PartKind::LedSmd, "ETH_LINK", "LINK", "ETH_LINK",
     mm_from_tl(78.5f, 19.5f, kBoardThicknessMm + 12.4f, 1.2f),
     {2.0f, 1.2f, 1.4f}, 0.0f, {0.18f, 0.45f, 0.22f}, -1, -1, false, kEmissiveEthLink, 0u},
    {45u, PartKind::LedSmd, "ETH_ACT", "ACT", "ETH_ACT",
     mm_from_tl(89.5f, 19.5f, kBoardThicknessMm + 12.4f, 1.2f),
     {2.0f, 1.2f, 1.4f}, 0.0f, {0.48f, 0.36f, 0.14f}, -1, -1, false, kEmissiveEthAct, 0u},

    // 46..49: Top-right HDMI, VGA, XADC, MIO Jumpers
    {46u, PartKind::HdmiPort, "J9", "HDMI", "HDMI",
     mm_from_tl(105.0f, 8.0f, kBoardThicknessMm, 6.0f),
     {15.0f, 6.0f, 11.5f}, 0.0f, {0.74f, 0.76f, 0.79f}, -1, -1, false, kEmissiveNone, 0u},
    {47u, PartKind::VgaPort, "J10", "VGA", "VGA",
     mm_from_tl(132.0f, 9.0f, kBoardThicknessMm, 12.6f),
     {30.8f, 12.6f, 12.5f}, 0.0f, {0.12f, 0.26f, 0.64f}, -1, -1, false, kEmissiveNone, 0u},
    {48u, PartKind::XadcHeader, "J2", "XADC", "XADC_2x10",
     mm_from_tl(140.0f, 29.0f, kBoardThicknessMm, 8.5f),
     {25.4f, 8.5f, 5.5f}, 0.0f, {0.12f, 0.13f, 0.15f}, -1, -1, false, kEmissiveNone, 0u},
    {49u, PartKind::JumperBank, "JP7-11", "MIO", "BOOT_MODE",
     mm_from_tl(124.0f, 41.0f, kBoardThicknessMm, 6.2f),
     {14.0f, 6.2f, 6.0f}, 0.0f, {0.14f, 0.42f, 0.80f}, -1, -1, false, kEmissiveNone, 0u},

    // 50..53: Zynq Heatsink, Twin DDR3 ICs, Right-edge FMC-LPC
    {50u, PartKind::Heatsink, "ZYNQ", "XC7Z020", "CLG484",
     mm_from_tl(80.0f, 65.0f, kBoardThicknessMm, 10.0f),
     {19.0f, 10.0f, 19.0f}, 0.0f, {0.18f, 0.19f, 0.22f}, -1, -1, true, kEmissiveNone, 0u},
    {51u, PartKind::IcPackage, "IC25", "DDR3", "MT41K128M16",
     mm_from_tl(46.0f, 59.0f, kBoardThicknessMm, 1.4f),
     {13.0f, 1.4f, 9.0f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {52u, PartKind::IcPackage, "IC26", "DDR3", "MT41K128M16",
     mm_from_tl(46.0f, 75.0f, kBoardThicknessMm, 1.4f),
     {13.0f, 1.4f, 9.0f}, 0.0f, {0.11f, 0.12f, 0.14f}, -1, -1, false, kEmissiveNone, 0u},
    {53u, PartKind::FmcConnector, "J1", "FMC-LPC", "LPC",
     mm_from_tl(148.0f, 66.0f, kBoardThicknessMm, 9.0f),
     {10.0f, 9.0f, 56.0f}, 0.0f, {0.72f, 0.68f, 0.56f}, -1, -1, true, kEmissiveNone, 0u},

    // 54..57: 4 Silver corner mounting holes / standoffs
    {54u, PartKind::MountingHole, "MH1", "MH1", "",
     mm_from_tl(5.0f, 5.0f, kBoardThicknessMm, 1.2f),
     {5.5f, 1.2f, 5.5f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {55u, PartKind::MountingHole, "MH2", "MH2", "",
     mm_from_tl(155.0f, 5.0f, kBoardThicknessMm, 1.2f),
     {5.5f, 1.2f, 5.5f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {56u, PartKind::MountingHole, "MH3", "MH3", "",
     mm_from_tl(5.0f, 129.6f, kBoardThicknessMm, 1.2f),
     {5.5f, 1.2f, 5.5f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
    {57u, PartKind::MountingHole, "MH4", "MH4", "",
     mm_from_tl(155.0f, 129.6f, kBoardThicknessMm, 1.2f),
     {5.5f, 1.2f, 5.5f}, 0.0f, {0.78f, 0.80f, 0.83f}, -1, -1, false, kEmissiveNone, 0u},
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
        const float pin_y = kBoardThicknessMm + 4.2f;

        for (std::size_t row = 0; row < 2u; ++row) {
            const float lz = (row == 0u) ? -1.27f : 1.27f;
            for (std::size_t col = 0; col < 4u; ++col) {
                const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                const float wx = hdr->center_mm.x + lx * c + lz * s;
                const float wz = hdr->center_mm.z - lx * s + lz * c;
                const std::size_t local_sig = row * 4u + col;
                out[idx++] = PmodPinSpec{
                    kBaseNets[p] + static_cast<uint32_t>(local_sig),
                    kPortNames[p],
                    kPinNums[local_sig],
                    OBB::from_center_size_yaw({wx, pin_y, wz}, {2.1f, 7.0f, 2.1f}, hdr->yaw_deg),
                    {wx, kBoardThicknessMm + 7.4f, wz},
                };
            }
        }
    }
    return out;
}

} // namespace vzlab::bench::d3d
