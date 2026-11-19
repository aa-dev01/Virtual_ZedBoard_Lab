#include "gem/cadence_gem.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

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

    SC_THREAD(dma_thread);
    dma_thread_handle_ = sc_core::sc_get_current_process_handle();
    sensitive << dma_event_;
    dont_initialize();
}

void CadenceGem::reset_registers() noexcept {
    ++reset_gen_;
    ++tx_gen_;
    ++rx_gen_;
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
    sa1_enabled_ = false;
    tx_pending_ = false;
    tx_in_flight_ = false;
    tx_halt_requested_ = false;
    rx_in_flight_ = false;
    rx_error_halt_ = false;
    current_rx_bd_ptr_ = 0u;
    current_tx_bd_ptr_ = 0u;
    rx_fifo_.clear();
    phy_.reset();
}

void CadenceGem::on_reset() {
    if (!reset_n.read()) {
        reset_registers();
    }
}

bool CadenceGem::reset_released() const noexcept {
    return (reset_n.get_interface() == nullptr) || reset_n.read();
}

void CadenceGem::drive_irq() {
    if (irq.get_interface() == nullptr) {
        return;
    }
    const bool active = reset_released() && ((isr_ & ~imr_) != 0u);
    irq.write(active);
}

void CadenceGem::update_irq() noexcept {
    if (sc_core::sc_get_status() == sc_core::SC_RUNNING) {
        irq_event_.notify();
    } else if (sc_core::sc_is_running()) {
        irq_event_.notify(sc_core::SC_ZERO_TIME);
    }
}

void CadenceGem::set_tx_sink(TxFrameSink sink) {
    tx_sink_ = std::move(sink);
}

void CadenceGem::attach_tap_bridge(std::unique_ptr<TapBridge> bridge) {
    tap_bridge_ = std::move(bridge);
}

std::size_t CadenceGem::poll_host_rx(std::size_t max_frames) {
    if (!tap_bridge_ || !reset_released() || (nwctrl_ & nwctrl::RXEN) == 0u) {
        return 0u;
    }
    return tap_bridge_->drain_rx(max_frames, [this](std::vector<uint8_t> frame) {
        return enqueue_rx_frame(std::move(frame));
    });
}

void CadenceGem::kick_pending() {
    if (!reset_released()) {
        return;
    }
    if ((tx_pending_ && (nwctrl_ & nwctrl::TXEN) != 0u) ||
        (!rx_fifo_.empty() && (nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_)) {
        if (sc_core::sc_is_running() &&
            sc_core::sc_get_current_process_handle() != dma_thread_handle_) {
            dma_event_.notify(sc_core::SC_ZERO_TIME);
        }
    }
    update_irq();
}

bool CadenceGem::enqueue_rx_frame(std::vector<uint8_t> frame) {
    if (rx_fifo_.size() >= kMaxRxFifo) {
        if ((nwctrl_ & nwctrl::RXEN) != 0u) {
            rxsr_ |= rxsr::OVR;
            raise_irq_bits(isr::ROVR);
        }
        return false;
    }
    rx_fifo_.push_back(std::move(frame));
    if ((nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_ &&
        sc_core::sc_is_running() &&
        sc_core::sc_get_current_process_handle() != dma_thread_handle_) {
        if (sc_core::sc_get_status() == sc_core::SC_RUNNING) {
            dma_event_.notify();
        } else {
            dma_event_.notify(sc_core::SC_ZERO_TIME);
        }
    }
    return true;
}

void CadenceGem::raise_irq_bits(uint32_t bits) noexcept {
    isr_ |= (bits & ~imr_ & isr::IMR_MASK);
    update_irq();
}

void CadenceGem::set_txsr_bits(uint32_t bits) noexcept {
    txsr_ |= (bits & (txsr::W1C_MASK | txsr::TGO));
}

void CadenceGem::set_rxsr_bits(uint32_t bits) noexcept {
    rxsr_ |= (bits & rxsr::W1C_MASK);
}

bool CadenceGem::rx_accepts_frame(
    const std::vector<uint8_t>& frame,
    bool& is_bcast,
    bool& is_mcast) const noexcept {
    if (frame.size() < 6u) {
        return false;
    }
    is_bcast = (frame[0] == 0xFFu && frame[1] == 0xFFu && frame[2] == 0xFFu &&
                frame[3] == 0xFFu && frame[4] == 0xFFu && frame[5] == 0xFFu);
    is_mcast = !is_bcast && ((frame[0] & 0x01u) != 0u);

    if (is_bcast) {
        return (nwcfg_ & nwcfg::NBC) == 0u;
    }
    if (is_mcast) {
        return (nwcfg_ & (nwcfg::CAF | nwcfg::MTI)) != 0u;
    }
    if ((nwcfg_ & nwcfg::CAF) != 0u) {
        return true;
    }
    if (!sa1_enabled_) {
        return false;
    }
    const uint32_t lo = static_cast<uint32_t>(frame[0]) |
                        (static_cast<uint32_t>(frame[1]) << 8u) |
                        (static_cast<uint32_t>(frame[2]) << 16u) |
                        (static_cast<uint32_t>(frame[3]) << 24u);
    const uint32_t hi = static_cast<uint32_t>(frame[4]) |
                        (static_cast<uint32_t>(frame[5]) << 8u);
    return lo == sab_[0] && hi == (sat_[0] & 0xFFFFu);
}

void CadenceGem::process_tx() {
    const uint64_t rgen = reset_gen_;
    const uint64_t tgen = tx_gen_;
    const uint64_t sgen = tx_start_gen_;
    if (tx_aborted(rgen, tgen)) {
        return;
    }

    struct TxInFlightGuard {
        bool& flag;
        explicit TxInFlightGuard(bool& f) noexcept : flag(f) { flag = true; }
        ~TxInFlightGuard() noexcept { flag = false; }
        TxInFlightGuard(const TxInFlightGuard&) = delete;
        TxInFlightGuard& operator=(const TxInFlightGuard&) = delete;
    };
    const TxInFlightGuard in_flight_guard(tx_in_flight_);

    std::size_t bds_visited = 0u;
    std::size_t frames_sent = 0u;

    while (tx_pending_ && !tx_aborted(rgen, tgen) &&
           bds_visited < kMaxTxBdsPerStart) {
        const uint32_t first_bd_ptr = current_tx_bd_ptr_;
        uint32_t bd_ptr = first_bd_ptr;
        uint32_t first_word1 = 0u;
        std::vector<uint8_t> frame;
        bool frame_done = false;
        bool stop_burst = false;

        for (std::size_t frag = 0u; frag < kMaxTxFragsPerFrame && bds_visited < kMaxTxBdsPerStart; ++frag) {
            TxBd bd{};
            const bool ok0 = tlm_read_u32(dma, bd_ptr, bd.word0, 0ULL, cfg_.ddr_end);
            if (tx_aborted(rgen, tgen)) {
                return;
            }
            if (!ok0) {
                txsr_ |= txsr::BEX | txsr::HRESP;
                raise_irq_bits(isr::TXERR | isr::HRESP);
                stop_burst = true;
                break;
            }
            const bool ok1 = tlm_read_u32(dma, static_cast<uint64_t>(bd_ptr) + 4ULL, bd.word1, 0ULL, cfg_.ddr_end);
            if (tx_aborted(rgen, tgen)) {
                return;
            }
            if (!ok1) {
                txsr_ |= txsr::BEX | txsr::HRESP;
                raise_irq_bits(isr::TXERR | isr::HRESP);
                stop_burst = true;
                break;
            }
            ++bds_visited;

            if ((bd.word1 & tx_bd::USED) != 0u) {
                if (frag == 0u) {
                    if (frames_sent == 0u) {
                        txsr_ |= txsr::UBR;
                        raise_irq_bits(isr::TXUBR);
                    }
                } else {
                    txsr_ |= txsr::UBR | txsr::BEX;
                    raise_irq_bits(isr::TXUBR | isr::TXERR);
                }
                stop_burst = true;
                break;
            }

            if (frag == 0u) {
                first_word1 = bd.word1;
            }

            const std::size_t frag_len = static_cast<std::size_t>(bd.word1 & tx_bd::LEN_MASK);
            if (frame.size() + frag_len > kMaxTxFrameBytes) {
                txsr_ |= txsr::BEX;
                raise_irq_bits(isr::TXERR);
                stop_burst = true;
                break;
            }

            if (frag_len > 0u) {
                const std::size_t old_size = frame.size();
                frame.resize(old_size + frag_len);
                const bool ok_data = tlm_read_bytes(
                    dma, bd.word0, frame.data() + old_size, frag_len, 0ULL, cfg_.ddr_end);
                if (tx_aborted(rgen, tgen)) {
                    return;
                }
                if (!ok_data) {
                    txsr_ |= txsr::BEX | txsr::HRESP;
                    raise_irq_bits(isr::TXERR | isr::HRESP);
                    stop_burst = true;
                    break;
                }
            }

            bd_ptr = ((bd.word1 & tx_bd::WRAP) != 0u) ? tbqp_ : (bd_ptr + 8u);
            if ((bd.word1 & tx_bd::LAST_BUF) != 0u) {
                frame_done = true;
                break;
            }
        }

        if (stop_burst) {
            break;
        }
        if (!frame_done) {
            txsr_ |= txsr::BEX;
            raise_irq_bits(isr::TXERR);
            break;
        }

        if (tx_aborted(rgen, tgen)) {
            return;
        }
        current_tx_bd_ptr_ = bd_ptr;

        if (tap_bridge_) {
            (void)tap_bridge_->send_frame(frame);
        }
        if (tx_sink_) {
            tx_sink_(frame);
        }
        if ((nwctrl_ & (nwctrl::LB | nwctrl::LBL)) != 0u) {
            enqueue_rx_frame(frame);
        }
        ++frames_sent;

        const bool ok_used = tlm_write_u32(
            dma,
            static_cast<uint64_t>(first_bd_ptr) + 4ULL,
            first_word1 | tx_bd::USED,
            0ULL,
            cfg_.ddr_end);
        if (tx_aborted(rgen, tgen)) {
            return;
        }
        if (!ok_used) {
            txsr_ |= txsr::BEX | txsr::HRESP;
            raise_irq_bits(isr::TXERR | isr::HRESP);
            break;
        }

        txsr_ |= txsr::COMP;
        raise_irq_bits(isr::TCOMP);
        if (tx_halt_requested_) {
            break;
        }
    }

    if (!tx_aborted(rgen, tgen) && (tx_start_gen_ == sgen || tx_halt_requested_)) {
        tx_pending_ = false;
        tx_halt_requested_ = false;
        txsr_ &= ~txsr::TGO;
        update_irq();
    }
}

void CadenceGem::process_rx() {
    const uint64_t rgen = reset_gen_;
    const uint64_t rxgen = rx_gen_;
    struct RxInFlightGuard {
        bool& flag;
        explicit RxInFlightGuard(bool& f) noexcept : flag(f) { flag = true; }
        ~RxInFlightGuard() noexcept { flag = false; }
        RxInFlightGuard(const RxInFlightGuard&) = delete;
        RxInFlightGuard& operator=(const RxInFlightGuard&) = delete;
    };

    while (!rx_aborted(rgen, rxgen) && !rx_error_halt_ && !rx_fifo_.empty()) {
        std::vector<uint8_t> frame = std::move(rx_fifo_.front());
        rx_fifo_.pop_front();
        const RxInFlightGuard in_flight_guard(rx_in_flight_);

        if (frame.empty()) {
            continue;
        }

        bool is_bcast = false;
        bool is_mcast = false;
        if (!rx_accepts_frame(frame, is_bcast, is_mcast)) {
            continue;
        }

        if (rbqp_ == 0u) {
            rxsr_ |= rxsr::BNA;
            raise_irq_bits(isr::RXUBR);
            continue;
        }

        if (frame.size() > rx_bd::LEN_MASK) {
            rxsr_ |= rxsr::OVR;
            raise_irq_bits(isr::ROVR);
            continue;
        }

        const uint32_t drbs_raw = (dmacfg_ & dmacfg::DRBS_MASK) >> dmacfg::DRBS_SHIFT;
        const uint32_t buf_cap = (drbs_raw != 0u ? drbs_raw : 1u) * dmacfg::DRBS_UNIT;
        const uint32_t rbof = (nwcfg_ & nwcfg::RBOF_MASK) >> nwcfg::RBOF_SHIFT;
        const uint32_t first_cap = (buf_cap > rbof) ? (buf_cap - rbof) : 1u;

        struct RxSeg {
            uint32_t bd_ptr;
            uint32_t word0;
            uint32_t next_ptr;
            uint32_t write_off;
            std::size_t frame_off;
            std::size_t chunk_len;
        };
        std::vector<RxSeg> segs;

        const uint32_t first_bd_ptr = current_rx_bd_ptr_;
        uint32_t scan_ptr = first_bd_ptr;
        std::size_t frame_off = 0u;
        std::size_t remaining = frame.size();
        bool plan_ok = true;

        while (remaining > 0u) {
            if ((!segs.empty() && scan_ptr == first_bd_ptr) || segs.size() >= kMaxBdChain) {
                rxsr_ |= rxsr::BNA;
                raise_irq_bits(isr::RXUBR);
                plan_ok = false;
                break;
            }

            uint32_t word0 = 0u;
            const bool ok0 = tlm_read_u32(dma, scan_ptr, word0, 0ULL, cfg_.ddr_end);
            if (rx_aborted(rgen, rxgen)) {
                return;
            }
            if (!ok0) {
                rxsr_ |= rxsr::HNO;
                raise_irq_bits(isr::HRESP);
                plan_ok = false;
                break;
            }

            if ((word0 & rx_bd::USED) != 0u) {
                rxsr_ |= rxsr::BNA;
                raise_irq_bits(isr::RXUBR);
                plan_ok = false;
                break;
            }

            const uint32_t write_off = segs.empty() ? rbof : 0u;
            const uint32_t seg_cap = segs.empty() ? first_cap : buf_cap;
            const std::size_t chunk_len = std::min<std::size_t>(remaining, static_cast<std::size_t>(seg_cap));
            const uint32_t next_ptr = ((word0 & rx_bd::WRAP) != 0u) ? rbqp_ : (scan_ptr + 8u);

            segs.push_back(RxSeg{scan_ptr, word0, next_ptr, write_off, frame_off, chunk_len});
            frame_off += chunk_len;
            remaining -= chunk_len;
            scan_ptr = next_ptr;
        }

        if (!plan_ok || segs.empty()) {
            continue;
        }

        bool payload_ok = true;
        for (const auto& seg : segs) {
            const uint64_t write_addr =
                static_cast<uint64_t>(seg.word0 & rx_bd::ADDR_MASK) + static_cast<uint64_t>(seg.write_off);
            const bool ok_write = tlm_write_bytes(
                dma, write_addr, frame.data() + seg.frame_off, seg.chunk_len, 0ULL, cfg_.ddr_end);
            if (rx_aborted(rgen, rxgen)) {
                return;
            }
            if (!ok_write) {
                rxsr_ |= rxsr::HNO;
                raise_irq_bits(isr::HRESP);
                payload_ok = false;
                break;
            }
        }
        if (!payload_ok) {
            continue;
        }

        bool word1_ok = true;
        for (std::size_t i = 0u; i < segs.size(); ++i) {
            uint32_t word1 = 0u;
            if (i == 0u) {
                word1 |= rx_bd::SOF_BIT;
            }
            if (i + 1u == segs.size()) {
                word1 |= rx_bd::EOF_BIT | (static_cast<uint32_t>(frame.size()) & rx_bd::LEN_MASK);
                if (is_bcast) {
                    word1 |= rx_bd::BCAST;
                } else if (is_mcast) {
                    word1 |= rx_bd::MCAST;
                } else {
                    word1 |= rx_bd::UCAST;
                }
            }
            const bool ok_w1 = tlm_write_u32(
                dma, static_cast<uint64_t>(segs[i].bd_ptr) + 4ULL, word1, 0ULL, cfg_.ddr_end);
            if (rx_aborted(rgen, rxgen)) {
                return;
            }
            if (!ok_w1) {
                rxsr_ |= rxsr::HNO;
                raise_irq_bits(isr::HRESP);
                word1_ok = false;
                break;
            }
        }
        if (!word1_ok) {
            continue;
        }

        bool used_ok = true;
        std::size_t committed_used = 0u;
        for (const auto& seg : segs) {
            const bool ok = tlm_write_u32(
                dma, static_cast<uint64_t>(seg.bd_ptr), seg.word0 | rx_bd::USED, 0ULL, cfg_.ddr_end);
            if (rx_aborted(rgen, rxgen)) {
                return;
            }
            if (!ok) {
                if (committed_used > 0u) {
                    rx_error_halt_ = true;
                }
                rxsr_ |= rxsr::HNO;
                raise_irq_bits(isr::HRESP);
                used_ok = false;
                break;
            }
            ++committed_used;
            current_rx_bd_ptr_ = seg.next_ptr;
        }
        if (!used_ok) {
            break;
        }

        rxsr_ |= rxsr::REC;
        raise_irq_bits(isr::RCOMP);
    }
}

void CadenceGem::dma_thread() {
    while (true) {
        while ((tx_pending_ && (nwctrl_ & nwctrl::TXEN) != 0u && reset_released()) ||
               (!rx_fifo_.empty() && (nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_ && reset_released())) {
            if (tx_pending_ && (nwctrl_ & nwctrl::TXEN) != 0u && reset_released()) {
                process_tx();
            }
            if (!rx_fifo_.empty() && (nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_ && reset_released()) {
                process_rx();
            }
        }
        sc_core::wait();
    }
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
    case reg::NWCTRL: {
        const bool was_txen = (nwctrl_ & nwctrl::TXEN) != 0u;
        const bool was_rxen = (nwctrl_ & nwctrl::RXEN) != 0u;
        nwctrl_ = (value & nwctrl::PERSISTENT_MASK) & ~nwctrl::SELF_CLEAR_MASK;
        const bool thalt_set = (value & nwctrl::THALT) != 0u;
        if (thalt_set) {
            tx_halt_requested_ = true;
            tx_pending_ = false;
            if (!tx_in_flight_) {
                txsr_ &= ~txsr::TGO;
            }
        }
        if (was_txen && (nwctrl_ & nwctrl::TXEN) == 0u) {
            tx_pending_ = false;
            tx_halt_requested_ = false;
            txsr_ &= ~txsr::TGO;
            current_tx_bd_ptr_ = tbqp_;
            ++tx_gen_;
        }
        if ((nwctrl_ & nwctrl::RXEN) == 0u) {
            rx_error_halt_ = false;
            if (was_rxen) {
                ++rx_gen_;
            }
        } else if (!was_rxen) {
            rx_error_halt_ = false;
        }
        bool trigger_dma = false;
        if (!thalt_set && (value & nwctrl::TXSTART) != 0u && (nwctrl_ & nwctrl::TXEN) != 0u) {
            tx_halt_requested_ = false;
            tx_pending_ = true;
            txsr_ |= txsr::TGO;
            ++tx_start_gen_;
            trigger_dma = true;
        }
        if ((nwctrl_ & nwctrl::RXEN) != 0u && !rx_error_halt_ && !rx_fifo_.empty()) {
            trigger_dma = true;
        }
        if (trigger_dma && sc_core::sc_is_running()) {
            if (sc_core::sc_get_status() == sc_core::SC_RUNNING) {
                dma_event_.notify();
            } else {
                dma_event_.notify(sc_core::SC_ZERO_TIME);
            }
        }
        break;
    }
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
    case reg::RBQP: {
        const bool was_rx_halted = rx_error_halt_;
        rbqp_ = value;
        rx_error_halt_ = false;
        if ((nwctrl_ & nwctrl::RXEN) == 0u || current_rx_bd_ptr_ == 0u) {
            current_rx_bd_ptr_ = rbqp_;
        }
        if (was_rx_halted && (nwctrl_ & nwctrl::RXEN) != 0u && !rx_fifo_.empty() &&
            sc_core::sc_is_running() &&
            sc_core::sc_get_current_process_handle() != dma_thread_handle_) {
            if (sc_core::sc_get_status() == sc_core::SC_RUNNING) {
                dma_event_.notify();
            } else {
                dma_event_.notify(sc_core::SC_ZERO_TIME);
            }
        }
        break;
    }
    case reg::TBQP:
        tbqp_ = value;
        if ((nwctrl_ & nwctrl::TXEN) == 0u || current_tx_bd_ptr_ == 0u) {
            current_tx_bd_ptr_ = tbqp_;
        }
        break;
    case reg::RXSR:
        rxsr_ &= ~(value & rxsr::W1C_MASK);
        if ((value & rxsr::HNO) != 0u) {
            const bool was_rx_halted = rx_error_halt_;
            rx_error_halt_ = false;
            if (was_rx_halted && (nwctrl_ & nwctrl::RXEN) != 0u && !rx_fifo_.empty() &&
                sc_core::sc_is_running() &&
                sc_core::sc_get_current_process_handle() != dma_thread_handle_) {
                if (sc_core::sc_get_status() == sc_core::SC_RUNNING) {
                    dma_event_.notify();
                } else {
                    dma_event_.notify(sc_core::SC_ZERO_TIME);
                }
            }
        }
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
        sa1_enabled_ = false;
        break;
    case reg::SAT1:
        sat_[0] = value;
        sa1_enabled_ = true;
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
