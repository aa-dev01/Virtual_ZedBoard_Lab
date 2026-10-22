#include <stdint.h>
#include "registers.h"
static inline void wr(uint32_t a,uint32_t v){*(volatile uint32_t*)a=v;__asm__ volatile("dsb sy":::"memory");}
static inline uint32_t rd(uint32_t a){uint32_t v=*(volatile uint32_t*)a;__asm__ volatile("dmb sy":::"memory");return v;}
static void putc(char c){while(rd(0xe000002cu)&16u){}wr(0xe0000030u,(uint32_t)c);}
static void puts(const char* s){while(*s)putc(*s++);}
static void hex(uint32_t n){const char* h="0123456789abcdef";for(int i=28;i>=0;i-=4)putc(h[(n>>i)&15]);}
__attribute__((noreturn)) static void fail(const char* message){puts("VZLAB FAIL ");puts(message);putc('\n');for(;;)__asm__ volatile("wfi");}
void exception_fail(void){fail("ARM exception");}
static volatile uint32_t interrupts,isr_tick,iar_seen;
void __attribute__((interrupt("IRQ"))) irq_handler(void){
    /* First PL timestamp read is an observation AFTER entry and MMIO transport. */
    isr_tick=rd(LAB_BASE+LAB_TIME_LO);
    const uint32_t iar=rd(0xf8f0010c);iar_seen=iar&1023;
    if(iar_seen!=61) fail("unexpected GIC ID");
    if(rd(LAB_BASE+LAB_IRQ_STATUS)!=1) fail("IRQ without RTL status");
    wr(LAB_BASE+LAB_IRQ_ACK,1);wr(0xf8f00110,iar);++interrupts;
}
static void check(int ok,const char* what){if(!ok)fail(what);}
static void labwr(uint32_t r,uint32_t v){wr(LAB_BASE+r,v);}
static uint32_t labrd(uint32_t r){return rd(LAB_BASE+r);}
static void irq_case(unsigned mode){
    labwr(LAB_CONTROL,0);labwr(LAB_IRQ_ENABLE,0);labwr(LAB_IRQ_ACK,1);labwr(LAB_COUNTER,0);
    labwr(LAB_IRQ_COMPARE,400);labwr(LAB_IRQ_ENABLE,1);
    const uint32_t before=interrupts;labwr(LAB_CONTROL,1);
    volatile uint32_t work=1;
    for(uint32_t n=0;interrupts==before && n<2000000u;++n){
        if(mode==0)work=work*1664525u+1013904223u;
        else if(mode==1)(void)labrd(LAB_COUNTER);
        else __asm__ volatile("wfi");
    }
    labwr(LAB_CONTROL,0);check(interrupts==before+1,"interrupt timeout/count");
    check(labrd(LAB_IRQ_STATUS)==0,"IRQ acknowledge");
    puts("IRQ mode=");hex(mode);puts(" isr_observed_tick=");hex(isr_tick);puts(" gic_id=");hex(iar_seen);putc('\n');
    (void)work;
}
void firmware_main(void){
    wr(0xe0000000,0x17); /* reset/enable TX/RX in the real Cadence UART */
    puts("VZLAB BOOT zedboard-direct-elf-v1\n");
    check(rd(0xf800000c)==1,"SLCR initially locked");
    check((rd(0xf8000240)&15)==15,"fabric initially reset");
    wr(0xf8000008,0xdf0d);check(rd(0xf800000c)==0,"SLCR unlock");
    wr(0xf8000900,15);wr(0xf8000108,0x0001e008); /* nominal 33 1/3 MHz * 30 */
    wr(0xf8000170,0x00100a00); /* divide nominal 1 GHz by 10 */
#ifdef VZLAB_BAD_CLOCK
    wr(0xf8000170,0x00101400);
#endif
#ifndef VZLAB_NO_RELEASE
    wr(0xf8000240,0);
#endif
    check(labrd(LAB_ID)==LAB_ID_VALUE,"peripheral ID/reset release");
    check(labrd(LAB_VERSION)==LAB_VERSION_VALUE,"version");
    check(labrd(LAB_GPIO)==0 && labrd(LAB_COUNTER)==0 && labrd(LAB_CONTROL)==0 &&
          labrd(LAB_IRQ_STATUS)==0 && labrd(LAB_IRQ_ENABLE)==0,"reset registers");
    labwr(LAB_GPIO,0xa55a00a5);check(labrd(LAB_GPIO)==0xa55a00a5,"GPIO readback");
    *(volatile uint8_t*)(LAB_BASE+LAB_GPIO+1)=0x3c;
    check(labrd(LAB_GPIO)==0xa55a3ca5,"GPIO byte strobe");
    labwr(LAB_COUNTER,10);labwr(LAB_CONTROL,1);
    check(labrd(LAB_COUNTER)>10,"RTL counter progress");labwr(LAB_CONTROL,0);
    /* Secure GIC group 0, SPI29 = interrupt ID61. No second subtraction. */
    wr(0xf8f01000,0);wr(0xf8f01180+4,1u<<29);
    wr(0xf8f01800+60,0x01010101);wr(0xf8f01400+60,0x80808080);
    wr(0xf8f01100+4,1u<<29);wr(0xf8f00104,0xff);wr(0xf8f00100,1);wr(0xf8f01000,1);
    __asm__ volatile("cpsie i":::"memory");
    irq_case(0);irq_case(1);irq_case(2);
    check(interrupts==3,"all IRQ modes");
    puts("VZLAB PASS ARM-RP-AXIL-RTL GPIO COUNTER IRQ compute poll WFI\n");
    for(;;)__asm__ volatile("wfi");
}
