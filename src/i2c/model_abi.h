#pragma once
#include <stdint.h>
#include <stddef.h>
// Private compiled model only. Public C device ABI is unchanged.
struct vzlab_i2c_pins {
 uint32_t awaddr,wdata,wstrb,araddr;
 uint8_t clk,reset_n,awvalid,wvalid,bready,arvalid,rready,scl_i,sda_i,scl_known,sda_known;
};
struct vzlab_i2c_values {
 uint32_t rdata,status,count,error;
 uint8_t awready,wready,bvalid,bresp,arready,rvalid,rresp,scl_o,scl_oe,sda_o,sda_oe,sample,high_phase,operation,device_reset_n;
};
struct vzlab_i2c_api {
 uint32_t version,bytes;
 void*(*create)(uint32_t,uint32_t);void(*destroy)(void*);
 int(*eval)(void*,uint64_t,const vzlab_i2c_pins*,vzlab_i2c_values*,char*,size_t);
};
extern "C" const vzlab_i2c_api* vzlab_i2c_model_entry_v1();
