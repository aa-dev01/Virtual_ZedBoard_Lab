// Fresh contract fixture; historical E3 sources were unavailable.
#include <systemc>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "arm/axi_signals.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* what) { if(!ok) throw std::runtime_error(what); }
struct Fixture : sc_module {
    sc_clock clock{"fclk0",10,SC_NS};
    sc_signal<bool> reset_n;
    vzlab::arm::AxiSignals s;
    tlm2axilite_bridge<32,32> bridge{"selected_bridge",false};
    tlm_utils::simple_initiator_socket<Fixture> master{"master"};
    std::string phase;
    sc_event reached, released;
    bool injecting{}, aw{}, wd{}, ar{}, done{};
    unsigned completions{}, writes{}, reads{};
    uint32_t storage{};
    SC_HAS_PROCESS(Fixture);
    Fixture(sc_module_name name,std::string p):sc_module(name),phase(std::move(p)) {
        bridge.clk(clock); bridge.resetn(reset_n); s.bind(bridge); master.bind(bridge.tgt_socket);
        SC_METHOD(slave); sensitive<<clock.posedge_event()<<reset_n.negedge_event();
        SC_THREAD(reset_driver); SC_THREAD(run);
    }
    void slave() {
        if(!reset_n.read()) {
            aw=wd=ar=false; storage=0;
            s.awready=false; s.wready=false; s.bvalid=false; s.arready=false; s.rvalid=false;
            s.bresp=0; s.rresp=0; s.rdata=0; return;
        }
        if(injecting && ((phase=="AW" && s.awvalid) || (phase=="W" && s.wvalid) ||
           (phase=="B" && aw && wd) || (phase=="AR" && s.arvalid) || (phase=="R" && ar))) reached.notify(SC_ZERO_TIME);
        if(s.awvalid && s.awready) aw=true;
        if(s.wvalid && s.wready) { wd=true; storage=s.wdata.read().to_uint(); }
        if(s.arvalid && s.arready) ar=true;
        if(s.bvalid && s.bready) { ++writes; aw=wd=false; s.bvalid=false; }
        else if(aw && wd && !(injecting && phase=="B")) s.bvalid=true;
        if(s.rvalid && s.rready) { ++reads; ar=false; s.rvalid=false; }
        else if(ar && !(injecting && phase=="R")) { s.rvalid=true; s.rdata=storage; }
        s.awready=!aw && !(injecting && phase=="AW");
        s.wready=!wd && !(injecting && phase=="W");
        s.arready=!ar && !(injecting && phase=="AR");
    }
    void reset_driver() {
        reset_n=false; wait(25,SC_NS); reset_n=true; released.notify(1,SC_NS);
        wait(reached); wait(1,SC_NS); reset_n=false;
        wait(30,SC_NS); injecting=false; reset_n=true; released.notify(1,SC_NS);
    }
    tlm::tlm_response_status transfer(bool read,uint32_t& data) {
        tlm::tlm_generic_payload tr; sc_time delay=SC_ZERO_TIME;
        tr.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);
        tr.set_address(8); tr.set_data_length(4); tr.set_streaming_width(4);
        tr.set_data_ptr(reinterpret_cast<unsigned char*>(&data));
        tr.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
        master->b_transport(tr,delay); ++completions;
        return tr.get_response_status();
    }
    void run() {
        wait(released);
        uint32_t data=0x12345678;
        require(transfer(false,data)==tlm::TLM_OK_RESPONSE,"ASSERT baseline write");
        data=0; require(transfer(true,data)==tlm::TLM_OK_RESPONSE && data==0x12345678,"ASSERT baseline read");
        injecting=true; wait(20,SC_NS); data=0xdeadbeef;
        const bool read=phase=="AR" || phase=="R";
        require(transfer(read,data)==tlm::TLM_GENERIC_ERROR_RESPONSE,"ASSERT reset error response");
        require(completions==3,"ASSERT reset exactly-once completion");
        wait(released); wait(20,SC_NS);
        data=0x51a7cafe;
        require(transfer(false,data)==tlm::TLM_OK_RESPONSE,"ASSERT subsequent write recovery");
        data=0; require(transfer(true,data)==tlm::TLM_OK_RESPONSE && data==0x51a7cafe,"ASSERT subsequent read recovery");
        wait(40,SC_NS); require(completions==5 && writes==2 && reads==2,"ASSERT stale response or completion");
        done=true; sc_pause();
    }
};
}
int sc_main(int argc,char** argv) {
    try {
        sc_set_time_resolution(1,SC_PS);
        Fixture fixture("fixture",argc>1?argv[1]:"W");
        sc_start(2000,SC_NS);
        require(fixture.done,"ASSERT reset completion and recovery (bounded simulation expired)");
        std::cout<<"PASS selected tlm2axilite_bridge<32,32> reset "<<fixture.phase<<" completions="<<fixture.completions<<" time="<<sc_time_stamp()<<'\n';
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
