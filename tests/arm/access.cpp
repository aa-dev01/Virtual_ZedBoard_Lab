#include "arm/platform.hpp"
#include <iostream>
#include <stdexcept>
namespace {
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
struct Test:sc_module {
    vzlab::arm::Platform platform;
    bool done{};
    SC_HAS_PROCESS(Test);
    Test(sc_module_name n,const char* model):sc_module(n),platform("rtl",-1,model){SC_THREAD(run);}
    int tx(bool read,uint64_t address,uint32_t& value,unsigned size=4,unsigned char* be=nullptr,unsigned be_len=0,unsigned streaming=UINT32_MAX){
        tlm::tlm_generic_payload p;sc_time delay=SC_ZERO_TIME;
        p.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);p.set_address(address);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&value));p.set_data_length(size);p.set_streaming_width(streaming==UINT32_MAX?size:streaming);
        p.set_byte_enable_ptr(be);p.set_byte_enable_length(be_len);platform.router.transport(p,delay);return p.get_response_status();
    }
    void run(){
        platform.endpoint_reset=true;platform.fabric_reset[0]=false;wait(20,SC_NS);platform.fabric_reset[0]=true;wait(10,SC_NS);
        uint32_t v=0;check(tx(true,0x43c00000,v)==1 && v==0x565a4c32,"ASSERT RTL ID");
        v=0x11223344;check(tx(false,0x43c00008,v)==1,"ASSERT full write");
        v=0xaa;check(tx(false,0x43c00009,v,1)==1,"ASSERT byte lane write");
        v=0;check(tx(true,0x43c00008,v)==1 && v==0x1122aa44,"ASSERT byte strobe placement");
        v=0;check(tx(true,0x43c00009,v,1)==1 && v==0xaa,"ASSERT byte read placement");
        v=0xbeef;check(tx(false,0x43c0000a,v,2)==1,"ASSERT halfword write");
        v=0;check(tx(true,0x43c00008,v)==1 && v==0xbeefaa44,"ASSERT halfword placement");
        unsigned char lanes[4]{0xff,0,0xff,0};v=0x01234567;
        check(tx(false,0x43c00008,v,4,lanes,4)==1,"ASSERT TLM byte enables");
        v=0;check(tx(true,0x43c00008,v)==1 && v==0xbe23aa67,"ASSERT TLM strobes");
        for(const auto a:{0x43bffffcULL,0x43c01000ULL,0x43c00080ULL}){v=0xdeadbeef;check(tx(false,a,v)<0,"ASSERT unmapped write error");check(tx(true,a,v)<0,"ASSERT unmapped read error");}
        for(unsigned size:{0u,3u,8u}){v=0;check(tx(false,0x43c00008,v,size)<0,"ASSERT unsupported size error");}
        v=0;check(tx(false,0x43c00009,v,2)<0,"ASSERT unaligned halfword error");
        check(tx(false,0x43c0000a,v,4)<0,"ASSERT unaligned word error");
        check(tx(false,0x43c00008,v,4,nullptr,0,2)<0,"ASSERT unsupported streaming error");
        unsigned char invalid=0x7f;
        check(tx(false,0x43c00008,v,4,&invalid,1)==tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,"ASSERT invalid enable value error");
        check(tx(false,0x43c00008,v,4,&invalid,0)==tlm::TLM_BYTE_ENABLE_ERROR_RESPONSE,"ASSERT zero enable length error");
        check(tx(false,0x43c00000,v)<0,"ASSERT RO write error");
        check(tx(true,0x43c00008,v)==1 && v==0xbe23aa67,"ASSERT errors preserve unrelated state");
        platform.fabric_reset[0]=false;wait(20,SC_NS);platform.fabric_reset[0]=true;wait(10,SC_NS);
        check(tx(true,0x43c00008,v)==1 && v==0,"ASSERT reset register value");done=true;sc_pause();
    }
};
}
int sc_main(int argc,char**argv){try{sc_set_time_resolution(1,SC_PS);if(argc!=2)return 2;Test t("test",argv[1]);sc_start(10000,SC_NS);check(t.done,"ASSERT access recovery deadline");std::cout<<"PASS exact bridge, production decode and real RTL narrow accesses/errors\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
