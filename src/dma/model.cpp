#include "dma/model_abi.h"
#include <verilated.h>
#include "Vlab_dma.h"
#include <cstdio>
#include <memory>
#include <stdexcept>
namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<Vlab_dma> rtl;
    Model(uint32_t mode,uint32_t seed) {context.threads(1);context.randReset(mode);context.randSeed(seed);rtl=std::make_unique<Vlab_dma>(&context);}
    ~Model() { if (rtl) rtl->final(); }
};
void* create(uint32_t mode,uint32_t seed){try{return new Model(mode,seed);}catch(...){return nullptr;}}
void destroy(void* p){delete static_cast<Model*>(p);}
int eval(void* p,uint64_t time,const vzlab_dma_pins* in,vzlab_dma_values* out,char* error,size_t size){
    try{
        auto& m=*static_cast<Model*>(p);auto& r=*m.rtl;m.context.time(time);
        r.clk=in->clk;r.reset_n=in->reset_n;r.adapter_active=in->adapter_active;
        r.awaddr=in->awaddr;r.awvalid=in->awvalid;r.wdata=in->wdata;r.wstrb=in->wstrb;r.wvalid=in->wvalid;r.bready=in->bready;
        r.araddr=in->araddr;r.arvalid=in->arvalid;r.rready=in->rready;
        r.req_ready=in->req_ready;r.rsp_valid=in->rsp_valid;r.rsp_error=in->rsp_error;r.rsp_data=in->rsp_data;r.eval();
        *out={r.rdata,r.req_address,r.req_data,r.desc_src,r.desc_dst,r.desc_length,r.desc_offset,r.desc_tag,r.status_observed,r.bytes_observed,r.error_observed,
          r.awready,r.wready,r.bvalid,r.bresp,r.arready,r.rvalid,r.rresp,r.req_valid,r.req_write,r.rsp_ready,r.irq};return 0;
    }catch(const std::exception& e){std::snprintf(error,size,"%s",e.what());return -1;}
    catch(...){std::snprintf(error,size,"DMA model exception");return -1;}
}
const vzlab_dma_api api{1,sizeof(vzlab_dma_api),create,destroy,eval};
}
extern "C" __attribute__((visibility("default"))) const vzlab_dma_api* vzlab_dma_model_entry_v1(){return &api;}
