#pragma once

#include <systemc>
#include <tlm>
#include <tlm_utils/simple_target_socket.h>

#include <array>
#include <cstdint>

#include "gem/gem_regs.hpp"
#include "gem/phy_88e1512.hpp"

namespace vzlab::gem {

struct GemConfig {
    uint32_t base_addr = GEM0_BASE;
    uint8_t phy_addr = 0u;
    uint64_t ddr_end = 0x08000000ULL;
};

class CadenceGem : public sc_core::sc_module {
public:
    using Config = GemConfig;

    tlm_utils::simple_target_socket<CadenceGem> target{"target"};
    sc_core::sc_in<bool> reset_n{"reset_n"};
    sc_core::sc_out<bool> irq{"irq"};

    SC_HAS_PROCESS(CadenceGem);
    explicit CadenceGem(sc_core::sc_module_name name);
    CadenceGem(sc_core::sc_module_name name, Config cfg);

    [[nodiscard]] const Config& config() const noexcept { return cfg_; }

    [[nodiscard]] Phy88E1512& phy() noexcept { return phy_; }
    [[nodiscard]] const Phy88E1512& phy() const noexcept { return phy_; }

    [[nodiscard]] uint32_t read_reg(uint32_t offset) const noexcept;
    void write_reg(uint32_t offset, uint32_t value) noexcept;

    void raise_irq_bits(uint32_t bits) noexcept;
    void set_txsr_bits(uint32_t bits) noexcept;
    void set_rxsr_bits(uint32_t bits) noexcept;

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay);
    void on_reset();
    void drive_irq();
    void reset_registers() noexcept;
    void update_irq() noexcept;

    Config cfg_{};
    Phy88E1512 phy_{0u};
    sc_core::sc_event irq_event_{"irq_event"};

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
