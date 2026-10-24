// SPDX-License-Identifier: MIT
// Finite test protocol; transports actual UART bytes, not a host echo service.
// Request: A6, opcode, uint16 little-endian length <=256, uint16 sequence,
// payload, uint32 FNV-1a(payload+sequence). Response B7/op/len/seq/payload/hash.
#ifndef VZLAB_UART_PROTOCOL_H
#define VZLAB_UART_PROTOCOL_H
#include <stdint.h>
static uint32_t checksum(const uint8_t*p,unsigned n,unsigned seq){uint32_t h=2166136261u^seq;for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;return h;}
static void respond(unsigned op,unsigned seq,uint8_t*p,unsigned n){
#ifdef VZLAB_UART_CORRUPT_RESPONSE
 if(n)p[0]^=1; // Deliberate guest defect: host independent expected data must fail.
#endif
 uint32_t h=checksum(p,n,seq);tx(0xb7);tx(op);tx(n);tx(n>>8);tx(seq);tx(seq>>8);
 for(unsigned i=0;i<n;++i){tx(p[i]);}for(unsigned i=0;i<4;++i){tx(h>>(i*8));}
}
static void text(const char*s){while(*s)tx((uint8_t)*s++);}
static void uart_fixture(void){
 text("\nVZLAB UART READY v1\n");unsigned expected=1;
 for(;;){
  if(rx()!=0xa6){text("VZLAB FAIL LINUX-UIO {\"assertion\":\"uart_sync\"}\n");continue;}
  unsigned op=rx(),n=rx();n|=(unsigned)rx()<<8;unsigned seq=rx();seq|=(unsigned)rx()<<8;
  if(n>256){text("VZLAB FAIL LINUX-UIO {\"assertion\":\"uart_length\"}\n");continue;}
  uint8_t data[256];for(unsigned i=0;i<n;++i)data[i]=rx();uint32_t h=0;for(unsigned i=0;i<4;++i)h|=(uint32_t)rx()<<(i*8);
  if(h!=checksum(data,n,seq)||seq!=expected++){text("VZLAB FAIL LINUX-UIO {\"assertion\":\"uart_checksum_or_sequence\"}\n");continue;}
  if(op==1){for(unsigned i=0;i<n;++i)data[i]^=(uint8_t)(0x5a+seq+i);respond(op,seq,data,n);}
  else if(op==2){ // Stress observer before mirror overflow, across read boundaries.
   text("VZLAB PASS LINUX-UIO {\"result\":\"PASS\"}\nVZLAB FAIL LIN");
   text("UX-UIO {\"assertion\":\"uart_first_failure\"}\n");
   for(unsigned i=0;i<32768;++i){tx('p');}text("\nVZLAB FAIL LINUX-UIO {\"assertion\":\"uart_second_failure\"}\nKernel panic - later\nVZLAB PASS LINUX-UIO\nVZLAB UART BURST DONE\n");
  }else text("VZLAB FAIL LINUX-UIO {\"assertion\":\"uart_opcode\"}\n");
 }
}
#endif
