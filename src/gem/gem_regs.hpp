#pragma once

#include <cstdint>

namespace vzlab::gem {

// Zynq-7000 GEM0 / GEM1 platform constants (UG585).
inline constexpr uint32_t GEM0_BASE = 0xE000B000u;
inline constexpr uint32_t GEM0_SPAN = 0x1000u;
inline constexpr uint32_t GEM0_SPI = 22u;
inline constexpr uint32_t GEM0_IRQ = 54u;

inline constexpr uint32_t GEM1_BASE = 0xE000C000u;
inline constexpr uint32_t GEM1_SPAN = 0x1000u;
inline constexpr uint32_t GEM1_SPI = 45u;
inline constexpr uint32_t GEM1_IRQ = 77u;

inline constexpr uint32_t GEM_REG_SPAN = 0x1000u;

// Register offsets within the 4 KiB GEM peripheral window.
namespace reg {
inline constexpr uint32_t NWCTRL = 0x000u;
inline constexpr uint32_t NWCFG = 0x004u;
inline constexpr uint32_t NWSR = 0x008u;
inline constexpr uint32_t USERIO = 0x00Cu;
inline constexpr uint32_t DMACFG = 0x010u;
inline constexpr uint32_t TXSR = 0x014u;
inline constexpr uint32_t RBQP = 0x018u;
inline constexpr uint32_t TBQP = 0x01Cu;
inline constexpr uint32_t RXSR = 0x020u;
inline constexpr uint32_t ISR = 0x024u;
inline constexpr uint32_t IER = 0x028u;
inline constexpr uint32_t IDR = 0x02Cu;
inline constexpr uint32_t IMR = 0x030u;
inline constexpr uint32_t PHYMNT = 0x034u;

inline constexpr uint32_t HASHB = 0x080u;
inline constexpr uint32_t HASHT = 0x084u;
inline constexpr uint32_t SAB1 = 0x088u;
inline constexpr uint32_t SAT1 = 0x08Cu;
inline constexpr uint32_t SAB2 = 0x090u;
inline constexpr uint32_t SAT2 = 0x094u;
inline constexpr uint32_t SAB3 = 0x098u;
inline constexpr uint32_t SAT3 = 0x09Cu;
inline constexpr uint32_t SAB4 = 0x0A0u;
inline constexpr uint32_t SAT4 = 0x0A4u;

inline constexpr uint32_t DESIGNCFG_DEBUG1 = 0x0FCu;

inline constexpr uint32_t STATS_START = 0x100u;
inline constexpr uint32_t STATS_END = 0x1ACu;

inline constexpr uint32_t DCFG1 = 0x280u;
inline constexpr uint32_t DCFG2 = 0x284u;
inline constexpr uint32_t DCFG3 = 0x288u;
inline constexpr uint32_t DCFG4 = 0x28Cu;
inline constexpr uint32_t DCFG5 = 0x290u;
inline constexpr uint32_t DCFG6 = 0x294u;
inline constexpr uint32_t DCFG7 = 0x298u;
inline constexpr uint32_t DCFG8 = 0x29Cu;
inline constexpr uint32_t DCFG9 = 0x2A0u;
inline constexpr uint32_t DCFG10 = 0x2A4u;
inline constexpr uint32_t DCFG11 = 0x2A8u;
inline constexpr uint32_t DCFG12 = 0x2ACu;
}  // namespace reg

// Reset values.
namespace rst {
inline constexpr uint32_t NWCTRL = 0x00000000u;
inline constexpr uint32_t NWCFG = 0x00080000u;
inline constexpr uint32_t NWSR = 0x00000004u;
inline constexpr uint32_t USERIO = 0x00000000u;
inline constexpr uint32_t DMACFG = 0x00020784u;
inline constexpr uint32_t TXSR = 0x00000000u;
inline constexpr uint32_t RBQP = 0x00000000u;
inline constexpr uint32_t TBQP = 0x00000000u;
inline constexpr uint32_t RXSR = 0x00000000u;
inline constexpr uint32_t ISR = 0x00000000u;
inline constexpr uint32_t IMR = 0x07FFFFFFu;
inline constexpr uint32_t PHYMNT = 0x00000000u;
inline constexpr uint32_t DESIGNCFG_DEBUG1 = 0x00201100u;
inline constexpr uint32_t DCFG1 = 0x00000001u;
inline constexpr uint32_t DCFG2 = 0x00000101u;
inline constexpr uint32_t DCFG6 = 0x00000000u;
}  // namespace rst

// 0x000 NWCTRL bits.
namespace nwctrl {
inline constexpr uint32_t LB = 1u << 0;
inline constexpr uint32_t LBL = 1u << 1;
inline constexpr uint32_t RXEN = 1u << 2;
inline constexpr uint32_t TXEN = 1u << 3;
inline constexpr uint32_t MDEN = 1u << 4;
inline constexpr uint32_t CLRSTAT = 1u << 5;
inline constexpr uint32_t INCSTAT = 1u << 6;
inline constexpr uint32_t WESTAT = 1u << 7;
inline constexpr uint32_t BP = 1u << 8;
inline constexpr uint32_t TXSTART = 1u << 9;
inline constexpr uint32_t THALT = 1u << 10;
inline constexpr uint32_t TPF = 1u << 11;
inline constexpr uint32_t TZQ = 1u << 12;

inline constexpr uint32_t SELF_CLEAR_MASK =
    CLRSTAT | INCSTAT | TXSTART | THALT | TPF | TZQ;
inline constexpr uint32_t PERSISTENT_MASK =
    LB | LBL | RXEN | TXEN | MDEN | WESTAT | BP | (1u << 15) | (1u << 16) | (1u << 17) | (1u << 18);
}  // namespace nwctrl

// 0x004 NWCFG bits.
namespace nwcfg {
inline constexpr uint32_t SPD = 1u << 0;
inline constexpr uint32_t FD = 1u << 1;
inline constexpr uint32_t DNVLAN = 1u << 2;
inline constexpr uint32_t JFRAME = 1u << 3;
inline constexpr uint32_t CAF = 1u << 4;
inline constexpr uint32_t NBC = 1u << 5;
inline constexpr uint32_t MTI = 1u << 6;
inline constexpr uint32_t UNI = 1u << 7;
inline constexpr uint32_t BIG = 1u << 8;
inline constexpr uint32_t GBE = 1u << 10;
inline constexpr uint32_t PCSSEL = 1u << 11;
inline constexpr uint32_t PAE = 1u << 12;
inline constexpr uint32_t RBOF_SHIFT = 14u;
inline constexpr uint32_t RBOF_MASK = 0x3u << RBOF_SHIFT;
inline constexpr uint32_t RFCS = 1u << 17;
inline constexpr uint32_t CLK_SHIFT = 18u;
inline constexpr uint32_t CLK_MASK = 0x7u << CLK_SHIFT;
inline constexpr uint32_t RXCOEN = 1u << 24;
}  // namespace nwcfg

// 0x008 NWSR bits.
namespace nwsr {
inline constexpr uint32_t MDIO = 1u << 0;
inline constexpr uint32_t LINK = 1u << 1;
inline constexpr uint32_t IDLE = 1u << 2;
}  // namespace nwsr

// 0x010 DMACFG bits.
namespace dmacfg {
inline constexpr uint32_t DRBS_SHIFT = 16u;
inline constexpr uint32_t DRBS_MASK = 0xFFu << DRBS_SHIFT;
inline constexpr uint32_t DRBS_UNIT = 64u;
}  // namespace dmacfg

// 0x014 TXSR bits (R/W1C except TGO which is RO).
namespace txsr {
inline constexpr uint32_t UBR = 1u << 0;
inline constexpr uint32_t COL = 1u << 1;
inline constexpr uint32_t RLE = 1u << 2;
inline constexpr uint32_t TGO = 1u << 3;
inline constexpr uint32_t BEX = 1u << 4;
inline constexpr uint32_t COMP = 1u << 5;
inline constexpr uint32_t UND = 1u << 6;
inline constexpr uint32_t HRESP = 1u << 8;

inline constexpr uint32_t W1C_MASK = UBR | COL | RLE | BEX | COMP | UND | HRESP;
}  // namespace txsr

// 0x020 RXSR bits (R/W1C).
namespace rxsr {
inline constexpr uint32_t BNA = 1u << 0;
inline constexpr uint32_t REC = 1u << 1;
inline constexpr uint32_t OVR = 1u << 2;
inline constexpr uint32_t HNO = 1u << 3;

inline constexpr uint32_t W1C_MASK = BNA | REC | OVR | HNO;
}  // namespace rxsr

// 0x024 ISR / 0x028 IER / 0x02C IDR / 0x030 IMR bits.
namespace isr {
inline constexpr uint32_t MFD = 1u << 0;
inline constexpr uint32_t RCOMP = 1u << 1;
inline constexpr uint32_t RXUBR = 1u << 2;
inline constexpr uint32_t TXUBR = 1u << 3;
inline constexpr uint32_t TUND = 1u << 4;
inline constexpr uint32_t RLEX = 1u << 5;
inline constexpr uint32_t TXERR = 1u << 6;
inline constexpr uint32_t TCOMP = 1u << 7;
inline constexpr uint32_t ROVR = 1u << 10;
inline constexpr uint32_t HRESP = 1u << 11;

inline constexpr uint32_t IMR_MASK = 0x07FFFFFFu;
}  // namespace isr

// 0x034 PHYMNT Clause 22 MDIO frame fields.
namespace phymnt {
inline constexpr uint32_t SOF_SHIFT = 30u;
inline constexpr uint32_t SOF_MASK = 0x3u << SOF_SHIFT;
inline constexpr uint32_t SOF_VALID = 0x1u;

inline constexpr uint32_t RW_SHIFT = 28u;
inline constexpr uint32_t RW_MASK = 0x3u << RW_SHIFT;
inline constexpr uint32_t RW_WRITE = 0x1u;
inline constexpr uint32_t RW_READ = 0x2u;

inline constexpr uint32_t PHYA_SHIFT = 23u;
inline constexpr uint32_t PHYA_MASK = 0x1Fu << PHYA_SHIFT;

inline constexpr uint32_t REGA_SHIFT = 18u;
inline constexpr uint32_t REGA_MASK = 0x1Fu << REGA_SHIFT;

inline constexpr uint32_t MUST10_SHIFT = 16u;
inline constexpr uint32_t MUST10_MASK = 0x3u << MUST10_SHIFT;
inline constexpr uint32_t MUST10_VALID = 0x2u;

inline constexpr uint32_t DATA_MASK = 0x0000FFFFu;
}  // namespace phymnt

[[nodiscard]] constexpr uint32_t encode_phymnt(
    bool is_read,
    uint8_t phy_addr,
    uint8_t reg_addr,
    uint16_t data = 0u) noexcept {
    const uint32_t rw = is_read ? phymnt::RW_READ : phymnt::RW_WRITE;
    return (phymnt::SOF_VALID << phymnt::SOF_SHIFT) |
           (rw << phymnt::RW_SHIFT) |
           ((static_cast<uint32_t>(phy_addr) & 0x1Fu) << phymnt::PHYA_SHIFT) |
           ((static_cast<uint32_t>(reg_addr) & 0x1Fu) << phymnt::REGA_SHIFT) |
           (phymnt::MUST10_VALID << phymnt::MUST10_SHIFT) |
           static_cast<uint32_t>(data);
}

}  // namespace vzlab::gem
