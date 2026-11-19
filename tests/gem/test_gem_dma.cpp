#include "gem/cadence_gem.hpp"

#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vzlab::gem;

void check(bool cond, const char* msg) {
    if (!cond) {
        throw std::runtime_error(msg);
    }
}

class TestDdrRam : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<TestDdrRam> target{"target"};

    explicit TestDdrRam(
        sc_core::sc_module_name name,
        std::size_t size_bytes = 0x100000u)
        : sc_core::sc_module(name),
          mem_(size_bytes, 0u) {
        target.register_b_transport(this, &TestDdrRam::b_transport);
    }

    [[nodiscard]] uint64_t size() const noexcept { return static_cast<uint64_t>(mem_.size()); }

    void set_access_delay(sc_core::sc_time delay) noexcept { access_delay_ = delay; }

    void clear(uint8_t fill = 0u) noexcept {
        std::fill(mem_.begin(), mem_.end(), fill);
    }

    void write_bytes(uint32_t addr, const std::vector<uint8_t>& data) {
        check(in_ddr_range(addr, data.size(), 0ULL, size()), "ASSERT TestDdrRam write_bytes in range");
        if (!data.empty()) {
            std::memcpy(mem_.data() + addr, data.data(), data.size());
        }
    }

    [[nodiscard]] std::vector<uint8_t> read_bytes(uint32_t addr, std::size_t len) const {
        check(in_ddr_range(addr, len, 0ULL, size()), "ASSERT TestDdrRam read_bytes in range");
        std::vector<uint8_t> out(len);
        if (len > 0u) {
            std::memcpy(out.data(), mem_.data() + addr, len);
        }
        return out;
    }

    void write_u32(uint32_t addr, uint32_t value) {
        check(in_ddr_range(addr, 4u, 0ULL, size()), "ASSERT TestDdrRam write_u32 in range");
        mem_[addr + 0u] = static_cast<uint8_t>(value & 0xFFu);
        mem_[addr + 1u] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
        mem_[addr + 2u] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
        mem_[addr + 3u] = static_cast<uint8_t>((value >> 24u) & 0xFFu);
    }

    [[nodiscard]] uint32_t read_u32(uint32_t addr) const {
        check(in_ddr_range(addr, 4u, 0ULL, size()), "ASSERT TestDdrRam read_u32 in range");
        return static_cast<uint32_t>(mem_[addr + 0u]) |
               (static_cast<uint32_t>(mem_[addr + 1u]) << 8u) |
               (static_cast<uint32_t>(mem_[addr + 2u]) << 16u) |
               (static_cast<uint32_t>(mem_[addr + 3u]) << 24u);
    }

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
        const auto addr = trans.get_address();
        const auto len = trans.get_data_length();
        auto* ptr = trans.get_data_ptr();

        if (!in_ddr_range(addr, len, 0ULL, size())) {
            trans.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
            return;
        }
        if (ptr == nullptr || trans.get_byte_enable_ptr() != nullptr ||
            trans.get_streaming_width() < len || (!trans.is_read() && !trans.is_write())) {
            trans.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
            return;
        }

        if (len > 0u) {
            if (trans.is_read()) {
                std::memcpy(ptr, mem_.data() + addr, len);
            } else {
                std::memcpy(mem_.data() + addr, ptr, len);
            }
        }
        delay += access_delay_;
        trans.set_response_status(tlm::TLM_OK_RESPONSE);
    }

    std::vector<uint8_t> mem_;
    sc_core::sc_time access_delay_{sc_core::SC_ZERO_TIME};
};

std::vector<uint8_t> make_eth_frame(
    const std::array<uint8_t, 6>& dst,
    const std::array<uint8_t, 6>& src,
    uint16_t ethertype,
    std::size_t total_len,
    uint8_t seed) {
    std::vector<uint8_t> frame(total_len, 0u);
    for (std::size_t i = 0u; i < 6u && i < total_len; ++i) {
        frame[i] = dst[i];
    }
    for (std::size_t i = 0u; i < 6u && (6u + i) < total_len; ++i) {
        frame[6u + i] = src[i];
    }
    if (total_len >= 14u) {
        frame[12] = static_cast<uint8_t>((ethertype >> 8u) & 0xFFu);
        frame[13] = static_cast<uint8_t>(ethertype & 0xFFu);
    }
    for (std::size_t i = 14u; i < total_len; ++i) {
        frame[i] = static_cast<uint8_t>((seed + i) & 0xFFu);
    }
    return frame;
}

class GemDmaTestBench : public sc_core::sc_module {
public:
    static constexpr uint64_t kDdrSize = 0x100000ULL;

    tlm_utils::simple_initiator_socket<GemDmaTestBench> init0{"init0"};
    tlm_utils::simple_initiator_socket<GemDmaTestBench> init_unbound{"init_unbound"};
    sc_core::sc_signal<bool> reset_n{"reset_n"};
    sc_core::sc_signal<bool> irq0{"irq0"};
    sc_core::sc_signal<bool> irq_unbound{"irq_unbound"};
    TestDdrRam ram{"ram", static_cast<std::size_t>(kDdrSize)};
    CadenceGem gem0{"gem0", CadenceGem::Config{GEM0_BASE, 0u, kDdrSize}};
    CadenceGem gem_unbound{"gem_unbound", CadenceGem::Config{GEM1_BASE, 0u, kDdrSize}};

    SC_HAS_PROCESS(GemDmaTestBench);
    GemDmaTestBench(sc_core::sc_module_name name, std::string target_case)
        : sc_core::sc_module(name),
          target_case_(std::move(target_case)) {
        gem0.reset_n(reset_n);
        gem0.irq(irq0);
        init0.bind(gem0.target);
        gem0.dma.bind(ram.target);

        gem_unbound.reset_n(reset_n);
        gem_unbound.irq(irq_unbound);
        init_unbound.bind(gem_unbound.target);

        SC_THREAD(run);
    }

    [[nodiscard]] bool passed() const noexcept { return passed_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    uint32_t read32(tlm_utils::simple_initiator_socket<GemDmaTestBench>& sock, uint32_t offset) {
        uint32_t val = 0u;
        tlm::tlm_generic_payload trans;
        sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
        trans.set_command(tlm::TLM_READ_COMMAND);
        trans.set_address(offset);
        trans.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        trans.set_data_length(4u);
        trans.set_streaming_width(4u);
        sock->b_transport(trans, delay);
        check(trans.get_response_status() == tlm::TLM_OK_RESPONSE, "ASSERT GEM reg read OK");
        return val;
    }

    void write32(tlm_utils::simple_initiator_socket<GemDmaTestBench>& sock, uint32_t offset, uint32_t val) {
        tlm::tlm_generic_payload trans;
        sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
        trans.set_command(tlm::TLM_WRITE_COMMAND);
        trans.set_address(offset);
        trans.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        trans.set_data_length(4u);
        trans.set_streaming_width(4u);
        sock->b_transport(trans, delay);
        check(trans.get_response_status() == tlm::TLM_OK_RESPONSE, "ASSERT GEM reg write OK");
    }

    void reset_all() {
        ram.clear();
        ram.set_access_delay(sc_core::SC_ZERO_TIME);
        tx_captured_.clear();
        gem0.set_tx_sink([this](const std::vector<uint8_t>& frame) { tx_captured_.push_back(frame); });
        reset_n.write(false);
        sc_core::wait(10, sc_core::SC_NS);
        reset_n.write(true);
        sc_core::wait(10, sc_core::SC_NS);
    }

    void test_dma_tx_single() {
        ram.set_access_delay(sc_core::sc_time(1, sc_core::SC_NS));
        const auto frame = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0x00u, 0x0Au, 0x35u, 0x01u, 0x02u, 0x03u},
            0x0806u,
            60u,
            0x10u);

        const uint32_t bd_base = 0x1000u;
        const uint32_t buf_addr = 0x4000u;
        ram.write_bytes(buf_addr, frame);
        ram.write_u32(bd_base + 0u, buf_addr);
        ram.write_u32(bd_base + 4u, tx_bd::LAST_BUF | static_cast<uint32_t>(frame.size()));
        ram.write_u32(bd_base + 8u, 0u);
        ram.write_u32(bd_base + 12u, tx_bd::USED);

        write32(init0, reg::TBQP, bd_base);
        write32(init0, reg::IER, isr::TCOMP | isr::TXUBR);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);

        sc_core::wait(50, sc_core::SC_NS);

        check(tx_captured_.size() == 1u, "ASSERT single TX frame captured");
        check(tx_captured_[0] == frame, "ASSERT single TX frame bytes match DDR");
        check(ram.read_u32(bd_base + 4u) == (tx_bd::USED | tx_bd::LAST_BUF | 60u),
              "ASSERT TX BD USED bit set on completion");
        const uint32_t txsr_val = read32(init0, reg::TXSR);
        check((txsr_val & txsr::COMP) != 0u, "ASSERT TXSR.COMP set");
        check((txsr_val & txsr::TGO) == 0u, "ASSERT TXSR.TGO cleared after burst");
        check((read32(init0, reg::ISR) & isr::TCOMP) != 0u, "ASSERT ISR.TCOMP set");
        check(irq0.read(), "ASSERT IRQ asserted on TX completion");

        // Triggering TXSTART when next BD already has USED=1 sets TXUBR/UBR without sending.
        write32(init0, reg::ISR, isr::TCOMP);
        write32(init0, reg::TXSR, txsr::COMP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(tx_captured_.size() == 1u, "ASSERT USED=1 first BD does not transmit");
        check((read32(init0, reg::TXSR) & txsr::UBR) != 0u, "ASSERT TXSR.UBR set");
        check((read32(init0, reg::TXSR) & txsr::TGO) == 0u, "ASSERT TXSR.TGO cleared on UBR");
        check((read32(init0, reg::ISR) & isr::TXUBR) != 0u, "ASSERT ISR.TXUBR set");
        check(irq0.read(), "ASSERT IRQ asserted on TXUBR");
    }

    void test_dma_tx_scatter_wrap() {
        const auto frame1 = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            {0x00u, 0x0Au, 0x35u, 0x01u, 0x02u, 0x03u},
            0x0800u,
            64u,
            0x20u);
        const std::vector<uint8_t> frag0(frame1.begin(), frame1.begin() + 20);
        const std::vector<uint8_t> frag1(frame1.begin() + 20, frame1.end());

        const auto frame2 = make_eth_frame(
            {0x01u, 0x00u, 0x5Eu, 0x00u, 0x00u, 0x01u},
            {0x00u, 0x0Au, 0x35u, 0x01u, 0x02u, 0x03u},
            0x0800u,
            68u,
            0x50u);

        const uint32_t bd_base = 0x1000u;
        ram.write_bytes(0x5000u, frag0);
        ram.write_bytes(0x5100u, frag1);
        ram.write_bytes(0x5200u, frame2);

        // BD 0: fragment 0 of frame 1 (no LAST_BUF)
        ram.write_u32(bd_base + 0u, 0x5000u);
        ram.write_u32(bd_base + 4u, 20u);
        // BD 1: fragment 1 of frame 1 (LAST_BUF)
        ram.write_u32(bd_base + 8u, 0x5100u);
        ram.write_u32(bd_base + 12u, tx_bd::LAST_BUF | 44u);
        // BD 2: frame 2 with WRAP back to bd_base
        ram.write_u32(bd_base + 16u, 0x5200u);
        ram.write_u32(bd_base + 20u, tx_bd::WRAP | tx_bd::LAST_BUF | 68u);

        write32(init0, reg::TBQP, bd_base);
        write32(init0, reg::IER, isr::TCOMP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(tx_captured_.size() == 2u, "ASSERT scatter-gather burst emitted 2 frames");
        check(tx_captured_[0] == frame1, "ASSERT scatter-gather frame1 concatenated accurately");
        check(tx_captured_[1] == frame2, "ASSERT wrapped frame2 emitted accurately");
        check((ram.read_u32(bd_base + 4u) & tx_bd::USED) != 0u, "ASSERT first BD of frame1 marked USED");
        check((ram.read_u32(bd_base + 12u) & tx_bd::USED) == 0u, "ASSERT continuation BD keeps USED=0");
        check((ram.read_u32(bd_base + 20u) & tx_bd::USED) != 0u, "ASSERT frame2 BD marked USED");

        // Verify TX ring pointer wrapped back to bd_base: recycle BD 0 with loopback enabled.
        const auto frame3 = make_eth_frame(
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            {0x00u, 0x0Au, 0x35u, 0x01u, 0x02u, 0x03u},
            0x0800u,
            48u,
            0x80u);
        ram.write_bytes(0x5300u, frame3);
        ram.write_u32(bd_base + 0u, 0x5300u);
        ram.write_u32(bd_base + 4u, tx_bd::LAST_BUF | 48u);
        // Mark BD 1 USED so burst stops after BD 0.
        ram.write_u32(bd_base + 12u, tx_bd::USED);

        // Prepare RX BD at 0x2000 for loopback verification.
        ram.write_u32(0x2000u, 0x6000u | rx_bd::WRAP);
        ram.write_u32(0x2004u, 0u);
        write32(init0, reg::RBQP, 0x2000u);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::NWCTRL, nwctrl::LB | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(tx_captured_.size() == 3u && tx_captured_[2] == frame3, "ASSERT wrapped BD 0 transmitted frame3");
        check((ram.read_u32(0x2000u) & rx_bd::USED) != 0u, "ASSERT loopback frame received into RX BD");
        check((ram.read_u32(0x2004u) & rx_bd::LEN_MASK) == 48u, "ASSERT loopback RX length == 48");
        check(ram.read_bytes(0x6000u, 48u) == frame3, "ASSERT loopback RX DDR payload matches TX");
    }

    void test_dma_rx_single_flags() {
        const uint32_t rx_ring = 0x2000u;
        const uint32_t buf0 = 0x6000u;
        const uint32_t buf1 = 0x7000u;
        const uint32_t buf2 = 0x8000u;

        // Pre-fill RBOF headroom bytes with 0xAA to verify RBOF=2 offset preservation.
        ram.write_bytes(buf0, {0xAAu, 0xAAu, 0x55u, 0x55u});
        ram.write_u32(rx_ring + 0u, buf0);
        ram.write_u32(rx_ring + 4u, 0u);
        ram.write_u32(rx_ring + 8u, buf1);
        ram.write_u32(rx_ring + 12u, 0u);
        ram.write_u32(rx_ring + 16u, buf2 | rx_bd::WRAP);
        ram.write_u32(rx_ring + 20u, 0u);

        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCFG, (2u << nwcfg::RBOF_SHIFT) | nwcfg::RXCOEN);
        write32(init0, reg::IER, isr::RCOMP);

        // Write SAB1 first -> SA1 stays disabled until SAT1 is written.
        const std::array<uint8_t, 6> my_mac{0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u};
        write32(init0, reg::SAB1, 0x33221102u);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);

        const auto ucast_match = make_eth_frame(my_mac, {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01}, 0x0800u, 64u, 0x01u);
        check(gem0.enqueue_rx_frame(ucast_match), "ASSERT enqueue ucast before SAT1");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) == 0u,
              "ASSERT SA1 disabled after SAB1 write until SAT1 written");

        // Now write SAT1 to enable SA1 matching, and send mismatched + matched unicast.
        write32(init0, reg::SAT1, 0x00005544u);
        const auto ucast_other = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x99u},
            {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01},
            0x0800u,
            64u,
            0x02u);
        check(gem0.enqueue_rx_frame(ucast_other), "ASSERT enqueue mismatched ucast");
        check(gem0.enqueue_rx_frame(ucast_match), "ASSERT enqueue matched ucast");
        sc_core::wait(20, sc_core::SC_NS);

        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) != 0u, "ASSERT BD0 USED set for matching SA1");
        const uint32_t w1_bd0 = ram.read_u32(rx_ring + 4u);
        check((w1_bd0 & rx_bd::UCAST) != 0u, "ASSERT BD0 UCAST flag");
        check((w1_bd0 & (rx_bd::BCAST | rx_bd::MCAST)) == 0u, "ASSERT BD0 not BCAST/MCAST");
        check((w1_bd0 & (rx_bd::SOF_BIT | rx_bd::EOF_BIT)) == (rx_bd::SOF_BIT | rx_bd::EOF_BIT),
              "ASSERT BD0 SOF/EOF bits");
        check((w1_bd0 & rx_bd::LEN_MASK) == 64u, "ASSERT BD0 length == 64");
        check(ram.read_bytes(buf0, 2u) == std::vector<uint8_t>({0xAAu, 0xAAu}), "ASSERT RBOF=2 headroom preserved");
        check(ram.read_bytes(buf0 + 2u, 64u) == ucast_match, "ASSERT RBOF=2 payload written at buf+2");
        check((read32(init0, reg::RXSR) & rxsr::REC) != 0u, "ASSERT RXSR.REC set");
        check((read32(init0, reg::ISR) & isr::RCOMP) != 0u, "ASSERT ISR.RCOMP set");
        check(irq0.read(), "ASSERT IRQ raised on RX");

        // Broadcast frame accepted by default (NBC=0) into BD1; rejected when NBC=1.
        const auto bcast = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x02},
            0x0806u,
            60u,
            0x30u);
        write32(init0, reg::NWCFG, (2u << nwcfg::RBOF_SHIFT) | nwcfg::NBC);
        check(gem0.enqueue_rx_frame(bcast), "ASSERT enqueue bcast with NBC");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 8u) & rx_bd::USED) == 0u, "ASSERT NBC rejects broadcast");

        write32(init0, reg::NWCFG, (2u << nwcfg::RBOF_SHIFT));
        check(gem0.enqueue_rx_frame(bcast), "ASSERT enqueue bcast with NBC=0");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 8u) & rx_bd::USED) != 0u, "ASSERT BD1 USED set for broadcast");
        const uint32_t w1_bd1 = ram.read_u32(rx_ring + 12u);
        check((w1_bd1 & rx_bd::BCAST) != 0u && (w1_bd1 & rx_bd::LEN_MASK) == 60u, "ASSERT BD1 BCAST flag & len");
        check(ram.read_bytes(buf1 + 2u, 60u) == bcast, "ASSERT BD1 broadcast payload");

        // Multicast frame rejected when MTI=0/CAF=0, accepted when MTI=1 into BD2 (WRAP).
        const auto mcast = make_eth_frame(
            {0x01u, 0x00u, 0x5Eu, 0x00u, 0x00u, 0xFBu},
            {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x03},
            0x0800u,
            62u,
            0x40u);
        check(gem0.enqueue_rx_frame(mcast), "ASSERT enqueue mcast with MTI=0");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 16u) & rx_bd::USED) == 0u, "ASSERT MTI=0 rejects multicast");

        write32(init0, reg::NWCFG, (2u << nwcfg::RBOF_SHIFT) | nwcfg::MTI);
        check(gem0.enqueue_rx_frame(mcast), "ASSERT enqueue mcast with MTI=1");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 16u) & rx_bd::USED) != 0u, "ASSERT BD2 USED set for multicast");
        const uint32_t w1_bd2 = ram.read_u32(rx_ring + 20u);
        check((w1_bd2 & rx_bd::MCAST) != 0u && (w1_bd2 & rx_bd::LEN_MASK) == 62u, "ASSERT BD2 MCAST flag & len");
        check(ram.read_bytes(buf2 + 2u, 62u) == mcast, "ASSERT BD2 multicast payload");

        // Verify BD ring wrapped back to BD0 (now re-arm BD0 only and receive another frame).
        ram.write_u32(rx_ring + 0u, buf0);
        ram.write_u32(rx_ring + 4u, 0u);
        check(gem0.enqueue_rx_frame(ucast_match), "ASSERT enqueue after RX ring wrap");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) != 0u, "ASSERT RX ring wrapped to BD0");
    }

    void test_dma_rx_buffna_drop() {
        const uint32_t rx_ring = 0x2000u;
        const uint32_t buf0 = 0x6000u;
        const uint32_t buf1 = 0x7000u;

        // BD 0 already owned by software (USED=1), BD 1 is free (USED=0).
        ram.write_u32(rx_ring + 0u, buf0 | rx_bd::USED);
        ram.write_u32(rx_ring + 4u, 0u);
        ram.write_u32(rx_ring + 8u, buf1 | rx_bd::WRAP);
        ram.write_u32(rx_ring + 12u, 0u);

        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::IER, isr::RXUBR | isr::ROVR | isr::RCOMP);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);

        const auto frame1 = make_eth_frame(
            {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u},
            {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u},
            0x0800u,
            60u,
            0x11u);
        check(gem0.enqueue_rx_frame(frame1), "ASSERT enqueue frame1 on USED BD0");
        sc_core::wait(10, sc_core::SC_NS);

        check((read32(init0, reg::RXSR) & rxsr::BNA) != 0u, "ASSERT RXSR.BNA set");
        check((read32(init0, reg::ISR) & isr::RXUBR) != 0u, "ASSERT ISR.RXUBR set");
        check(irq0.read(), "ASSERT IRQ raised on RXUBR");
        check((ram.read_u32(rx_ring + 8u) & rx_bd::USED) == 0u,
              "ASSERT BNA did not advance RX BD pointer to BD1");

        // Free BD0 and verify next frame lands in BD0 (confirming pointer did not advance).
        write32(init0, reg::ISR, isr::RXUBR);
        write32(init0, reg::RXSR, rxsr::BNA);
        ram.write_u32(rx_ring + 0u, buf0);
        check(gem0.enqueue_rx_frame(frame1), "ASSERT enqueue frame1 after freeing BD0");
        sc_core::wait(10, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) != 0u, "ASSERT BD0 received frame after BNA recovery");
        check(ram.read_bytes(buf0, 60u) == frame1, "ASSERT BD0 payload matches after BNA recovery");

        // RX FIFO overflow (>64 queued frames while RXEN=1) sets RXSR.OVR and ISR.ROVR.
        write32(init0, reg::ISR, isr::RCOMP);
        for (std::size_t i = 0u; i < CadenceGem::kMaxRxFifo; ++i) {
            check(gem0.enqueue_rx_frame(frame1), "ASSERT enqueue within 64-entry RX FIFO capacity");
        }
        check(!gem0.enqueue_rx_frame(frame1), "ASSERT 65th frame overflows bounded RX FIFO");
        sc_core::wait(10, sc_core::SC_NS);
        check((read32(init0, reg::RXSR) & rxsr::OVR) != 0u, "ASSERT RXSR.OVR set on FIFO overflow");
        check((read32(init0, reg::ISR) & isr::ROVR) != 0u, "ASSERT ISR.ROVR set on FIFO overflow");
    }

    void test_dma_ddr_oob_hresp() {
        // Overflow-safe boundary check verification.
        check(!in_ddr_range(std::numeric_limits<uint64_t>::max() - 2ULL, 8u, 0ULL, kDdrSize),
              "ASSERT overflow address rejected");
        check(!in_ddr_range(kDdrSize - 4ULL, 8u, 0ULL, kDdrSize),
              "ASSERT straddling ddr_end rejected");

        // 1. TX buffer address straddling ddr_end -> TXSR.BEX | TXSR.HRESP, ISR.TXERR | ISR.HRESP.
        const uint32_t tx_ring = 0x1000u;
        ram.write_u32(tx_ring + 0u, static_cast<uint32_t>(kDdrSize - 16ULL));
        ram.write_u32(tx_ring + 4u, tx_bd::LAST_BUF | 64u);
        write32(init0, reg::TBQP, tx_ring);
        write32(init0, reg::IER, isr::TXERR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(tx_captured_.empty(), "ASSERT OOB TX frame not emitted");
        check((read32(init0, reg::TXSR) & (txsr::BEX | txsr::HRESP)) == (txsr::BEX | txsr::HRESP),
              "ASSERT TXSR.BEX and TXSR.HRESP set on OOB TX buffer");
        check((read32(init0, reg::TXSR) & txsr::TGO) == 0u, "ASSERT TXSR.TGO cleared on OOB error");
        check((read32(init0, reg::ISR) & (isr::TXERR | isr::HRESP)) == (isr::TXERR | isr::HRESP),
              "ASSERT ISR.TXERR and ISR.HRESP set on OOB TX buffer");
        check(irq0.read(), "ASSERT IRQ raised on TX HRESP");

        // 2. TX TBQP out of bounds -> BEX | HRESP.
        write32(init0, reg::ISR, isr::TXERR | isr::HRESP);
        write32(init0, reg::TXSR, txsr::BEX | txsr::HRESP);
        write32(init0, reg::NWCTRL, 0u);
        write32(init0, reg::TBQP, static_cast<uint32_t>(kDdrSize));
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);
        check((read32(init0, reg::TXSR) & (txsr::BEX | txsr::HRESP)) == (txsr::BEX | txsr::HRESP),
              "ASSERT TXSR.BEX/HRESP on OOB TBQP");
        check((read32(init0, reg::ISR) & (isr::TXERR | isr::HRESP)) == (isr::TXERR | isr::HRESP),
              "ASSERT ISR.TXERR/HRESP on OOB TBQP");

        // 3. RX buffer straddling ddr_end -> RXSR.HNO, ISR.HRESP.
        write32(init0, reg::ISR, isr::TXERR | isr::HRESP);
        const uint32_t rx_ring = 0x2000u;
        ram.write_u32(rx_ring + 0u, static_cast<uint32_t>(kDdrSize - 16ULL));
        ram.write_u32(rx_ring + 4u, 0u);
        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCFG, nwcfg::CAF | (2u << nwcfg::RBOF_SHIFT));
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        const auto frame = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF},
            0x0800u,
            64u,
            0x00u);
        check(gem0.enqueue_rx_frame(frame), "ASSERT enqueue frame for OOB RX buffer");
        sc_core::wait(20, sc_core::SC_NS);
        check((read32(init0, reg::RXSR) & rxsr::HNO) != 0u, "ASSERT RXSR.HNO set on OOB RX buffer");
        check((read32(init0, reg::ISR) & isr::HRESP) != 0u, "ASSERT ISR.HRESP set on OOB RX buffer");
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) == 0u, "ASSERT OOB RX BD remains unused");

        // 4. RX RBQP out of bounds -> RXSR.HNO, ISR.HRESP.
        write32(init0, reg::ISR, isr::HRESP);
        write32(init0, reg::RXSR, rxsr::HNO);
        write32(init0, reg::NWCTRL, 0u);
        write32(init0, reg::RBQP, static_cast<uint32_t>(kDdrSize + 0x1000ULL));
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        check(gem0.enqueue_rx_frame(frame), "ASSERT enqueue frame for OOB RBQP");
        sc_core::wait(20, sc_core::SC_NS);
        check((read32(init0, reg::RXSR) & rxsr::HNO) != 0u, "ASSERT RXSR.HNO set on OOB RBQP");
        check((read32(init0, reg::ISR) & isr::HRESP) != 0u, "ASSERT ISR.HRESP set on OOB RBQP");

        // 5. Unbound optional dma socket triggers BEX | HRESP cleanly without crash.
        write32(init_unbound, reg::IER, isr::TXERR | isr::HRESP);
        write32(init_unbound, reg::TBQP, 0x1000u);
        write32(init_unbound, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);
        check((read32(init_unbound, reg::TXSR) & (txsr::BEX | txsr::HRESP)) == (txsr::BEX | txsr::HRESP),
              "ASSERT unbound DMA socket sets TXSR.BEX/HRESP");
        check((read32(init_unbound, reg::ISR) & (isr::TXERR | isr::HRESP)) == (isr::TXERR | isr::HRESP),
              "ASSERT unbound DMA socket sets ISR.TXERR/HRESP");
        check(irq_unbound.read(), "ASSERT unbound DMA socket raises IRQ on HRESP");
    }

    void test_irq_assertion_clear() {
        const auto tx_frame = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0x02u, 0x10u, 0x20u, 0x30u, 0x40u, 0x50u},
            0x0800u,
            60u,
            0x05u);
        const auto rx_frame = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            0x0800u,
            60u,
            0x07u);

        ram.write_bytes(0x4000u, tx_frame);
        ram.write_u32(0x1000u, 0x4000u);
        ram.write_u32(0x1004u, tx_bd::LAST_BUF | 60u);
        ram.write_u32(0x1008u, 0u);
        ram.write_u32(0x100Cu, tx_bd::USED);
        ram.write_u32(0x2000u, 0x6000u | rx_bd::WRAP);
        ram.write_u32(0x2004u, 0u);

        write32(init0, reg::TBQP, 0x1000u);
        write32(init0, reg::RBQP, 0x2000u);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::IER, isr::TCOMP | isr::RCOMP | isr::MFD);
        write32(init0, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
        check(gem0.enqueue_rx_frame(rx_frame), "ASSERT enqueue rx_frame");

        sc_core::wait(20, sc_core::SC_NS);

        check((read32(init0, reg::ISR) & (isr::TCOMP | isr::RCOMP | isr::MFD)) ==
                  (isr::TCOMP | isr::RCOMP | isr::MFD),
              "ASSERT TX, RX, and MDIO ISR flags all pending");
        check(irq0.read(), "ASSERT IRQ asserted");

        // Partial W1C clears TCOMP and MFD; RCOMP keeps IRQ high.
        write32(init0, reg::ISR, isr::TCOMP | isr::MFD);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == isr::RCOMP, "ASSERT only RCOMP remains in ISR");
        check(irq0.read(), "ASSERT IRQ remains high while RCOMP unmasked");

        // Masking RCOMP via IDR drops IRQ while preserving ISR.RCOMP.
        write32(init0, reg::IDR, isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(read32(init0, reg::ISR) == isr::RCOMP, "ASSERT ISR.RCOMP preserved when masked");
        check(!irq0.read(), "ASSERT IRQ deasserted when RCOMP masked");

        // Re-enabling RCOMP via IER re-asserts IRQ, and W1C clears it.
        write32(init0, reg::IER, isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(irq0.read(), "ASSERT IRQ re-asserted on IER unmask");
        write32(init0, reg::ISR, isr::RCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(!irq0.read(), "ASSERT IRQ cleared after W1C RCOMP");

        // Active-low reset drops active IRQ and resets queue pointers & SA1.
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID2));
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(irq0.read(), "ASSERT IRQ high before reset");
        reset_n.write(false);
        sc_core::wait(5, sc_core::SC_NS);
        check(!irq0.read(), "ASSERT IRQ low during reset");
        reset_n.write(true);
        sc_core::wait(5, sc_core::SC_NS);
        check(read32(init0, reg::ISR) == 0u, "ASSERT ISR cleared on reset");
        check(read32(init0, reg::RBQP) == 0u && read32(init0, reg::TBQP) == 0u,
              "ASSERT RBQP/TBQP cleared on reset");
    }

    void test_dma_rx_multi_bd_split() {
        // Default DMACFG has DRBS = 2 -> 128-byte RX buffers; with RBOF = 2, BD0 holds 126 bytes.
        check(read32(init0, reg::DMACFG) == rst::DMACFG, "ASSERT default DMACFG has DRBS=2 (128B)");

        const uint32_t rx_ring = 0x2000u;
        const uint32_t buf0 = 0x6000u;
        const uint32_t buf1 = 0x7000u;
        const std::vector<uint8_t> headroom{0xAAu, 0xAAu};
        const std::vector<uint8_t> canary0{0xDEu, 0xADu, 0xBEu, 0xEFu};
        const std::vector<uint8_t> canary1{0xC0u, 0xDEu, 0xCAu, 0xFEu};

        ram.write_bytes(buf0, headroom);
        ram.write_bytes(buf0 + 128u, canary0);
        ram.write_bytes(buf1 + 24u, canary1);
        ram.write_u32(rx_ring + 0u, buf0);
        ram.write_u32(rx_ring + 4u, 0u);
        ram.write_u32(rx_ring + 8u, buf1 | rx_bd::WRAP);
        ram.write_u32(rx_ring + 12u, 0u);

        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCFG, (2u << nwcfg::RBOF_SHIFT) | nwcfg::CAF);
        write32(init0, reg::IER, isr::RCOMP | isr::RXUBR);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);

        const auto frame150 = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            0x0800u,
            150u,
            0x31u);
        check(gem0.enqueue_rx_frame(frame150), "ASSERT enqueue 150B RX frame");
        sc_core::wait(20, sc_core::SC_NS);

        // Verify BD0: bytes [0..125] at buf0 + 2, SOF=1, EOF=0, headroom & canary0 untouched.
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) != 0u, "ASSERT BD0 USED set on multi-BD split");
        const uint32_t w1_bd0 = ram.read_u32(rx_ring + 4u);
        check((w1_bd0 & rx_bd::SOF_BIT) != 0u, "ASSERT BD0 SOF set");
        check((w1_bd0 & rx_bd::EOF_BIT) == 0u, "ASSERT BD0 EOF clear");
        check(ram.read_bytes(buf0, 2u) == headroom, "ASSERT BD0 RBOF headroom preserved");
        check(ram.read_bytes(buf0 + 2u, 126u) ==
                  std::vector<uint8_t>(frame150.begin(), frame150.begin() + 126),
              "ASSERT BD0 received frame[0..125] at buf0+2");
        check(ram.read_bytes(buf0 + 128u, 4u) == canary0,
              "ASSERT sentinel canary at buf0+128 untouched (no buffer overflow)");

        // Verify BD1: bytes [126..149] at buf1 + 0, SOF=0, EOF=1, LEN==150, canary1 untouched.
        check((ram.read_u32(rx_ring + 8u) & rx_bd::USED) != 0u, "ASSERT BD1 USED set on multi-BD split");
        const uint32_t w1_bd1 = ram.read_u32(rx_ring + 12u);
        check((w1_bd1 & rx_bd::SOF_BIT) == 0u, "ASSERT BD1 SOF clear");
        check((w1_bd1 & rx_bd::EOF_BIT) != 0u, "ASSERT BD1 EOF set");
        check((w1_bd1 & rx_bd::LEN_MASK) == 150u, "ASSERT BD1 total frame length == 150");
        check((w1_bd1 & rx_bd::UCAST) != 0u, "ASSERT BD1 UCAST flag set on EOF descriptor");
        check(ram.read_bytes(buf1, 24u) ==
                  std::vector<uint8_t>(frame150.begin() + 126, frame150.end()),
              "ASSERT BD1 received frame[126..149] at buf1+0");
        check(ram.read_bytes(buf1 + 24u, 4u) == canary1, "ASSERT sentinel canary at buf1+24 untouched");
        check((read32(init0, reg::RXSR) & rxsr::REC) != 0u, "ASSERT RXSR.REC set");
        check((read32(init0, reg::ISR) & isr::RCOMP) != 0u, "ASSERT ISR.RCOMP set");

        // Partial ring availability: BD0 free, BD1 USED -> 150B frame triggers BNA/RXUBR atomically.
        write32(init0, reg::ISR, isr::RCOMP | isr::RXUBR);
        write32(init0, reg::RXSR, rxsr::REC | rxsr::BNA);
        ram.write_u32(rx_ring + 0u, buf0);
        ram.write_u32(rx_ring + 4u, 0u);
        ram.write_u32(rx_ring + 8u, buf1 | rx_bd::WRAP | rx_bd::USED);
        ram.write_u32(rx_ring + 12u, 0u);
        ram.write_bytes(buf0 + 2u, std::vector<uint8_t>(126u, 0x55u));

        check(gem0.enqueue_rx_frame(frame150), "ASSERT enqueue 150B frame with BD1 USED");
        sc_core::wait(20, sc_core::SC_NS);

        check((read32(init0, reg::RXSR) & rxsr::BNA) != 0u, "ASSERT RXSR.BNA set when BD1 USED");
        check((read32(init0, reg::ISR) & isr::RXUBR) != 0u, "ASSERT ISR.RXUBR set when BD1 USED");
        check((read32(init0, reg::RXSR) & rxsr::REC) == 0u, "ASSERT RXSR.REC clear on BNA drop");
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) == 0u, "ASSERT BD0 remains USED=0 on partial BNA");
        check(ram.read_bytes(buf0 + 2u, 4u) == std::vector<uint8_t>({0x55u, 0x55u, 0x55u, 0x55u}),
              "ASSERT BD0 buffer untouched on atomic BNA drop");

        // Verify RX cursor remained at BD0 by sending a 60B frame that fits in BD0 alone.
        write32(init0, reg::ISR, isr::RXUBR);
        write32(init0, reg::RXSR, rxsr::BNA);
        const auto frame60 = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            0x0806u,
            60u,
            0x60u);
        check(gem0.enqueue_rx_frame(frame60), "ASSERT enqueue 60B frame after BNA");
        sc_core::wait(20, sc_core::SC_NS);
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) != 0u, "ASSERT cursor stayed at BD0 after partial BNA");
        check((ram.read_u32(rx_ring + 4u) & (rx_bd::SOF_BIT | rx_bd::EOF_BIT | rx_bd::LEN_MASK)) ==
                  (rx_bd::SOF_BIT | rx_bd::EOF_BIT | 60u),
              "ASSERT 60B recovery frame landed cleanly in BD0");
        check(ram.read_bytes(buf0 + 2u, 60u) == frame60, "ASSERT BD0 payload matches 60B recovery frame");

        // Single-BD ring with WRAP pointing to itself cannot hold a 150B frame -> BNA without wrap loop.
        write32(init0, reg::NWCTRL, 0u);
        write32(init0, reg::ISR, isr::RCOMP | isr::RXUBR);
        write32(init0, reg::RXSR, rxsr::REC | rxsr::BNA);
        ram.write_u32(rx_ring + 0u, buf0 | rx_bd::WRAP);
        ram.write_u32(rx_ring + 4u, 0u);
        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        check(gem0.enqueue_rx_frame(frame150), "ASSERT enqueue 150B frame on 1-BD ring");
        sc_core::wait(20, sc_core::SC_NS);
        check((read32(init0, reg::RXSR) & rxsr::BNA) != 0u, "ASSERT 1-BD ring triggers RXSR.BNA for 150B frame");
        check((read32(init0, reg::ISR) & isr::RXUBR) != 0u, "ASSERT 1-BD ring triggers ISR.RXUBR for 150B frame");
        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) == 0u, "ASSERT 1-BD ring leaves BD0 USED=0");
    }

    void test_dma_tx_inflight_abort() {
        // 1. In-flight reset pulse (0 -> 1) while TX DMA wait is suspended in DDR access.
        ram.set_access_delay(sc_core::sc_time(10, sc_core::SC_NS));
        const auto stale_frame = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            0x0800u,
            60u,
            0x11u);

        const uint32_t tx_ring = 0x1000u;
        const uint32_t buf0 = 0x4000u;
        ram.write_bytes(buf0, stale_frame);
        ram.write_u32(tx_ring + 0u, buf0);
        ram.write_u32(tx_ring + 4u, tx_bd::LAST_BUF | 60u);
        ram.write_u32(tx_ring + 8u, 0u);
        ram.write_u32(tx_ring + 12u, tx_bd::USED);

        write32(init0, reg::TBQP, tx_ring);
        write32(init0, reg::IER, isr::TCOMP | isr::TXUBR | isr::TXERR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);

        // Wait 5 ns so process_tx() is mid-flight inside its first 10 ns TLM read, then pulse reset 0 -> 1.
        sc_core::wait(5, sc_core::SC_NS);
        reset_n.write(false);
        sc_core::wait(1, sc_core::SC_NS);
        reset_n.write(true);

        // Allow the suspended TLM wait to finish and unwind.
        sc_core::wait(40, sc_core::SC_NS);

        check(tx_captured_.empty(), "ASSERT in-flight reset pulse prevented TX frame emission");
        check((ram.read_u32(tx_ring + 4u) & tx_bd::USED) == 0u,
              "ASSERT in-flight reset pulse kept old TX BD USED=0");
        check(read32(init0, reg::ISR) == 0u, "ASSERT post-reset ISR == 0");
        check(read32(init0, reg::TXSR) == 0u, "ASSERT post-reset TXSR == 0");
        check(!irq0.read(), "ASSERT post-reset IRQ low");

        // 2. In-flight NWCTRL.TXEN clear cancellation while TX DMA payload read is suspended.
        reset_all();
        ram.set_access_delay(sc_core::sc_time(10, sc_core::SC_NS));
        ram.write_bytes(buf0, stale_frame);
        ram.write_u32(tx_ring + 0u, buf0);
        ram.write_u32(tx_ring + 4u, tx_bd::LAST_BUF | 60u);
        ram.write_u32(tx_ring + 8u, 0u);
        ram.write_u32(tx_ring + 12u, tx_bd::USED);

        write32(init0, reg::TBQP, tx_ring);
        write32(init0, reg::IER, isr::TCOMP | isr::TXUBR | isr::TXERR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);

        // Wait 25 ns: word0 (10 ns) + word1 (10 ns) complete, payload read (10 ns) is mid-flight.
        sc_core::wait(25, sc_core::SC_NS);
        write32(init0, reg::NWCTRL, 0u);
        sc_core::wait(40, sc_core::SC_NS);

        check(tx_captured_.empty(), "ASSERT clearing TXEN in-flight prevented frame emission");
        check((ram.read_u32(tx_ring + 4u) & tx_bd::USED) == 0u,
              "ASSERT clearing TXEN in-flight kept old TX BD USED=0");
        check(read32(init0, reg::ISR) == 0u, "ASSERT clearing TXEN in-flight raised no ISR bits");
        check(read32(init0, reg::TXSR) == 0u, "ASSERT clearing TXEN in-flight left TXSR == 0");

        // Prove current_tx_bd_ptr_ remained rewound to TBQP: install a fresh frame at TBQP and re-enable TX.
        const auto fresh_frame = make_eth_frame(
            {0x02u, 0x99u, 0x88u, 0x77u, 0x66u, 0x55u},
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            0x0800u,
            64u,
            0x77u);
        const uint32_t buf1 = 0x4200u;
        ram.write_bytes(buf1, fresh_frame);
        ram.write_u32(tx_ring + 0u, buf1);
        ram.write_u32(tx_ring + 4u, tx_bd::LAST_BUF | 64u);

        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(60, sc_core::SC_NS);

        check(tx_captured_.size() == 1u, "ASSERT only fresh TX frame emitted after TXEN re-enable");
        check(tx_captured_[0] == fresh_frame, "ASSERT fresh TX frame read from rewound TBQP");
        check((ram.read_u32(tx_ring + 4u) & tx_bd::USED) != 0u, "ASSERT fresh TX BD marked USED");
        check((read32(init0, reg::TXSR) & txsr::COMP) != 0u, "ASSERT TXSR.COMP set for fresh frame");
        check((read32(init0, reg::ISR) & isr::TCOMP) != 0u, "ASSERT ISR.TCOMP set for fresh frame");

        // 3. In-flight reset pulse (0 -> 1) during RX DMA wait aborts cleanly without stale IRQ/USED.
        reset_all();
        ram.set_access_delay(sc_core::sc_time(10, sc_core::SC_NS));
        const uint32_t rx_ring = 0x2000u;
        const uint32_t rx_buf = 0x6000u;
        ram.write_u32(rx_ring + 0u, rx_buf | rx_bd::WRAP);
        ram.write_u32(rx_ring + 4u, 0u);
        write32(init0, reg::RBQP, rx_ring);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::IER, isr::RCOMP | isr::RXUBR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        check(gem0.enqueue_rx_frame(stale_frame), "ASSERT enqueue RX frame for in-flight reset test");

        sc_core::wait(5, sc_core::SC_NS);
        reset_n.write(false);
        sc_core::wait(1, sc_core::SC_NS);
        reset_n.write(true);
        sc_core::wait(40, sc_core::SC_NS);

        check((ram.read_u32(rx_ring + 0u) & rx_bd::USED) == 0u,
              "ASSERT in-flight RX reset pulse kept RX BD USED=0");
        check(read32(init0, reg::ISR) == 0u, "ASSERT post-RX-reset ISR == 0");
        check(read32(init0, reg::RXSR) == 0u, "ASSERT post-RX-reset RXSR == 0");
        check(!irq0.read(), "ASSERT post-RX-reset IRQ low");

        // 4. In-flight RXEN clear -> RBQP replace -> RXEN re-enable aborts old RX DMA across RXEN toggle.
        reset_all();
        ram.set_access_delay(sc_core::sc_time(10, sc_core::SC_NS));
        const uint32_t old_rx_ring = 0x2000u;
        const uint32_t old_rx_buf = 0x6000u;
        const uint32_t new_rx_ring = 0x2400u;
        const uint32_t new_rx_buf = 0x7000u;
        ram.write_u32(old_rx_ring + 0u, old_rx_buf | rx_bd::WRAP);
        ram.write_u32(old_rx_ring + 4u, 0u);
        ram.write_u32(new_rx_ring + 0u, new_rx_buf | rx_bd::WRAP);
        ram.write_u32(new_rx_ring + 4u, 0u);

        write32(init0, reg::RBQP, old_rx_ring);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::IER, isr::RCOMP | isr::RXUBR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        check(gem0.enqueue_rx_frame(stale_frame), "ASSERT enqueue stale RX frame before RXEN toggle");

        // Wait 5 ns (old RX BD read of 10 ns is mid-flight), then clear RXEN, replace RBQP, and re-enable RXEN
        // before the suspended 10 ns DDR access completes.
        sc_core::wait(5, sc_core::SC_NS);
        write32(init0, reg::NWCTRL, 0u);
        write32(init0, reg::RBQP, new_rx_ring);
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        sc_core::wait(50, sc_core::SC_NS);

        check((ram.read_u32(old_rx_ring + 0u) & rx_bd::USED) == 0u,
              "ASSERT RXEN toggle aborted old RX frame (old BD USED=0)");
        check((ram.read_u32(new_rx_ring + 0u) & rx_bd::USED) == 0u,
              "ASSERT new RX ring untouched before new frame arrives");
        check(read32(init0, reg::ISR) == 0u, "ASSERT aborted RX frame raised no ISR bits");
        check(read32(init0, reg::RXSR) == 0u, "ASSERT aborted RX frame set no RXSR bits");
        check(!irq0.read(), "ASSERT IRQ remains low after RXEN toggle abort");

        // Subsequent new RX frame must land cleanly at the replacement RBQP ring.
        const auto new_rx_frame = make_eth_frame(
            {0x02u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u},
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            0x0800u,
            64u,
            0x91u);
        check(gem0.enqueue_rx_frame(new_rx_frame), "ASSERT enqueue new RX frame after RBQP replace");
        sc_core::wait(60, sc_core::SC_NS);

        check((ram.read_u32(old_rx_ring + 0u) & rx_bd::USED) == 0u,
              "ASSERT old RX ring remains untouched after new RX frame");
        check((ram.read_u32(new_rx_ring + 0u) & rx_bd::USED) != 0u,
              "ASSERT new RX frame landed at replacement RBQP BD0");
        check((ram.read_u32(new_rx_ring + 4u) & rx_bd::LEN_MASK) == 64u,
              "ASSERT new RX frame length == 64 at replacement RBQP");
        check(ram.read_bytes(new_rx_buf, 64u) == new_rx_frame,
              "ASSERT new RX frame payload written cleanly to new RBQP buffer");
        check((read32(init0, reg::RXSR) & rxsr::REC) != 0u, "ASSERT RXSR.REC set for new RX frame");
        check((read32(init0, reg::ISR) & isr::RCOMP) != 0u, "ASSERT ISR.RCOMP set for new RX frame");

        // 5. In-flight THALT completes the current frame and halts before fetching frame 2.
        reset_all();
        ram.set_access_delay(sc_core::sc_time(10, sc_core::SC_NS));
        const auto halt_frame1 = make_eth_frame(
            {0x02u, 0x10u, 0x20u, 0x30u, 0x40u, 0x50u},
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            0x0800u,
            60u,
            0x21u);
        const auto halt_frame2 = make_eth_frame(
            {0x02u, 0x60u, 0x70u, 0x80u, 0x90u, 0xA0u},
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            0x0800u,
            64u,
            0x42u);
        const uint32_t halt_buf0 = 0x4400u;
        const uint32_t halt_buf1 = 0x4600u;
        ram.write_bytes(halt_buf0, halt_frame1);
        ram.write_bytes(halt_buf1, halt_frame2);
        ram.write_u32(tx_ring + 0u, halt_buf0);
        ram.write_u32(tx_ring + 4u, tx_bd::LAST_BUF | 60u);
        ram.write_u32(tx_ring + 8u, halt_buf1);
        ram.write_u32(tx_ring + 12u, tx_bd::WRAP | tx_bd::LAST_BUF | 64u);

        write32(init0, reg::TBQP, tx_ring);
        write32(init0, reg::IER, isr::TCOMP | isr::TXUBR | isr::TXERR | isr::HRESP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);

        // Wait 25 ns: word0 (10 ns) + word1 (10 ns) complete, frame 1 payload read (10 ns) is mid-flight.
        sc_core::wait(25, sc_core::SC_NS);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::THALT);
        check((read32(init0, reg::TXSR) & txsr::TGO) != 0u,
              "ASSERT TXSR.TGO remains set while in-flight frame completes after THALT");

        // Wait for frame 1 payload read + BD0 USED write to finish.
        sc_core::wait(60, sc_core::SC_NS);

        check(tx_captured_.size() == 1u, "ASSERT THALT allowed only frame 1 to complete");
        check(tx_captured_[0] == halt_frame1, "ASSERT frame 1 bytes transmitted cleanly under THALT");
        check((ram.read_u32(tx_ring + 4u) & tx_bd::USED) != 0u, "ASSERT BD[0] marked USED after THALT");
        check((ram.read_u32(tx_ring + 12u) & tx_bd::USED) == 0u, "ASSERT BD[1] remains USED=0 after THALT");
        check((read32(init0, reg::TXSR) & txsr::COMP) != 0u, "ASSERT TXSR.COMP set after frame 1 completed");
        check((read32(init0, reg::TXSR) & txsr::TGO) == 0u, "ASSERT TXSR.TGO cleared after post-frame THALT");
        check((read32(init0, reg::ISR) & isr::TCOMP) != 0u, "ASSERT ISR.TCOMP set after frame 1 completed");

        // Re-issuing TXSTART resumes from BD[1] and transmits frame 2.
        write32(init0, reg::ISR, isr::TCOMP);
        write32(init0, reg::TXSR, txsr::COMP);
        write32(init0, reg::NWCTRL, nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(80, sc_core::SC_NS);

        check(tx_captured_.size() == 2u && tx_captured_[1] == halt_frame2,
              "ASSERT TXSTART after THALT resumes at BD[1] and emits frame 2");
        check((ram.read_u32(tx_ring + 12u) & tx_bd::USED) != 0u, "ASSERT BD[1] marked USED after resume");
        check((read32(init0, reg::TXSR) & txsr::TGO) == 0u, "ASSERT TXSR.TGO cleared after frame 2");
    }

    void run_case(std::string_view name) {
        reset_all();
        if (name == "dma-tx-single") {
            test_dma_tx_single();
        } else if (name == "dma-tx-scatter-wrap") {
            test_dma_tx_scatter_wrap();
        } else if (name == "dma-rx-single-flags") {
            test_dma_rx_single_flags();
        } else if (name == "dma-rx-buffna-drop") {
            test_dma_rx_buffna_drop();
        } else if (name == "dma-ddr-oob-hresp") {
            test_dma_ddr_oob_hresp();
        } else if (name == "irq-assertion-clear") {
            test_irq_assertion_clear();
        } else if (name == "dma-rx-multi-bd-split") {
            test_dma_rx_multi_bd_split();
        } else if (name == "dma-tx-inflight-abort") {
            test_dma_tx_inflight_abort();
        } else {
            throw std::runtime_error("ASSERT unknown DMA test case");
        }
    }

    void run() {
        try {
            if (target_case_.empty()) {
                for (const char* name : {
                         "dma-tx-single",
                         "dma-tx-scatter-wrap",
                         "dma-rx-single-flags",
                         "dma-rx-buffna-drop",
                         "dma-ddr-oob-hresp",
                         "irq-assertion-clear",
                         "dma-rx-multi-bd-split",
                         "dma-tx-inflight-abort"}) {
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
    std::vector<std::vector<uint8_t>> tx_captured_{};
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
            std::cerr << "Usage: vzlab-gem-dma-tests [--case <name>]\n";
            return 2;
        }
    }

    GemDmaTestBench tb("tb", case_name);
    sc_core::sc_start();
    if (!tb.passed()) {
        std::cerr << (tb.error().empty() ? "ASSERT DMA test failed" : tb.error()) << '\n';
        return 1;
    }
    std::cout << "PASS " << (case_name.empty() ? "all" : case_name) << '\n';
    return 0;
}
