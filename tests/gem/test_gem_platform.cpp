#include "gem/cadence_gem.hpp"
#include "gem/gem_bus.hpp"

#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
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

    explicit TestDdrRam(sc_core::sc_module_name name, std::size_t size_bytes = 0x100000u)
        : sc_core::sc_module(name),
          mem_(size_bytes, 0u) {
        target.register_b_transport(this, &TestDdrRam::b_transport);
    }

    [[nodiscard]] uint64_t size() const noexcept { return static_cast<uint64_t>(mem_.size()); }

    void write_bytes(uint32_t addr, const std::vector<uint8_t>& data) {
        check(in_ddr_range(addr, data.size(), 0ULL, size()), "ASSERT DDR write_bytes in range");
        if (!data.empty()) {
            std::memcpy(mem_.data() + addr, data.data(), data.size());
        }
    }

    [[nodiscard]] std::vector<uint8_t> read_bytes(uint32_t addr, std::size_t len) const {
        check(in_ddr_range(addr, len, 0ULL, size()), "ASSERT DDR read_bytes in range");
        std::vector<uint8_t> out(len);
        if (len > 0u) {
            std::memcpy(out.data(), mem_.data() + addr, len);
        }
        return out;
    }

    void write_u32(uint32_t addr, uint32_t value) {
        check(in_ddr_range(addr, 4u, 0ULL, size()), "ASSERT DDR write_u32 in range");
        mem_[addr + 0u] = static_cast<uint8_t>(value & 0xFFu);
        mem_[addr + 1u] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
        mem_[addr + 2u] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
        mem_[addr + 3u] = static_cast<uint8_t>((value >> 24u) & 0xFFu);
    }

    [[nodiscard]] uint32_t read_u32(uint32_t addr) const {
        check(in_ddr_range(addr, 4u, 0ULL, size()), "ASSERT DDR read_u32 in range");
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
        trans.set_response_status(tlm::TLM_OK_RESPONSE);
        (void)delay;
    }

    std::vector<uint8_t> mem_;
};

std::vector<uint8_t> build_arp_request(
    const std::array<uint8_t, 6>& src_mac,
    const std::array<uint8_t, 4>& src_ip,
    const std::array<uint8_t, 4>& target_ip) {
    std::vector<uint8_t> f(42u, 0u);
    std::fill_n(f.data(), 6u, 0xFFu);
    std::memcpy(&f[6], src_mac.data(), 6u);
    f[12] = 0x08u;
    f[13] = 0x06u;
    f[14] = 0x00u;
    f[15] = 0x01u;
    f[16] = 0x08u;
    f[17] = 0x00u;
    f[18] = 6u;
    f[19] = 4u;
    f[20] = 0x00u;
    f[21] = 0x01u;
    std::memcpy(&f[22], src_mac.data(), 6u);
    std::memcpy(&f[28], src_ip.data(), 4u);
    std::memset(&f[32], 0, 6u);
    std::memcpy(&f[38], target_ip.data(), 4u);
    return f;
}

std::vector<uint8_t> build_icmp_echo_request(
    const std::array<uint8_t, 6>& dst_mac,
    const std::array<uint8_t, 6>& src_mac,
    const std::array<uint8_t, 4>& src_ip,
    const std::array<uint8_t, 4>& dst_ip,
    uint16_t id,
    uint16_t seq,
    std::string_view payload) {
    const std::size_t ip_len = 20u + 8u + payload.size();
    std::vector<uint8_t> f(14u + ip_len, 0u);
    std::memcpy(&f[0], dst_mac.data(), 6u);
    std::memcpy(&f[6], src_mac.data(), 6u);
    f[12] = 0x08u;
    f[13] = 0x00u;

    f[14] = 0x45u;
    f[15] = 0x00u;
    f[16] = static_cast<uint8_t>((ip_len >> 8u) & 0xFFu);
    f[17] = static_cast<uint8_t>(ip_len & 0xFFu);
    f[18] = 0x12u;
    f[19] = 0x34u;
    f[20] = 0x40u;
    f[21] = 0x00u;
    f[22] = 64u;
    f[23] = 1u;
    std::memcpy(&f[26], src_ip.data(), 4u);
    std::memcpy(&f[30], dst_ip.data(), 4u);
    const uint16_t ip_sum = EchoResponder::inet_checksum(&f[14], 20u);
    f[24] = static_cast<uint8_t>((ip_sum >> 8u) & 0xFFu);
    f[25] = static_cast<uint8_t>(ip_sum & 0xFFu);

    f[34] = 8u;
    f[35] = 0u;
    f[38] = static_cast<uint8_t>((id >> 8u) & 0xFFu);
    f[39] = static_cast<uint8_t>(id & 0xFFu);
    f[40] = static_cast<uint8_t>((seq >> 8u) & 0xFFu);
    f[41] = static_cast<uint8_t>(seq & 0xFFu);
    if (!payload.empty()) {
        std::memcpy(&f[42], payload.data(), payload.size());
    }
    const uint16_t icmp_sum = EchoResponder::inet_checksum(&f[34], 8u + payload.size());
    f[36] = static_cast<uint8_t>((icmp_sum >> 8u) & 0xFFu);
    f[37] = static_cast<uint8_t>(icmp_sum & 0xFFu);
    return f;
}

class GemPlatformTestBench : public sc_core::sc_module {
public:
    static constexpr uint64_t kDdrSize = 0x100000ULL;

    tlm_utils::simple_initiator_socket<GemPlatformTestBench> init0{"init0"};
    tlm_utils::simple_initiator_socket<GemPlatformTestBench> init1{"init1"};
    sc_core::sc_signal<bool> reset_n{"reset_n"};
    sc_core::sc_signal<bool> irq0{"irq0"};
    sc_core::sc_signal<bool> irq1{"irq1"};

    TestDdrRam ram{"ram", static_cast<std::size_t>(kDdrSize)};
    DdrBus ddr_bus{"ddr_bus"};
    GemMmioWindow mmio0{"mmio0", GEM0_BASE, GEM0_SPAN};
    GemMmioWindow mmio1{"mmio1", GEM1_BASE, GEM1_SPAN};
    CadenceGem gem0{"gem0", CadenceGem::Config{GEM0_BASE, 0u, kDdrSize}};
    CadenceGem gem1{"gem1", CadenceGem::Config{GEM1_BASE, 7u, kDdrSize}};

    SC_HAS_PROCESS(GemPlatformTestBench);
    explicit GemPlatformTestBench(sc_core::sc_module_name name) : sc_core::sc_module(name) {
        init0.bind(mmio0.target);
        mmio0.initiator.bind(gem0.target);
        gem0.reset_n(reset_n);
        gem0.irq(irq0);
        gem0.dma.bind(ddr_bus.target);

        init1.bind(mmio1.target);
        mmio1.initiator.bind(gem1.target);
        gem1.reset_n(reset_n);
        gem1.irq(irq1);
        gem1.dma.bind(ddr_bus.target);

        ddr_bus.initiator.bind(ram.target);

        SC_THREAD(run);
    }

    [[nodiscard]] bool passed() const noexcept { return passed_; }
    [[nodiscard]] bool paused_for_kick() const noexcept { return paused_for_kick_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    tlm::tlm_response_status raw_tx(
        tlm_utils::simple_initiator_socket<GemPlatformTestBench>& sock,
        bool is_read,
        uint64_t addr,
        uint32_t& val) {
        tlm::tlm_generic_payload trans;
        sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
        trans.set_command(is_read ? tlm::TLM_READ_COMMAND : tlm::TLM_WRITE_COMMAND);
        trans.set_address(addr);
        trans.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        trans.set_data_length(4u);
        trans.set_streaming_width(4u);
        sock->b_transport(trans, delay);
        return trans.get_response_status();
    }

    uint32_t read32(tlm_utils::simple_initiator_socket<GemPlatformTestBench>& sock, uint64_t addr) {
        uint32_t val = 0u;
        check(raw_tx(sock, true, addr, val) == tlm::TLM_OK_RESPONSE, "ASSERT MMIO read OK");
        return val;
    }

    void write32(tlm_utils::simple_initiator_socket<GemPlatformTestBench>& sock, uint64_t addr, uint32_t val) {
        check(raw_tx(sock, false, addr, val) == tlm::TLM_OK_RESPONSE, "ASSERT MMIO write OK");
    }

    void run() {
        try {
            reset_n.write(false);
            sc_core::wait(10, sc_core::SC_NS);
            reset_n.write(true);
            sc_core::wait(10, sc_core::SC_NS);

            // 1. GemMmioWindow decodes both absolute QEMU addresses and relative offsets, rejects OOB.
            write32(init0, GEM0_BASE + reg::NWCTRL, nwctrl::MDEN);
            write32(init1, GEM1_BASE + reg::NWCTRL, nwctrl::MDEN);
            write32(init0, GEM0_BASE + reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID1));
            write32(init1, GEM1_BASE + reg::PHYMNT, encode_phymnt(true, 7u, phy_reg::PHYID2));
            check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0141u,
                  "ASSERT GemMmioWindow decodes both absolute GEM0 and relative offset");
            check((read32(init1, GEM1_BASE + reg::PHYMNT) & phymnt::DATA_MASK) == 0x0DD1u,
                  "ASSERT GemMmioWindow decodes GEM1 PHY7");

            uint32_t scratch = 0u;
            check(raw_tx(init0, true, GEM0_BASE + GEM0_SPAN, scratch) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT GemMmioWindow rejects out-of-window address");
            check(raw_tx(init1, true, GEM0_BASE, scratch) == tlm::TLM_ADDRESS_ERROR_RESPONSE,
                  "ASSERT GemMmioWindow1 rejects GEM0 address");

            // 2. Shared DdrBus arbitrates concurrent GEM0 & GEM1 rings in different DDR regions + independent IRQs.
            const std::array<uint8_t, 6> mac0{0x00u, 0x0Au, 0x35u, 0x00u, 0x01u, 0x22u};
            const std::array<uint8_t, 6> mac1{0x00u, 0x0Au, 0x35u, 0x00u, 0x01u, 0x23u};
            const std::array<uint8_t, 4> ip0{10u, 0u, 2u, 15u};
            const std::array<uint8_t, 4> ip_gw{10u, 0u, 2u, 2u};

            // Attach TapBridge + EchoResponder onto GEM0; attach second Socketpair TapBridge onto GEM1.
            auto tap0 = std::make_unique<TapBridge>(TapConfig{TapMode::Socketpair, "tap-vz0"});
            EchoResponder echo(EchoConfig{{0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u}, ip_gw});
            echo.attach_peer_fd(tap0->peer_fd());
            gem0.attach_tap_bridge(std::move(tap0));

            auto tap1 = std::make_unique<TapBridge>(TapConfig{TapMode::Socketpair, "tap-vz1"});
            const int peer1 = tap1->peer_fd();
            gem1.attach_tap_bridge(std::move(tap1));

            // Configure GEM0 RX & TX rings in DDR [0x1000..0x8000] and GEM1 rings in [0x11000..0x18000].
            ram.write_u32(0x2000u, 0x6000u);
            ram.write_u32(0x2004u, 0u);
            ram.write_u32(0x2008u, 0x6800u | rx_bd::WRAP);
            ram.write_u32(0x200Cu, 0u);

            ram.write_u32(0x12000u, 0x16000u | rx_bd::WRAP);
            ram.write_u32(0x12004u, 0u);

            write32(init0, GEM0_BASE + reg::SAB1, 0x00350A00u);
            write32(init0, GEM0_BASE + reg::SAT1, 0x00002201u);
            write32(init0, GEM0_BASE + reg::RBQP, 0x2000u);
            write32(init0, GEM0_BASE + reg::TBQP, 0x1000u);
            write32(init0, GEM0_BASE + reg::ISR, isr::IMR_MASK);
            write32(init0, GEM0_BASE + reg::IER, isr::RCOMP | isr::TCOMP);
            write32(init0, GEM0_BASE + reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN);
            check(gem0.rx_enabled(), "ASSERT GEM0 rx_enabled() true");

            write32(init1, GEM1_BASE + reg::SAB1, 0x00350A00u);
            write32(init1, GEM1_BASE + reg::SAT1, 0x00002301u);
            write32(init1, GEM1_BASE + reg::RBQP, 0x12000u);
            write32(init1, GEM1_BASE + reg::TBQP, 0x11000u);
            write32(init1, GEM1_BASE + reg::ISR, isr::IMR_MASK);
            write32(init1, GEM1_BASE + reg::IER, isr::RCOMP);
            write32(init1, GEM1_BASE + reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN);
            check(gem1.rx_enabled(), "ASSERT GEM1 rx_enabled() true");

            // 3. GEM0 sends ARP Request -> EchoResponder answers with ARP Reply -> GEM0 receives into RX BD0.
            const auto arp_req = build_arp_request(mac0, ip0, ip_gw);
            ram.write_bytes(0x4000u, arp_req);
            ram.write_u32(0x1000u, 0x4000u);
            ram.write_u32(0x1004u, tx_bd::LAST_BUF | static_cast<uint32_t>(arp_req.size()));
            ram.write_u32(0x1008u, 0u);
            ram.write_u32(0x100Cu, tx_bd::USED);

            write32(init0, GEM0_BASE + reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
            sc_core::wait(20, sc_core::SC_NS);
            check(irq0.read() && !irq1.read(), "ASSERT GEM0 IRQ independent of GEM1 IRQ on TX");
            write32(init0, GEM0_BASE + reg::ISR, isr::TCOMP);
            sc_core::wait(sc_core::SC_ZERO_TIME);
            check(!irq0.read(), "ASSERT GEM0 IRQ cleared");

            check(echo.poll() == 1u && echo.arp_replies() == 1u, "ASSERT EchoResponder answered ARP Request");
            check(gem0.tap_bridge()->has_rx_ready(10), "ASSERT ARP Reply visible on GEM0 epoll");
            check(gem0.poll_host_rx() == 1u, "ASSERT GEM0 poll_host_rx drained ARP Reply");
            sc_core::wait(20, sc_core::SC_NS);

            check((ram.read_u32(0x2000u) & rx_bd::USED) != 0u, "ASSERT GEM0 RX BD0 received ARP Reply");
            const auto arp_rep = ram.read_bytes(0x6000u, 60u);
            check(arp_rep[12] == 0x08u && arp_rep[13] == 0x06u && arp_rep[21] == 0x02u,
                  "ASSERT ARP Reply opcode == 2");
            check(std::memcmp(&arp_rep[22], echo.config().host_mac.data(), 6u) == 0,
                  "ASSERT ARP Reply sender MAC matches EchoResponder");
            check(std::memcmp(&arp_rep[28], ip_gw.data(), 4u) == 0,
                  "ASSERT ARP Reply sender IP matches 10.0.2.2");

            // 4. GEM0 sends ICMP Echo Request -> EchoResponder replies -> GEM0 receives into RX BD1.
            write32(init0, GEM0_BASE + reg::ISR, isr::RCOMP);
            const auto icmp_req = build_icmp_echo_request(
                echo.config().host_mac, mac0, ip0, ip_gw, 0x5A01u, 1u, "vzlab-ping");
            ram.write_bytes(0x4200u, icmp_req);
            ram.write_u32(0x1008u, 0x4200u);
            ram.write_u32(0x100Cu, tx_bd::WRAP | tx_bd::LAST_BUF | static_cast<uint32_t>(icmp_req.size()));
            ram.write_u32(0x1004u, tx_bd::USED);
            write32(init0, GEM0_BASE + reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
            sc_core::wait(20, sc_core::SC_NS);

            check(echo.poll() == 1u && echo.icmp_replies() == 1u, "ASSERT EchoResponder answered ICMP Echo");
            check(gem0.poll_host_rx() == 1u, "ASSERT GEM0 poll_host_rx drained ICMP Echo Reply");
            sc_core::wait(20, sc_core::SC_NS);

            check((ram.read_u32(0x2008u) & rx_bd::USED) != 0u, "ASSERT GEM0 RX BD1 received ICMP Reply");
            const std::size_t rx_len = ram.read_u32(0x200Cu) & rx_bd::LEN_MASK;
            check(rx_len == icmp_req.size(), "ASSERT ICMP Echo Reply length matches request");
            const auto icmp_rep = ram.read_bytes(0x6800u, rx_len);
            check(icmp_rep[12] == 0x08u && icmp_rep[13] == 0x00u && icmp_rep[23] == 1u,
                  "ASSERT ICMP Echo Reply IPv4/ICMP protocol");
            check(EchoResponder::inet_checksum(&icmp_rep[14], 20u) == 0u,
                  "ASSERT ICMP Echo Reply IPv4 header checksum valid");
            check(EchoResponder::inet_checksum(&icmp_rep[34], rx_len - 34u) == 0u,
                  "ASSERT ICMP Echo Reply ICMP checksum valid");
            check(icmp_rep[34] == 0u && icmp_rep[35] == 0u && icmp_rep[38] == 0x5Au && icmp_rep[39] == 0x01u,
                  "ASSERT ICMP Echo Reply type=0 id=0x5A01");
            check(std::memcmp(&icmp_rep[42], "vzlab-ping", 10u) == 0,
                  "ASSERT ICMP Echo Reply payload preserved");

            // 5. Independent GEM1 RX injection asserts irq1 while irq0 stays cleared.
            write32(init0, GEM0_BASE + reg::ISR, isr::TCOMP | isr::RCOMP);
            sc_core::wait(sc_core::SC_ZERO_TIME);
            check(!irq0.read(), "ASSERT GEM0 IRQ clear before GEM1 test");

            const auto g1_frame = build_icmp_echo_request(
                mac1, mac0, ip0, ip_gw, 0x1122u, 7u, "gem1-rx");
            check(::send(peer1, g1_frame.data(), g1_frame.size(), MSG_NOSIGNAL) ==
                      static_cast<ssize_t>(g1_frame.size()),
                  "ASSERT peer1 sent frame to GEM1");
            check(gem1.poll_host_rx() == 1u, "ASSERT GEM1 poll_host_rx drained 1 frame");
            sc_core::wait(20, sc_core::SC_NS);

            check(!irq0.read() && irq1.read(), "ASSERT GEM1 IRQ asserted independently of GEM0");
            check((ram.read_u32(0x12000u) & rx_bd::USED) != 0u, "ASSERT GEM1 RX BD0 populated via shared DdrBus");
            check(ram.read_bytes(0x16000u, g1_frame.size()) == g1_frame, "ASSERT GEM1 DDR payload exact");

            // 6. Pause simulation, enqueue RX frame outside sc_start() (sc_is_running()==false),
            //    resume simulation and verify kick_pending() inside SC_THREAD delivers frame + asserts irq0.
            write32(init0, GEM0_BASE + reg::ISR, isr::IMR_MASK);
            sc_core::wait(sc_core::SC_ZERO_TIME);
            check(!irq0.read(), "ASSERT GEM0 IRQ cleared before pre-start wakeup regression");
            ram.write_u32(0x2000u, 0x6000u);
            ram.write_u32(0x2004u, 0u);
            ram.write_u32(0x2008u, 0x6800u | rx_bd::WRAP);
            ram.write_u32(0x200Cu, 0u);
            write32(init0, GEM0_BASE + reg::RBQP, 0x2000u);

            paused_for_kick_ = true;
            sc_core::sc_pause();
            sc_core::wait(sc_core::SC_ZERO_TIME);

            check(sc_core::sc_is_running(), "ASSERT resumed inside SystemC thread");
            gem0.kick_pending();
            sc_core::wait(20, sc_core::SC_NS);

            check((ram.read_u32(0x2000u) & rx_bd::USED) != 0u,
                  "ASSERT pre-start enqueued RX frame delivered after kick_pending()");
            check(irq0.read(), "ASSERT irq0 asserted after kick_pending() inside SC_THREAD");
            const auto kick_rx = ram.read_bytes(0x6000u, 60u);
            check(std::memcmp(&kick_rx[42], "kick-ok", 7u) == 0,
                  "ASSERT pre-start RX payload preserved across sc_start boundary");

            passed_ = true;
        } catch (const std::exception& e) {
            error_ = e.what();
        }
        sc_core::sc_stop();
    }

    bool paused_for_kick_{false};
    std::string error_;
    bool passed_{false};
};

}  // namespace

int sc_main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
    GemPlatformTestBench tb("tb");
    sc_core::sc_start();
    if (!tb.passed() && tb.error().empty() && tb.paused_for_kick()) {
        // Simulation paused before sc_stop(): sc_get_status() is SC_PAUSED (not SC_RUNNING).
        check(sc_core::sc_get_status() == sc_core::SC_PAUSED,
              "ASSERT sc_get_status() is SC_PAUSED between sc_start calls");
        const auto wake_frame = build_icmp_echo_request(
            {0x00u, 0x0Au, 0x35u, 0x00u, 0x01u, 0x22u},
            {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u},
            {10u, 0u, 2u, 2u},
            {10u, 0u, 2u, 15u},
            0x7788u,
            2u,
            "kick-ok-pad-012345");
        check(tb.gem0.enqueue_rx_frame(wake_frame), "ASSERT pre-start enqueue_rx_frame accepted");
        check(!tb.irq0.read(), "ASSERT irq0 still low while sc_is_running()==false");
        sc_core::sc_start();
    }
    if (!tb.passed()) {
        std::cerr << (tb.error().empty() ? "ASSERT platform test failed" : tb.error()) << '\n';
        return 1;
    }
    std::cout << "PASS gem.platform-mmio-irq\n";
    return 0;
}
