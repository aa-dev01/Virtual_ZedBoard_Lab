#include <stdint.h>
#include "dma_registers.h"
static inline void wr(uint32_t a,uint32_t v){*(volatile uint32_t*)a=v;__asm__ volatile("dsb sy":::"memory");}
static inline uint32_t rd(uint32_t a){uint32_t v=*(volatile uint32_t*)a;__asm__ volatile("dmb sy":::"memory");return v;}
static void text(const char* s){while(*s){while(rd(0xe000002c)&16){}wr(0xe0000030,*s++);}}
__attribute__((noreturn))static void fail(const char* s){text("VZLAB FAIL DMA ");text(s);text("\n");for(;;)__asm__ volatile("wfi");}
void exception_fail(void){fail("ARM exception");}
void irq_handler(void){fail("unexpected IRQ");}
static void check(int v,const char* s){if(!v)fail(s);}
static void put(uint32_t r,uint32_t v){wr(DMA_BASE+r,v);}
static uint32_t get(uint32_t r){return rd(DMA_BASE+r);}
static uint32_t source[258],dest[258];
static void start(uint32_t src,uint32_t dst,uint32_t length){put(DMA_SRC,src);put(DMA_DST,dst);put(DMA_LENGTH,length);put(DMA_TAG,0xc2);put(DMA_COMMAND,DMA_START);}
static void terminal(uint32_t status,uint32_t error){
 unsigned i;for(i=0;i<100000;i++)if(get(DMA_STATUS)&14)break;
 check(i<100000,"terminal deadline");check(get(DMA_STATUS)==status && get(DMA_ERROR)==error,"terminal error code");put(DMA_IRQ_ACK,1);
}
static void valid(void){
 for(unsigned i=0;i<258;i++){source[i]=0x13579113u^i*0x100101;dest[i]=0xa5a55a5a;}
 start((uint32_t)(source+1),(uint32_t)(dest+1),1024);terminal(DMA_DONE,0);
 check(get(DMA_BYTES)==1024,"valid bytes");
 for(unsigned i=0;i<258;i++)check(dest[i]==(i>0 && i<257?source[i]:0xa5a55a5a),"valid copied data/guards");
}
void firmware_main(void){
 wr(0xe0000000,0x17);text("VZLAB DMA MANAGED PROBE\n");
 wr(0xf8000008,0xdf0d);wr(0xf8000900,15);wr(0xf8000108,0x1e008);wr(0xf8000170,0x100a00);wr(0xf8000240,0);
 check(get(DMA_ID)==DMA_ID_VALUE && get(DMA_STATUS)==0,"reset ID");
 // Complete ranges are enforced at the trusted adapter, not just this firmware.
 start((uint32_t)source,0x43c00000,4);terminal(DMA_FAILED,DMA_ERR_RANGE);
 start(0xfffffffcu,(uint32_t)dest,8);terminal(DMA_FAILED,DMA_ERR_RANGE);
 start(0x07fffffcu,(uint32_t)dest,8);terminal(DMA_FAILED,DMA_ERR_RANGE);
 // Negative hardware description contains a true unmapped DDR hole here.
 start(0x07000000,(uint32_t)dest,4);terminal(DMA_FAILED,DMA_ERR_TRANSPORT);
 text("VZLAB DMA DECODE_ERROR RECOVERED\n");
 wr(0x07fffffc,0xdead4a11);start(0x07fffffc,(uint32_t)dest,4);terminal(DMA_DONE,0);check(dest[0]==0xdead4a11,"last DDR word");valid();
 for(unsigned repeat=0;repeat<3;repeat++){
   start((uint32_t)source,(uint32_t)dest,1024);
   unsigned i;for(i=0;i<100000;i++)if(get(DMA_STATUS)&DMA_ADAPTER_ACTIVE)break;
   check(i<100000,"pending DMA observed");wr(0xf8000240,15);wr(0xf8000240,0);
   for(i=0;i<100000;i++)if(get(DMA_STATUS)==0)break;
   check(i<100000 && get(DMA_BYTES)==0 && get(DMA_ERROR)==0,"reset epoch clean");valid();
 }
 text("VZLAB PASS DMA MANAGED ERROR RESET RECOVERY\n");for(;;)__asm__ volatile("wfi");
}
