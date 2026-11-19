#pragma once

#include <systemc>
#include <tlm>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include "gem/gem_dma.hpp"
#include "gem/gem_regs.hpp"
#include "gem/phy_88e1512.hpp"
#include "gem/tap_bridge.hpp"

namespace vzlab::gem {

struct GemConfig {
    uint32_t base_addr = GEM0_BASE;
    uint8_t phy_addr = 0u;
    uint64_t ddr_end = 0x08000000ULL;
};

class CadenceGem : public sc_core::sc_module {
public:
    using Config = GemConfig;
    using TxFrameSink = std::function<void(const std::vector<uint8_t>&)>;

    static constexpr std::size_t kMaxRxFifo = 64u;
    static constexpr std::size_t kMaxTxBdsPerStart = 1024u;
    static constexpr std::size_t kMaxTxFragsPerFrame = 64u;
    static constexpr std::size_t kMaxTxFrameBytes = 16384u;
    static constexpr std::size_t kMaxBdChain = 256u;

    tlm_utils::simple_target_socket<CadenceGem> target{"target"};
    tlm_utils::simple_initiator_socket_optional<CadenceGem> dma{"dma"};
    sc_core::sc_in<bool> reset_n{"reset_n"};
    sc_core::sc_out<bool> irq{"irq"};

    SC_HAS_PROCESS(CadenceGem);
    explicit CadenceGem(sc_core::sc_module_name name);
    CadenceGem(sc_core::sc_module_name name, Config cfg);

    [[nodiscard]] const Config& config() const noexcept { return cfg_; }

    [[nodiscard]] Phy88E1512& phy() noexcept { return phy_; }
    [[nodiscard]] const Phy88E1512& phy() const noexcept { return phy_; }

    void set_tx_sink(TxFrameSink sink);
    bool enqueue_rx_frame(std::vector<uint8_t> frame);
    void attach_tap_bridge(std::unique_ptr<TapBridge> bridge);
    [[nodiscard]] TapBridge* tap_bridge() const noexcept { return tap_bridge_.get(); }
    [[nodiscard]] int host_fd() const noexcept { return tap_bridge_ ? tap_bridge_->host_fd() : -1; }
    [[nodiscard]] bool rx_enabled() const noexcept { return reset_released() && (nwctrl_ & nwctrl::RXEN) != 0u; }
    [[nodiscard]] bool has_pending_work() const noexcept {
        return reset_released() &&
               (tx_pending_ || rx_in_flight_ ||
                ((nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_ && !rx_fifo_.empty()));
    }
    std::size_t poll_host_rx(std::size_t max_frames = 16u);
    void kick_pending();

    [[nodiscard]] uint32_t read_reg(uint32_t offset) const noexcept;
    void write_reg(uint32_t offset, uint32_t value) noexcept;

    void raise_irq_bits(uint32_t bits) noexcept;
    void set_txsr_bits(uint32_t bits) noexcept;
    void set_rxsr_bits(uint32_t bits) noexcept;

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay);
    void on_reset();
    void drive_irq();
    void dma_thread();
    void process_tx();
    void process_rx();
    [[nodiscard]] bool reset_released() const noexcept;
    [[nodiscard]] bool reset_aborted(uint64_t rgen) const noexcept {
        return !reset_released() || reset_gen_ != rgen;
    }
    [[nodiscard]] bool tx_aborted(uint64_t rgen, uint64_t tgen) const noexcept {
        return reset_aborted(rgen) || tx_gen_ != tgen || (nwctrl_ & nwctrl::TXEN) == 0u;
    }
    [[nodiscard]] bool rx_aborted(uint64_t rgen, uint64_t rxgen) const noexcept {
        return reset_aborted(rgen) || rx_gen_ != rxgen || (nwctrl_ & nwctrl::RXEN) == 0u;
    }
    [[nodiscard]] bool rx_accepts_frame(
        const std::vector<uint8_t>& frame,
        bool& is_bcast,
        bool& is_mcast) const noexcept;
    void reset_registers() noexcept;
    void update_irq() noexcept;

    Config cfg_{};
    Phy88E1512 phy_{0u};
    sc_core::sc_event irq_event_{"irq_event"};
    sc_core::sc_event dma_event_{"dma_event"};
    sc_core::sc_process_handle dma_thread_handle_{};

    TxFrameSink tx_sink_{};
    std::unique_ptr<TapBridge> tap_bridge_{};
    std::deque<std::vector<uint8_t>> rx_fifo_{};
    bool tx_pending_{false};
    bool tx_in_flight_{false};
    bool tx_halt_requested_{false};
    bool rx_in_flight_{false};
    bool rx_error_halt_{false};
    bool sa1_enabled_{false};
    uint32_t current_rx_bd_ptr_{0u};
    uint32_t current_tx_bd_ptr_{0u};
    uint64_t reset_gen_{0u};
    uint64_t tx_gen_{0u};
    uint64_t rx_gen_{0u};
    uint64_t tx_start_gen_{0u};

    uint32_t nwctrl_{rst::NWCTRL};
    uint32_t nwcfg_{rst::NWCFG};
    uint32_t nwsr_{rst::NWSR};
    uint32_t userio_{rst::USERIO};
    uint32_t dmacfg_{rst::DMACFG};
    uint32_t txsr_{rst::TXSR};
    uint32_t rbqp_{rst::RBQP};
    uint32_t tbqp_{rst::TBQP};
    uint32_t rxsr_{rst::RXSR};
    uint32_t isr_{rst::ISR};
    uint32_t imr_{rst::IMR};
    uint32_t phymnt_{rst::PHYMNT};
    uint32_t hashb_{0u};
    uint32_t hasht_{0u};
    std::array<uint32_t, 4> sab_{};
    std::array<uint32_t, 4> sat_{};
};

}  // namespace vzlab::gem
