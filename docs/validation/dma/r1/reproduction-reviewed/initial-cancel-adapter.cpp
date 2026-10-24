#include "dma/engine.hpp"
#include <tlm_utils/simple_target_socket.h>
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sc_core;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Bench : sc_module {
    sc_clock clk{"fclk", sc_time(10, SC_NS)};
    sc_signal<bool> reset;
    vzlab::dma::Engine engine;
    tlm_utils::simple_target_socket<Bench> memory{"memory"};
    tlm_utils::simple_initiator_socket<Bench> mmio{"mmio"};
    std::array<unsigned char, 8192> bytes{};
    sc_event entered, release;
    bool cancel_in_flight{}, have_aw{}, have_w{}, held{}, done{};
    uint64_t cancel_ps = std::numeric_limits<uint64_t>::max();
    unsigned calls{}, write_calls{};
    SC_HAS_PROCESS(Bench);
    Bench(sc_module_name name, const char* model) : sc_module(name), engine("dma", model) {
        engine.clk(clk); engine.reset_n(reset); engine.memory.bind(memory);
        memory.register_b_transport(this, &Bench::transport);
        mmio.bind(engine.bridge.tgt_socket);
        SC_THREAD(run); SC_THREAD(schedule_response);
        SC_METHOD(cancel_committed); sensitive << engine.pins.bvalid.posedge_event(); dont_initialize();
    }
    void transport(tlm::tlm_generic_payload& p, sc_time&) {
        ++calls;
        std::cout << "TRANSACTION ps=" << sc_time_stamp().value() << " op=" << (p.is_write() ? 'W' : 'R') << '\n';
        if (sc_time_stamp().value() > cancel_ps)
            throw std::runtime_error("ASSERT CANCEL no later-edge transaction: cancel_ps=" + std::to_string(cancel_ps) + " accepted_ps=" + std::to_string(sc_time_stamp().value()));
        require(p.get_address()+4 <= bytes.size(), "ASSERT backend range");
        if (calls == 1) { held=true; entered.notify(SC_ZERO_TIME); wait(release); held=false; }
        else wait(30, SC_NS);
        for (unsigned i=0; i<4; ++i)
            if (p.is_write()) bytes[p.get_address()+i]=p.get_data_ptr()[i];
            else p.get_data_ptr()[i]=bytes[p.get_address()+i];
        if (p.is_write()) ++write_calls;
        p.set_response_status(tlm::TLM_OK_RESPONSE);
    }
    void put(uint32_t reg, uint32_t value) {
        tlm::tlm_generic_payload p; sc_time delay=SC_ZERO_TIME;
        p.set_command(tlm::TLM_WRITE_COMMAND); p.set_address(reg);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&value)); p.set_data_length(4); p.set_streaming_width(4);
        mmio->b_transport(p,delay); require(p.is_response_ok(), "ASSERT MMIO response");
    }
    void schedule_response() {
        for (;;) {
            wait(clk.posedge_event());
            if (!cancel_in_flight) continue;
            have_aw |= engine.pins.awvalid.read() && engine.pins.awready.read();
            have_w |= engine.pins.wvalid.read() && engine.pins.wready.read();
            if (have_aw && have_w && cancel_ps == std::numeric_limits<uint64_t>::max()) {
                // Both MMIO channels have handshaken. The next edge commits
                // CANCEL; publish the held read response on the intervening low half-cycle.
                cancel_ps=(sc_time_stamp()+sc_time(10,SC_NS)).value();
                release.notify(5, SC_NS);
            }
        }
    }
    void cancel_committed() {
        if (cancel_in_flight) {
            require(sc_time_stamp().value()==cancel_ps, "ASSERT observed CANCEL commit edge");
            require(engine.pins.bresp.read()==0, "ASSERT CANCEL accepted");
            std::cout << "CANCEL ps=" << cancel_ps << '\n';
        }
    }
    void run() {
        bytes.fill(0xa5); for(unsigned i=0;i<16;++i)bytes[i]=i+31;
        reset=false; wait(20,SC_NS);reset=true;wait(20,SC_NS);
        put(DMA_SRC,0);put(DMA_DST,4096);put(DMA_LENGTH,16);put(DMA_IRQ_ENABLE,1);put(DMA_COMMAND,DMA_START);
        while (!held) wait(entered);
        cancel_in_flight=true;put(DMA_COMMAND,DMA_CANCEL);cancel_in_flight=false;
        wait(200,SC_NS);
        require(engine.values.status==DMA_CANCELLED && engine.values.bytes==0, "ASSERT cancelled read has zero completed bytes");
        require(calls==1 && write_calls==0, "ASSERT read cancellation performs no destination write");
        for(unsigned i=4096;i<bytes.size();++i)require(bytes[i]==0xa5,"ASSERT cancelled destination unchanged");
        require(engine.accepted_jobs==1 && engine.terminal_jobs==1 && engine.irq.read(), "ASSERT exactly one cancellation terminal and IRQ");
        done=true;sc_pause();
    }
};
}
int sc_main(int argc,char** argv) {
    try { sc_set_time_resolution(1,SC_PS); if(argc!=2)return 2; Bench b("test",argv[1]);sc_start(100,SC_US);
        require(b.done,"ASSERT bounded cancellation recovery"); std::cout<<"PASS CANCEL adapter\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
