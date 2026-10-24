#include "arm/platform.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <iostream>
using namespace sc_core;
static void check(bool v,const char*s){if(!v)throw std::runtime_error(s);}
struct Test:sc_module{
 sc_clock clk{"fclk",sc_time(10,SC_NS)};sc_signal<bool> reset;
 vzlab::spi::Engine engine;vzlab::arm::Router router{"router"};
 tlm_utils::simple_initiator_socket<Test> mmio{"mmio"};tlm_utils::simple_target_socket<Test> unused{"unused"};
 vzlab::DriverHandle other;std::string which;bool done{};unsigned bytes{};
 SC_HAS_PROCESS(Test);
 Test(sc_module_name n,const char* model,const char* plugin,const char*c):sc_module(n),engine("spi",model,plugin),which(c){
  engine.clk(clk);engine.reset_n(reset);mmio.bind(router.target);router.spi_enabled=true;router.spi_base=SPI_BASE;router.spi_span=SPI_SPAN;router.spi_initiator.bind(engine.bridge.tgt_socket);router.initiator.bind(unused);unused.register_b_transport(this,&Test::unexpected);
  other=engine.miso.bind(99,vzlab::DriveMode::push_pull,vzlab::Logic::released());SC_THREAD(run);
 }
 void unexpected(tlm::tlm_generic_payload&,sc_time&){throw std::runtime_error("ASSERT SPI transaction misrouted");}
 int tx(bool read,uint32_t reg,uint32_t&value,unsigned char*be=nullptr){tlm::tlm_generic_payload p;sc_time d=SC_ZERO_TIME;
  p.set_address(SPI_BASE+reg);p.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);p.set_data_ptr(reinterpret_cast<unsigned char*>(&value));p.set_data_length(4);p.set_streaming_width(4);p.set_byte_enable_ptr(be);p.set_byte_enable_length(be?4:0);mmio->b_transport(p,d);return p.get_response_status();}
 void put(uint32_t r,uint32_t v){check(tx(false,r,v)==1,"ASSERT SPI MMIO write");}
 uint32_t get(uint32_t r){uint32_t v=0;check(tx(true,r,v)==1,"ASSERT SPI MMIO read");return v;}
 unsigned byte(unsigned v){put(SPI_TX,v);put(SPI_COMMAND,SPI_START);while(get(SPI_STATUS)&SPI_BUSY){}check((get(SPI_STATUS)&15)==SPI_DONE,"ASSERT SPI successful byte");++bytes;return get(SPI_RX);}
 void begin(unsigned op,unsigned addr,unsigned n){put(SPI_COMMAND,SPI_SELECT);byte(op);byte(addr);byte(n);}
 void end(){put(SPI_COMMAND,SPI_DESELECT);wait(20,SC_NS);check(engine.miso.read().z==1,"ASSERT deselected MISO release");}
 unsigned char expected[256]{};
 void verify(){for(unsigned a=0;a<256;a+=16){begin(3,a,16);for(unsigned i=0;i<16;++i)check(byte(0)==expected[a+i],"ASSERT SPI complete EEPROM data and guards");end();}}
 void active(){put(SPI_DIVIDER,20);put(SPI_COMMAND,SPI_SELECT);put(SPI_TX,0xa5);put(SPI_COMMAND,SPI_START);check(get(SPI_STATUS)&SPI_BUSY,"ASSERT active SPI byte");}
 void run(){
  reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);
  check(get(SPI_ID)==SPI_ID_VALUE&&get(SPI_STATUS)==0&&get(SPI_DIVIDER)==2,"ASSERT SPI reset values");
  check(engine.miso.read().z==1,"ASSERT initial MISO release");
  for(unsigned i=0;i<256;++i)expected[i]=(i*29+7)&255;
  if(which=="data"||which=="edge"||which=="premature"||which=="corrupt"){
   verify();for(unsigned a:{0u,17u,128u,240u}){begin(2,a,16);for(unsigned i=0;i<16;++i){expected[a+i]=(a*3+i*71)&255;byte(expected[a+i]);}end();verify();}
   begin(2,9,4);byte(0x99);end();verify(); // incomplete frame discarded
   begin(2,250,16);for(unsigned i=0;i<16;++i)byte(0);end();verify(); // crossing discarded
   begin(2,9,1);byte(0x99);byte(0xff);end();verify(); // extra payload discarded
   for(unsigned length:{0u,17u}){begin(2,3,length);for(unsigned i=0;i<17;++i)byte(0x99);end();verify();}
   begin(0x71,7,1);check(byte(0)==0,"ASSERT unsupported EEPROM command returns zero");end();verify();
   put(SPI_DIVIDER,1);verify(); // highest supported clock, deferred feedback still settles
   put(SPI_DIVIDER,65535);check(get(SPI_DIVIDER)==65535,"ASSERT maximum divider readback");
   put(SPI_COMMAND,SPI_RESET);verify(); // memory survives device/controller reset
  }else if(which=="framing"){
   for(auto action:{0u,1u,2u})for(unsigned samples:{7u,8u}){
    put(SPI_COMMAND,SPI_RESET);begin(2,11,1);put(SPI_DIVIDER,8);const unsigned payload=0x33+action*17+samples*3;put(SPI_TX,payload);put(SPI_COMMAND,SPI_START);
    unsigned rises=0;while(rises<samples){wait(engine.sclk.changed_event());if(engine.sclk.binary())++rises;}
    if(action==2){reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);}
    else{put(SPI_COMMAND,action==0?SPI_CANCEL:SPI_RESET);if(samples==8)expected[11]=payload;}
    wait(30,SC_NS);check(engine.cs.binary()==1&&engine.sclk.binary()==0,"ASSERT frame abort pin boundary");
    if(action==0)check(get(SPI_STATUS)==SPI_CANCELLED&&get(SPI_COUNT)==3,"ASSERT cancelled final byte is not counted");
    else check(get(SPI_STATUS)==0&&get(SPI_COUNT)==0,"ASSERT reset terminal accounting");
    put(SPI_COMMAND,SPI_RESET);verify();
   }
  }else if(which=="cancel"||which=="reset"){
   for(unsigned delay:{0u,100u,300u,900u,3100u}){
    active();wait(delay,SC_NS);
    if(which=="cancel"){put(SPI_COMMAND,SPI_CANCEL);check(get(SPI_STATUS)==SPI_CANCELLED,"ASSERT cancellation terminal");}
    else{reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);check(get(SPI_STATUS)==0,"ASSERT reset cancels active byte");}
    wait(100,SC_NS);check(engine.cs.binary()==1&&engine.sclk.binary()==0&&engine.miso.read().z==1,"ASSERT abort releases frame and pins");put(SPI_COMMAND,SPI_RESET);
   }verify();
  }else if(which=="contention"||which=="unknown"||which=="release"){
   put(SPI_COMMAND,SPI_SELECT);wait(10,SC_NS);
   if(which=="contention")engine.miso.drive(other,99,vzlab::Logic::known(1));else if(which=="release")engine.devices.stop(0);else engine.miso.drive(other,99,vzlab::Logic::unknown());
   wait(10,SC_NS);check(which=="release"?engine.miso.read().z==1:engine.miso.read().x==1,"ASSERT central resolver unknown/release");
   put(SPI_TX,0);put(SPI_COMMAND,SPI_START);while(get(SPI_STATUS)&SPI_BUSY){}
   check(get(SPI_STATUS)==SPI_FAILED&&get(SPI_ERROR)==SPI_ERR_MISO,"ASSERT active unknown MISO fails sample");
   if(which=="contention")check(!engine.miso.diagnostics().empty(),"ASSERT central contention diagnostic");
   engine.miso.drive(other,99,vzlab::Logic::released());put(SPI_COMMAND,SPI_ACK);if(which!="release")verify();
  }else if(which=="access"){
   uint32_t v=0;for(unsigned r:{1u,32u,4092u})check(tx(true,r,v)<0,"ASSERT invalid SPI address");
   for(auto r:{std::pair{SPI_DIVIDER,0u},std::pair{SPI_DIVIDER,65536u},std::pair{SPI_TX,256u},std::pair{SPI_COMMAND,SPI_START}}){v=r.second;check(tx(false,r.first,v)<0,"ASSERT invalid SPI command/value");}
   unsigned char be[4]{255,0,0,0};v=1;check(tx(false,SPI_TX,v,be)<0,"ASSERT partial write rejected");verify();
  }else throw std::runtime_error("unknown case");
  done=true;sc_pause();
 }
};
int sc_main(int argc,char**argv){try{
 sc_set_time_resolution(1,SC_PS);if(argc!=4)return 2;Test t("test",argv[1],argv[2],argv[3]);
 sc_start(SC_ZERO_TIME);while(sc_pending_activity_at_current_time())sc_start(SC_ZERO_TIME);t.engine.cold_start();
 sc_start(100,SC_MS);check(t.done,"ASSERT bounded SPI completion/recovery");std::cout<<"PASS SPI "<<argv[3]<<" bytes="<<t.bytes<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
