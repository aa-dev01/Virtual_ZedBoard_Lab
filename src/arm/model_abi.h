#pragma once
#include <stdint.h>
#include <stddef.h>
// Private, fixture-specific process-local DSO table, not public C device ABI.
struct vzlab_arm_pins {
    uint32_t awaddr,wdata,wstrb,araddr,switches,buttons;
    uint8_t clk,reset_n,awvalid,wvalid,bready,arvalid,rready;
};
struct vzlab_arm_values {
    uint32_t rdata,gpio,count,ticks;
    uint8_t awready,wready,bvalid,bresp,arready,rvalid,rresp,irq;
};
struct vzlab_arm_api {
    uint32_t version,bytes;
    void* (*create)(uint32_t mode,uint32_t seed);
    void (*destroy)(void*);
    int (*eval)(void*,uint64_t,const vzlab_arm_pins*,vzlab_arm_values*,char*,size_t);
};
extern "C" const vzlab_arm_api* vzlab_arm_model_entry_v1();
