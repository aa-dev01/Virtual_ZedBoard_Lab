// R1: real production Router/Engine/compiled RTL and resolved X/Z, no eval stub.
#include "arm/platform.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
using namespace sc_core;
namespace {
constexpr uint64_t limit=1048576;
constexpr const char* marker="TRACE_TRUNCATED byte_limit=1048576\n";
void check(bool value,const char* what){if(!value)throw std::runtime_error(what);}
struct Test:sc_module {
    std::filesystem::path path;
    std::ofstream log;
    sc_clock clock{"fclk",sc_time(10,SC_NS)};
    sc_signal<bool> reset;
    vzlab::spi::Engine engine;
    vzlab::arm::Router router{"router"};
    tlm_utils::simple_initiator_socket<Test> mmio{"mmio"};
    tlm_utils::simple_target_socket<Test> unused{"unused"};
    vzlab::DriverHandle injection;
    uint32_t failures{},recoveries{};bool parked{},done{};
    uint64_t before_burst{},after_burst{},filled{};
    SC_HAS_PROCESS(Test);
    Test(sc_module_name name,const char* model,const char* plugin,const char* file)
        :sc_module(name),path(file),log(path),engine("spi",model,plugin,&log){
        check(bool(log),"ASSERT capture evidence file opens");
        engine.clk(clock);engine.reset_n(reset);mmio.bind(router.target);
        router.log=&log;router.spi_enabled=true;router.spi_base=SPI_BASE;router.spi_span=SPI_SPAN;
        router.spi_initiator.bind(engine.bridge.tgt_socket);router.initiator.bind(unused);
        unused.register_b_transport(this,&Test::unexpected);
        injection=engine.miso.bind(99,vzlab::DriveMode::push_pull,vzlab::Logic::released());
        SC_THREAD(run);
    }
    void unexpected(tlm::tlm_generic_payload&,sc_time&){throw std::runtime_error("ASSERT SPI capture access routed incorrectly");}
    uint32_t access(bool read,uint32_t reg,uint32_t value=0){
        tlm::tlm_generic_payload p;sc_time delay=SC_ZERO_TIME;
        p.set_address(SPI_BASE+reg);p.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&value));p.set_data_length(4);p.set_streaming_width(4);
        mmio->b_transport(p,delay);check(p.get_response_status()==tlm::TLM_OK_RESPONSE,"ASSERT capture MMIO completion");return value;
    }
    void put(uint32_t reg,uint32_t value){access(false,reg,value);}
    uint32_t get(uint32_t reg){return access(true,reg);}
    void fail_sample(bool unknown){
        engine.miso.drive(injection,99,unknown?vzlab::Logic::unknown():vzlab::Logic::released());
        wait(10,SC_NS);
        check(unknown?engine.miso.read().x==1:engine.miso.read().z==1,"ASSERT real resolved MISO X/Z");
        put(SPI_COMMAND,SPI_SELECT);put(SPI_TX,0);put(SPI_COMMAND,SPI_START);
        unsigned polls=0;while(get(SPI_STATUS)&SPI_BUSY)check(++polls<100,"ASSERT failed sample completes promptly");
        check(get(SPI_STATUS)==SPI_FAILED && get(SPI_ERROR)==SPI_ERR_MISO,"ASSERT controller error survives capture saturation");
        check(get(SPI_COUNT)==recoveries,"ASSERT failed samples never complete a byte");++failures;
        put(SPI_COMMAND,SPI_ACK);
        check(get(SPI_STATUS)==0 && get(SPI_ERROR)==0,"ASSERT error clear/retry survives saturation");
    }
    void recover(){
        engine.miso.drive(injection,99,vzlab::Logic::known(1));wait(10,SC_NS);
        put(SPI_COMMAND,SPI_SELECT);put(SPI_TX,0xa5);put(SPI_COMMAND,SPI_START);
        unsigned polls=0;while(get(SPI_STATUS)&SPI_BUSY)check(++polls<100,"ASSERT recovery completes promptly");
        check(get(SPI_STATUS)==(SPI_SELECTED|SPI_DONE) && get(SPI_RX)==255,"ASSERT real RTL recovery readback");
        ++recoveries;check(get(SPI_COUNT)==recoveries,"ASSERT exactly one recovery completion");
        put(SPI_COMMAND,SPI_DESELECT);put(SPI_COMMAND,SPI_ACK);
        engine.miso.drive(injection,99,vzlab::Logic::released());wait(10,SC_NS);
    }
    std::string contents(){log.flush();std::ifstream f(path);return {std::istreambuf_iterator<char>(f),{}};}
    void run(){
        reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);
        // Initial useful diagnostics use the real C11 device plus an X driver.
        put(SPI_COMMAND,SPI_SELECT);engine.miso.drive(injection,99,vzlab::Logic::unknown());wait(10,SC_NS);
        put(SPI_TX,0);put(SPI_COMMAND,SPI_START);while(get(SPI_STATUS)&SPI_BUSY){}
        check(get(SPI_ERROR)==SPI_ERR_MISO,"ASSERT useful below-quota controller error");
        put(SPI_COMMAND,SPI_ACK);engine.miso.drive(injection,99,vzlab::Logic::released());
        auto early=contents();check(early.size()<limit && early.find("SPI_UNKNOWN ps=")!=std::string::npos && early.find("resolved=X")!=std::string::npos && early.find("BUS ps=")!=std::string::npos && early.find("SPI ps=")!=std::string::npos,"ASSERT useful diagnostics below capture quota");
        // Retire the external driver through the public host. A real released
        // Net can now alternate Z/X and known1; RTL/bridge stay unchanged.
        engine.devices.stop(0);wait(10,SC_NS);
        for(unsigned n=0;n<4096;++n){
            fail_sample(n%2==0);
            if(n%64==0)recover();
            if(n==2047){
                before_burst=std::filesystem::file_size(path);
                check(before_burst>=limit-256,"ASSERT repeated failures actually cross capture quota");
                parked=true;sc_pause();wait(clock.posedge_event());
            }
        }
        after_burst=std::filesystem::file_size(path);
        recover();filled=std::filesystem::file_size(path);
        auto data=contents();size_t notices=0,at=0;while((at=data.find(marker,at))!=std::string::npos){++notices;at+=std::char_traits<char>::length(marker);}
        std::ofstream result(path.string()+".json");
        result<<"{\"failures\":"<<failures<<",\"recoveries\":"<<recoveries<<",\"before_burst\":"<<before_burst<<",\"after_burst\":"<<after_burst<<",\"final_bytes\":"<<filled<<",\"notices\":"<<notices<<",\"paused_and_resumed\":"<<(parked?"true":"false")<<"}\n";result.close();
        check(filled<=limit,"ASSERT SPI error diagnostics obey capture byte quota");
        check(notices==1 && data.ends_with(marker),"ASSERT exactly one terminal capture truncation notice");
        check(before_burst==after_burst && after_burst==filled,"ASSERT no capture growth after truncation or recovery");
        done=true;sc_pause();
    }
};
}
int sc_main(int argc,char**argv){try{
    if(argc!=4)return 2;sc_set_time_resolution(1,SC_PS);Test t("test",argv[1],argv[2],argv[3]);
    sc_start(SC_ZERO_TIME);while(sc_pending_activity_at_current_time())sc_start(SC_ZERO_TIME);t.engine.cold_start();
    sc_start(100,SC_MS);check(t.parked&&!t.done,"ASSERT capture stress reaches pause boundary");
    const auto held=sc_time_stamp();std::this_thread::sleep_for(std::chrono::milliseconds(2));check(sc_time_stamp()==held,"ASSERT pause preserves physical time");
    sc_start(100,SC_MS);check(t.done,"ASSERT bounded capture stress completion");
    std::cout<<"PASS production capture quota, X/Z recovery and pause/resume failures="<<t.failures<<" recoveries="<<t.recoveries<<" bytes="<<t.filled<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
