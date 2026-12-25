#include "i2c/model_abi.h"
#include <verilated.h>
#include "Vlab_i2c.h"
#include <cstdio>
#include <memory>
#include <stdexcept>
namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<Vlab_i2c> rtl;
    Model(uint32_t mode,uint32_t seed) {context.threads(1);context.randReset(mode);context.randSeed(seed);rtl=std::make_unique<Vlab_i2c>(&context);}
    ~Model() { if (rtl) rtl->final(); }
};
void* create(uint32_t mode,uint32_t seed){try{return new Model(mode,seed);}catch(...){return nullptr;}}
void destroy(void* p){delete static_cast<Model*>(p);}
int eval(void* p,uint64_t time,const vzlab_i2c_pins* in,vzlab_i2c_values* out,char* error,size_t size){
    try{
        auto& m=*static_cast<Model*>(p);auto& r=*m.rtl;m.context.time(time);
        r.clk=in->clk;r.reset_n=in->reset_n;
        r.awaddr=in->awaddr;r.awvalid=in->awvalid;r.wdata=in->wdata;r.wstrb=in->wstrb;r.wvalid=in->wvalid;r.bready=in->bready;
        r.araddr=in->araddr;r.arvalid=in->arvalid;r.rready=in->rready;r.scl_i=in->scl_i;r.sda_i=in->sda_i;r.scl_known=in->scl_known;r.sda_known=in->sda_known;r.eval();
        *out={r.rdata,r.status_observed,r.count_observed,r.error_observed,
          r.awready,r.wready,r.bvalid,r.bresp,r.arready,r.rvalid,r.rresp,r.scl_o,r.scl_oe,r.sda_o,r.sda_oe,r.sample_observed,r.high_observed,r.operation_observed,r.device_reset_n};return 0;
    }catch(const std::exception& e){std::snprintf(error,size,"%s",e.what());return -1;}
    catch(...){std::snprintf(error,size,"I2C model exception");return -1;}
}
const vzlab_i2c_api api{1,sizeof(vzlab_i2c_api),create,destroy,eval};
}
extern "C" __attribute__((visibility("default"))) const vzlab_i2c_api* vzlab_i2c_model_entry_v1(){return &api;}
