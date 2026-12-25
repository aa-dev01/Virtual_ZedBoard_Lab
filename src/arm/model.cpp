#include "arm/model_abi.h"
#include <verilated.h>
#include "Vlab_axil.h"
#include <cstdio>
#include <memory>
#include <stdexcept>
namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<Vlab_axil> rtl;
    Model(uint32_t mode,uint32_t seed) { context.threads(1);context.randReset(mode);context.randSeed(seed);rtl=std::make_unique<Vlab_axil>(&context); }
    ~Model() { if (rtl) rtl->final(); }
};
void* create(uint32_t mode,uint32_t seed) { try {return new Model(mode,seed);}catch(...) {return nullptr;} }
void destroy(void* p) {delete static_cast<Model*>(p);}
int eval(void* p,uint64_t time,const vzlab_arm_pins* in,vzlab_arm_values* out,char* error,size_t size) {
    try {
        auto& m=*static_cast<Model*>(p);auto& r=*m.rtl;m.context.time(time);
        r.clk=in->clk;r.reset_n=in->reset_n;r.awaddr=in->awaddr;r.awvalid=in->awvalid;
        r.wdata=in->wdata;r.wstrb=in->wstrb;r.wvalid=in->wvalid;r.bready=in->bready;
        r.araddr=in->araddr;r.arvalid=in->arvalid;r.rready=in->rready;
        r.switches=in->switches;r.buttons=in->buttons;r.eval();
        *out={r.rdata,r.gpio_observed,r.count_observed,r.ticks_observed,r.awready,r.wready,r.bvalid,r.bresp,r.arready,r.rvalid,r.rresp,r.irq};
        return 0;
    }catch(const std::exception& e){std::snprintf(error,size,"%s",e.what());return -1;}
    catch(...){std::snprintf(error,size,"arm model exception");return -1;}
}
const vzlab_arm_api api{1,sizeof(vzlab_arm_api),create,destroy,eval};
}
extern "C" __attribute__((visibility("default"))) const vzlab_arm_api* vzlab_arm_model_entry_v1(){return &api;}
