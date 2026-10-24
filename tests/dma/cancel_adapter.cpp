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
    unsigned calls{}, write_calls{}, irq_assertions{};
    std::string test;
    SC_HAS_PROCESS(Bench);
    Bench(sc_module_name name, const char* model, std::string which) : sc_module(name), engine("dma", model), test(std::move(which)) {
        engine.clk(clk); engine.reset_n(reset); engine.memory.bind(memory);
        memory.register_b_transport(this, &Bench::transport);
        mmio.bind(engine.bridge.tgt_socket);
        SC_THREAD(run); SC_THREAD(schedule_response);
        SC_METHOD(cancel_committed); sensitive << engine.pins.bvalid.posedge_event(); dont_initialize();
        SC_METHOD(irq_asserted); sensitive << engine.irq.posedge_event(); dont_initialize();
    }
    void irq_asserted() { ++irq_assertions; }
    void transport(tlm::tlm_generic_payload& p, sc_time&) {
        ++calls;
        std::cout << "TRANSACTION ps=" << sc_time_stamp().value() << " op=" << (p.is_write() ? 'W' : 'R') << '\n';
        if (sc_time_stamp().value() > cancel_ps)
            throw std::runtime_error("ASSERT CANCEL no later-edge transaction: cancel_ps=" + std::to_string(cancel_ps) + " accepted_ps=" + std::to_string(sc_time_stamp().value()));
        require(p.get_address()+4 <= bytes.size(), "ASSERT backend range");
        const unsigned blocked = test.starts_with("read-") ? 1 : 2;
        if (calls == blocked) { held=true; entered.notify(SC_ZERO_TIME); wait(release); held=false; }
        else wait(30, SC_NS);
        for (unsigned i=0; i<4; ++i)
            if (p.is_write()) bytes[p.get_address()+i]=p.get_data_ptr()[i];
            else p.get_data_ptr()[i]=bytes[p.get_address()+i];
        if (p.is_write()) ++write_calls;
        std::cout << "RESPONSE ps=" << sc_time_stamp().value() << " op=" << (p.is_write() ? 'W' : 'R') << '\n';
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
                // CANCEL; publish the held response before that edge (coincident)
                // or after it (before). AFTER releases before the MMIO call.
                cancel_ps=(sc_time_stamp()+sc_time(10,SC_NS)).value();
                if (!test.ends_with("after")) release.notify(test.ends_with("before") ? 15 : 5, SC_NS);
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
    uint32_t get(uint32_t reg) {
        uint32_t value=0; tlm::tlm_generic_payload p;sc_time delay=SC_ZERO_TIME;
        p.set_command(tlm::TLM_READ_COMMAND);p.set_address(reg);p.set_data_ptr(reinterpret_cast<unsigned char*>(&value));
        p.set_data_length(4);p.set_streaming_width(4);mmio->b_transport(p,delay);
        require(p.is_response_ok(),"ASSERT MMIO read");return value;
    }
    void pattern() { bytes.fill(0xa5);for(unsigned i=0;i<32;++i)bytes[i]=i+31; }
    void compare(unsigned copied) {
        for(unsigned i=0;i<bytes.size();++i) {
            unsigned char expected=i<32 ? i+31 : i>=4096 && i<4096+copied ? i-4096+31 : 0xa5;
            require(bytes[i]==expected,"ASSERT exact destination/source contents and sentinels");
        }
    }
    void run() {
        pattern();
        reset=false; wait(20,SC_NS);reset=true;wait(20,SC_NS);
        const bool final=test.starts_with("final-");
        put(DMA_SRC,0);put(DMA_DST,4096);put(DMA_LENGTH,final?4:16);put(DMA_IRQ_ENABLE,1);put(DMA_COMMAND,DMA_START);
        while (!held) wait(entered);
        if(test.ends_with("after")) release.notify(SC_ZERO_TIME);
        cancel_in_flight=true;put(DMA_COMMAND,DMA_CANCEL);cancel_in_flight=false;
        wait(200,SC_NS);
        const unsigned copied=test.starts_with("read-") && !test.ends_with("after") ? 0 : 4;
        const unsigned status=test=="final-after" ? DMA_DONE : DMA_CANCELLED;
        require(engine.values.status==status && get(DMA_STATUS)==status,"ASSERT exact cancellation terminal outcome");
        require(engine.values.bytes==copied && get(DMA_BYTES)==copied,"ASSERT exact cancellation completed bytes");
        require(write_calls==copied/4,"ASSERT no omitted or extra destination writes");compare(copied);
        require(!engine.active() && !engine.values.req_valid,"ASSERT cancelled adapter quiescent");
        require(engine.accepted_jobs==1 && engine.terminal_jobs==1 && irq_assertions==1 && engine.irq.read(), "ASSERT exactly one cancellation terminal and IRQ");
        cancel_ps=std::numeric_limits<uint64_t>::max();
        put(DMA_IRQ_ACK,1);wait(20,SC_NS);
        require(get(DMA_STATUS)==0 && !engine.irq.read() && irq_assertions==1,"ASSERT cancellation IRQ acknowledged once");
        for(unsigned tag : {99u,100u}) {
            pattern();put(DMA_LENGTH,16);put(DMA_TAG,tag);put(DMA_COMMAND,DMA_START);
            for(unsigned i=0;i<1000 && !(engine.values.status&DMA_DONE);++i)wait(10,SC_NS);
            require(get(DMA_STATUS)==DMA_DONE && get(DMA_BYTES)==16,"ASSERT successful subsequent transfer");
            compare(16);put(DMA_IRQ_ACK,1);wait(20,SC_NS);
            require(!engine.irq.read() && get(DMA_STATUS)==0,"ASSERT subsequent IRQ acknowledged and rearmed");
        }
        require(engine.accepted_jobs==3 && engine.terminal_jobs==3 && irq_assertions==3,"ASSERT exactly one terminal and IRQ per accepted transfer");
        std::cout<<"RESULT case="<<test<<" cancelled_bytes="<<copied<<" status="<<status<<" calls="<<calls<<" accepted="<<engine.accepted_jobs<<" terminal="<<engine.terminal_jobs<<" irq="<<irq_assertions<<'\n';
        done=true;sc_pause();
    }
};
}
int sc_main(int argc,char** argv) {
    try { sc_set_time_resolution(1,SC_PS); if(argc<2 || argc>3)return 2; Bench b("test",argv[1],argc==3?argv[2]:"read-coincident");sc_start(100,SC_US);
        require(b.done,"ASSERT bounded cancellation recovery"); std::cout<<"PASS CANCEL adapter\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
