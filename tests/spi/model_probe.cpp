#include "spi/model_abi.h"
#include <dlfcn.h>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
int main(int argc,char**argv){try{
 if(argc!=6)return 2;void*lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib)throw std::runtime_error(dlerror());
 auto entry=reinterpret_cast<const vzlab_spi_api*(*)()>(dlsym(lib,"vzlab_spi_model_entry_v1"));if(!entry)throw std::runtime_error("SPI entry absent");const auto*api=entry();void*m=api->create(std::stoul(argv[2]),std::stoul(argv[3]));if(!m)throw std::runtime_error("create");
 vzlab_spi_pins p{};vzlab_spi_values v{};char error[256]{};p.reset_n=1;api->eval(m,0,&p,&v,error,sizeof(error));
 std::ifstream input(argv[4]);std::ofstream output(argv[5]);std::array<uint32_t,13>a{};uint64_t time=0;
 while(input>>std::hex>>a[0]){
  for(unsigned i=1;i<a.size();++i)if(!(input>>std::hex>>a[i]))throw std::runtime_error("truncated input");
  p={a[2],a[4],a[5],a[8],uint8_t(a[0]),uint8_t(a[1]),uint8_t(a[3]),uint8_t(a[6]),uint8_t(a[7]),uint8_t(a[9]),uint8_t(a[10]),uint8_t(a[11]),uint8_t(a[12])};
  if(api->eval(m,time,&p,&v,error,sizeof(error)))throw std::runtime_error(error);
  for(auto n:std::array<uint32_t,15>{v.rdata,v.status,v.count,v.error,v.awready,v.wready,v.bvalid,v.bresp,v.arready,v.rvalid,v.rresp,v.cs_n,v.sclk,v.mosi,v.sample})output<<std::hex<<n<<' ';
  output<<'\n';time+=5000;
 }api->destroy(m);return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
