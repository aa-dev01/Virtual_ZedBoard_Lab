// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "registers.h"
#ifdef VZLAB_DMA
void vzlab_dma_test(void);
#endif
static volatile uint32_t *regs;
static void barrier(void){__asm__ volatile("dmb sy":::"memory");}
static uint32_t rd(unsigned offset){barrier();uint32_t v=regs[offset/4];barrier();return v;}
static void wr(unsigned offset,uint32_t value){barrier();regs[offset/4]=value;__asm__ volatile("dsb sy":::"memory");}
static void fail(const char* assertion){printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"%s\",\"errno\":%d}\n",assertion,errno);for(;;)pause();}
static void check(int value,const char* what){if(!value)fail(what);}
static uint64_t ns(void){struct timespec t;check(!clock_gettime(CLOCK_MONOTONIC,&t),"clock_gettime");return(uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static void bus_error(int sig){(void)sig;const char text[]="VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"MMIO_BUS\"}\n";write(1,text,sizeof(text)-1);for(;;)pause();}
int main(void){
    setvbuf(stdout,0,_IONBF,0);signal(SIGBUS,bus_error);signal(SIGSEGV,bus_error);
    mkdir("/proc",0755);mkdir("/sys",0755);mkdir("/dev",0755);
    check(!mount("proc","/proc","proc",0,0),"mount_proc");check(!mount("sysfs","/sys","sysfs",0,0),"mount_sys");
    check(!mount("devtmpfs","/dev","devtmpfs",0,0),"mount_dev");
    puts("VZLAB LINUX USER pid1 musl UIO");
    int fd=open("/dev/uio0",O_RDWR|O_CLOEXEC);check(fd>=0,"open_uio");
    regs=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);check(regs!=MAP_FAILED,"mmap_uio");
    check(rd(LAB_ID)==LAB_ID_VALUE,"id");check(rd(LAB_VERSION)==LAB_VERSION_VALUE,"version");
    check(rd(LAB_GPIO)==0,"gpio_reset");check(rd(LAB_CONTROL)==0&&rd(LAB_COUNTER)==0&&rd(LAB_IRQ_STATUS)==0&&rd(LAB_IRQ_ENABLE)==0,"rtl_reset");
    wr(LAB_GPIO,0xa55a00a5);check(rd(LAB_GPIO)==0xa55a00a5,"gpio_readback");
    wr(LAB_COUNTER,17);wr(LAB_CONTROL,1);check(rd(LAB_COUNTER)>17,"counter");wr(LAB_CONTROL,0);
    uint32_t previous=0,enable=1;struct pollfd p={fd,POLLIN,0};
    for(unsigned n=0;n<8;++n){
        wr(LAB_CONTROL,0);wr(LAB_IRQ_ENABLE,0);wr(LAB_IRQ_ACK,1);wr(LAB_COUNTER,0);wr(LAB_IRQ_COMPARE,128+n);
        check(write(fd,&enable,4)==4,"uio_enable");wr(LAB_IRQ_ENABLE,1);const uint64_t start=ns();wr(LAB_CONTROL,1);
        int ready=poll(&p,1,3);
        if(ready==0){
            // This specific diagnosis requires a real RTL asserted source and
            // a working guest timer, rather than accepting an unrelated hang.
            const uint32_t status=rd(LAB_IRQ_STATUS),active=rd(LAB_IRQ_ENABLE),count=rd(LAB_COUNTER);
            if(status==1&&active==1&&count>=128+n&&ns()-start>=2000000)fail("IRQ_ROUTE");
            fail("IRQ_SOURCE_OR_TIMER");
        }
        check(ready==1&&(p.revents&POLLIN),"uio_poll");uint32_t event=0;
        check(read(fd,&event,4)==4&&event==previous+1,"irq_event_count");previous=event;
        check(rd(LAB_IRQ_STATUS)==1,"irq_level_asserted");check(poll(&p,1,0)==0,"masked_irq_no_storm");
        wr(LAB_CONTROL,0);wr(LAB_IRQ_ENABLE,0);wr(LAB_IRQ_ACK,1);check(rd(LAB_IRQ_STATUS)==0,"irq_deassert");
        check(write(fd,&enable,4)==4,"uio_rearm");check(poll(&p,1,0)==0,"ack_no_extra_event");
        printf("VZLAB LINUX IRQ {\"event\":%u,\"pending\":0,\"rearmed\":1}\n",event);
    }
    #ifdef VZLAB_DMA
    vzlab_dma_test();
    #endif
    wr(LAB_GPIO,0xa5);
    printf("VZLAB PASS LINUX-UIO {\"result\":\"PASS\",\"id\":%u,\"version\":%u,\"irqs\":%u,\"inputs\":%u}\n",rd(LAB_ID),rd(LAB_VERSION),previous,rd(LAB_INPUTS));
    uint32_t last=0; // Initial zero input keeps the demonstrated A5 output.
    for(;;){
        const uint32_t value=rd(LAB_INPUTS);
        if(value!=last){const uint32_t gpio=(value&255)^((value>>8)&31);wr(LAB_GPIO,gpio);check((rd(LAB_GPIO)&255)==gpio,"monitor_gpio");last=value;
            printf("VZLAB LINUX INPUT {\"inputs\":%u,\"gpio\":%u}\n",value,gpio);}
        struct timespec sleep={0,100000};nanosleep(&sleep,0);
    }
}
