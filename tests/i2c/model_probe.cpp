#include "i2c/model_abi.h"
#include <dlfcn.h>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
int main(int argc,char**argv){try{
 if(argc!=6)return 2;void*l=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!l)throw std::runtime_error(dlerror());
 auto api=reinterpret_cast<const vzlab_i2c_api*(*)()>(dlsym(l,"vzlab_i2c_model_entry_v1"))();
 auto m=api->create(std::stoul(argv[2]),std::stoul(argv[3]));if(!m)throw std::runtime_error("create");
 std::ifstream input(argv[4]);std::ofstream output(argv[5]);std::array<uint32_t,15>a{};vzlab_i2c_pins p{};vzlab_i2c_values v{};char error[256]{};uint64_t time=0;
 // Match production cold setup: establish inactive reset, then assert it in row0.
 p.reset_n=1;if(api->eval(m,0,&p,&v,error,sizeof(error)))throw std::runtime_error(error);
 while(input>>std::hex>>a[0]){
  for(unsigned i=1;i<a.size();++i)if(!(input>>std::hex>>a[i]))throw std::runtime_error("truncated input");
  p={a[2],a[4],a[5],a[8],uint8_t(a[0]),uint8_t(a[1]),uint8_t(a[3]),uint8_t(a[6]),uint8_t(a[7]),uint8_t(a[9]),uint8_t(a[10]),0,0,uint8_t(a[13]),uint8_t(a[14])};
  for(unsigned delta=0;;++delta){if(delta==8)throw std::runtime_error("feedback did not settle");p.scl_i=a[11]&&!v.scl_oe;p.sda_i=a[12]&&!v.sda_oe;
   if(api->eval(m,time,&p,&v,error,sizeof(error)))throw std::runtime_error(error);
   if(p.scl_i==bool(a[11]&&!v.scl_oe)&&p.sda_i==bool(a[12]&&!v.sda_oe))break;}
  for(auto n:std::array<uint32_t,19>{v.rdata,v.status,v.count,v.error,v.awready,v.wready,v.bvalid,v.bresp,v.arready,v.rvalid,v.rresp,v.scl_o,v.scl_oe,v.sda_o,v.sda_oe,v.sample,v.high_phase,v.operation,v.device_reset_n})output<<std::hex<<n<<' ';
  output<<'\n';time+=5000;
 }api->destroy(m);return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
