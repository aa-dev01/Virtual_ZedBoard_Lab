#include "arm/model_abi.h"
#include <dlfcn.h>
#include <fstream>
#include <iostream>
#include <array>
#include <stdexcept>
int main(int argc,char** argv){
    try{
        if(argc!=6)throw std::runtime_error("probe MODEL MODE SEED INPUT OUTPUT");
        void* lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib)throw std::runtime_error(dlerror());
        auto entry=reinterpret_cast<const vzlab_arm_api*(*)()>(dlsym(lib,"vzlab_arm_model_entry_v1"));
        if(!entry)throw std::runtime_error("ARM entry absent");const auto* api=entry();
        void* model=api->create(std::stoul(argv[2]),std::stoul(argv[3]));if(!model)throw std::runtime_error("create");
        std::ifstream input(argv[4]);std::ofstream output(argv[5]);uint64_t time=0;
        vzlab_arm_pins pins{};vzlab_arm_values values{};char error[256]{};pins.reset_n=1;
        api->eval(model,0,&pins,&values,error,sizeof(error));
        std::array<uint32_t,13> v{};
        while(input>>std::hex>>v[0]){
            for(unsigned i=1;i<v.size();++i)if(!(input>>std::hex>>v[i]))throw std::runtime_error("truncated pins");
            pins={v[2],v[4],v[5],v[8],v[11],v[12],uint8_t(v[0]),uint8_t(v[1]),uint8_t(v[3]),uint8_t(v[6]),uint8_t(v[7]),uint8_t(v[9]),uint8_t(v[10])};
            if(api->eval(model,time,&pins,&values,error,sizeof(error)))throw std::runtime_error(error);
            for(auto n:std::array<uint32_t,12>{values.rdata,values.gpio,values.count,values.ticks,values.awready,values.wready,values.bvalid,values.bresp,values.arready,values.rvalid,values.rresp,values.irq}) output<<std::hex<<n<<' ';
            output<<'\n';time+=5000;
        }
        api->destroy(model);return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
