#include "dma/model_abi.h"
#include <dlfcn.h>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
int main(int argc,char** argv){try{
    if(argc!=6)throw std::runtime_error("probe MODEL MODE SEED INPUT OUTPUT");
    void* lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib)throw std::runtime_error(dlerror());
    auto entry=reinterpret_cast<const vzlab_dma_api*(*)()>(dlsym(lib,"vzlab_dma_model_entry_v1"));if(!entry)throw std::runtime_error("DMA entry absent");
    const auto* api=entry();void* model=api->create(std::stoul(argv[2]),std::stoul(argv[3]));if(!model)throw std::runtime_error("create");
    vzlab_dma_pins p{};vzlab_dma_values v{};char error[256]{};p.reset_n=1;api->eval(model,0,&p,&v,error,sizeof(error));
    std::ifstream input(argv[4]);std::ofstream output(argv[5]);std::array<uint32_t,16>a{};uint64_t time=0;
    while(input>>std::hex>>a[0]){
      for(unsigned i=1;i<a.size();++i)if(!(input>>std::hex>>a[i]))throw std::runtime_error("truncated pins");
      p={a[3],a[5],a[6],a[9],a[14],a[15],uint8_t(a[0]),uint8_t(a[1]),uint8_t(a[2]),uint8_t(a[4]),uint8_t(a[7]),uint8_t(a[8]),uint8_t(a[10]),uint8_t(a[11]),uint8_t(a[12]),uint8_t(a[13])};
      if(api->eval(model,time,&p,&v,error,sizeof(error)))throw std::runtime_error(error);
      for(auto n:std::array<uint32_t,22>{v.rdata,v.req_address,v.req_data,v.src,v.dst,v.length,v.offset,v.tag,v.status,v.bytes,v.error,
        v.awready,v.wready,v.bvalid,v.bresp,v.arready,v.rvalid,v.rresp,v.req_valid,v.req_write,v.rsp_ready,v.irq})output<<std::hex<<n<<' ';
      output<<'\n';time+=5000;
    }
    api->destroy(model);return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
