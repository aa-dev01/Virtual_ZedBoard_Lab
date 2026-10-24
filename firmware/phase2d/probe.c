#include <stdint.h>
#include "registers.h"
static volatile uint32_t started,go,complete,irqs[2],words[32],digest;
static void wr(uint32_t a,uint32_t v){*(volatile uint32_t*)a=v;__asm__ volatile("dsb sy":::"memory");}
static uint32_t rd(uint32_t a){uint32_t v=*(volatile uint32_t*)a;__asm__ volatile("dmb sy":::"memory");return v;}
static unsigned cpu(void){unsigned c;__asm__ volatile("mrc p15,0,%0,c0,c0,5":"=r"(c));return c&3;}
static void puts(const char*s){while(*s){while(rd(0xe000002c)&16){}wr(0xe0000030,(unsigned)*s++);}}
static void fail(const char*s){puts("VZLAB FAIL SMP PROBE ");puts(s);puts("\n");for(;;)__asm__ volatile("wfi");}
void exception_fail(void){fail("exception");}
void __attribute__((interrupt("IRQ"))) irq_handler(void){
 unsigned c=cpu(),iar=rd(0xf8f0010c);if((iar&1023)!=61 || c>1)fail("GIC_identity");
 wr(LAB_BASE+LAB_CONTROL,0);wr(LAB_BASE+LAB_IRQ_ACK,1);wr(0xf8f00110,iar);++irqs[c];
}
extern void secondary_entry(void);
static __attribute__((unused)) int cpu_on(void){register unsigned r0 __asm__("r0")=0x84000003,r1 __asm__("r1")=1,r2 __asm__("r2")=(unsigned)secondary_entry,r3 __asm__("r3")=0x2d;
 __asm__ volatile(".arch_extension sec\n smc #0":"+r"(r0):"r"(r1),"r"(r2),"r"(r3):"memory");return(int)r0;}
void probe_main(unsigned id){
 if(id==1){wr(0xf8f00104,255);wr(0xf8f00100,1);__asm__ volatile("cpsie i":::"memory");started=1;__asm__ volatile("dmb sy":::"memory");
  for(;;){if(go==1){unsigned sum=0;__asm__ volatile("dmb sy":::"memory");for(unsigned i=0;i<32;++i){if(words[i]!=(0x2d000000u+i*71))fail("shared_payload");sum^=words[i];}
    if(rd(LAB_BASE+LAB_ID)!=LAB_ID_VALUE)fail("secondary_real_RTL_ID");digest=sum;go=2;__asm__ volatile("dmb sy":::"memory");complete=1;}
  } }
 if(id!=0)fail("CPU_identity");wr(0xe0000000,0x17);puts("VZLAB SMP PROBE primary\n");
 wr(0xf8000008,0xdf0d);wr(0xf8000900,15);wr(0xf8000108,0x1e008);wr(0xf8000170,0x100a00);wr(0xf8000240,0);
 if(rd(LAB_BASE+LAB_ID)!=LAB_ID_VALUE)fail("primary_real_RTL_ID");
 wr(0xf8f01000,0);wr(0xf8f01184,1u<<29);wr(0xf8f0183c,0x01010101);wr(0xf8f0143c,0x80808080);wr(0xf8f01104,1u<<29);wr(0xf8f00104,255);wr(0xf8f00100,1);wr(0xf8f01000,1);
#ifndef VZLAB_NO_SECONDARY_START
 if(cpu_on()!=0)fail("PSCI_CPU_ON");
#endif
 for(unsigned i=0;i<2000000 && !started;++i)__asm__ volatile("nop");if(!started)fail("secondary_participation");puts("VZLAB SMP PROBE CPU1 started via PSCI\n");
 unsigned sum=0;for(unsigned i=0;i<32;++i){words[i]=0x2d000000u+i*71;sum^=words[i];}__asm__ volatile("dmb sy":::"memory");go=1;
 for(unsigned i=0;i<2000000 && !complete;++i)__asm__ volatile("nop");if(!complete || digest!=sum)fail("shared_progress");puts("VZLAB SMP PROBE shared handoff PASS\n");
 __asm__ volatile("cpsie i":::"memory");for(unsigned c=0;c<2;++c){wr(0xf8f0183c,c?0x02020202:0x01010101);wr(LAB_BASE+LAB_CONTROL,0);wr(LAB_BASE+LAB_IRQ_ACK,1);wr(LAB_BASE+LAB_COUNTER,0);wr(LAB_BASE+LAB_IRQ_COMPARE,128);wr(LAB_BASE+LAB_IRQ_ENABLE,1);wr(LAB_BASE+LAB_CONTROL,1);
  for(unsigned i=0;i<2000000 && !irqs[c];++i)__asm__ volatile("nop");if(irqs[c]!=1)fail(c?"CPU1_IRQ":"CPU0_IRQ");}
 puts("VZLAB PASS SMP PROBE CPU0 CPU1 PSCI SHARED RTL GIC\n");for(;;)__asm__ volatile("wfi");
}
