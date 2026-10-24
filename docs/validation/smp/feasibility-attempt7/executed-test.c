// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <sched.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
static void check(int ok,const char*s){if(!ok){printf("VZLAB FAIL LINUX-UIO {\"assertion\":\"SMP_%s\",\"errno\":%d}\n",s,errno);for(;;)pause();}}
void vzlab_smp_test(void){
    char online[32]={0};FILE*f=fopen("/sys/devices/system/cpu/online","r");check(f!=NULL && fgets(online,sizeof(online),f)!=NULL,"online_set");fclose(f);
    check(online[0]=='0' && online[1]=='-' && online[2]=='1' && online[3]=='\n',"two_cpu_participation");
    for(unsigned c=0;c<2;++c){cpu_set_t mask;CPU_ZERO(&mask);CPU_SET(c,&mask);check(!sched_setaffinity(0,sizeof(mask),&mask),"pin");check(sched_getcpu()==(int)c,"actual_cpu");
        struct timespec before,after,delay={0,1000000};check(!clock_gettime(CLOCK_MONOTONIC,&before),"clock");check(!nanosleep(&delay,0),"timer_event");check(!clock_gettime(CLOCK_MONOTONIC,&after),"clock");check(after.tv_sec>before.tv_sec||after.tv_nsec>before.tv_nsec,"timer_progress");printf("VZLAB SMP PROBE LINUX CPU%u pin/timer PASS\n",c);}
    cpu_set_t mask;CPU_ZERO(&mask);CPU_SET(0,&mask);check(!sched_setaffinity(0,sizeof(mask),&mask),"restore_primary");puts("VZLAB SMP PASS feasibility two online, actual affinity and per-CPU timers");
}
