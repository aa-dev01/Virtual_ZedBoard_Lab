#pragma once

#include <cstdint>

namespace vzlab::gem {

// IEEE 802.3 Clause 22 Marvell 88E1512 Gigabit Ethernet PHY model.
namespace phy_reg {
inline constexpr uint8_t BMCR = 0x00u;
inline constexpr uint8_t BMSR = 0x01u;
inline constexpr uint8_t PHYID1 = 0x02u;
inline constexpr uint8_t PHYID2 = 0x03u;
inline constexpr uint8_t ANAR = 0x04u;
inline constexpr uint8_t ANLPAR = 0x05u;
inline constexpr uint8_t ANER = 0x06u;
inline constexpr uint8_t CTRL1000 = 0x09u;
inline constexpr uint8_t STAT1000 = 0x0Au;
inline constexpr uint8_t EXTSR = 0x0Fu;
inline constexpr uint8_t M1011_PHY_STATUS = 0x11u;
inline constexpr uint8_t PAGE_ADDR = 0x16u;
}  // namespace phy_reg

namespace phy_bmcr {
inline constexpr uint16_t RESET = 1u << 15;
inline constexpr uint16_t LOOPBACK = 1u << 14;
inline constexpr uint16_t SPEED_LSB = 1u << 13;
inline constexpr uint16_t AN_EN = 1u << 12;
inline constexpr uint16_t POWER_DOWN = 1u << 11;
inline constexpr uint16_t ISOLATE = 1u << 10;
inline constexpr uint16_t RESTART_AN = 1u << 9;
inline constexpr uint16_t DUPLEX = 1u << 8;
inline constexpr uint16_t COL_TEST = 1u << 7;
inline constexpr uint16_t SPEED_MSB = 1u << 6;

inline constexpr uint16_t DEFAULT_VAL = 0x1140u;
inline constexpr uint16_t WRITABLE_MASK =
    LOOPBACK | SPEED_LSB | AN_EN | POWER_DOWN | ISOLATE | DUPLEX | COL_TEST | SPEED_MSB;
}  // namespace phy_bmcr

namespace phy_bmsr {
inline constexpr uint16_t LINK_UP_DEFAULT = 0x796Du;
inline constexpr uint16_t AN_COMPLETE = 1u << 5;
inline constexpr uint16_t LINK_STATUS = 1u << 2;
}  // namespace phy_bmsr

namespace phy_id {
inline constexpr uint16_t MARVELL_PHYID1 = 0x0141u;
inline constexpr uint16_t M88E1512_PHYID2 = 0x0DD1u;
}  // namespace phy_id

class Phy88E1512 {
public:
    explicit Phy88E1512(uint8_t phy_addr = 0u) noexcept
        : phy_addr_(static_cast<uint8_t>(phy_addr & 0x1Fu)) {
        reset();
    }

    void reset() noexcept {
        bmcr_ = phy_bmcr::DEFAULT_VAL;
        anar_ = 0x01E1u;
        ctrl1000_ = 0x0200u;
        page_addr_ = 0x0000u;
    }

    [[nodiscard]] uint8_t phy_addr() const noexcept { return phy_addr_; }

    void set_link_up(bool up) noexcept { link_up_ = up; }
    [[nodiscard]] bool link_up() const noexcept { return link_up_; }

    [[nodiscard]] uint16_t read(uint8_t phy_addr, uint8_t reg_addr) const noexcept {
        if (phy_addr != phy_addr_) {
            return 0xFFFFu;
        }
        switch (reg_addr & 0x1Fu) {
        case phy_reg::BMCR:
            return bmcr_;
        case phy_reg::BMSR: {
            uint16_t bmsr = phy_bmsr::LINK_UP_DEFAULT;
            if (!link_up_) {
                bmsr &= static_cast<uint16_t>(~(phy_bmsr::LINK_STATUS | phy_bmsr::AN_COMPLETE));
            } else if ((bmcr_ & phy_bmcr::AN_EN) == 0u) {
                bmsr &= static_cast<uint16_t>(~phy_bmsr::AN_COMPLETE);
            }
            return bmsr;
        }
        case phy_reg::PHYID1:
            return phy_id::MARVELL_PHYID1;
        case phy_reg::PHYID2:
            return phy_id::M88E1512_PHYID2;
        case phy_reg::ANAR:
            return anar_;
        case phy_reg::ANLPAR:
            return link_up_ ? 0xCDE1u : 0x0000u;
        case phy_reg::ANER:
            return 0x000Du;
        case phy_reg::CTRL1000:
            return ctrl1000_;
        case phy_reg::STAT1000:
            return link_up_ ? 0x3800u : 0x0000u;
        case phy_reg::EXTSR:
            return 0x3000u;
        case phy_reg::M1011_PHY_STATUS:
            if (page_addr_ != 0u) {
                return 0x0000u;
            }
            return link_up_ ? 0xAC0Cu : 0x0000u;
        case phy_reg::PAGE_ADDR:
            return page_addr_;
        default:
            return 0x0000u;
        }
    }

    void write(uint8_t phy_addr, uint8_t reg_addr, uint16_t value) noexcept {
        if (phy_addr != phy_addr_) {
            return;
        }
        switch (reg_addr & 0x1Fu) {
        case phy_reg::BMCR:
            if ((value & phy_bmcr::RESET) != 0u) {
                reset();
            } else {
                bmcr_ = static_cast<uint16_t>(value & phy_bmcr::WRITABLE_MASK);
            }
            break;
        case phy_reg::ANAR:
            anar_ = value;
            break;
        case phy_reg::CTRL1000:
            ctrl1000_ = value;
            break;
        case phy_reg::PAGE_ADDR:
            page_addr_ = value;
            break;
        default:
            break;
        }
    }

private:
    uint8_t phy_addr_{0u};
    bool link_up_{true};
    uint16_t bmcr_{phy_bmcr::DEFAULT_VAL};
    uint16_t anar_{0x01E1u};
    uint16_t ctrl1000_{0x0200u};
    uint16_t page_addr_{0x0000u};
};

}  // namespace vzlab::gem
