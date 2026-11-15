#include "gem/cadence_gem.hpp"

#include <cstring>

namespace vzlab::gem {

CadenceGem::CadenceGem(sc_core::sc_module_name name)
    : CadenceGem(name, Config{}) {}

CadenceGem::CadenceGem(sc_core::sc_module_name name, Config cfg)
    : sc_core::sc_module(name),
      cfg_(cfg),
      phy_(cfg.phy_addr) {
    target.register_b_transport(this, &CadenceGem::b_transport);
    irq.initialize(false);
    reset_registers();

    SC_METHOD(on_reset);
    sensitive << reset_n;

    SC_METHOD(drive_irq);
    sensitive << reset_n << irq_event_;
}

void CadenceGem::reset_registers() noexcept {
    nwctrl_ = rst::NWCTRL;
    nwcfg_ = rst::NWCFG;
    nwsr_ = rst::NWSR;
    userio_ = rst::USERIO;
    dmacfg_ = rst::DMACFG;
    txsr_ = rst::TXSR;
    rbqp_ = rst::RBQP;
    tbqp_ = rst::TBQP;
    rxsr_ = rst::RXSR;
    isr_ = rst::ISR;
    imr_ = rst::IMR;
    phymnt_ = rst::PHYMNT;
    hashb_ = 0u;
    hasht_ = 0u;
    sab_.fill(0u);
    sat_.fill(0u);
    phy_.reset();
}

void CadenceGem::on_reset() {
    if (!reset_n.read()) {
        reset_registers();
    }
}

void CadenceGem::drive_irq() {
    if (irq.get_interface() == nullptr) {
        return;
    }
    const bool reset_released = (reset_n.get_interface() == nullptr) || reset_n.read();
    const bool active = reset_released && ((isr_ & ~imr_) != 0u);
    irq.write(active);
}

void CadenceGem::update_irq() noexcept {
    if (sc_core::sc_is_running()) {
        irq_event_.notify();
    }
}

void CadenceGem::raise_irq_bits(uint32_t bits) noexcept {
    isr_ |= (bits & isr::IMR_MASK);
    update_irq();
}

void CadenceGem::set_txsr_bits(uint32_t bits) noexcept {
    txsr_ |= (bits & (txsr::W1C_MASK | txsr::TGO));
}

void CadenceGem::set_rxsr_bits(uint32_t bits) noexcept {
    rxsr_ |= (bits & rxsr::W1C_MASK);
}

uint32_t CadenceGem::read_reg(uint32_t offset) const noexcept {
    switch (offset) {
    case reg::NWCTRL:
        return nwctrl_;
    case reg::NWCFG:
        return nwcfg_;
    case reg::NWSR:
        return nwsr_;
    case reg::USERIO:
        return userio_;
    case reg::DMACFG:
        return dmacfg_;
    case reg::TXSR:
        return txsr_;
    case reg::RBQP:
        return rbqp_;
    case reg::TBQP:
        return tbqp_;
    case reg::RXSR:
        return rxsr_;
    case reg::ISR:
        return isr_;
    case reg::IER:
    case reg::IDR:
        return 0u;
    case reg::IMR:
        return imr_;
    case reg::PHYMNT:
        return phymnt_;
    case reg::HASHB:
        return hashb_;
    case reg::HASHT:
        return hasht_;
    case reg::SAB1:
        return sab_[0];
    case reg::SAT1:
        return sat_[0];
    case reg::SAB2:
        return sab_[1];
    case reg::SAT2:
        return sat_[1];
    case reg::SAB3:
        return sab_[2];
    case reg::SAT3:
        return sat_[2];
    case reg::SAB4:
        return sab_[3];
    case reg::SAT4:
        return sat_[3];
    case reg::DESIGNCFG_DEBUG1:
        return rst::DESIGNCFG_DEBUG1;
    case reg::DCFG1:
        return rst::DCFG1;
    case reg::DCFG2:
        return rst::DCFG2;
    case reg::DCFG6:
        return rst::DCFG6;
    default:
        return 0u;
    }
}

void CadenceGem::write_reg(uint32_t offset, uint32_t value) noexcept {
    switch (offset) {
    case reg::NWCTRL:
        nwctrl_ = (value & nwctrl::PERSISTENT_MASK) & ~nwctrl::SELF_CLEAR_MASK;
        break;
    case reg::NWCFG:
        nwcfg_ = value;
        break;
    case reg::USERIO:
        userio_ = value;
        break;
    case reg::DMACFG:
        dmacfg_ = value;
        break;
    case reg::TXSR:
        txsr_ &= ~(value & txsr::W1C_MASK);
        break;
    case reg::RBQP:
        rbqp_ = value;
        break;
    case reg::TBQP:
        tbqp_ = value;
        break;
    case reg::RXSR:
        rxsr_ &= ~(value & rxsr::W1C_MASK);
        break;
    case reg::ISR:
        isr_ &= ~(value & isr::IMR_MASK);
        update_irq();
        break;
    case reg::IER:
        imr_ &= ~(value & isr::IMR_MASK);
        update_irq();
        break;
    case reg::IDR:
        imr_ |= (value & isr::IMR_MASK);
        update_irq();
        break;
    case reg::PHYMNT: {
        phymnt_ = value;
        const uint32_t sof = (value >> phymnt::SOF_SHIFT) & 0x3u;
        const uint32_t rw = (value >> phymnt::RW_SHIFT) & 0x3u;
        const uint8_t phya = static_cast<uint8_t>((value >> phymnt::PHYA_SHIFT) & 0x1Fu);
        const uint8_t rega = static_cast<uint8_t>((value >> phymnt::REGA_SHIFT) & 0x1Fu);
        const uint32_t must10 = (value >> phymnt::MUST10_SHIFT) & 0x3u;
        const uint16_t data = static_cast<uint16_t>(value & phymnt::DATA_MASK);

        if ((nwctrl_ & nwctrl::MDEN) != 0u &&
            sof == phymnt::SOF_VALID &&
            must10 == phymnt::MUST10_VALID) {
            if (rw == phymnt::RW_READ) {
                const uint16_t result = phy_.read(phya, rega);
                phymnt_ = (value & ~phymnt::DATA_MASK) | static_cast<uint32_t>(result);
                nwsr_ |= nwsr::IDLE;
                raise_irq_bits(isr::MFD);
            } else if (rw == phymnt::RW_WRITE) {
                phy_.write(phya, rega, data);
                nwsr_ |= nwsr::IDLE;
                raise_irq_bits(isr::MFD);
            }
        }
        break;
    }
    case reg::HASHB:
        hashb_ = value;
        break;
    case reg::HASHT:
        hasht_ = value;
        break;
    case reg::SAB1:
        sab_[0] = value;
        break;
    case reg::SAT1:
        sat_[0] = value;
        break;
    case reg::SAB2:
        sab_[1] = value;
        break;
    case reg::SAT2:
        sat_[1] = value;
        break;
    case reg::SAB3:
        sab_[2] = value;
        break;
    case reg::SAT3:
        sat_[2] = value;
        break;
    case reg::SAB4:
        sab_[3] = value;
        break;
    case reg::SAT4:
        sat_[3] = value;
        break;
    default:
        // RO registers (NWSR, IMR, DESIGNCFG_DEBUG1, stats, DCFG*) and reserved words ignore writes.
        break;
    }
}

void CadenceGem::b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
    const auto addr = trans.get_address();
    if (addr >= GEM_REG_SPAN || (addr & 0x3ULL) != 0ULL) {
        trans.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
        return;
    }

    const auto* be = trans.get_byte_enable_ptr();
    const auto be_len = trans.get_byte_enable_length();
    if (be == nullptr) {
        if (be_len != 0u) {
            trans.set_response_status(tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE);
            return;
        }
    } else {
        if (be_len != 4u || be[0] != 0xFFu || be[1] != 0xFFu || be[2] != 0xFFu || be[3] != 0xFFu) {
            trans.set_response_status(tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE);
            return;
        }
    }

    if (trans.get_data_ptr() == nullptr ||
        trans.get_data_length() != 4u ||
        trans.get_streaming_width() < 4u ||
        (!trans.is_read() && !trans.is_write())) {
        trans.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
        return;
    }

    const auto offset = static_cast<uint32_t>(addr);
    if (trans.is_read()) {
        const uint32_t val = read_reg(offset);
        std::memcpy(trans.get_data_ptr(), &val, sizeof(val));
    } else {
        uint32_t val = 0u;
        std::memcpy(&val, trans.get_data_ptr(), sizeof(val));
        write_reg(offset, val);
    }

    trans.set_response_status(tlm::TLM_OK_RESPONSE);
    (void)delay;
}

}  // namespace vzlab::gem
