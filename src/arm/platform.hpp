#pragma once
#include <systemc>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
#include <tlm_utils/tlm_quantumkeeper.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "remote-port-tlm.h"
#include "remote-port-tlm-memory-master.h"
#include "remote-port-tlm-wires.h"
#include "arm/axi_signals.hpp"
#include "arm/model_abi.h"
#include "ipc/protocol.hpp"
#include "trace/capture.hpp"
#include <filesystem>
#include <fstream>
#include <memory>
#include <poll.h>
#include <string>
#ifdef VZLAB_I2C_ENABLED
#include "i2c/engine.hpp"
#endif
#ifdef VZLAB_SPI_ENABLED
#include "spi/engine.hpp"
#endif
#ifdef VZLAB_DMA_ENABLED
#include "dma/engine.hpp"
#endif
#if defined(VZLAB_DMA_ENABLED) || defined(VZLAB_GEM_ENABLED)
#include "remote-port-tlm-memory-slave.h"
#endif
#ifdef VZLAB_GEM_ENABLED
#include "gem/cadence_gem.hpp"
#include "gem/gem_bus.hpp"
#endif

namespace vzlab { class Net; }
namespace vzlab::worker { class VgaCapture; }

namespace vzlab::arm {
class Endpoint : public remoteport_tlm {
public:
    sc_event ready;
    bool waiting{},writing{};
    int socket;
    short poll_events() const {return (reading_wait_?POLLIN:0)|(writing_wait_?POLLOUT:0);}
    Endpoint(sc_module_name name,int fd):remoteport_tlm(name,fd,nullptr),socket(fd){}
    ssize_t rp_read(void*,size_t) override;
    ssize_t rp_write(const void*,size_t) override;
private:
    bool reading_wait_{},writing_wait_{};
    sc_mutex send_lock_;
    void refresh(){waiting=reading_wait_||writing_wait_;writing=writing_wait_;}
};
struct Router : sc_module {
    tlm_utils::simple_target_socket<Router> target{"target"};
    tlm_utils::simple_initiator_socket<Router> initiator{"initiator"};
    std::ofstream* log{};
    tlm_utils::simple_initiator_socket_optional<Router> dma_initiator{"dma_initiator"};
    tlm_utils::simple_initiator_socket_optional<Router> spi_initiator{"spi"};
    tlm_utils::simple_initiator_socket_optional<Router> i2c_initiator{"i2c"};
    bool dma_enabled{},spi_enabled{},i2c_enabled{};
    uint64_t dma_base{},dma_span{},spi_base{},spi_span{},i2c_base{},i2c_span{};
    uint64_t transactions{};
    uint64_t trace_dropped{};
    explicit Router(sc_module_name name):sc_module(name){target.register_b_transport(this,&Router::transport);}
    void transport(tlm::tlm_generic_payload&,sc_time&);
};
class Platform : public sc_module {
public:
    sc_clock fclk0{"ps_fclk0_100mhz",sc_time(10,SC_NS)};
    sc_signal<bool> endpoint_reset{"endpoint_reset"};
    AxiSignals pins;
    sc_vector<sc_signal<bool>> fabric_reset{"reset_wires",17};
    tlm2axilite_bridge<32,32> bridge{"gp0_axilite",false};
    Endpoint rp;
    remoteport_tlm_memory_master gp0{"gp0"};
    remoteport_tlm_wires irq_wires,reset_wires{"fabric_resets",0,17};
    Router router{"decode"};
    sc_signal<bool> irq{"rtl_irq"};
    sc_signal<sc_bv<8>> switches{"switches"};
    sc_signal<sc_bv<5>> buttons{"buttons"};
#ifdef VZLAB_DMA_ENABLED
    std::unique_ptr<vzlab::dma::Engine> dma;
#endif
#if defined(VZLAB_DMA_ENABLED) || defined(VZLAB_GEM_ENABLED)
    std::unique_ptr<remoteport_tlm_memory_slave> ddr;
#endif
#ifdef VZLAB_GEM_ENABLED
    std::unique_ptr<gem::DdrBus> ddr_bus;
    std::unique_ptr<gem::CadenceGem> gem0;
    std::unique_ptr<gem::CadenceGem> gem1;
    std::unique_ptr<gem::GemMmioWindow> gem0_mmio;
    std::unique_ptr<gem::GemMmioWindow> gem1_mmio;
    std::unique_ptr<remoteport_tlm_memory_master> gem0_rp;
    std::unique_ptr<remoteport_tlm_memory_master> gem1_rp;
    std::unique_ptr<remoteport_tlm_wires> gem_irq_wires;
    sc_signal<bool> gem0_irq{"gem0_irq"};
    sc_signal<bool> gem1_irq{"gem1_irq"};
    std::unique_ptr<gem::LoopbackSwitch> gem_switch;
    std::unique_ptr<gem::EchoResponder> gem_echo;
#endif
#ifdef VZLAB_SPI_ENABLED
    std::unique_ptr<spi::Engine> spi;
#endif
#ifdef VZLAB_I2C_ENABLED
    std::unique_ptr<i2c::Engine> i2c;
#endif
    vzlab_arm_values values{};
    bool reset_observed{},release_observed{};
    uint64_t evaluations{};
    SC_HAS_PROCESS(Platform);
    Platform(sc_module_name,int,const std::filesystem::path&,const std::filesystem::path& log={},unsigned mode=1,unsigned seed=1,const std::filesystem::path& dma_model={},const std::filesystem::path& spi_model={},const std::filesystem::path& spi_device={},const std::filesystem::path& i2c_model={},const std::filesystem::path& i2c_device={},Capture* external_capture=nullptr,bool gem_enabled=false,const std::string& gem_mode="auto",bool enable_gem_echo=false);
    ~Platform();
    bool inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = ~0ULL);
    bool clear_fault(uint32_t net_id = 0xFFFFFFFFu);
    void register_input_nets(Net* sw, Net* btn) { sw_net_ = sw; btn_net_ = btn; }
    bool has_vga() const noexcept { return ext_ != nullptr; }
    // Non-owning; the caller clears it before the capture is destroyed.
    void set_vga_capture(worker::VgaCapture* vga) noexcept { vga_ = vga; }
private:
    void evaluate();
    void observe_irq();
#ifdef VZLAB_GEM_ENABLED
    void gem_service_loop();
#endif
    Capture* capture_{nullptr};
    bool prev_fabric_reset_{};
    Logic prev_irq_{};
    Logic prev_gpio_{};
    bool init_tracked_{false};
    std::array<ipc::FaultConfig, ipc::analyzer_max_nets> faults_{};
    Net* sw_net_{nullptr};
    Net* btn_net_{nullptr};
    struct ModelDeleter {
        void (*destroy)(void*){nullptr};
        void operator()(void* p) const noexcept { if (p && destroy) destroy(p); }
    };
    void* library_{}; const vzlab_arm_api* api_{};
    std::unique_ptr<void, ModelDeleter> model_{nullptr, ModelDeleter{}};
    const vzlab_arm_ext_api* ext_{};
    worker::VgaCapture* vga_{};
    std::ofstream log_;
};
}
