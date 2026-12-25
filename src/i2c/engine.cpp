#include "i2c/engine.hpp"
#include "trace/bounded_log.hpp"
#include <dlfcn.h>
#include <iostream>
namespace vzlab::i2c {
Engine::Engine(sc_module_name name,const std::filesystem::path& model,const std::filesystem::path& device,std::ofstream* log,unsigned mode,unsigned seed):sc_module(name),
 devices("devices",plugin::Host::Graph{{&scl,&reset,&sda},[this]{return faulted_;},[this](std::string d){faulted_=true;diagnostic_=std::move(d);},[this]{return diagnostic_;}},4096),log_(log){
 library_=dlopen(model.c_str(),RTLD_NOW|RTLD_LOCAL);if(!library_){const char* err=dlerror();throw Error(err?err:"dlopen failed");}
 auto entry=reinterpret_cast<const vzlab_i2c_api*(*)()>(dlsym(library_,"vzlab_i2c_model_entry_v1"));
 if(!entry || !(api_=entry()) || api_->version!=1 || api_->bytes!=sizeof(*api_) || !api_->create || !api_->destroy || !api_->eval)throw Error("incompatible private I2C model");
 model_={api_->create(mode,seed),ModelDeleter{api_->destroy}};if(!model_)throw Error("I2C create failed");
 bridge.clk(clk);bridge.resetn(reset_n);pins.bind(bridge);
 scl_driver_=scl.bind(3,DriveMode::open_drain,Logic::released());sda_driver_=sda.bind(3,DriveMode::open_drain,Logic::released());reset_driver_=reset.bind(3,DriveMode::push_pull,Logic::known(0));
 devices.add(device,"",{{"reset_n",NetId::reset_n,VZLAB_READ|VZLAB_SUBSCRIBE},
 {"scl",static_cast<NetId>(0),VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE,VZLAB_OPEN_DRAIN},
 {"sda",static_cast<NetId>(2),VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE,VZLAB_OPEN_DRAIN}});
 vzlab_i2c_pins cold{};cold.reset_n=1;char error[256];error[0]='\0';if(api_->eval(model_.get(),0,&cold,&values,error,sizeof(error)))throw Error(error);
 SC_METHOD(evaluate);sensitive<<clk<<reset_n<<pins.awvalid<<pins.awaddr<<pins.wvalid<<pins.wdata<<pins.wstrb<<pins.bready<<pins.arvalid<<pins.araddr<<pins.rready<<scl.changed_event()<<sda.changed_event();
 SC_METHOD(observe);sensitive<<scl.changed_event()<<sda.changed_event();dont_initialize();
}
Engine::~Engine(){devices.shutdown();}
void Engine::observe(){
 const auto c=scl.read(),d=sda.read();
 if(c.x||c.z||d.x||d.z){last_scl_=bool(c.bits);last_sda_=bool(d.bits);return;}
 if(reset_n.read()){
  if(c.bits&&!last_scl_){++rises;++byte_rises_;}
  if(!c.bits&&last_scl_){++falls;++byte_falls_;}
  if(c.bits&&last_scl_&&bool(d.bits)!=last_sda_){if(d.bits)++stops;else ++starts;}
 }
 last_scl_=bool(c.bits);last_sda_=bool(d.bits);
}
void Engine::evaluate(){
 if(faulted_)throw Error(diagnostic_);
 const auto c=scl.read(),d=sda.read();const auto old=values;const bool edge=clk.read()&&!previous_clk_;
 vzlab_i2c_pins in{pins.awaddr.read().to_uint(),pins.wdata.read().to_uint(),pins.wstrb.read().to_uint(),pins.araddr.read().to_uint(),
 uint8_t(clk.read()),uint8_t(reset_n.read()),uint8_t(pins.awvalid.read()),uint8_t(pins.wvalid.read()),uint8_t(pins.bready.read()),uint8_t(pins.arvalid.read()),uint8_t(pins.rready.read()),
 uint8_t(c.bits),uint8_t(d.bits),uint8_t(!c.x&&!c.z),uint8_t(!d.x&&!d.z)};
 char error[256];error[0]='\0';if(api_->eval(model_.get(),now_ps(),&in,&values,error,sizeof(error)))throw Error(error);
 if(values.scl_o||values.sda_o)throw Error("ASSERT I2C open-drain output must be zero");
 if(reset_n.read()&&edge){
  if(!(old.status&I2C_BUSY)&&(values.status&I2C_BUSY))byte_rises_=byte_falls_=0;
  if(values.high_phase&&!c.bits)throw Error("ASSERT I2C high phase waits for resolved SCL");
  if(values.sample&&(!c.bits||c.x||c.z))throw Error("ASSERT I2C sampling only on resolved SCL high");
  if((old.status&I2C_BUSY)&&!(values.status&I2C_BUSY)&&(values.status&I2C_DONE)&&values.operation>=3 && (byte_rises_!=9||byte_falls_!=9))throw Error("ASSERT I2C completion after ninth falling edge");
  if(old.sda_oe!=values.sda_oe && c.bits && values.operation>=3 && (values.status&I2C_BUSY))throw Error("ASSERT I2C SDA stable during data high clocks");
  if(!values.scl_oe&&!c.bits&&(values.status&I2C_BUSY))++stretch_waits;
  if(values.error && old.error!=values.error){std::cerr<<"I2C error="<<values.error<<" at "<<now_ps()<<" ps scl="<<c.str()<<" sda="<<d.str()<<'\n';}
 }
 previous_clk_=clk.read();
 pins.awready=bool(values.awready);pins.wready=bool(values.wready);pins.bvalid=bool(values.bvalid);pins.bresp=values.bresp;
 pins.arready=bool(values.arready);pins.rvalid=bool(values.rvalid);pins.rresp=values.rresp;pins.rdata=values.rdata;
 reset.drive(reset_driver_,3,Logic::known(values.device_reset_n));scl.drive(scl_driver_,3,values.scl_oe?Logic::known(0):Logic::released());sda.drive(sda_driver_,3,values.sda_oe?Logic::known(0):Logic::released());
 if(old.scl_oe!=values.scl_oe||old.sda_oe!=values.sda_oe||old.status!=values.status||old.error!=values.error){
  trace::bounded_log(log_,[&](auto& row){row<<"I2C ps="<<now_ps()<<" scl="<<c.str()<<" sda="<<d.str()<<" scl_oe="<<unsigned(values.scl_oe)<<" sda_oe="<<unsigned(values.sda_oe)<<" op="<<unsigned(values.operation)<<" status="<<values.status<<" count="<<values.count<<" error="<<values.error<<'\n';});
 }
}
}
