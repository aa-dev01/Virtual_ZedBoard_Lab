#include "spi/engine.hpp"
#include <dlfcn.h>
#include <iostream>
#include "trace/bounded_log.hpp"
namespace vzlab::spi {
Engine::Engine(sc_core::sc_module_name name,const std::filesystem::path& model,const std::filesystem::path& device,std::ofstream* log,unsigned mode,unsigned seed):sc_module(name),
 devices("devices",plugin::Host::Graph{{&sclk,&reset,&cs,&mosi,&miso},[this]{return faulted_;},[this](std::string d){faulted_=true;diagnostic_=std::move(d);},[this]{return diagnostic_;}},4096),log_(log){
 library_=dlopen(model.c_str(),RTLD_NOW|RTLD_LOCAL);if(!library_){const char* err=dlerror();throw Error(err?err:"dlopen failed");}
 auto entry=reinterpret_cast<const vzlab_spi_api*(*)()>(dlsym(library_,"vzlab_spi_model_entry_v1"));
 if(!entry || !(api_=entry()) || api_->version!=1 || api_->bytes!=sizeof(*api_) || !api_->create || !api_->destroy || !api_->eval)throw Error("incompatible private SPI model");
 model_={api_->create(mode,seed),ModelDeleter{api_->destroy}};if(!model_)throw Error("SPI create failed");
 bridge.clk(clk);bridge.resetn(reset_n);pins.bind(bridge);
 clock_driver_=sclk.bind(3,DriveMode::push_pull,Logic::known(0));reset_driver_=reset.bind(3,DriveMode::push_pull,Logic::known(0));
 cs_driver_=cs.bind(3,DriveMode::push_pull,Logic::known(1));mosi_driver_=mosi.bind(3,DriveMode::push_pull,Logic::known(0));
 devices.add(device,"",{{"reset_n",NetId::reset_n,VZLAB_READ|VZLAB_SUBSCRIBE},
  {"cs_n",static_cast<NetId>(2),VZLAB_READ|VZLAB_SUBSCRIBE},{"sclk",static_cast<NetId>(0),VZLAB_READ|VZLAB_SUBSCRIBE},
  {"mosi",static_cast<NetId>(3),VZLAB_READ|VZLAB_SUBSCRIBE},{"miso",static_cast<NetId>(4),VZLAB_DRIVE}});
 vzlab_spi_pins cold{};cold.reset_n=1;char error[256];error[0]='\0';if(api_->eval(model_.get(),0,&cold,&values,error,sizeof(error)))throw Error(error);
 SC_METHOD(evaluate);sensitive<<clk<<reset_n<<pins.awvalid<<pins.awaddr<<pins.wvalid<<pins.wdata<<pins.wstrb<<pins.bready<<pins.arvalid<<pins.araddr<<pins.rready<<miso.changed_event();
}
Engine::~Engine(){devices.shutdown();}
void Engine::evaluate(){
 if(faulted_)throw Error(diagnostic_);
 const auto input=miso.read();const bool edge=clk.read()&&!previous_clk_;const auto old=values;
 vzlab_spi_pins in{pins.awaddr.read().to_uint(),pins.wdata.read().to_uint(),pins.wstrb.read().to_uint(),pins.araddr.read().to_uint(),
 uint8_t(clk.read()),uint8_t(reset_n.read()),uint8_t(pins.awvalid.read()),uint8_t(pins.wvalid.read()),uint8_t(pins.bready.read()),uint8_t(pins.arvalid.read()),uint8_t(pins.rready.read()),uint8_t(input.bits),uint8_t(!input.x&&!input.z)};
 char error[256];error[0]='\0';if(api_->eval(model_.get(),now_ps(),&in,&values,error,sizeof(error)))throw Error(error);
 // Independent protocol monitor: these checks diagnose, never repair RTL output.
 if(!reset_n.read()){rises_=falls_=0;}
 else if(edge){
  if(!(old.status&1) && (values.status&1))rises_=falls_=0;
  if(!old.sclk&&values.sclk)++rises_;
  if(old.sclk&&!values.sclk)++falls_;
  if(values.sample && !(!old.sclk&&values.sclk))throw Error("ASSERT SPI samples only on rising SCLK");
  if(!(old.status&2)&&(values.status&2) && (values.sclk || rises_!=8 || falls_!=8))throw Error("ASSERT SPI completion after eighth falling edge");
  if(values.error==2 && old.error!=2){std::cerr<<"SPI binary sample received "<<input.str()<<" at "<<now_ps()<<" ps; error2\n";trace::bounded_log(log_,[&](auto& row){row<<"SPI_UNKNOWN ps="<<now_ps()<<" resolved="<<input.str()<<" contention="<<miso.contention()<<'\n';});}
 }
 previous_clk_=clk.read();
 pins.awready=bool(values.awready);pins.wready=bool(values.wready);pins.bvalid=bool(values.bvalid);pins.bresp=values.bresp;
 pins.arready=bool(values.arready);pins.rvalid=bool(values.rvalid);pins.rresp=values.rresp;pins.rdata=values.rdata;
 reset.drive(reset_driver_,3,Logic::known(reset_n.read()));cs.drive(cs_driver_,3,Logic::known(values.cs_n));
 sclk.drive(clock_driver_,3,Logic::known(values.sclk));mosi.drive(mosi_driver_,3,Logic::known(values.mosi));
 if(old.cs_n!=values.cs_n||old.sclk!=values.sclk||old.status!=values.status){
  if(trace::bounded_log(log_,[&](auto& row){
   row<<"SPI ps="<<now_ps()<<" cs="<<unsigned(values.cs_n)<<" sclk="<<unsigned(values.sclk)<<" mosi="<<unsigned(values.mosi)<<" miso="<<input.str()<<" status="<<values.status<<" count="<<values.count<<" rx="<<values.rdata<<'\n';
  }))++records_;
 }
}
}
