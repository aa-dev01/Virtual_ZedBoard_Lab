#pragma once
#include <stdint.h>
#include <stddef.h>
// Private fixture DSO ABI. No public device ABI or IPC table changes.
struct vzlab_dma_pins {
    uint32_t awaddr,wdata,wstrb,araddr,rsp_error,rsp_data;
    uint8_t clk,reset_n,adapter_active,awvalid,wvalid,bready,arvalid,rready,req_ready,rsp_valid;
};
struct vzlab_dma_values {
    uint32_t rdata,req_address,req_data,src,dst,length,offset,tag,status,bytes,error;
    uint8_t awready,wready,bvalid,bresp,arready,rvalid,rresp,req_valid,req_write,rsp_ready,irq;
};
struct vzlab_dma_api {
    uint32_t version,bytes;
    void* (*create)(uint32_t,uint32_t);
    void (*destroy)(void*);
    int (*eval)(void*,uint64_t,const vzlab_dma_pins*,vzlab_dma_values*,char*,size_t);
};
extern "C" const vzlab_dma_api* vzlab_dma_model_entry_v1();
