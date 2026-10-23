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
#include <filesystem>
#include <fstream>

namespace vzlab::arm {
class Endpoint : public remoteport_tlm {
public:
    sc_event ready;
    bool waiting{},writing{};
    int socket;
    Endpoint(sc_module_name name,int fd):remoteport_tlm(name,fd,nullptr),socket(fd){}
    ssize_t rp_read(void*,size_t) override;
    ssize_t rp_write(const void*,size_t) override;
};
struct Router : sc_module {
    tlm_utils::simple_target_socket<Router> target{"target"};
    tlm_utils::simple_initiator_socket<Router> initiator{"initiator"};
    std::ofstream* log{};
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
    remoteport_tlm_wires irq_wires{"irqf2p",1,0},reset_wires{"fabric_resets",0,17};
    Router router{"decode"};
    sc_signal<bool> irq{"rtl_irq"};
    sc_signal<sc_bv<8>> switches{"switches"};
    sc_signal<sc_bv<5>> buttons{"buttons"};
    vzlab_arm_values values{};
    bool reset_observed{},release_observed{};
    uint64_t evaluations{};
    SC_HAS_PROCESS(Platform);
    Platform(sc_module_name,int,const std::filesystem::path&,const std::filesystem::path& log={},unsigned mode=1,unsigned seed=1);
    ~Platform();
private:
    void evaluate();
    void observe_irq();
    void* library_{}; void* model_{}; const vzlab_arm_api* api_{};
    std::ofstream log_;
};
}
