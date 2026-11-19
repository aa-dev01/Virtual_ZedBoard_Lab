#include "gem/cadence_gem.hpp"

#include <sys/socket.h>
#include <unistd.h>

#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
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

class EnvGuard {
public:
    explicit EnvGuard(const char* key) : key_(key) {
        const char* existing = std::getenv(key_);
        if (existing != nullptr) {
            had_value_ = true;
            old_value_ = existing;
        }
    }
    ~EnvGuard() {
        if (had_value_) {
            ::setenv(key_, old_value_.c_str(), 1);
        } else {
            ::unsetenv(key_);
        }
    }
    EnvGuard(const EnvGuard&) = delete;
    EnvGuard& operator=(const EnvGuard&) = delete;

private:
    const char* key_;
    bool had_value_{false};
    std::string old_value_{};
};

class TestDdrRam : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<TestDdrRam> target{"target"};

    explicit TestDdrRam(sc_core::sc_module_name name, std::size_t size_bytes = 0x100000u)
        : sc_core::sc_module(name),
          mem_(size_bytes, 0u) {
        target.register_b_transport(this, &TestDdrRam::b_transport);
    }

    [[nodiscard]] uint64_t size() const noexcept { return static_cast<uint64_t>(mem_.size()); }

    void clear() noexcept { std::fill(mem_.begin(), mem_.end(), 0u); }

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
        trans.set_response_status(tlm::TLM_OK_RESPONSE);
        (void)delay;
    }

    std::vector<uint8_t> mem_;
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

class GemTapTestBench : public sc_core::sc_module {
public:
    static constexpr uint64_t kDdrSize = 0x100000ULL;

    tlm_utils::simple_initiator_socket<GemTapTestBench> init0{"init0"};
    tlm_utils::simple_initiator_socket<GemTapTestBench> init1{"init1"};
    sc_core::sc_signal<bool> reset_n{"reset_n"};
    sc_core::sc_signal<bool> irq0{"irq0"};
    sc_core::sc_signal<bool> irq1{"irq1"};
    TestDdrRam ram0{"ram0", static_cast<std::size_t>(kDdrSize)};
    TestDdrRam ram1{"ram1", static_cast<std::size_t>(kDdrSize)};
    CadenceGem gem0{"gem0", CadenceGem::Config{GEM0_BASE, 0u, kDdrSize}};
    CadenceGem gem1{"gem1", CadenceGem::Config{GEM1_BASE, 7u, kDdrSize}};

    SC_HAS_PROCESS(GemTapTestBench);
    GemTapTestBench(sc_core::sc_module_name name, std::string target_case)
        : sc_core::sc_module(name),
          target_case_(std::move(target_case)) {
        gem0.reset_n(reset_n);
        gem0.irq(irq0);
        init0.bind(gem0.target);
        gem0.dma.bind(ram0.target);

        gem1.reset_n(reset_n);
        gem1.irq(irq1);
        init1.bind(gem1.target);
        gem1.dma.bind(ram1.target);

        SC_THREAD(run);
    }

    [[nodiscard]] bool passed() const noexcept { return passed_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    uint32_t read32(tlm_utils::simple_initiator_socket<GemTapTestBench>& sock, uint32_t offset) {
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

    void write32(tlm_utils::simple_initiator_socket<GemTapTestBench>& sock, uint32_t offset, uint32_t val) {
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
        ram0.clear();
        ram1.clear();
        gem0.attach_tap_bridge(nullptr);
        gem1.attach_tap_bridge(nullptr);
        gem0.set_tx_sink(nullptr);
        gem1.set_tx_sink(nullptr);
        reset_n.write(false);
        sc_core::wait(10, sc_core::SC_NS);
        reset_n.write(true);
        sc_core::wait(10, sc_core::SC_NS);
    }

    void test_tap_socketpair_fallback() {
        // 1. Disabled mode leaves all descriptors closed.
        TapBridge disabled(TapConfig{TapMode::Disabled, "tap-vz0"});
        check(disabled.host_fd() == -1 && disabled.peer_fd() == -1 && disabled.epoll_fd() == -1,
              "ASSERT Disabled TapBridge has invalid FDs");
        check(!disabled.is_real_tap() && !disabled.is_socketpair(), "ASSERT Disabled mode flags false");
        check(!disabled.has_rx_ready(0), "ASSERT Disabled has_rx_ready false");
        check(!disabled.send_frame(std::vector<uint8_t>(60u, 0x11u)), "ASSERT Disabled send_frame false");
        std::vector<uint8_t> tmp;
        check(!disabled.try_recv_frame(tmp), "ASSERT Disabled try_recv_frame false");
        check(disabled.drain_rx(4u, [](std::vector<uint8_t>) { return true; }) == 0u, "ASSERT Disabled drain_rx 0");

        // 2. Socketpair mode creates valid host/peer/epoll FDs and supports RAII move.
        TapBridge sp(TapConfig{TapMode::Socketpair, "tap-sp0"});
        check(sp.is_socketpair() && !sp.is_real_tap(), "ASSERT Socketpair mode flags");
        check(sp.host_fd() >= 0 && sp.peer_fd() >= 0 && sp.epoll_fd() >= 0, "ASSERT Socketpair FDs valid");
        check(sp.device_name() == "tap-sp0", "ASSERT Socketpair device_name preserved");
        const int orig_host = sp.host_fd();
        TapBridge sp_moved(std::move(sp));
        check(sp_moved.host_fd() == orig_host && sp.host_fd() == -1, "ASSERT TapBridge RAII move");

        // 3. Auto mode honors VZLAB_TAP_DEV override and succeeds via real TAP or socketpair fallback.
        {
            EnvGuard env_guard("VZLAB_TAP_DEV");
            ::setenv("VZLAB_TAP_DEV", "vzlab-auto0", 1);
            TapBridge auto_bridge(TapConfig{TapMode::Auto, "tap-vz0"});
            check(auto_bridge.device_name() == "vzlab-auto0", "ASSERT Auto honors VZLAB_TAP_DEV override");
            check(auto_bridge.is_real_tap() || auto_bridge.is_socketpair(),
                  "ASSERT Auto initializes real TAP or socketpair fallback");
            check(auto_bridge.host_fd() >= 0 && auto_bridge.epoll_fd() >= 0,
                  "ASSERT Auto bridge has valid host and epoll FDs");
        }

        // 4. Explicit config name is not overwritten by VZLAB_TAP_DEV.
        {
            EnvGuard env_guard("VZLAB_TAP_DEV");
            ::setenv("VZLAB_TAP_DEV", "vzlab-env-ignored", 1);
            TapBridge explicit_bridge(TapConfig{TapMode::Socketpair, "tap-explicit"});
            check(explicit_bridge.device_name() == "tap-explicit",
                  "ASSERT explicit device_name overrides VZLAB_TAP_DEV");
        }

        // 5. TapOnly with invalid interface name throws std::runtime_error with OS error text.
        bool threw = false;
        try {
            TapBridge bad_tap(TapConfig{TapMode::TapOnly, "bad/if"});
        } catch (const std::runtime_error& e) {
            threw = std::string_view(e.what()).size() > 0u;
        }
        check(threw, "ASSERT TapOnly invalid interface throws std::runtime_error");

        // 6. Frame length checks (<14 and >16384 rejected).
        check(!sp_moved.send_frame(std::vector<uint8_t>(13u, 0xAAu)), "ASSERT <14B frame rejected");
        check(!sp_moved.send_frame(std::vector<uint8_t>(16385u, 0xAAu)), "ASSERT >16384B frame rejected");
    }

    void test_tap_tx_rx_loopback() {
        auto bridge = std::make_unique<TapBridge>(TapConfig{TapMode::Socketpair, "tap-vz0"});
        const int peer = bridge->peer_fd();
        check(peer >= 0, "ASSERT socketpair peer_fd valid");

        gem0.attach_tap_bridge(std::move(bridge));
        check(gem0.tap_bridge() != nullptr && gem0.host_fd() >= 0, "ASSERT TapBridge attached to GEM0");

        // TX DMA -> TapBridge -> peer_fd().
        const auto tx_frame = make_eth_frame(
            {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            0x0806u,
            60u,
            0x21u);
        ram0.write_bytes(0x4000u, tx_frame);
        ram0.write_u32(0x1000u, 0x4000u);
        ram0.write_u32(0x1004u, tx_bd::LAST_BUF | 60u);
        ram0.write_u32(0x1008u, 0u);
        ram0.write_u32(0x100Cu, tx_bd::USED);

        // Prepare RX BD at 0x2000 for peer_fd() -> GEM0 RX DMA.
        ram0.write_u32(0x2000u, 0x6000u | rx_bd::WRAP);
        ram0.write_u32(0x2004u, 0u);

        write32(init0, reg::TBQP, 0x1000u);
        write32(init0, reg::RBQP, 0x2000u);
        write32(init0, reg::NWCFG, nwcfg::CAF);
        write32(init0, reg::IER, isr::TCOMP | isr::RCOMP);
        write32(init0, reg::NWCTRL, nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);

        sc_core::wait(20, sc_core::SC_NS);

        check(gem0.tap_bridge()->tx_frames() == 1u, "ASSERT TapBridge tx_frames == 1");
        std::vector<uint8_t> peer_rx(TapBridge::kMaxEthFrame, 0u);
        const ssize_t nread = ::recv(peer, peer_rx.data(), peer_rx.size(), 0);
        check(nread == 60, "ASSERT peer_fd received 60-byte TX frame");
        peer_rx.resize(static_cast<std::size_t>(nread));
        check(peer_rx == tx_frame, "ASSERT peer_fd received exact TX frame bytes");

        // peer_fd() -> epoll has_rx_ready -> poll_host_rx -> RX DMA -> DDR.
        const auto rx_frame = make_eth_frame(
            {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
            {0x02u, 0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu},
            0x0800u,
            64u,
            0x77u);
        write32(init0, reg::ISR, isr::TCOMP);
        sc_core::wait(sc_core::SC_ZERO_TIME);
        check(!irq0.read(), "ASSERT IRQ cleared before host RX injection");

        const ssize_t nsent = ::send(peer, rx_frame.data(), rx_frame.size(), MSG_NOSIGNAL);
        check(nsent == 64, "ASSERT peer_fd injected 64-byte RX frame");
        check(gem0.tap_bridge()->has_rx_ready(10), "ASSERT epoll reports RX ready");
        check(gem0.poll_host_rx(16u) == 1u, "ASSERT poll_host_rx drained 1 frame");
        check(gem0.tap_bridge()->rx_frames() == 1u, "ASSERT TapBridge rx_frames == 1");

        sc_core::wait(20, sc_core::SC_NS);

        check((ram0.read_u32(0x2000u) & rx_bd::USED) != 0u, "ASSERT RX BD USED set after tap RX");
        check((ram0.read_u32(0x2004u) & rx_bd::LEN_MASK) == 64u, "ASSERT RX BD length == 64");
        check(ram0.read_bytes(0x6000u, 64u) == rx_frame, "ASSERT DDR RX payload matches peer_fd frame");
        check((read32(init0, reg::ISR) & isr::RCOMP) != 0u, "ASSERT ISR.RCOMP set after tap RX");
        check(irq0.read(), "ASSERT IRQ asserted after tap RX");
    }

    void test_tap_virtual_switch() {
        // Verify GEM0 (0xE000B000, phy=0) and GEM1 (0xE000C000, phy=7) MDIO identities.
        check(gem0.config().base_addr == GEM0_BASE && gem1.config().base_addr == GEM1_BASE,
              "ASSERT GEM0 and GEM1 base addresses");
        write32(init0, reg::NWCTRL, nwctrl::MDEN);
        write32(init1, reg::NWCTRL, nwctrl::MDEN);
        write32(init0, reg::PHYMNT, encode_phymnt(true, 0u, phy_reg::PHYID2));
        write32(init1, reg::PHYMNT, encode_phymnt(true, 7u, phy_reg::PHYID2));
        check((read32(init0, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0DD1u, "ASSERT GEM0 PHY0 ID2");
        check((read32(init1, reg::PHYMNT) & phymnt::DATA_MASK) == 0x0DD1u, "ASSERT GEM1 PHY7 ID2");

        // Configure 3-port LoopbackSwitch: p0=GEM0, p1=GEM1, p2=monitor.
        LoopbackSwitch sw;
        std::vector<std::vector<uint8_t>> monitor_frames;
        const std::size_t p0 = sw.add_port([this](std::vector<uint8_t> f) {
            return gem0.enqueue_rx_frame(std::move(f));
        });
        const std::size_t p1 = sw.add_port([this](std::vector<uint8_t> f) {
            return gem1.enqueue_rx_frame(std::move(f));
        });
        const std::size_t p2 = sw.add_port([&monitor_frames](std::vector<uint8_t> f) {
            monitor_frames.push_back(std::move(f));
            return true;
        });

        gem0.set_tx_sink([&sw, p0](const std::vector<uint8_t>& f) { sw.forward(p0, f); });
        gem1.set_tx_sink([&sw, p1](const std::vector<uint8_t>& f) { sw.forward(p1, f); });

        const std::array<uint8_t, 6> mac0{0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u};
        const std::array<uint8_t, 6> mac1{0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u};
        const std::array<uint8_t, 6> bcast{0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};

        // Configure SA1 on GEM0 and GEM1 (no CAF promiscuous mode).
        write32(init0, reg::SAB1, 0x00000002u);
        write32(init0, reg::SAT1, 0x00000100u);
        write32(init1, reg::SAB1, 0x00000002u);
        write32(init1, reg::SAT1, 0x00000200u);

        // Set up RX rings for GEM0 (2 BDs) and GEM1 (2 BDs).
        ram0.write_u32(0x2000u, 0x6000u);
        ram0.write_u32(0x2004u, 0u);
        ram0.write_u32(0x2008u, 0x6100u | rx_bd::WRAP);
        ram0.write_u32(0x200Cu, 0u);

        ram1.write_u32(0x2000u, 0x6000u);
        ram1.write_u32(0x2004u, 0u);
        ram1.write_u32(0x2008u, 0x6100u | rx_bd::WRAP);
        ram1.write_u32(0x200Cu, 0u);

        write32(init0, reg::RBQP, 0x2000u);
        write32(init1, reg::RBQP, 0x2000u);
        write32(init0, reg::TBQP, 0x1000u);
        write32(init1, reg::TBQP, 0x1000u);
        write32(init0, reg::IER, isr::RCOMP | isr::TCOMP);
        write32(init1, reg::IER, isr::RCOMP | isr::TCOMP);

        // 1. GEM0 broadcasts -> floods to GEM1 + monitor, learns mac0 -> p0, never echoes to GEM0.
        const auto f_bcast = make_eth_frame(bcast, mac0, 0x0806u, 60u, 0x10u);
        ram0.write_bytes(0x4000u, f_bcast);
        ram0.write_u32(0x1000u, 0x4000u);
        ram0.write_u32(0x1004u, tx_bd::LAST_BUF | 60u);
        ram0.write_u32(0x1008u, 0u);
        ram0.write_u32(0x100Cu, tx_bd::USED);

        write32(init1, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN);
        write32(init0, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(sw.learned_port(mac0) == std::optional<std::size_t>{p0}, "ASSERT switch learned mac0 -> p0");
        check(!sw.learned_port(mac1).has_value(), "ASSERT mac1 not yet learned");
        check(monitor_frames.size() == 1u && monitor_frames[0] == f_bcast, "ASSERT broadcast flooded to monitor");
        check((ram1.read_u32(0x2000u) & rx_bd::USED) != 0u, "ASSERT broadcast delivered to GEM1 RX BD0");
        check((ram1.read_u32(0x2004u) & rx_bd::BCAST) != 0u, "ASSERT GEM1 BD0 BCAST flag");
        check(ram1.read_bytes(0x6000u, 60u) == f_bcast, "ASSERT GEM1 BD0 payload matches broadcast");
        check((ram0.read_u32(0x2000u) & rx_bd::USED) == 0u, "ASSERT broadcast not echoed back to GEM0");
        check(irq1.read(), "ASSERT GEM1 IRQ raised on broadcast RX");

        // 2. GEM1 sends unknown unicast -> floods to monitor & GEM0 (GEM0 SA1 filters it out), learns mac1 -> p1.
        const std::array<uint8_t, 6> unknown_mac{0x02u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u};
        const auto f_unknown = make_eth_frame(unknown_mac, mac1, 0x0800u, 64u, 0x30u);
        ram1.write_bytes(0x4000u, f_unknown);
        ram1.write_u32(0x1000u, 0x4000u);
        ram1.write_u32(0x1004u, tx_bd::LAST_BUF | 64u);
        ram1.write_u32(0x1008u, 0u);
        ram1.write_u32(0x100Cu, tx_bd::USED);
        write32(init1, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(sw.learned_port(mac1) == std::optional<std::size_t>{p1}, "ASSERT switch learned mac1 -> p1");
        check(monitor_frames.size() == 2u && monitor_frames[1] == f_unknown,
              "ASSERT unknown unicast flooded to monitor");
        check((ram0.read_u32(0x2000u) & rx_bd::USED) == 0u,
              "ASSERT GEM0 SA1 rejected unknown destination frame");

        // 3. GEM1 sends unicast to learned mac0 -> strictly forwarded to GEM0, NOT flooded to monitor (p2)!
        const auto f_g1_to_g0 = make_eth_frame(mac0, mac1, 0x0800u, 70u, 0x50u);
        ram1.write_bytes(0x4100u, f_g1_to_g0);
        ram1.write_u32(0x1008u, 0x4100u);
        ram1.write_u32(0x100Cu, tx_bd::WRAP | tx_bd::LAST_BUF | 70u);
        ram1.write_u32(0x1004u, tx_bd::USED);
        write32(init1, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(monitor_frames.size() == 2u, "ASSERT known unicast GEM1->GEM0 NOT flooded to monitor p2");
        check((ram0.read_u32(0x2000u) & rx_bd::USED) != 0u, "ASSERT GEM0 RX BD0 received unicast");
        check((ram0.read_u32(0x2004u) & rx_bd::UCAST) != 0u, "ASSERT GEM0 BD0 UCAST flag");
        check(ram0.read_bytes(0x6000u, 70u) == f_g1_to_g0, "ASSERT GEM0 BD0 unicast payload matches");

        // 4. GEM0 replies unicast to learned mac1 -> strictly forwarded to GEM1, NOT flooded to monitor (p2)!
        const auto f_g0_to_g1 = make_eth_frame(mac1, mac0, 0x0800u, 72u, 0x70u);
        ram0.write_bytes(0x4100u, f_g0_to_g1);
        ram0.write_u32(0x1008u, 0x4100u);
        ram0.write_u32(0x100Cu, tx_bd::WRAP | tx_bd::LAST_BUF | 72u);
        ram0.write_u32(0x1004u, tx_bd::USED);
        write32(init0, reg::NWCTRL, nwctrl::MDEN | nwctrl::RXEN | nwctrl::TXEN | nwctrl::TXSTART);
        sc_core::wait(20, sc_core::SC_NS);

        check(monitor_frames.size() == 2u, "ASSERT known unicast GEM0->GEM1 NOT flooded to monitor p2");
        check((ram1.read_u32(0x2008u) & rx_bd::USED) != 0u, "ASSERT GEM1 RX BD1 received reply");
        check((ram1.read_u32(0x200Cu) & rx_bd::UCAST) != 0u, "ASSERT GEM1 BD1 UCAST flag");
        check(ram1.read_bytes(0x6100u, 72u) == f_g0_to_g1, "ASSERT GEM1 BD1 reply payload matches");
        (void)p2;
    }

    void test_tap_nonblocking_drain() {
        auto bridge = std::make_unique<TapBridge>(TapConfig{TapMode::Socketpair, "tap-nb"});
        const int peer = bridge->peer_fd();

        // Empty non-blocking checks return false immediately.
        check(!bridge->has_rx_ready(0), "ASSERT empty bridge has_rx_ready(0) false");
        std::vector<uint8_t> empty_frame;
        check(!bridge->try_recv_frame(empty_frame), "ASSERT empty try_recv_frame false");

        gem0.attach_tap_bridge(std::move(bridge));

        // Prepare 8 RX BDs in DDR.
        for (uint32_t i = 0u; i < 8u; ++i) {
            const uint32_t wrap = (i == 7u) ? rx_bd::WRAP : 0u;
            ram0.write_u32(0x2000u + i * 8u, (0x6000u + i * 0x100u) | wrap);
            ram0.write_u32(0x2004u + i * 8u, 0u);
        }
        write32(init0, reg::RBQP, 0x2000u);
        write32(init0, reg::NWCFG, nwcfg::CAF);

        // Send 6 frames into peer_fd while RXEN=0.
        std::vector<std::vector<uint8_t>> sent_frames;
        for (uint8_t i = 0u; i < 6u; ++i) {
            auto f = make_eth_frame(
                {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u},
                {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x20u},
                0x0800u,
                60u,
                static_cast<uint8_t>(0x10u + i));
            check(::send(peer, f.data(), f.size(), MSG_NOSIGNAL) == 60, "ASSERT peer send 60B frame");
            sent_frames.push_back(std::move(f));
        }

        // poll_host_rx with RXEN=0 must not drain frames.
        check(gem0.poll_host_rx(16u) == 0u, "ASSERT poll_host_rx returns 0 when RXEN=0");
        check(gem0.tap_bridge()->has_rx_ready(0), "ASSERT queued frames remain when RXEN=0");

        // Enable RXEN, drain bounded batch of 4 frames, verify 2 remain, then drain remaining 2.
        write32(init0, reg::NWCTRL, nwctrl::RXEN);
        check(gem0.poll_host_rx(4u) == 4u, "ASSERT poll_host_rx(4) drained exactly 4 frames");
        check(gem0.tap_bridge()->has_rx_ready(0), "ASSERT 2 frames remain ready after bounded drain");
        check(gem0.poll_host_rx(16u) == 2u, "ASSERT second poll_host_rx drained remaining 2 frames");
        check(!gem0.tap_bridge()->has_rx_ready(0), "ASSERT socketpair empty after draining all 6");
        check(gem0.tap_bridge()->rx_frames() == 6u, "ASSERT rx_frames == 6");

        sc_core::wait(20, sc_core::SC_NS);
        for (uint32_t i = 0u; i < 6u; ++i) {
            check((ram0.read_u32(0x2000u + i * 8u) & rx_bd::USED) != 0u, "ASSERT drained BD USED set");
            check(ram0.read_bytes(0x6000u + i * 0x100u, 60u) == sent_frames[i],
                  "ASSERT drained BD payload matches sent frame");
        }

        // Non-blocking send saturation increments tx_drops() without blocking.
        int sndbuf = 4096;
        ::setsockopt(gem0.host_fd(), SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
        const std::vector<uint8_t> big_frame(1500u, 0x5Au);
        bool saw_drop = false;
        for (int i = 0; i < 512; ++i) {
            if (!gem0.tap_bridge()->send_frame(big_frame)) {
                saw_drop = true;
                break;
            }
        }
        check(saw_drop && gem0.tap_bridge()->tx_drops() >= 1u,
              "ASSERT non-blocking send saturation increments tx_drops without blocking");
    }

    void run_case(std::string_view name) {
        reset_all();
        if (name == "tap-socketpair-fallback") {
            test_tap_socketpair_fallback();
        } else if (name == "tap-tx-rx-loopback") {
            test_tap_tx_rx_loopback();
        } else if (name == "tap-virtual-switch") {
            test_tap_virtual_switch();
        } else if (name == "tap-nonblocking-drain") {
            test_tap_nonblocking_drain();
        } else {
            throw std::runtime_error("ASSERT unknown TAP test case");
        }
    }

    void run() {
        try {
            if (target_case_.empty()) {
                for (const char* name : {
                         "tap-socketpair-fallback",
                         "tap-tx-rx-loopback",
                         "tap-virtual-switch",
                         "tap-nonblocking-drain"}) {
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
            std::cerr << "Usage: vzlab-gem-tap-tests [--case <name>]\n";
            return 2;
        }
    }

    GemTapTestBench tb("tb", case_name);
    sc_core::sc_start();
    if (!tb.passed()) {
        std::cerr << (tb.error().empty() ? "ASSERT TAP test failed" : tb.error()) << '\n';
        return 1;
    }
    std::cout << "PASS " << (case_name.empty() ? "all" : case_name) << '\n';
    return 0;
}
