#include "gem/cadence_gem.hpp"

#include <tlm_utils/simple_initiator_socket.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace vzlab::gem;

void check(bool cond, const char* msg) {
    if (!cond) {
        throw std::runtime_error(msg);
    }
}

class GemTestBench : public sc_core::sc_module {
public:
    tlm_utils::simple_initiator_socket<GemTestBench> init0{"init0"};
    tlm_utils::simple_initiator_socket<GemTestBench> init1{"init1"};
    sc_core::sc_signal<bool> reset_n{"reset_n"};
    sc_core::sc_signal<bool> irq0{"irq0"};
    sc_core::sc_signal<bool> irq1{"irq1"};
    CadenceGem gem0{"gem0", CadenceGem::Config{GEM0_BASE, 0u, 0x08000000ULL}};
    CadenceGem gem1{"gem1", CadenceGem::Config{GEM1_BASE, 7u, 0x08000000ULL}};

    SC_HAS_PROCESS(GemTestBench);
    GemTestBench(sc_core::sc_module_name name, std::string target_case)
        : sc_core::sc_module(name),
          target_case_(std::move(target_case)) {
        gem0.reset_n(reset_n);
        gem0.irq(irq0);
        init0.bind(gem0.target);

        gem1.reset_n(reset_n);
        gem1.irq(irq1);
        init1.bind(gem1.target);

        SC_THREAD(run);
    }

    [[nodiscard]] bool passed() const noexcept { return passed_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    tlm::tlm_response_status tx_raw(
        tlm_utils::simple_initiator_socket<GemTestBench>& sock,
        tlm::tlm_command cmd,
        uint64_t addr,
        unsigned char* data_ptr,
        unsigned data_len,
        unsigned streaming_width,
        unsigned char* be_ptr = nullptr,
        unsigned be_len = 0u) {
        tlm::tlm_generic_payload payload;
        sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
        payload.set_command(cmd);
        payload.set_address(addr);
        payload.set_data_ptr(data_ptr);
        payload.set_data_length(data_len);
        payload.set_streaming_width(streaming_width);
        payload.set_byte_enable_ptr(be_ptr);
        payload.set_byte_enable_length(be_len);
        sock->b_transport(payload, delay);
        return payload.get_response_status();
    }

    uint32_t read32(tlm_utils::simple_initiator_socket<GemTestBench>& sock, uint32_t offset) {
        uint32_t val = 0u;
        const auto status = tx_raw(
            sock,
            tlm::TLM_READ_COMMAND,
            offset,
            reinterpret_cast<unsigned char*>(&val),
            4u,
            4u);
        check(status == tlm::TLM_OK_RESPONSE, "ASSERT TLM read status OK");
        return val;
    }

    void write32(tlm_utils::simple_initiator_socket<GemTestBench>& sock, uint32_t offset, uint32_t val) {
        const auto status = tx_raw(
            sock,
            tlm::TLM_WRITE_COMMAND,
            offset,
            reinterpret_cast<unsigned char*>(&val),
            4u,
            4u);
        check(status == tlm::TLM_OK_RESPONSE, "ASSERT TLM write status OK");
    }

    void pulse_reset() {
        reset_n.write(false);
        sc_core::wait(10, sc_core::SC_NS);
        reset_n.write(true);
        sc_core::wait(10, sc_core::SC_NS);
    }

    void test_regs_reset_rw() {
        static_assert(GEM0_BASE == 0xE000B000u && GEM0_SPAN == 0x1000u && GEM0_SPI == 22u && GEM0_IRQ == 54u);
        static_assert(GEM1_BASE == 0xE000C000u && GEM1_SPAN == 0x1000u && GEM1_SPI == 45u && GEM1_IRQ == 77u);

        check(read32(init0, reg::NWCTRL) == 0x00000000u, "ASSERT NWCTRL reset");
        check(read32(init0, reg::NWCFG) == 0x00080000u, "ASSERT NWCFG reset");
        check(read32(init0, reg::NWSR) == 0x00000004u, "ASSERT NWSR reset");
        check(read32(init0, reg::USERIO) == 0x00000000u, "ASSERT USERIO reset");
        check(read32(init0, reg::DMACFG) == 0x00020784u, "ASSERT DMACFG reset");
        check(read32(init0, reg::TXSR) == 0x00000000u, "ASSERT TXSR reset");
        check(read32(init0, reg::RBQP) == 0x00000000u, "ASSERT RBQP reset");
        check(read32(init0, reg::TBQP) == 0x00000000u, "ASSERT TBQP reset");
        check(read32(init0, reg::RXSR) == 0x00000000u, "ASSERT RXSR reset");
        check(read32(init0, reg::ISR) == 0x00000000u, "ASSERT ISR reset");
        check(read32(init0, reg::IER) == 0x00000000u, "ASSERT IER reads zero");
        check(read32(init0, reg::IDR) == 0x00000000u, "ASSERT IDR reads zero");
        check(read32(init0, reg::IMR) == 0x07FFFFFFu, "ASSERT IMR reset");
        check(read32(init0, reg::PHYMNT) == 0x00000000u, "ASSERT PHYMNT reset");
        check(read32(init0, reg::HASHB) == 0x00000000u, "ASSERT HASHB reset");
        check(read32(init0, reg::HASHT) == 0x00000000u, "ASSERT HASHT reset");
        for (uint32_t off = reg::SAB1; off <= reg::SAT4; off += 4u) {
            check(read32(init0, off) == 0x00000000u, "ASSERT SAB/SAT reset");
        }
        check(read32(init0, reg::DESIGNCFG_DEBUG1) == 0x00201100u, "ASSERT DESIGNCFG_DEBUG1 reset");
        check(read32(init0, reg::DCFG1) == 0x00000001u, "ASSERT DCFG1 value");
        check(read32(init0, reg::DCFG2) == 0x00000101u, "ASSERT DCFG2 value");
        check(read32(init0, reg::DCFG6) == 0x00000000u, "ASSERT DCFG6 value");
        for (uint32_t off = reg::STATS_START; off <= reg::STATS_END; off += 4u) {
            check(read32(init0, off) == 0x00000000u, "ASSERT stats stub reset");
        }

        // NWCTRL: persistent bits hold, self-clearing bits clear.
        const uint32_t persistent =
            nwctrl::LB | nwctrl::LBL | nwctrl::RXEN | nwctrl::TXEN |
            nwctrl::MDEN | nwctrl::WESTAT | nwctrl::BP;
        const uint32_t self_clear =
            nwctrl::CLRSTAT | nwctrl::INCSTAT | nwctrl::TXSTART |
            nwctrl::THALT | nwctrl::TPF | nwctrl::TZQ;
        write32(init0, reg::NWCTRL, persistent | self_clear);
        check(read32(init0, reg::NWCTRL) == persistent, "ASSERT NWCTRL self-clear & persistent bits");

        // Standard R/W registers.
        write32(init0, reg::NWCFG, nwcfg::GBE | nwcfg::FD | nwcfg::RXCOEN | nwcfg::RFCS | (2u << nwcfg::CLK_SHIFT));
        check(read32(init0, reg::NWCFG) == (nwcfg::GBE | nwcfg::FD | nwcfg::RXCOEN | nwcfg::RFCS | (2u << nwcfg::CLK_SHIFT)),
              "ASSERT NWCFG R/W");
        write32(init0, reg::USERIO, 0xCAFEBABEu);
        check(read32(init0, reg::USERIO) == 0xCAFEBABEu, "ASSERT USERIO R/W");
        write32(init0, reg::DMACFG, 0x00100F84u);
        check(read32(init0, reg::DMACFG) == 0x00100F84u, "ASSERT DMACFG R/W");
        write32(init0, reg::RBQP, 0x01001000u);
        write32(init0, reg::TBQP, 0x01002000u);
        check(read32(init0, reg::RBQP) == 0x01001000u, "ASSERT RBQP R/W");
        check(read32(init0, reg::TBQP) == 0x01002000u, "ASSERT TBQP R/W");
        write32(init0, reg::HASHB, 0x11223344u);
        write32(init0, reg::HASHT, 0x55667788u);
        check(read32(init0, reg::HASHB) == 0x11223344u, "ASSERT HASHB R/W");
        check(read32(init0, reg::HASHT) == 0x55667788u, "ASSERT HASHT R/W");
        write32(init0, reg::SAB1, 0x04030201u);
        write32(init0, reg::SAT1, 0x00000605u);
        write32(init0, reg::SAB4, 0xAABBCCDDu);
        write32(init0, reg::SAT4, 0x0000EEFFu);
        check(read32(init0, reg::SAB1) == 0x04030201u, "ASSERT SAB1 R/W");
        check(read32(init0, reg::SAT1) == 0x00000605u, "ASSERT SAT1 R/W");
        check(read32(init0, reg::SAB4) == 0xAABBCCDDu, "ASSERT SAB4 R/W");
        check(read32(init0, reg::SAT4) == 0x0000EEFFu, "ASSERT SAT4 R/W");

        // RO registers ignore writes.
        write32(init0, reg::NWSR, 0xFFFFFFFFu);
        write32(init0, reg::IMR, 0x00000000u);
        write32(init0, reg::DESIGNCFG_DEBUG1, 0xDEADBEEFu);
        write32(init0, reg::DCFG1, 0xDEADBEEFu);
        write32(init0, reg::DCFG2, 0xDEADBEEFu);
        write32(init0, reg::DCFG6, 0xDEADBEEFu);
        write32(init0, reg::STATS_START, 0x12345678u);
        check(read32(init0, reg::NWSR) == 0x00000004u, "ASSERT NWSR RO");
        check(read32(init0, reg::IMR) == 0x07FFFFFFu, "ASSERT IMR RO");
        check(read32(init0, reg::DESIGNCFG_DEBUG1) == 0x00201100u, "ASSERT DESIGNCFG_DEBUG1 RO");
        check(read32(init0, reg::DCFG1) == 0x00000001u, "ASSERT DCFG1 RO");
        check(read32(init0, reg::DCFG2) == 0x00000101u, "ASSERT DCFG2 RO");
        check(read32(init0, reg::DCFG6) == 0x00000000u, "ASSERT DCFG6 RO");
        check(read32(init0, reg::STATS_START) == 0x00000000u, "ASSERT stats RO");

        // Active-low reset restores registers.
        pulse_reset();
        check(read32(init0, reg::NWCTRL) == 0x00000000u, "ASSERT NWCTRL post-reset");
        check(read32(init0, reg::NWCFG) == 0x00080000u, "ASSERT NWCFG post-reset");
        check(read32(init0, reg::DMACFG) == 0x00020784u, "ASSERT DMACFG post-reset");
        check(read32(init0, reg::RBQP) == 0x00000000u, "ASSERT RBQP post-reset");
        check(read32(init0, reg::SAB1) == 0x00000000u, "ASSERT SAB1 post-reset");
    }

    void test_regs_ier_idr_imr() {
        check(read32(init0, reg::IMR) == isr::IMR_MASK, "ASSERT initial IMR all masked");
        check(!irq0.read(), "ASSERT initial IRQ low");

        // Raise masked interrupt -> ISR stays 0 and IRQ remains low.
        gem0.raise_irq_bits(isr::TCOMP | isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == 0u, "ASSERT masked interrupt does not latch into ISR");
        check(!irq0.read(), "ASSERT masked interrupt does not drive IRQ");

        // Unmask TCOMP via IER (WO, reads 0), then raise TCOMP | RCOMP -> only TCOMP latches.
        write32(init0, reg::IER, isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::IER) == 0u, "ASSERT IER reads 0");
        check(read32(init0, reg::IMR) == (isr::IMR_MASK & ~isr::TCOMP), "ASSERT IER clears IMR bit");
        check(!irq0.read(), "ASSERT IRQ remains low before unmasked event");
        gem0.raise_irq_bits(isr::TCOMP | isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == isr::TCOMP, "ASSERT only unmasked TCOMP latches in ISR");
        check(irq0.read(), "ASSERT unmasked pending TCOMP drives IRQ high");

        // Mask TCOMP back via IDR (WO, reads 0) -> IRQ drops while ISR retains TCOMP.
        write32(init0, reg::IDR, isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::IDR) == 0u, "ASSERT IDR reads 0");
        check(read32(init0, reg::IMR) == isr::IMR_MASK, "ASSERT IDR sets IMR bit");
        check(read32(init0, reg::ISR) == isr::TCOMP, "ASSERT ISR retains TCOMP after masking");
        check(!irq0.read(), "ASSERT masking TCOMP drops IRQ low");

        // Writing 0xFFFFFFFF to IER only clears bits within IMR_MASK; IDR restores IMR_MASK.
        write32(init0, reg::IER, 0xFFFFFFFFu);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::IMR) == 0u, "ASSERT IER clears all mask bits");
        check(irq0.read(), "ASSERT IRQ active when unmasked");
        write32(init0, reg::IDR, 0xFFFFFFFFu);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::IMR) == isr::IMR_MASK, "ASSERT IDR clamps to IMR_MASK");
        check(!irq0.read(), "ASSERT IRQ low when all masked");

        // Regression check for Linux macb_interrupt(): masked MDIO PHYMNT must not latch phantom MFD.
        write32(init0, reg::ISR, isr::IMR_MASK);
        write32(init0, reg::IER, isr::TCOMP);
        write32(init0, reg::NWCTRL, nwctrl::MDEN);
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
        gem0.raise_irq_bits(isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == isr::TCOMP,
              "ASSERT masked MDIO PHYMNT does not latch phantom MFD");
        check(irq0.read(), "ASSERT unmasked TCOMP drives IRQ high");
        write32(init0, reg::ISR, isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == 0u, "ASSERT W1C TCOMP clears ISR completely");
        check(!irq0.read(), "ASSERT IRQ drops low after W1C TCOMP");

        // Active-low reset drops IRQ and restores IMR.
        write32(init0, reg::IER, isr::RCOMP);
        gem0.raise_irq_bits(isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(irq0.read(), "ASSERT IRQ high before reset");
        reset_n.write(false);
        sc_core::wait(5, sc_core::SC_NS);
        check(!irq0.read(), "ASSERT IRQ deasserts during reset_n low");
        reset_n.write(true);
        sc_core::wait(5, sc_core::SC_NS);
        check(read32(init0, reg::IMR) == isr::IMR_MASK, "ASSERT IMR restored after reset");
        check(read32(init0, reg::ISR) == 0u, "ASSERT ISR cleared after reset");
    }

    void test_regs_w1c_status() {
        // ISR R/W1C and read non-destructive check (masked MFD is ignored).
        write32(init0, reg::IER, isr::RCOMP | isr::TCOMP);
        gem0.raise_irq_bits(isr::RCOMP | isr::TCOMP | isr::MFD);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == (isr::RCOMP | isr::TCOMP), "ASSERT only unmasked ISR bits set");
        check(read32(init0, reg::ISR) == (isr::RCOMP | isr::TCOMP), "ASSERT ISR read does not clear");
        check(irq0.read(), "ASSERT IRQ active with unmasked ISR");

        write32(init0, reg::ISR, 0u);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == (isr::RCOMP | isr::TCOMP), "ASSERT ISR W1C ignores 0");

        write32(init0, reg::ISR, isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == isr::TCOMP, "ASSERT ISR W1C clears only RCOMP");
        check(irq0.read(), "ASSERT IRQ stays high while TCOMP remains set");

        write32(init0, reg::ISR, isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == 0u, "ASSERT ISR cleared after W1C TCOMP");
        check(!irq0.read(), "ASSERT IRQ drops when unmasked bits cleared");

        // TXSR R/W1C (TGO is RO).
        gem0.set_txsr_bits(txsr::UBR | txsr::COL | txsr::TGO | txsr::COMP | txsr::HRESP);
        check(read32(init0, reg::TXSR) == (txsr::UBR | txsr::COL | txsr::TGO | txsr::COMP | txsr::HRESP),
              "ASSERT TXSR initial set");
        write32(init0, reg::TXSR, txsr::UBR | txsr::COMP | txsr::TGO);
        check(read32(init0, reg::TXSR) == (txsr::COL | txsr::TGO | txsr::HRESP),
              "ASSERT TXSR W1C clears UBR/COMP while keeping RO TGO");
        write32(init0, reg::TXSR, txsr::COL | txsr::HRESP);
        check(read32(init0, reg::TXSR) == txsr::TGO, "ASSERT TXSR clears remaining W1C bits");

        // RXSR R/W1C.
        gem0.set_rxsr_bits(rxsr::BNA | rxsr::REC | rxsr::OVR | rxsr::HNO);
        write32(init0, reg::RXSR, rxsr::BNA | rxsr::OVR);
        check(read32(init0, reg::RXSR) == (rxsr::REC | rxsr::HNO), "ASSERT RXSR partial W1C");
        write32(init0, reg::RXSR, rxsr::REC | rxsr::HNO);
        check(read32(init0, reg::RXSR) == 0u, "ASSERT RXSR full W1C");
    }

    void test_mdio_phy_id() {
        // With MDEN=0, PHYMNT read must not trigger MDIO or set ISR.MFD.
        write32(init0, reg::IER, isr::MFD);
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check((read32(init0, reg::ISR) & isr::MFD) == 0u, "ASSERT MDEN=0 suppresses MDIO");
        check(!irq0.read(), "ASSERT IRQ low when MDEN=0");

        // Enable MDEN, test invalid SOF / MUST10 frames do not execute MDIO.
        write32(init0, reg::NWCTRL, nwctrl::MDEN);
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1) & ~phymnt::SOF_MASK);
        check((read32(init0, reg::ISR) & isr::MFD) == 0u, "ASSERT bad SOF ignored");
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1) & ~phymnt::MUST10_MASK);
        check((read32(init0, reg::ISR) & isr::MFD) == 0u, "ASSERT bad MUST10 ignored");

        // Valid PHYID1 read on gem0 (phy_addr=0).
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0141u, "ASSERT PHYID1 == 0x0141");
        check((read32(init0, reg::NWSR) & nwsr::IDLE) != 0u, "ASSERT NWSR IDLE set");
        check((read32(init0, reg::ISR) & isr::MFD) != 0u, "ASSERT ISR MFD set");
        check(irq0.read(), "ASSERT IRQ asserted on MFD");
        write32(init0, reg::ISR, isr::MFD);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(!irq0.read(), "ASSERT IRQ cleared after W1C MFD");

        // Valid PHYID2, EXTSR, M1011_PHY_STATUS reads.
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID2));
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0DD1u, "ASSERT PHYID2 == 0x0DD1");
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::EXTSR));
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0x3000u, "ASSERT EXTSR == 0x3000");
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::M1011_PHY_STATUS));
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0xAC0Cu, "ASSERT M1011_PHY_STATUS == 0xAC0C");

        // Non-matching PHY address returns 0xFFFF.
        write32(init0, reg::PHYMNT, encode_phymnt(true, 1u, phy_reg::PHYID1));
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0xFFFFu, "ASSERT wrong PHY addr returns 0xFFFF");

        // Non-zero configured PHY address on gem1 (phy_addr=7).
        write32(init1, reg::NWCTRL, nwctrl::MDEN);
        write32(init1, reg::PHYMNT, encode_phymnt(true, 7u, phy_reg::PHYID1));
        check((read32(init1, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0141u, "ASSERT gem1 PHY7 PHYID1");
        write32(init1, reg::PHYMNT, encode_phymnt(true, 7u, phy_reg::PHYID2));
        check((read32(init1, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0DD1u, "ASSERT gem1 PHY7 PHYID2");
        write32(init1, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
        check((read32(init1, reg::PHYMNT) & phymnt::DATA_MASK) == 0xFFFFu, "ASSERT gem1 PHY0 returns 0xFFFF");
    }

    void test_mdio_autoneg_link() {
        write32(init0, reg::NWCTRL, nwctrl::MDEN);

        auto mdio_read = [&](uint8_t reg_addr) -> uint16_t {
            write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, reg_addr));
            return static_cast<uint16_t>(read32(init0, reg::PHYMNT) & phymnt::DATA_MASK);
        };
        auto mdio_write = [&](uint8_t reg_addr, uint16_t val) {
            write32(init0, reg::PHYMNT, encode_phymnt(false, 0u, reg_addr, val));
        };

        check(mdio_read(phy_reg::BMCR) == 0x1140u, "ASSERT BMCR default 0x1140");
        check(mdio_read(phy_reg::BMSR) == 0x796Du, "ASSERT BMSR link-up default 0x796D");
        check(mdio_read(phy_reg::ANAR) == 0x01E1u, "ASSERT ANAR default 0x01E1");
        check(mdio_read(phy_reg::ANLPAR) == 0xCDE1u, "ASSERT ANLPAR link-up 0xCDE1");
        check(mdio_read(phy_reg::ANER) == 0x000Du, "ASSERT ANER default 0x000D");
        check(mdio_read(phy_reg::CTRL1000) == 0x0200u, "ASSERT CTRL1000 default 0x0200");
        check(mdio_read(phy_reg::STAT1000) == 0x3800u, "ASSERT STAT1000 link-up 0x3800");
        check(mdio_read(phy_reg::PAGE_ADDR) == 0x0000u, "ASSERT PAGE_ADDR default 0x0000");

        // Writable PHY registers update and RO PHY registers stay immutable.
        mdio_write(phy_reg::ANAR, 0x01A1u);
        mdio_write(phy_reg::CTRL1000, 0x0300u);
        mdio_write(phy_reg::PAGE_ADDR, 0x0002u);
        check(mdio_read(phy_reg::ANAR) == 0x01A1u, "ASSERT ANAR write persisted");
        check(mdio_read(phy_reg::CTRL1000) == 0x0300u, "ASSERT CTRL1000 write persisted");
        check(mdio_read(phy_reg::PAGE_ADDR) == 0x0002u, "ASSERT PAGE_ADDR write persisted");
        mdio_write(phy_reg::PAGE_ADDR, 0x0000u);

        mdio_write(phy_reg::PHYID1, 0x1234u);
        mdio_write(phy_reg::BMSR, 0x0000u);
        check(mdio_read(phy_reg::PHYID1) == 0x0141u, "ASSERT PHYID1 RO");
        check(mdio_read(phy_reg::BMSR) == 0x796Du, "ASSERT BMSR RO");

        // Dynamic link down/up reflection.
        gem0.phy().set_link_up(false);
        check(!gem0.phy().link_up(), "ASSERT phy link_up() false");
        const uint16_t bmsr_down = mdio_read(phy_reg::BMSR);
        check((bmsr_down & phy_bmsr::LINK_STATUS) == 0u, "ASSERT BMSR LINK_STATUS cleared on link down");
        check((bmsr_down & phy_bmsr::AN_COMPLETE) == 0u, "ASSERT BMSR AN_COMPLETE cleared on link down");
        check(mdio_read(phy_reg::ANLPAR) == 0x0000u, "ASSERT ANLPAR 0 on link down");
        check(mdio_read(phy_reg::STAT1000) == 0x0000u, "ASSERT STAT1000 0 on link down");
        check(mdio_read(phy_reg::M1011_PHY_STATUS) == 0x0000u, "ASSERT M1011 status 0 on link down");

        gem0.phy().set_link_up(true);
        check(gem0.phy().link_up(), "ASSERT phy link_up() true");
        check(mdio_read(phy_reg::BMSR) == 0x796Du, "ASSERT BMSR restored on link up");
        check(mdio_read(phy_reg::ANLPAR) == 0xCDE1u, "ASSERT ANLPAR restored on link up");
        check(mdio_read(phy_reg::STAT1000) == 0x3800u, "ASSERT STAT1000 restored on link up");
        check(mdio_read(phy_reg::M1011_PHY_STATUS) == 0xAC0Cu, "ASSERT M1011 status restored on link up");

        // BMCR RESTART_AN self-clears while LOOPBACK persists, then BMCR RESET resets PHY regs.
        mdio_write(phy_reg::BMCR, phy_bmcr::DEFAULT_VAL | phy_bmcr::LOOPBACK | phy_bmcr::RESTART_AN);
        check(mdio_read(phy_reg::BMCR) == (phy_bmcr::DEFAULT_VAL | phy_bmcr::LOOPBACK),
              "ASSERT BMCR RESTART_AN self-cleared and LOOPBACK persisted");

        mdio_write(phy_reg::BMCR, phy_bmcr::RESET);
        check(mdio_read(phy_reg::BMCR) == 0x1140u, "ASSERT BMCR soft reset self-clears and restores 0x1140");
        check(mdio_read(phy_reg::ANAR) == 0x01E1u, "ASSERT ANAR restored by BMCR.RESET");
        check(mdio_read(phy_reg::CTRL1000) == 0x0200u, "ASSERT CTRL1000 restored by BMCR.RESET");
    }

    void test_regs_invalid_access() {
        write32(init0, reg::RBQP, 0x12345000u);

        uint32_t data = 0xDEADBEEFu;
        auto* ptr = reinterpret_cast<unsigned char*>(&data);

        // Out-of-range offsets -> TLM_ADDRESS_ERROR_RESPONSE.
        for (const uint64_t bad_addr : {0x1000ULL, 0x1004ULL, 0x2000ULL, 0xFFFFFFFFULL}) {
            check(tx_raw(init0, tlm::TLM_READ_COMMAND, bad_addr, ptr, 4u, 4u) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT out-of-range read error");
            check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, bad_addr, ptr, 4u, 4u) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT out-of-range write error");
        }

        // Unaligned offsets -> TLM_ADDRESS_ERROR_RESPONSE.
        for (const uint64_t unaligned : {0x019ULL, 0x01AULL, 0x01BULL}) {
            check(tx_raw(init0, tlm::TLM_READ_COMMAND, unaligned, ptr, 4u, 4u) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT unaligned read error");
            check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, unaligned, ptr, 4u, 4u) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT unaligned write error");
        }

        // Unsupported data length, streaming width, null data pointer, or command -> TLM_BURST_ERROR_RESPONSE.
        for (const unsigned bad_len : {0u, 1u, 2u, 8u}) {
            std::array<unsigned char, 8> buf{};
            check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, buf.data(), bad_len, bad_len) ==
                      tlm::TLM_BURST_ERROR_RESPONSE,
                  "ASSERT unsupported data_length error");
        }
        check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, ptr, 4u, 2u) == tlm::TLM_BURST_ERROR_RESPONSE,
              "ASSERT unsupported streaming_width error");
        check(tx_raw(init0, tlm::TLM_READ_COMMAND, reg::RBQP, nullptr, 4u, 4u) == tlm::TLM_BURST_ERROR_RESPONSE,
              "ASSERT nullptr data_ptr error");
        check(tx_raw(init0, tlm::TLM_IGNORE_COMMAND, reg::RBQP, ptr, 4u, 4u) == tlm::TLM_BURST_ERROR_RESPONSE,
              "ASSERT unsupported TLM command error");

        // Unsupported / partial byte enables -> TLM_BYTE_ENABLE_ERROR_RESPONSE.
        std::array<unsigned char, 4> partial_be{0xFFu, 0x00u, 0xFFu, 0x00u};
        std::array<unsigned char, 4> invalid_be{0x7Fu, 0xFFu, 0xFFu, 0xFFu};
        std::array<unsigned char, 4> full_be{0xFFu, 0xFFu, 0xFFu, 0xFFu};
        check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, ptr, 4u, 4u, partial_be.data(), 4u) ==
                  tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,
              "ASSERT partial byte enable rejected");
        check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, ptr, 4u, 4u, invalid_be.data(), 4u) ==
                  tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,
              "ASSERT non-0xFF byte enable rejected");
        check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, ptr, 4u, 4u, full_be.data(), 2u) ==
                  tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,
              "ASSERT short byte_enable_length rejected");
        check(tx_raw(init0, tlm::TLM_WRITE_COMMAND, reg::RBQP, ptr, 4u, 4u, nullptr, 4u) ==
                  tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,
              "ASSERT nullptr byte_enable_ptr with non-zero length rejected");

        // Valid all-0xFF 4-byte enable read works, and state remained preserved across all prior errors.
        uint32_t readback = 0u;
        check(tx_raw(init0, tlm::TLM_READ_COMMAND, reg::RBQP, reinterpret_cast<unsigned char*>(&readback),
                     4u, 4u, full_be.data(), 4u) == tlm::TLM_OK_RESPONSE,
              "ASSERT full 4-byte 0xFF enable read succeeds");
        check(readback == 0x12345000u, "ASSERT invalid accesses preserve unrelated state");
    }

    void run_case(std::string_view name) {
        pulse_reset();
        if (name == "regs-reset-rw") {
            test_regs_reset_rw();
        } else if (name == "regs-ier-idr-imr") {
            test_regs_ier_idr_imr();
        } else if (name == "regs-w1c-status") {
            test_regs_w1c_status();
        } else if (name == "mdio-phy-id") {
            test_mdio_phy_id();
        } else if (name == "mdio-autoneg-link") {
            test_mdio_autoneg_link();
        } else if (name == "regs-invalid-access") {
            test_regs_invalid_access();
        } else {
            throw std::runtime_error("ASSERT unknown test case");
        }
    }

    void run() {
        try {
            if (target_case_.empty()) {
                for (const char* name : {
                         "regs-reset-rw",
                         "regs-ier-idr-imr",
                         "regs-w1c-status",
                         "mdio-phy-id",
                         "mdio-autoneg-link",
                         "regs-invalid-access"}) {
                    run_case(name);
                }
            } else {
                run_case(target_case_);
            }
            passed_ = true;
        } catch (const std::exception& e) {
            error_ = e.what();
        }
        sc_core::sc_stop();
    }

    std::string target_case_;
    std::string error_;
    bool passed_{false};
};

}  // namespace

int sc_main(int argc, char** argv) {
    sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
    std::string case_name;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--case" && i + 1 < argc) {
            case_name = argv[++i];
        } else {
            std::cerr << "Usage: vzlab-gem-tests [--case <name>]\n";
            return 2;
        }
    }

    GemTestBench tb("tb", case_name);
    sc_core::sc_start();
    if (!tb.passed()) {
        std::cerr << (tb.error().empty() ? "ASSERT test failed" : tb.error()) << '\n';
        return 1;
    }
    std::cout << "PASS " << (case_name.empty() ? "all" : case_name) << '\n';
    return 0;
}
