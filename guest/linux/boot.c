// SPDX-License-Identifier: MIT
#include <stdint.h>
#include "registers.h"
static void wr(uint32_t a,uint32_t v){*(volatile uint32_t*)a=v;__asm__ volatile("dsb sy":::"memory");}
static uint32_t rd(uint32_t a){uint32_t v=*(volatile uint32_t*)a;__asm__ volatile("dmb sy":::"memory");return v;}
static void puts(const char*s){while(*s){while(rd(0xe000002c)&16){}wr(0xe0000030,(uint32_t)*s++);}}
static void check(int ok){if(!ok){puts("VZLAB LINUX FAIL bootshim reset/ID\n");for(;;)__asm__ volatile("wfi");}}
void boot_main(void){
    wr(0xe0000000,0x17);puts("VZLAB LINUX BOOT zedboard-linux-uio-v1\n");
    check(rd(0xf800000c)==1 && (rd(0xf8000240)&15)==15);
    wr(0xf8000008,0xdf0d);wr(0xf8000900,15);wr(0xf8000108,0x1e008);wr(0xf8000170,0x100a00);wr(0xf8000240,0);
    check(rd(LAB_BASE+LAB_ID)==LAB_ID_VALUE && rd(LAB_BASE+LAB_IRQ_ENABLE)==0);
    check(rd(0xf8000108)==0x1e008 && rd(0xf8000170)==0x100a00 && (rd(0xf8000900)&15)==15 && (rd(0xf8000240)&15)==0);
    // Keep SLCR unlocked under the fixed-profile guard so unexpected Linux
    // clock writes diagnose rather than being silently ignored as locked.
    puts("VZLAB LINUX BOOT entry=00008000 dtb=06000000 reset_id=PASS\n");
}
