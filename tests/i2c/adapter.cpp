#include "arm/platform.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <iostream>
#include <thread>
#include <chrono>
using namespace sc_core;
static void check(bool v,const char*s){if(!v)throw std::runtime_error(s);}
struct Test:sc_module {
 sc_clock clk{"fclk",sc_time(10,SC_NS)};sc_signal<bool> reset;
 vzlab::i2c::Engine engine;vzlab::arm::Router router{"router"};
 tlm_utils::simple_initiator_socket<Test> mmio{"mmio"};tlm_utils::simple_target_socket<Test> unused{"unused"};
 vzlab::DriverHandle clock_fault,data_fault;std::string which;bool done{},pause_requested{},pause_verified{};unsigned commands{};
 SC_HAS_PROCESS(Test);
 Test(sc_module_name n,const char*model,const char*plugin,const char*c):sc_module(n),engine("i2c",model,plugin),which(c){
  engine.clk(clk);engine.reset_n(reset);mmio.bind(router.target);router.i2c_enabled=true;router.i2c_base=I2C_BASE;router.i2c_span=I2C_SPAN;
  router.i2c_initiator.bind(engine.bridge.tgt_socket);router.initiator.bind(unused);unused.register_b_transport(this,&Test::unexpected);
  clock_fault=engine.scl.bind(99,vzlab::DriveMode::push_pull,vzlab::Logic::released());data_fault=engine.sda.bind(99,vzlab::DriveMode::push_pull,vzlab::Logic::released());SC_THREAD(run);
 }
 void unexpected(tlm::tlm_generic_payload&,sc_time&){throw std::runtime_error("ASSERT I2C transaction misrouted");}
 int tx(bool read,uint32_t reg,uint32_t& v,unsigned char*be=nullptr){tlm::tlm_generic_payload p;sc_time d=SC_ZERO_TIME;p.set_address(I2C_BASE+reg);p.set_command(read?tlm::TLM_READ_COMMAND:tlm::TLM_WRITE_COMMAND);p.set_data_ptr(reinterpret_cast<unsigned char*>(&v));p.set_data_length(4);p.set_streaming_width(4);p.set_byte_enable_ptr(be);p.set_byte_enable_length(be?4:0);mmio->b_transport(p,d);return p.get_response_status();}
 void put(unsigned reg,unsigned v){check(tx(false,reg,v)==1,"ASSERT I2C MMIO write");}
 unsigned get(unsigned reg){uint32_t v=0;check(tx(true,reg,v)==1,"ASSERT I2C MMIO read");return v;}
 unsigned wait_done(unsigned error=0){unsigned polls=0,s;do{s=get(I2C_STATUS);check(++polls<40000,"ASSERT bounded I2C terminal deadline");}while(s&I2C_BUSY);
  check((s&15)==(error?I2C_FAILED:I2C_DONE),"ASSERT I2C terminal outcome");check(get(I2C_ERROR)==error,"ASSERT I2C terminal error");++commands;return get(I2C_RX);}
 unsigned cmd(unsigned c,unsigned error=0){auto before=get(I2C_COUNT);put(I2C_COMMAND,c);auto value=wait_done(error);
  if(c>=I2C_WRITE&&c<=I2C_READ_NACK)check(get(I2C_COUNT)==before+unsigned(!error),"ASSERT exact completed byte count");
  if(c==I2C_STOP)check(get(I2C_STATUS)==I2C_DONE&&engine.scl.binary()==1&&engine.sda.binary()==1,"ASSERT STOP releases resolved bus and clears ACTIVE");return value;}
 void send(unsigned v,unsigned error=0){put(I2C_TX,v);cmd(I2C_WRITE,error);}
 void select(unsigned reg){cmd(I2C_START);send(0xa4);send(reg);}
 unsigned read(unsigned reg){select(reg);cmd(I2C_START);send(0xa5);auto v=cmd(I2C_READ_NACK);cmd(I2C_STOP);return v;}
 unsigned char expected[32]{};
 void verify(){for(unsigned i=0;i<32;++i)check(read(i)==expected[i],"ASSERT I2C complete register data and guards");}
 void run(){
  reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);
  check(get(I2C_ID)==I2C_ID_VALUE&&get(I2C_STATUS)==0&&get(I2C_DIVIDER)==4,"ASSERT I2C reset values");check(engine.scl.binary()==1&&engine.sda.binary()==1,"ASSERT released I2C pull-ups");
  for(unsigned i=0;i<32;++i)expected[i]=i<16?(i*17+3)&255:0;expected[0]=0xa7;expected[1]=1;
  if(which=="data"||which=="edge"||which=="high"||which=="stretch"||which=="premature"){
   verify();for(unsigned round=0;round<3;++round){select(16);for(unsigned i=16;i<32;++i){expected[i]=(round*71+i*13)&255;send(expected[i]);}cmd(I2C_STOP);verify();}
   select(16);cmd(I2C_START);send(0xa5);for(unsigned i=16;i<32;++i)check(cmd(i==31?I2C_READ_NACK:I2C_READ_ACK)==expected[i],"ASSERT I2C ACK continuation and final NACK");cmd(I2C_STOP);
   check(engine.stretch_waits>0,"ASSERT real device stretches resolved SCL");check(engine.starts>0&&engine.stops>0,"ASSERT actual START STOP edges");
  }else if(which=="nack"){
   cmd(I2C_START);send(0xa2,I2C_ERR_NACK);put(I2C_COMMAND,I2C_ACK);check(get(I2C_STATUS)==0,"ASSERT address NACK clear");
   select(0);send(9,I2C_ERR_NACK);put(I2C_COMMAND,I2C_ACK);
   cmd(I2C_START);send(0xa4);send(32,I2C_ERR_NACK);put(I2C_COMMAND,I2C_ACK);verify();
  }else if(which=="stuck"||which=="unknown"){
   for(bool clock:{false,true}){
    auto& net=clock?engine.scl:engine.sda;auto h=clock?clock_fault:data_fault;
    net.drive(h,99,which=="unknown"?vzlab::Logic::unknown():vzlab::Logic::known(0));wait(10,SC_NS);
    cmd(I2C_START,which=="unknown"?I2C_ERR_BUS:I2C_ERR_TIMEOUT);
    check(!engine.values.scl_oe&&!engine.values.sda_oe,"ASSERT failure releases master contributions");
    net.drive(h,99,vzlab::Logic::released());put(I2C_COMMAND,I2C_RESET);verify();
   }
  }else if(which=="contention"){
   for(bool clock:{false,true}){cmd(I2C_START);auto& net=clock?engine.scl:engine.sda;auto h=clock?clock_fault:data_fault;
    net.drive(h,99,vzlab::Logic::known(1));wait(10,SC_NS);send(0xa4,I2C_ERR_BUS);
    check(!engine.values.scl_oe&&!engine.values.sda_oe,"ASSERT contention releases master");
    net.drive(h,99,vzlab::Logic::released());put(I2C_COMMAND,I2C_RESET);verify();}
  }else if(which=="cancel"||which=="reset"){
   for(unsigned delay:{0u,70u,500u,1000u}){
    select(16);cmd(I2C_START);send(0xa5);put(I2C_DIVIDER,16);put(I2C_TX,0);put(I2C_COMMAND,I2C_READ_ACK);wait(delay,SC_NS);
    if(which=="cancel"){put(I2C_COMMAND,I2C_CANCEL);check(get(I2C_STATUS)==I2C_CANCELLED,"ASSERT active cancellation terminal");}
    else{reset=false;wait(20,SC_NS);reset=true;wait(20,SC_NS);check(get(I2C_STATUS)==0,"ASSERT reset cancels byte");}
    wait(600,SC_NS);check(engine.scl.binary()==1&&engine.sda.binary()==1&&engine.devices.timer_count()==0,"ASSERT reset/cancel releases drivers and invalidates stretch timer");put(I2C_COMMAND,I2C_RESET);verify();
   }
  }else if(which=="stretch-cancel"||which=="pause"){
   cmd(I2C_START);put(I2C_TX,0xa4);put(I2C_COMMAND,I2C_WRITE);
   for(unsigned n=0;!engine.devices.timer_count();++n){check(n<500,"ASSERT finite real stretch admission");wait(10,SC_NS);}
   check(engine.values.status&I2C_BUSY,"ASSERT stretch belongs to active byte");
   if(which=="pause") {pause_requested=true;sc_pause();wait(10,SC_NS);wait_done();cmd(I2C_STOP);check(pause_verified,"ASSERT actual paused timer observation");}
   else {put(I2C_COMMAND,I2C_CANCEL);wait(700,SC_NS);check(get(I2C_STATUS)==I2C_CANCELLED&&engine.devices.timer_count()==0&&engine.scl.binary()==1&&engine.sda.binary()==1,"ASSERT cancelled stretch cannot publish stale work");}
   put(I2C_COMMAND,I2C_RESET);verify();
  }else if(which=="incomplete"){
   select(16);send(0x63);expected[16]=0x63;put(I2C_TX,0xa5);put(I2C_COMMAND,I2C_WRITE);wait(50,SC_NS);put(I2C_COMMAND,I2C_CANCEL);put(I2C_COMMAND,I2C_RESET);verify();
  }else if(which=="bounds"){
   select(16);for(unsigned i=16;i<32;++i){expected[i]=i+77;send(expected[i]);}send(0xee,I2C_ERR_NACK);put(I2C_COMMAND,I2C_RESET);verify();
   select(31);cmd(I2C_START);send(0xa5);check(cmd(I2C_READ_ACK)==expected[31],"ASSERT last valid register");check(cmd(I2C_READ_NACK)==255,"ASSERT register bank does not wrap");cmd(I2C_STOP);
  }else if(which=="access"){
   uint32_t v=0;for(unsigned r:{1u,36u,4092u})check(tx(true,r,v)<0,"ASSERT invalid I2C register");
   for(auto p:{std::pair{I2C_DIVIDER,1u},std::pair{I2C_TIMEOUT,15u},std::pair{I2C_TX,256u},std::pair{I2C_COMMAND,I2C_WRITE}}){v=p.second;check(tx(false,p.first,v)<0,"ASSERT invalid I2C access");}put(I2C_COMMAND,I2C_RESET);verify();
  }else throw std::runtime_error("unknown case");
  done=true;sc_pause();
 }
};
int sc_main(int argc,char**argv){try{
 sc_set_time_resolution(1,SC_PS);if(argc!=4)return 2;Test t("test",argv[1],argv[2],argv[3]);sc_start(SC_ZERO_TIME);while(sc_pending_activity_at_current_time())sc_start(SC_ZERO_TIME);t.engine.cold_start();
 for(unsigned n=0;n<100000&&!t.done;++n){sc_start(100,SC_NS);while(sc_pending_activity_at_current_time())sc_start(SC_ZERO_TIME);t.engine.devices.drain_due();
  if(t.pause_requested&&!t.pause_verified){auto when=sc_time_stamp();auto timers=t.engine.devices.timer_count();auto c=t.engine.scl.read(),d=t.engine.sda.read();
   std::this_thread::sleep_for(std::chrono::milliseconds(10));check(sc_time_stamp()==when&&timers==1&&t.engine.devices.timer_count()==timers&&t.engine.scl.read()==c&&t.engine.sda.read()==d,"ASSERT pause preserves simulation timer and committed drives");t.pause_verified=true;}}

 check(t.done,"ASSERT bounded I2C adapter completion");std::cout<<"PASS I2C "<<argv[3]<<" commands="<<t.commands<<" stretch="<<t.engine.stretch_waits<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
