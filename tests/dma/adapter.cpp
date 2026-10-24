#include "dma/engine.hpp"
#include <tlm_utils/simple_target_socket.h>
#include <tlm_utils/simple_initiator_socket.h>
#include <array>
#include <iostream>
#include <stdexcept>
using namespace sc_core;
namespace {
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
struct Memory:sc_module {
    tlm_utils::simple_target_socket<Memory> target{"target"};
    std::array<unsigned char,8192> bytes{};
    unsigned delay_ns=70,fail_at=0,calls=0;bool busy{},writing{};
    sc_event entered;
    explicit Memory(sc_module_name n):sc_module(n){target.register_b_transport(this,&Memory::transport);}
    void transport(tlm::tlm_generic_payload& p,sc_time&){
        ++calls;busy=true;writing=p.is_write();entered.notify(SC_ZERO_TIME);wait(delay_ns,SC_NS);
        check(p.get_data_length()==4 && p.get_address()+4<=bytes.size(),"ASSERT forbidden request reached backend");
        if(fail_at==calls)p.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
        else{
            for(unsigned i=0;i<4;++i)if(p.is_write())bytes[p.get_address()+i]=p.get_data_ptr()[i];else p.get_data_ptr()[i]=bytes[p.get_address()+i];
            p.set_response_status(tlm::TLM_OK_RESPONSE);
        }
        busy=false;
    }
};
struct Test:sc_module {
    sc_clock clk{"fclk",sc_time(10,SC_NS)};sc_signal<bool> reset;
    vzlab::dma::Engine engine;
    Memory mem{"memory"};tlm_utils::simple_initiator_socket<Test> mmio{"mmio"};
    bool done{};std::string test;
    SC_HAS_PROCESS(Test);
    Test(sc_module_name n,const char* model,std::string which):sc_module(n),engine("dma",model),test(std::move(which)){
        engine.clk(clk);engine.reset_n(reset);engine.memory.bind(mem.target);mmio.bind(engine.bridge.tgt_socket);SC_THREAD(run);
    }
    int tx(bool read,uint32_t reg,uint32_t& value,unsigned char* be=nullptr){
        tlm::tlm_generic_payload p;sc_time delay=SC_ZERO_TIME;
        p.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);p.set_address(reg);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&value));p.set_data_length(4);p.set_streaming_width(4);
        p.set_byte_enable_ptr(be);p.set_byte_enable_length(be?4:0);mmio->b_transport(p,delay);return p.get_response_status();
    }
    void put(uint32_t reg,uint32_t v){check(tx(false,reg,v)==1,"ASSERT DMA MMIO write");}
    uint32_t get(uint32_t reg){uint32_t v=0;check(tx(true,reg,v)==1,"ASSERT DMA MMIO read");return v;}
    void start(uint32_t s,uint32_t d,uint32_t n,uint32_t tag=7){put(DMA_SRC,s);put(DMA_DST,d);put(DMA_LENGTH,n);put(DMA_TAG,tag);put(DMA_IRQ_ENABLE,1);put(DMA_COMMAND,DMA_START);}
    void terminal(uint32_t expected,uint32_t bytes){
        for(unsigned i=0;i<15000;++i){if(get(DMA_STATUS)&(DMA_DONE|DMA_FAILED|DMA_CANCELLED))break;wait(10,SC_NS);}
        check(get(DMA_STATUS)==expected,"ASSERT DMA terminal outcome");check(get(DMA_BYTES)==bytes,"ASSERT exact completed bytes");
        check(engine.irq.read(),"ASSERT completion IRQ");put(DMA_IRQ_ACK,1);wait(10,SC_NS);
        check(!engine.irq.read() && get(DMA_STATUS)==0,"ASSERT IRQ ack and rearm");
    }
    void pattern(){for(unsigned i=0;i<mem.bytes.size();++i)mem.bytes[i]=i<2048?((i*71+13)^(i>>3))&255:0xa5;}
    void compare(unsigned n){for(unsigned i=0;i<mem.bytes.size();++i){const auto expected=i<2048?((i*71+13)^(i>>3))&255:(i>=4096 && i<4096+n?mem.bytes[i-4096]:0xa5);check(mem.bytes[i]==expected,"ASSERT complete copied data and surrounding sentinels");}}
    void run(){
        reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);
        check(get(DMA_ID)==DMA_ID_VALUE && get(DMA_STATUS)==0 && get(DMA_BYTES)==0,"ASSERT DMA reset values");
        if(test=="copy" || test=="premature" || test=="corrupt"){
            for(unsigned n:{4u,16u,64u,256u,1024u}){pattern();start(0,4096,n,n);terminal(DMA_DONE,n);compare(n);}
            check(mem.calls==2*(4+16+64+256+1024)/4,"ASSERT RTL one read and write per word");
        }else if(test=="forbidden"){
            start(0,0x43c00000,4);terminal(DMA_FAILED,0);check(mem.calls==0,"ASSERT forbidden request reached backend");
        }else if(test=="range"){
            struct Desc{uint32_t s,d,n;};
            for(auto r:{Desc{0,4096,0},Desc{0,4096,3},Desc{0,4096,1028},Desc{1,4096,4},Desc{0,4097,4},
                Desc{0,0,4},Desc{0,512,1024},Desc{0xfffffffcu,4096,8},Desc{0,0xfffffffcu,8},Desc{0x07fffffcu,4096,8},
                Desc{0,0x07fffffcu,8},Desc{0,0x43c00000,4},Desc{0x43c10000,4096,4},Desc{0,0xffff0000,4}}){
                start(r.s,r.d,r.n);terminal(DMA_FAILED,0);check(get(DMA_ERROR)==DMA_ERR_RANGE,"ASSERT range error diagnosis");
            }
            check(mem.calls==0,"ASSERT invalid full range never reaches managed backend");pattern();start(0,4096,4);terminal(DMA_DONE,4);compare(4);
            uint32_t v=9;unsigned char be[4]{255,0,0,0};check(tx(false,DMA_SRC,v,be)<0,"ASSERT partial DMA register write rejected");
        }else if(test=="error" || test=="error-read"){
            pattern();mem.fail_at=test=="error-read"?3:4;start(0,4096,16);terminal(DMA_FAILED,4);check(get(DMA_ERROR)==DMA_ERR_TRANSPORT,"ASSERT transport error diagnosis");compare(4);
            check(mem.calls==mem.fail_at,"ASSERT no issue after transport failure");pattern();mem.fail_at=0;start(0,4096,16);terminal(DMA_DONE,16);compare(16);
        }else if(test=="cancel" || test=="reset-read" || test=="reset-write"){
            pattern();mem.delay_ns=1000;start(0,4096,16);
            while(!mem.busy || (test=="reset-write" && !mem.writing))wait(mem.entered);
            if(test=="cancel"){put(DMA_COMMAND,DMA_CANCEL);terminal(DMA_CANCELLED,0);compare(0);}
            else{
                const bool write=mem.writing;reset=false;wait(1100,SC_NS);
                check(!engine.active(),"ASSERT reset drains issued transport");check(!engine.irq.read(),"ASSERT no stale IRQ after reset");
                check(engine.reset_cancellations==1,"ASSERT exactly one reset cancellation");compare(write?4:0);
                reset=true;wait(20,SC_NS);check(get(DMA_STATUS)==0 && get(DMA_BYTES)==0,"ASSERT new reset epoch clean");
            }
            pattern();mem.delay_ns=10;start(0,4096,16,99);terminal(DMA_DONE,16);compare(16);
        }else throw std::runtime_error("unknown test");
        check(engine.accepted_jobs==engine.terminal_jobs,"ASSERT exactly one terminal outcome per accepted DMA");
        done=true;sc_pause();
    }
};
}
int sc_main(int argc,char**argv){try{sc_set_time_resolution(1,SC_PS);if(argc!=3)return 2;Test t("test",argv[1],argv[2]);sc_start(10,SC_MS);check(t.done,"ASSERT bounded DMA recovery deadline");std::cout<<"PASS DMA "<<argv[2]<<" requests="<<t.mem.calls<<"\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
