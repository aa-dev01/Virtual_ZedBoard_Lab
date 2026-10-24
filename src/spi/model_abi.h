#pragma once
#include <stdint.h>
#include <stddef.h>
// Private compiled RTL boundary. Public device v1 is independent.
struct vzlab_spi_pins {
 uint32_t awaddr,wdata,wstrb,araddr;
 uint8_t clk,reset_n,awvalid,wvalid,bready,arvalid,rready,miso_i,miso_known;
};
struct vzlab_spi_values {
 uint32_t rdata,status,count,error;
 uint8_t awready,wready,bvalid,bresp,arready,rvalid,rresp,cs_n,sclk,mosi,sample;
};
struct vzlab_spi_api {
 uint32_t version,bytes;
 void*(*create)(uint32_t,uint32_t);void(*destroy)(void*);
 int(*eval)(void*,uint64_t,const vzlab_spi_pins*,vzlab_spi_values*,char*,size_t);
};
extern "C" const vzlab_spi_api* vzlab_spi_model_entry_v1();
