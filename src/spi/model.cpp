#include "spi/model_abi.h"
#include <verilated.h>
#include "Vlab_spi.h"
#include <cstdio>
#include <memory>
#include <stdexcept>
namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<Vlab_spi> rtl;
    Model(uint32_t mode,uint32_t seed) {context.threads(1);context.randReset(mode);context.randSeed(seed);rtl=std::make_unique<Vlab_spi>(&context);}
    ~Model() { if (rtl) rtl->final(); }
};
void* create(uint32_t mode,uint32_t seed){try{return new Model(mode,seed);}catch(...){return nullptr;}}
void destroy(void* p){delete static_cast<Model*>(p);}
int eval(void* p,uint64_t time,const vzlab_spi_pins* in,vzlab_spi_values* out,char* error,size_t size){
    try{
        auto& m=*static_cast<Model*>(p);auto& r=*m.rtl;m.context.time(time);
        r.clk=in->clk;r.reset_n=in->reset_n;
        r.awaddr=in->awaddr;r.awvalid=in->awvalid;r.wdata=in->wdata;r.wstrb=in->wstrb;r.wvalid=in->wvalid;r.bready=in->bready;
        r.araddr=in->araddr;r.arvalid=in->arvalid;r.rready=in->rready;r.miso_i=in->miso_i;r.miso_known=in->miso_known;r.eval();
        *out={r.rdata,r.status_observed,r.count_observed,r.error_observed,
          r.awready,r.wready,r.bvalid,r.bresp,r.arready,r.rvalid,r.rresp,r.cs_n,r.sclk,r.mosi,r.sample_observed};return 0;
    }catch(const std::exception& e){std::snprintf(error,size,"%s",e.what());return -1;}
    catch(...){std::snprintf(error,size,"SPI model exception");return -1;}
}
const vzlab_spi_api api{1,sizeof(vzlab_spi_api),create,destroy,eval};
}
extern "C" __attribute__((visibility("default"))) const vzlab_spi_api* vzlab_spi_model_entry_v1(){return &api;}
