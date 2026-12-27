#include "arm/platform.hpp"
#include "sim/net.hpp"
#include "trace/bounded_log.hpp"
#include "worker/vga_capture.hpp"
#include <sys/socket.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <mutex>
#include <stdexcept>

namespace vzlab::arm {
ssize_t Endpoint::rp_read(void* ptr, size_t count) {
    size_t done = 0;
    while (done < count) {
        const auto r = recv(socket, static_cast<char*>(ptr) + done, count - done, MSG_DONTWAIT);
        if (r > 0) { done += r; continue; }
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            reading_wait_ = true; refresh(); sc_pause(); wait(ready); reading_wait_ = false; refresh(); continue;
        }
        throw std::runtime_error("Remote-Port peer lost during read");
    }
    return done;
}
ssize_t Endpoint::rp_write(const void* ptr, size_t count) {
    std::unique_lock<sc_mutex> lock(send_lock_);
    size_t done = 0;
    while (done < count) {
        const auto r = send(socket, static_cast<const char*>(ptr) + done, count - done, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (r > 0) { done += r; continue; }
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            writing_wait_ = true; refresh(); sc_pause(); wait(ready); writing_wait_ = false; refresh(); continue;
        }
        throw std::runtime_error("Remote-Port peer lost during write");
    }
    return done;
}
void Router::transport(tlm::tlm_generic_payload& tr, sc_time& delay) {
    const auto address = tr.get_address();
    const auto size = tr.get_data_length();
    const auto* enables = tr.get_byte_enable_ptr();
    const auto enable_size = tr.get_byte_enable_length();
    bool invalid_enables = (!enables && enable_size) || (enables && (!enable_size || enable_size > size));
    if (enables && enable_size <= 4)
        for (unsigned n = 0; n < enable_size; ++n) if (enables[n] != 0 && enables[n] != 0xff) invalid_enables = true;
    const bool i2c_access = i2c_enabled && address >= i2c_base && address - i2c_base < i2c_span;
    const bool spi_access = spi_enabled && address >= spi_base && address - spi_base < spi_span;
    const bool dma_access = dma_enabled && address >= dma_base && address - dma_base < dma_span;
    if (!dma_access && !spi_access && !i2c_access && (address < 0x43c00000 || address >= 0x43c01000))
        tr.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
    else if (invalid_enables) tr.set_response_status(tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE);
    else if (!tr.get_data_ptr() || (size != 1 && size != 2 && size != 4) || address % size ||
             tr.get_streaming_width() < size || (tr.get_byte_enable_ptr() && !tr.get_byte_enable_length()) ||
             (!tr.is_read() && !tr.is_write()))
        tr.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
    else if ((dma_access || spi_access || i2c_access) && (size != 4 || enables))
        tr.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
    else {
        tr.set_address(address - (i2c_access ? i2c_base : spi_access ? spi_base : dma_access ? dma_base : 0x43c00000));
        if (i2c_access) i2c_initiator->b_transport(tr, delay);
        else if (spi_access) spi_initiator->b_transport(tr, delay);
        else if (dma_access) dma_initiator->b_transport(tr, delay);
        else initiator->b_transport(tr, delay);
        tr.set_address(address);
    }
    ++transactions;
    if (!trace::bounded_log(log, [&](auto& row) {
            uint32_t data = 0;
            if (tr.get_data_ptr()) std::memcpy(&data, tr.get_data_ptr(), std::min(size, 4u));
            row << "BUS ps=" << sc_time_stamp().value() << " n=" << transactions << " op=" << (tr.is_read() ? "R" : "W")
                << " addr=" << std::hex << address << " data=" << data << std::dec << " size=" << size << " status=" << tr.get_response_status() << '\n';
        }) && log && log->is_open()) ++trace_dropped;
}
namespace {
void apply_fault_to_logic(Logic& v, const ipc::FaultConfig& f, uint64_t width_mask) noexcept {
    const uint64_t m = f.bit_mask & width_mask;
    switch (f.kind) {
    case ipc::FaultKind::stuck_0: v.bits &= ~m; v.x &= ~m; v.z &= ~m; break;
    case ipc::FaultKind::stuck_1: v.bits |= m; v.x &= ~m; v.z &= ~m; break;
    case ipc::FaultKind::force_x: v.bits &= ~m; v.z &= ~m; v.x |= m; break;
    case ipc::FaultKind::open_z:  v.bits &= ~m; v.x &= ~m; v.z |= m; break;
    case ipc::FaultKind::invert:  v.bits ^= (~(v.x | v.z) & m); break;
    default: break;
    }
}
} // namespace

Platform::Platform(sc_module_name name, int socket, const std::filesystem::path& model, const std::filesystem::path& log,
                   unsigned mode, unsigned seed, const std::filesystem::path& dma_model, const std::filesystem::path& spi_model,
                   const std::filesystem::path& spi_device, const std::filesystem::path& i2c_model, const std::filesystem::path& i2c_device,
                   Capture* external_capture, bool gem_enabled, const std::string& gem_mode, bool enable_gem_echo)
    : sc_module(name), rp("remote_port", socket), irq_wires("irqf2p", dma_model.empty() ? 1 : 2, 0), capture_(external_capture) {
    model_.open(model, "vzlab_arm_model_entry_v1", "ARM", mode, seed);
    if (auto ext_entry = model_.optional_sym<const vzlab_arm_ext_api* (*)()>("vzlab_arm_model_ext_entry_v1")) {
        const auto* ext = ext_entry();
        if (ext && ext->version == VZLAB_ARM_EXT_VERSION && ext->bytes >= sizeof(vzlab_arm_ext_api) &&
            (ext->capabilities & VZLAB_ARM_CAP_VGA) != 0u && ext->read_vga) ext_ = ext;
    }
    if (!log.empty()) { log_.open(log); if (!log_) throw std::runtime_error("cannot open ARM bus evidence"); router.log = &log_; }
#ifdef VZLAB_I2C_ENABLED
    if (!i2c_model.empty()) {
        i2c = std::make_unique<i2c::Engine>("i2c", i2c_model, i2c_device, &log_, mode, seed);
        if (capture_) i2c->attach_capture(capture_);
        i2c->clk(fclk0); i2c->reset_n(fabric_reset[0]);
        router.i2c_enabled = true; router.i2c_base = I2C_BASE; router.i2c_span = I2C_SPAN;
        router.i2c_initiator.bind(i2c->bridge.tgt_socket);
    }
#else
    if (!i2c_model.empty() || !i2c_device.empty()) throw std::runtime_error("I2C was not compiled");
#endif
#ifdef VZLAB_SPI_ENABLED
    if (!spi_model.empty()) {
        spi = std::make_unique<spi::Engine>("spi", spi_model, spi_device, &log_, mode, seed);
        if (capture_) spi->attach_capture(capture_);
        spi->clk(fclk0); spi->reset_n(fabric_reset[0]);
        router.spi_enabled = true; router.spi_base = SPI_BASE; router.spi_span = SPI_SPAN;
        router.spi_initiator.bind(spi->bridge.tgt_socket);
    }
#else
    if (!spi_model.empty() || !spi_device.empty()) throw std::runtime_error("SPI was not compiled");
#endif
#ifdef VZLAB_DMA_ENABLED
    if (!dma_model.empty()) {
        dma = std::make_unique<vzlab::dma::Engine>("dma", dma_model, &log_, mode, seed);
        ddr = std::make_unique<remoteport_tlm_memory_slave>("qemu_managed_ddr");
        dma->clk(fclk0); dma->reset_n(fabric_reset[0]);
        if (!gem_enabled) dma->memory.bind(ddr->sk);
        rp.register_dev(11, ddr.get());
        router.dma_enabled = true; router.dma_base = DMA_BASE; router.dma_span = DMA_SPAN;
        router.dma_initiator.bind(dma->bridge.tgt_socket);
        irq_wires.wires_in[1](dma->irq);
    }
#else
    if (!dma_model.empty()) throw std::runtime_error("DMA profile is not configured");
#endif
#ifdef VZLAB_GEM_ENABLED
    if (gem_enabled) {
        if (!ddr) { ddr = std::make_unique<remoteport_tlm_memory_slave>("qemu_managed_ddr"); rp.register_dev(11, ddr.get()); }
        ddr_bus = std::make_unique<gem::DdrBus>("ddr_bus");
        ddr_bus->initiator.bind(ddr->sk);
#ifdef VZLAB_DMA_ENABLED
        if (dma) dma->memory.bind(ddr_bus->target);
#endif
        gem_irq_wires = std::make_unique<remoteport_tlm_wires>("gem_irqs", 2, 0);
        auto wire_gem = [&](auto& rp_m, auto& mmio, auto& g, auto& irq_sig, const char* nm, uint64_t base, uint64_t span, uint32_t phy, int dev_id, int irq_idx) {
            rp_m = std::make_unique<remoteport_tlm_memory_master>((std::string(nm) + "_rp").c_str());
            mmio = std::make_unique<gem::GemMmioWindow>((std::string(nm) + "_mmio").c_str(), base, span);
            g = std::make_unique<gem::CadenceGem>(nm, gem::GemConfig{base, phy, 0x08000000ULL});
            rp_m->sk.bind(mmio->target); mmio->initiator.bind(g->target);
            g->reset_n(fabric_reset[0]); g->dma.bind(ddr_bus->target); g->irq(irq_sig);
            gem_irq_wires->wires_in[irq_idx](irq_sig); rp.register_dev(dev_id, rp_m.get());
        };
        wire_gem(gem0_rp, gem0_mmio, gem0, gem0_irq, "gem0", gem::GEM0_BASE, gem::GEM0_SPAN, 0u, 12, 0);
        wire_gem(gem1_rp, gem1_mmio, gem1, gem1_irq, "gem1", gem::GEM1_BASE, gem::GEM1_SPAN, 7u, 13, 1);
        rp.register_dev(14, gem_irq_wires.get());

        bool switch_mode = (gem_mode == "switch");
        gem::TapMode tap_mode = gem::TapMode::Auto;
        if (gem_mode == "tap") tap_mode = gem::TapMode::TapOnly;
        else if (gem_mode == "socketpair") tap_mode = gem::TapMode::Socketpair;
        else if (gem_mode == "disabled") tap_mode = gem::TapMode::Disabled;
        else if (!switch_mode && !gem_mode.empty() && gem_mode != "auto")
            throw std::runtime_error("invalid VZLAB_GEM_MODE: " + gem_mode);

        if (switch_mode) {
            gem_switch = std::make_unique<gem::LoopbackSwitch>();
            const auto p0 = gem_switch->add_port([this](std::vector<uint8_t> f) { return gem0->enqueue_rx_frame(std::move(f)); });
            const auto p1 = gem_switch->add_port([this](std::vector<uint8_t> f) { return gem1->enqueue_rx_frame(std::move(f)); });
            gem0->set_tx_sink([this, p0](const std::vector<uint8_t>& f) { gem_switch->forward(p0, f); });
            gem1->set_tx_sink([this, p1](const std::vector<uint8_t>& f) { gem_switch->forward(p1, f); });
            if (enable_gem_echo) {
                gem_echo = std::make_unique<gem::EchoResponder>();
                const auto pe = gem_switch->add_port([this](std::vector<uint8_t> f) { return gem_echo->handle_frame(f); });
                gem_echo->set_reply_sink([this, pe](std::vector<uint8_t> r) { gem_switch->forward(pe, r); return true; });
            }
        } else {
            gem0->attach_tap_bridge(std::make_unique<gem::TapBridge>(gem::TapConfig{tap_mode, "tap-vz0"}));
            gem1->attach_tap_bridge(std::make_unique<gem::TapBridge>(gem::TapConfig{gem::TapMode::Socketpair, "tap-vz1"}));
            if (enable_gem_echo && gem0->tap_bridge() && gem0->tap_bridge()->peer_fd() >= 0) {
                gem_echo = std::make_unique<gem::EchoResponder>();
                gem_echo->attach_peer_fd(gem0->tap_bridge()->peer_fd());
            }
        }
        SC_THREAD(gem_service_loop);
    }
#else
    if (gem_enabled) throw std::runtime_error("GEM was not compiled");
    (void)gem_mode; (void)enable_gem_echo;
#endif
    bridge.clk(fclk0); bridge.resetn(fabric_reset[0]); pins.bind(bridge);
    rp.rst(endpoint_reset); rp.register_dev(7, &gp0); rp.register_dev(9, &irq_wires); rp.register_dev(10, &reset_wires);
    for (unsigned i = 0; i < 17; ++i) reset_wires.wires_out[i](fabric_reset[i]);
    gp0.sk.bind(router.target); router.initiator.bind(bridge.tgt_socket); irq_wires.wires_in[0](irq);
    vzlab_arm_pins setup{}; setup.reset_n = 1;
    model_.eval(0, setup, values);
    SC_METHOD(evaluate);
    sensitive << fclk0 << fabric_reset[0] << pins.awvalid << pins.awaddr << pins.wvalid << pins.wdata << pins.wstrb
              << pins.bready << pins.arvalid << pins.araddr << pins.rready << switches << buttons;
    SC_METHOD(observe_irq); sensitive << irq;
}
Platform::~Platform() = default;
void Platform::evaluate() {
    const bool reset_n = fabric_reset[0].read();
    if ((!reset_observed && !reset_n) || (reset_observed && !release_observed && reset_n))
        trace::bounded_log(&log_, [&](auto& row) { row << "RESET ps=" << sc_time_stamp().value() << " reset_n=" << reset_n << " source=QEMU_SLCR_wire0\n"; });
    if (!reset_n) reset_observed = true;
    if (reset_n && reset_observed) release_observed = true;
    vzlab_arm_pins in{pins.awaddr.read().to_uint() & ~3u, pins.wdata.read().to_uint(), pins.wstrb.read().to_uint(),
                      pins.araddr.read().to_uint() & ~3u, switches.read().to_uint(), buttons.read().to_uint(),
                      fclk0.read(), reset_n, pins.awvalid.read(), pins.wvalid.read(), pins.bready.read(),
                      pins.arvalid.read(), pins.rready.read()};
    model_.eval(sc_time_stamp().value(), in, values);
    if (vga_ && ext_) {
        vzlab_arm_vga_values v{};
        if (ext_->read_vga(model_.raw(), &v) == 0) vga_->on_eval(fclk0.read(), v.rgb12, v.hsync, v.vsync, sc_time_stamp().value());
    }
    ++evaluations;
    pins.drive_responses(values);
    Logic cur_irq = Logic::known(values.irq ? 1u : 0u, 1);
    if (faults_[12].kind != ipc::FaultKind::none) apply_fault_to_logic(cur_irq, faults_[12], 1u);
    irq = (cur_irq.bits & 1u) != 0u;
    if (capture_) {
        const uint64_t t = sc_time_stamp().value();
        Logic cur_gpio = Logic::known(values.gpio & 0xFFu, 8);
        if (faults_[18].kind != ipc::FaultKind::none) apply_fault_to_logic(cur_gpio, faults_[18], 0xFFu);
        if (!init_tracked_ || reset_n != prev_fabric_reset_) { capture_->record(t, 0, 1, "fabric_reset", Logic::known(reset_n ? 1 : 0, 1)); prev_fabric_reset_ = reset_n; }
        if (!init_tracked_ || cur_irq != prev_irq_) { capture_->record(t, 0, 12, "irq", cur_irq); prev_irq_ = cur_irq; }
        if (!init_tracked_ || cur_gpio != prev_gpio_) { capture_->record(t, 0, 18, "gpio", cur_gpio); prev_gpio_ = cur_gpio; }
        init_tracked_ = true;
    }
}
void Platform::observe_irq() {
    trace::bounded_log(&log_, [&](auto& row) { row << "IRQ ps=" << sc_time_stamp().value() << " level=" << irq.read() << " rtl_ticks=" << values.ticks << '\n'; });
}
#ifdef VZLAB_GEM_ENABLED
void Platform::gem_service_loop() {
    auto tick_gem = [](auto& g) {
        if (!g) return false;
        bool a = (g->rx_enabled() && g->poll_host_rx() > 0u) || g->has_pending_work();
        g->kick_pending();
        return a || g->has_pending_work();
    };
    while (true) {
        const bool active = (gem_echo && gem_echo->poll() > 0u) | tick_gem(gem0) | tick_gem(gem1);
        wait(active ? sc_time(100, SC_NS) : sc_time(10, SC_US));
    }
}
#endif
bool Platform::inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask) {
    if (net_id >= ipc::analyzer_max_nets) return false;
    faults_[net_id] = {net_id, kind, bit_mask};
#ifdef VZLAB_SPI_ENABLED
    if (spi && net_id >= 21 && net_id <= 25) return spi->inject_fault(net_id, kind, bit_mask);
#endif
#ifdef VZLAB_I2C_ENABLED
    if (i2c && (net_id == 10 || net_id == 11 || net_id == 26)) return i2c->inject_fault(net_id, kind, bit_mask);
#endif
    if (sw_net_ && net_id == 16) { sw_net_->set_fault(kind, bit_mask); return true; }
    if (btn_net_ && net_id == 17) { btn_net_->set_fault(kind, bit_mask); return true; }
    return net_id == 12 || net_id == 18;
}
bool Platform::clear_fault(uint32_t net_id) {
    if (net_id == 0xFFFFFFFFu) {
        faults_.fill({});
#ifdef VZLAB_SPI_ENABLED
        if (spi) spi->clear_fault();
#endif
#ifdef VZLAB_I2C_ENABLED
        if (i2c) i2c->clear_fault();
#endif
        if (sw_net_) sw_net_->clear_fault();
        if (btn_net_) btn_net_->clear_fault();
        return true;
    }
    if (net_id >= ipc::analyzer_max_nets) return false;
    faults_[net_id] = {};
#ifdef VZLAB_SPI_ENABLED
    if (spi && net_id >= 21 && net_id <= 25) { spi->clear_fault(net_id); return true; }
#endif
#ifdef VZLAB_I2C_ENABLED
    if (i2c && (net_id == 10 || net_id == 11 || net_id == 26)) { i2c->clear_fault(net_id); return true; }
#endif
    if (sw_net_ && net_id == 16) { sw_net_->clear_fault(); return true; }
    if (btn_net_ && net_id == 17) { btn_net_->clear_fault(); return true; }
    return net_id == 12 || net_id == 18;
}
}
