#include "trace/bounded_log.hpp"
#include "arm/platform.hpp"
#include "sim/net.hpp"
#include "worker/vga_capture.hpp"
#include <dlfcn.h>
#include <sys/socket.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <mutex>

namespace vzlab::arm {
ssize_t Endpoint::rp_read(void* ptr,size_t count) {
    size_t done=0;
    while(done<count) {
        const auto r=recv(socket,static_cast<char*>(ptr)+done,count-done,MSG_DONTWAIT);
        if(r>0) {done+=r;continue;}
        if(r<0 && errno==EINTR) continue;
        if(r<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) {
            reading_wait_=true;refresh();sc_pause();wait(ready);reading_wait_=false;refresh();continue;
        }
        throw std::runtime_error("Remote-Port peer lost during read");
    }
    return done;
}
ssize_t Endpoint::rp_write(const void* ptr,size_t count) {
    std::unique_lock<sc_mutex> lock(send_lock_);
    size_t done=0;
    while(done<count) {
        const auto r=send(socket,static_cast<const char*>(ptr)+done,count-done,MSG_DONTWAIT|MSG_NOSIGNAL);
        if(r>0) {done+=r;continue;}
        if(r<0 && errno==EINTR) continue;
        if(r<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) {
            writing_wait_=true;refresh();sc_pause();wait(ready);writing_wait_=false;refresh();continue;
        }
        throw std::runtime_error("Remote-Port peer lost during write");
    }
    return done;
}
void Router::transport(tlm::tlm_generic_payload& tr,sc_time& delay) {
    const auto address=tr.get_address(); const auto size=tr.get_data_length();
    const auto* enables=tr.get_byte_enable_ptr();const auto enable_size=tr.get_byte_enable_length();
    bool invalid_enables=(!enables && enable_size) || (enables && (!enable_size || enable_size>size));
    if(enables && enable_size<=4)for(unsigned n=0;n<enable_size;++n)if(enables[n]!=0 && enables[n]!=0xff)invalid_enables=true;
    const bool i2c_access=i2c_enabled && address>=i2c_base && address-i2c_base<i2c_span;
    const bool spi_access=spi_enabled && address>=spi_base && address-spi_base<spi_span;
    const bool dma_access=dma_enabled && address>=dma_base && address-dma_base<dma_span;
    if(!dma_access && !spi_access && !i2c_access && (address<0x43c00000 || address>=0x43c01000)) tr.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
    else if(invalid_enables)tr.set_response_status(tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE);
    else if(!tr.get_data_ptr() || (size!=1 && size!=2 && size!=4) || address%size ||
            tr.get_streaming_width()<size || (tr.get_byte_enable_ptr() && !tr.get_byte_enable_length()) ||
            (!tr.is_read() && !tr.is_write())) tr.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
    else if((dma_access || spi_access || i2c_access) && (size!=4 || enables))tr.set_response_status(tlm::TLM_BURST_ERROR_RESPONSE);
    else {
        // The exact bridge uses address low bits for byte-lane placement.
        tr.set_address(address-(i2c_access?i2c_base:spi_access?spi_base:dma_access?dma_base:0x43c00000));
        if(i2c_access)i2c_initiator->b_transport(tr,delay);else if(spi_access)spi_initiator->b_transport(tr,delay);else if(dma_access)dma_initiator->b_transport(tr,delay);else initiator->b_transport(tr,delay);
        tr.set_address(address);
    }
    ++transactions;
    if(!trace::bounded_log(log,[&](auto& row){
        uint32_t data=0;if(tr.get_data_ptr())std::memcpy(&data,tr.get_data_ptr(),std::min(size,4u));
        row<<"BUS ps="<<sc_time_stamp().value()<<" n="<<transactions<<" op="<<(tr.is_read()?"R":"W")
            <<" addr="<<std::hex<<address<<" data="<<data<<std::dec<<" size="<<size<<" status="<<tr.get_response_status()<<'\n';
    }) && log && log->is_open())++trace_dropped;
}
Platform::Platform(sc_module_name name,int socket,const std::filesystem::path& model,const std::filesystem::path& log,unsigned mode,unsigned seed,const std::filesystem::path& dma_model,const std::filesystem::path& spi_model,const std::filesystem::path& spi_device,const std::filesystem::path& i2c_model,const std::filesystem::path& i2c_device,Capture* external_capture,bool gem_enabled,const std::string& gem_mode,bool enable_gem_echo)
    :sc_module(name),rp("remote_port",socket),irq_wires("irqf2p",dma_model.empty()?1:2,0),capture_(external_capture) {
    library_=dlopen(model.c_str(),RTLD_NOW|RTLD_LOCAL);
    if(!library_) throw std::runtime_error(dlerror());
    auto entry=reinterpret_cast<const vzlab_arm_api*(*)()>(dlsym(library_,"vzlab_arm_model_entry_v1"));
    if(!entry || !(api_=entry()) || api_->version!=1 || api_->bytes!=sizeof(vzlab_arm_api) || !api_->create || !api_->destroy || !api_->eval) throw std::runtime_error("incompatible private ARM model");
    if(auto ext_entry=reinterpret_cast<const vzlab_arm_ext_api*(*)()>(dlsym(library_,"vzlab_arm_model_ext_entry_v1"))) {
        const vzlab_arm_ext_api* ext=ext_entry();
        if(ext && ext->version==VZLAB_ARM_EXT_VERSION && ext->bytes>=sizeof(vzlab_arm_ext_api) &&
           (ext->capabilities&VZLAB_ARM_CAP_VGA)!=0u && ext->read_vga) ext_=ext;
    }
    if(!(model_=api_->create(mode,seed))) throw std::runtime_error("ARM model creation failed");
    if(!log.empty()) {log_.open(log);if(!log_) throw std::runtime_error("cannot open ARM bus evidence");router.log=&log_;}
    #ifdef VZLAB_I2C_ENABLED
    if(!i2c_model.empty()){
        i2c=std::make_unique<i2c::Engine>("i2c",i2c_model,i2c_device,&log_,mode,seed);
        if(capture_) i2c->attach_capture(capture_);
        i2c->clk(fclk0);i2c->reset_n(fabric_reset[0]);router.i2c_enabled=true;router.i2c_base=I2C_BASE;router.i2c_span=I2C_SPAN;
        router.i2c_initiator.bind(i2c->bridge.tgt_socket);
    }
#else
    if(!i2c_model.empty() || !i2c_device.empty())throw std::runtime_error("I2C was not compiled");
#endif
    #ifdef VZLAB_SPI_ENABLED
    if(!spi_model.empty()){
        spi=std::make_unique<spi::Engine>("spi",spi_model,spi_device,&log_,mode,seed);
        if(capture_) spi->attach_capture(capture_);
        spi->clk(fclk0);spi->reset_n(fabric_reset[0]);router.spi_enabled=true;router.spi_base=SPI_BASE;router.spi_span=SPI_SPAN;
        router.spi_initiator.bind(spi->bridge.tgt_socket);
    }
#else
    if(!spi_model.empty() || !spi_device.empty())throw std::runtime_error("SPI was not compiled");
#endif
    #ifdef VZLAB_DMA_ENABLED
    if(!dma_model.empty()){
        dma=std::make_unique<vzlab::dma::Engine>("dma",dma_model,&log_,mode,seed);
        ddr=std::make_unique<remoteport_tlm_memory_slave>("qemu_managed_ddr");
        dma->clk(fclk0);dma->reset_n(fabric_reset[0]);
        if(!gem_enabled) dma->memory.bind(ddr->sk);
        rp.register_dev(11,ddr.get());router.dma_enabled=true;router.dma_base=DMA_BASE;router.dma_span=DMA_SPAN;router.dma_initiator.bind(dma->bridge.tgt_socket);
        irq_wires.wires_in[1](dma->irq);
    }
#else
    if(!dma_model.empty())throw std::runtime_error("DMA profile is not configured");
#endif
#ifdef VZLAB_GEM_ENABLED
    if(gem_enabled){
        if(!ddr){
            ddr=std::make_unique<remoteport_tlm_memory_slave>("qemu_managed_ddr");
            rp.register_dev(11,ddr.get());
        }
        ddr_bus=std::make_unique<gem::DdrBus>("ddr_bus");
        ddr_bus->initiator.bind(ddr->sk);
#ifdef VZLAB_DMA_ENABLED
        if(dma) dma->memory.bind(ddr_bus->target);
#endif
        gem0_rp=std::make_unique<remoteport_tlm_memory_master>("gem0_rp");
        gem1_rp=std::make_unique<remoteport_tlm_memory_master>("gem1_rp");
        gem0_mmio=std::make_unique<gem::GemMmioWindow>("gem0_mmio",gem::GEM0_BASE,gem::GEM0_SPAN);
        gem1_mmio=std::make_unique<gem::GemMmioWindow>("gem1_mmio",gem::GEM1_BASE,gem::GEM1_SPAN);
        gem0=std::make_unique<gem::CadenceGem>("gem0",gem::GemConfig{gem::GEM0_BASE,0u,0x08000000ULL});
        gem1=std::make_unique<gem::CadenceGem>("gem1",gem::GemConfig{gem::GEM1_BASE,7u,0x08000000ULL});
        gem_irq_wires=std::make_unique<remoteport_tlm_wires>("gem_irqs",2,0);

        gem0_rp->sk.bind(gem0_mmio->target);
        gem0_mmio->initiator.bind(gem0->target);
        gem0->reset_n(fabric_reset[0]);
        gem0->dma.bind(ddr_bus->target);
        gem0->irq(gem0_irq);

        gem1_rp->sk.bind(gem1_mmio->target);
        gem1_mmio->initiator.bind(gem1->target);
        gem1->reset_n(fabric_reset[0]);
        gem1->dma.bind(ddr_bus->target);
        gem1->irq(gem1_irq);

        gem_irq_wires->wires_in[0](gem0_irq);
        gem_irq_wires->wires_in[1](gem1_irq);

        rp.register_dev(12,gem0_rp.get());
        rp.register_dev(13,gem1_rp.get());
        rp.register_dev(14,gem_irq_wires.get());

        bool switch_mode=false;
        gem::TapMode tap_mode=gem::TapMode::Auto;
        if(gem_mode.empty() || gem_mode=="auto") tap_mode=gem::TapMode::Auto;
        else if(gem_mode=="tap") tap_mode=gem::TapMode::TapOnly;
        else if(gem_mode=="socketpair") tap_mode=gem::TapMode::Socketpair;
        else if(gem_mode=="disabled") tap_mode=gem::TapMode::Disabled;
        else if(gem_mode=="switch") switch_mode=true;
        else throw std::runtime_error("invalid VZLAB_GEM_MODE: "+gem_mode);

        if(switch_mode){
            gem_switch=std::make_unique<gem::LoopbackSwitch>();
            const std::size_t p0=gem_switch->add_port([this](std::vector<uint8_t> f){return gem0->enqueue_rx_frame(std::move(f));});
            const std::size_t p1=gem_switch->add_port([this](std::vector<uint8_t> f){return gem1->enqueue_rx_frame(std::move(f));});
            gem0->set_tx_sink([this,p0](const std::vector<uint8_t>& f){gem_switch->forward(p0,f);});
            gem1->set_tx_sink([this,p1](const std::vector<uint8_t>& f){gem_switch->forward(p1,f);});
            if(enable_gem_echo){
                gem_echo=std::make_unique<gem::EchoResponder>();
                const std::size_t pe=gem_switch->add_port([this](std::vector<uint8_t> f){return gem_echo->handle_frame(f);});
                gem_echo->set_reply_sink([this,pe](std::vector<uint8_t> reply){gem_switch->forward(pe,reply);return true;});
            }
        } else {
            gem0->attach_tap_bridge(std::make_unique<gem::TapBridge>(gem::TapConfig{tap_mode,"tap-vz0"}));
            gem1->attach_tap_bridge(std::make_unique<gem::TapBridge>(gem::TapConfig{gem::TapMode::Socketpair,"tap-vz1"}));
            if(enable_gem_echo && gem0->tap_bridge() && gem0->tap_bridge()->peer_fd()>=0){
                gem_echo=std::make_unique<gem::EchoResponder>();
                gem_echo->attach_peer_fd(gem0->tap_bridge()->peer_fd());
            }
        }
        SC_THREAD(gem_service_loop);
    }
#else
    if(gem_enabled)throw std::runtime_error("GEM was not compiled");
    (void)gem_mode;(void)enable_gem_echo;
#endif
    bridge.clk(fclk0);bridge.resetn(fabric_reset[0]);pins.bind(bridge);
    rp.rst(endpoint_reset);rp.register_dev(7,&gp0);rp.register_dev(9,&irq_wires);rp.register_dev(10,&reset_wires);
    for(unsigned i=0;i<17;++i)reset_wires.wires_out[i](fabric_reset[i]);
    gp0.sk.bind(router.target);router.initiator.bind(bridge.tgt_socket);irq_wires.wires_in[0](irq);
    // Establish an actual high->low reset edge in the binary backend at cold setup.
    vzlab_arm_pins setup{};setup.reset_n=1;char error[256]{};
    if(api_->eval(model_,0,&setup,&values,error,sizeof(error))) throw std::runtime_error(error);
    SC_METHOD(evaluate);
    sensitive<<fclk0<<fabric_reset[0]<<pins.awvalid<<pins.awaddr<<pins.wvalid<<pins.wdata<<pins.wstrb
             <<pins.bready<<pins.arvalid<<pins.araddr<<pins.rready<<switches<<buttons;
    SC_METHOD(observe_irq);sensitive<<irq;
}
Platform::~Platform() {if(model_)api_->destroy(model_); /* process exit owns DSO mapping */}
void Platform::evaluate() {
    const bool reset_n=fabric_reset[0].read();
    if((!reset_observed && !reset_n) || (reset_observed && !release_observed && reset_n)) {
        trace::bounded_log(&log_,[&](auto& row){row<<"RESET ps="<<sc_time_stamp().value()<<" reset_n="<<reset_n<<" source=QEMU_SLCR_wire0\n";});
    }
    if(!reset_n) reset_observed=true;
    if(reset_n && reset_observed) release_observed=true;
    vzlab_arm_pins in{pins.awaddr.read().to_uint(),pins.wdata.read().to_uint(),pins.wstrb.read().to_uint(),pins.araddr.read().to_uint(),
        switches.read().to_uint(),buttons.read().to_uint(),fclk0.read(),reset_n,pins.awvalid.read(),pins.wvalid.read(),pins.bready.read(),pins.arvalid.read(),pins.rready.read()};
    // AXI bus addresses are byte addresses; AXI-Lite registers decode words.
    in.awaddr&=~3u;in.araddr&=~3u;
    char error[256]{};
    if(api_->eval(model_,sc_time_stamp().value(),&in,&values,error,sizeof(error))) throw std::runtime_error(error);
    if(vga_ && ext_) {
        vzlab_arm_vga_values v{};
        if(ext_->read_vga(model_,&v)==0) vga_->on_eval(fclk0.read(),v.rgb12,v.hsync,v.vsync,sc_time_stamp().value());
    }
    ++evaluations;
    pins.awready=bool(values.awready);pins.wready=bool(values.wready);pins.bvalid=bool(values.bvalid);pins.bresp=values.bresp;
    pins.arready=bool(values.arready);pins.rvalid=bool(values.rvalid);pins.rresp=values.rresp;pins.rdata=values.rdata;irq=bool(values.irq);
    if(capture_) {
        const uint64_t t = sc_time_stamp().value();
        Logic cur_irq = Logic::known(values.irq ? 1 : 0, 1);
        Logic cur_gpio = Logic::known(values.gpio & 0xFFu, 8);
        if (faults_[18].kind != ipc::FaultKind::none) {
            const uint64_t mask = faults_[18].bit_mask & 0xFFu;
            switch (faults_[18].kind) {
            case ipc::FaultKind::stuck_0:
                cur_gpio.bits &= ~mask; cur_gpio.x &= ~mask; cur_gpio.z &= ~mask; break;
            case ipc::FaultKind::stuck_1:
                cur_gpio.bits |= mask; cur_gpio.x &= ~mask; cur_gpio.z &= ~mask; break;
            case ipc::FaultKind::force_x:
                cur_gpio.bits &= ~mask; cur_gpio.z &= ~mask; cur_gpio.x |= mask; break;
            case ipc::FaultKind::open_z:
                cur_gpio.bits &= ~mask; cur_gpio.x &= ~mask; cur_gpio.z |= mask; break;
            case ipc::FaultKind::invert: {
                uint64_t known = ~(cur_gpio.x | cur_gpio.z) & mask;
                cur_gpio.bits ^= known;
                break;
            }
            default: break;
            }
        }
        if (faults_[12].kind != ipc::FaultKind::none) {
            const uint64_t mask = faults_[12].bit_mask & 1u;
            switch (faults_[12].kind) {
            case ipc::FaultKind::stuck_0:
                cur_irq.bits &= ~mask; cur_irq.x &= ~mask; cur_irq.z &= ~mask; break;
            case ipc::FaultKind::stuck_1:
                cur_irq.bits |= mask; cur_irq.x &= ~mask; cur_irq.z &= ~mask; break;
            case ipc::FaultKind::force_x:
                cur_irq.bits &= ~mask; cur_irq.z &= ~mask; cur_irq.x |= mask; break;
            case ipc::FaultKind::open_z:
                cur_irq.bits &= ~mask; cur_irq.x &= ~mask; cur_irq.z |= mask; break;
            case ipc::FaultKind::invert: {
                uint64_t known = ~(cur_irq.x | cur_irq.z) & mask;
                cur_irq.bits ^= known;
                break;
            }
            default: break;
            }
        }
        if(!init_tracked_ || reset_n != prev_fabric_reset_) {
            capture_->record(t, 0, 1, "fabric_reset", Logic::known(reset_n ? 1 : 0, 1));
            prev_fabric_reset_ = reset_n;
        }
        if(!init_tracked_ || cur_irq != prev_irq_) {
            capture_->record(t, 0, 12, "irq", cur_irq);
            prev_irq_ = cur_irq;
        }
        if(!init_tracked_ || cur_gpio != prev_gpio_) {
            capture_->record(t, 0, 18, "gpio", cur_gpio);
            prev_gpio_ = cur_gpio;
        }
        init_tracked_ = true;
    }
}
void Platform::observe_irq() {
    trace::bounded_log(&log_,[&](auto& row){row<<"IRQ ps="<<sc_time_stamp().value()<<" level="<<irq.read()<<" rtl_ticks="<<values.ticks<<'\n';});
}
#ifdef VZLAB_GEM_ENABLED
void Platform::gem_service_loop() {
    while (true) {
        if (gem_echo) (void)gem_echo->poll();
        if (gem0) {
            if (gem0->rx_enabled()) (void)gem0->poll_host_rx();
            gem0->kick_pending();
        }
        if (gem1) {
            if (gem1->rx_enabled()) (void)gem1->poll_host_rx();
            gem1->kick_pending();
        }
        wait(sc_time(100, SC_NS));
    }
}
#endif
bool Platform::inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask) {
    if (net_id >= ipc::analyzer_max_nets) return false;
    faults_[net_id] = {net_id, kind, bit_mask};
#ifdef VZLAB_SPI_ENABLED
    if (spi && net_id >= 21 && net_id <= 25) {
        return spi->inject_fault(net_id, kind, bit_mask);
    }
#endif
#ifdef VZLAB_I2C_ENABLED
    if (i2c && (net_id == 10 || net_id == 11 || net_id == 26)) {
        return i2c->inject_fault(net_id, kind, bit_mask);
    }
#endif
    if (sw_net_ && net_id == 16) {
        sw_net_->set_fault(kind, bit_mask);
        return true;
    }
    if (btn_net_ && net_id == 17) {
        btn_net_->set_fault(kind, bit_mask);
        return true;
    }
    if (net_id == 12 || net_id == 18) {
        return true;
    }
    return false;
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
    if (spi && net_id >= 21 && net_id <= 25) {
        spi->clear_fault(net_id);
        return true;
    }
#endif
#ifdef VZLAB_I2C_ENABLED
    if (i2c && (net_id == 10 || net_id == 11 || net_id == 26)) {
        i2c->clear_fault(net_id);
        return true;
    }
#endif
    if (sw_net_ && net_id == 16) {
        sw_net_->clear_fault();
        return true;
    }
    if (btn_net_ && net_id == 17) {
        btn_net_->clear_fault();
        return true;
    }
    if (net_id == 12 || net_id == 18) {
        return true;
    }
    return false;
}
}
