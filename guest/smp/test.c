// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "uapi.h"
#include "dma_stats.h"
#include "registers.h"
#define JOBS 8
#define ROUNDS 32
struct record {uint32_t cpu,tag,bytes,irq;uint64_t guest_ns;};
struct shared {
    _Atomic unsigned turn,ready[2],go,progress[2],finished[2];
    uint32_t payload[64];struct record jobs[2][JOBS];
};
static void check(int ok,const char*s){if(!ok){printf("VZLAB FAIL LINUX-UIO {\"assertion\":\"SMP_%s\",\"errno\":%d}\n",s,errno);for(;;)pause();}}
static uint64_t now(void){struct timespec t;check(!clock_gettime(CLOCK_MONOTONIC,&t),"clock");return(uint64_t)t.tv_sec*1000000000+t.tv_nsec;}
static void pin(unsigned cpu){cpu_set_t mask;CPU_ZERO(&mask);CPU_SET(cpu,&mask);check(!sched_setaffinity(0,sizeof(mask),&mask),"affinity");check(sched_getcpu()==(int)cpu,"actual_cpu");}
static void wait_value(_Atomic unsigned *p,unsigned value){uint64_t end=now()+100000000;while(atomic_load_explicit(p,memory_order_acquire)!=value){check(now()<end,"shared_progress_deadline");sched_yield();}}
static unsigned irq_counts(const char* match,uint64_t counts[2]){
    FILE*f=fopen("/proc/interrupts","r");check(f!=NULL,"interrupt_inventory");char line[512];unsigned irq=0;int found=0;
    while(fgets(line,sizeof(line),f))if(strstr(line,match)){unsigned long long a,b;check(sscanf(line," %u: %llu %llu",&irq,&a,&b)==3,"two_cpu_irq_columns");counts[0]=a;counts[1]=b;found=1;break;}
    fclose(f);check(found,"IRQ_name");return irq;
}
static void affinity(unsigned irq,unsigned cpu){char path[96],text[32];snprintf(path,sizeof(path),"/proc/irq/%u/smp_affinity_list",irq);int fd=open(path,O_WRONLY);check(fd>=0,"IRQ_affinity_open");char data[3]={(char)('0'+cpu),'\n',0};check(write(fd,data,2)==2,"IRQ_affinity_write");close(fd);
    snprintf(path,sizeof(path),"/proc/irq/%u/effective_affinity_list",irq);fd=open(path,O_RDONLY);check(fd>=0,"IRQ_affinity_effective");int n=read(fd,text,sizeof(text));close(fd);check(n==2&&text[0]==data[0]&&text[1]=='\n',"IRQ_affinity_confirmed");}
static uint32_t rd(volatile uint32_t*r,unsigned off){__asm__ volatile("dmb sy":::"memory");uint32_t v=r[off/4];__asm__ volatile("dmb sy":::"memory");return v;}
static void wr(volatile uint32_t*r,unsigned off,uint32_t v){__asm__ volatile("dmb sy":::"memory");r[off/4]=v;__asm__ volatile("dsb sy":::"memory");}
static struct record transfer(int fd,unsigned cpu,unsigned index,unsigned n){
    check(sched_getcpu()==(int)cpu,"DMA_submission_CPU");struct vzlab_dma_job*j=calloc(1,sizeof(*j));check(j!=NULL,"job_allocate");
    j->length=n;j->source_offset=16+cpu*4;j->destination_offset=32+(index%8)*4;j->tag=0x2d000000u+(cpu<<16)+index;
    uint8_t original[VZLAB_DMA_BUFFER],expected[VZLAB_DMA_BUFFER];
    for(unsigned i=0;i<VZLAB_DMA_BUFFER;++i){j->source[i]=(i*71+cpu*29+index*13+(i>>3))&255;j->destination[i]=(i*37+0xa5+cpu*7)&255;}
    memcpy(original,j->source,sizeof(original));memcpy(expected,j->destination,sizeof(expected));memcpy(expected+j->destination_offset,j->source+j->source_offset,n);
    check(!ioctl(fd,VZLAB_DMA_RUN,j),"DMA_run");check(j->status==2&&j->bytes==n&&!j->error,"DMA_terminal");
    check(!memcmp(j->source,original,sizeof(original))&&!memcmp(j->destination,expected,sizeof(expected)),"DMA_full_buffers_and_guards");
    struct record result={cpu,j->tag,j->bytes,j->interrupts,j->elapsed_ns};free(j);return result;
}
static void worker(unsigned cpu,int fd,volatile uint32_t*r,struct shared*s){
    pin(cpu);atomic_store_explicit(&s->ready[cpu],1,memory_order_release);wait_value(&s->ready[1-cpu],1);
    for(unsigned round=1;round<=ROUNDS;++round){
        if(cpu==0){wait_value(&s->turn,0);for(unsigned i=0;i<64;++i)s->payload[i]=round*0x10001u+i*71;
#ifdef VZLAB_SMP_CORRUPT_HANDOFF
            if(round==1)s->payload[17]^=1;
#endif
            atomic_store_explicit(&s->turn,1,memory_order_release);wait_value(&s->turn,2);
            for(unsigned i=0;i<64;++i){check(s->payload[i]==((round*0x10001u+i*71)^0x5a5a5a5a),"shared_return_data");}atomic_store_explicit(&s->turn,0,memory_order_release);
        }else{wait_value(&s->turn,1);for(unsigned i=0;i<64;++i){check(s->payload[i]==round*0x10001u+i*71,"shared_forward_data");s->payload[i]^=0x5a5a5a5a;}atomic_store_explicit(&s->turn,2,memory_order_release);}
        atomic_fetch_add_explicit(&s->progress[cpu],1,memory_order_release);
    }
    wait_value(&s->progress[1-cpu],ROUNDS);atomic_store_explicit(&s->finished[cpu],1,memory_order_release);wait_value(&s->finished[1-cpu],1);
    static const unsigned lengths[JOBS]={1024,4,16,64,256,4,16,1024};uint32_t before=rd(r,LAB_TIME_LO);
    for(unsigned i=0;i<JOBS;++i){check(sched_getcpu()==(int)cpu&&rd(r,LAB_ID)==LAB_ID_VALUE,"concurrent_RTL_CPU_and_ID");s->jobs[cpu][i]=transfer(fd,cpu,i,lengths[i]);check(rd(r,LAB_TIME_LO)>before,"concurrent_RTL_time_progress");}
}
static void print_record(struct record r){printf("VZLAB SMP DMA {\"cpu\":%u,\"tag\":%u,\"bytes\":%u,\"irq\":%u,\"guest_ns\":%llu}\n",r.cpu,r.tag,r.bytes,r.irq,(unsigned long long)r.guest_ns);}
void vzlab_smp_test(void){
    char online[32]={0};FILE*f=fopen("/sys/devices/system/cpu/online","r");check(f&&fgets(online,sizeof(online),f),"online_set");fclose(f);check(!strcmp(online,"0-1\n"),"two_cpu_participation");
    for(unsigned c=0;c<2;++c){pin(c);uint64_t before=now();struct timespec delay={0,1000000};check(!nanosleep(&delay,0)&&now()>before,"per_CPU_timer");}pin(0);
    int fd=open("/dev/vzlab-dma",O_RDWR|O_CLOEXEC);check(fd>=0,"DMA_open");int other=open("/dev/vzlab-dma",O_RDWR|O_CLOEXEC);check(other<0&&errno==EBUSY,"exclusive_buffer_owner");
    struct vzlab_dma_stats initial;check(!ioctl(fd,VZLAB_DMA_STATS,&initial)&&initial.admitted==0&&!initial.active,"fresh_DMA_generation");
    uint64_t counts[2];unsigned dma_irq=irq_counts("vzlab-dma",counts);affinity(dma_irq,0);
    int uio=open("/dev/uio0",O_RDWR|O_CLOEXEC);check(uio>=0,"UIO_open");volatile uint32_t*r=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,uio,0);check(r!=MAP_FAILED,"UIO_map");
    struct shared*s=mmap(0,sizeof(*s),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);check(s!=MAP_FAILED&&atomic_is_lock_free(&s->turn),"shared_atomic_layout");memset(s,0,sizeof(*s));
    pid_t child=fork();check(child>=0,"fork");if(!child){worker(1,fd,r,s);close(fd);_exit(0);}worker(0,fd,r,s);int status;check(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"secondary_worker_completion");
    check(atomic_load(&s->progress[0])==ROUNDS&&atomic_load(&s->progress[1])==ROUNDS,"both_CPU_progress");
    unsigned seen[2*JOBS+1]={0};for(unsigned c=0;c<2;++c)for(unsigned i=0;i<JOBS;++i){struct record job=s->jobs[c][i];check(job.cpu==c&&job.irq>=1&&job.irq<=2*JOBS&&!seen[job.irq]++,"serialized_unique_completion");}
    for(unsigned irq=1;irq<=2*JOBS;++irq)for(unsigned c=0;c<2;++c)for(unsigned i=0;i<JOBS;++i)if(s->jobs[c][i].irq==irq)print_record(s->jobs[c][i]);
    struct vzlab_dma_stats st;check(!ioctl(fd,VZLAB_DMA_STATS,&st),"DMA_stats");check(st.admitted==16&&st.retired==16&&!st.active&&st.max_active==1&&st.contentions>0,"DMA_serialized_buffer_ownership");check(st.admitted_cpu[0]==8&&st.admitted_cpu[1]==8,"both_CPU_DMA_participation");
    // Affinity is changed only between fully acknowledged jobs. Linux's actual
    // per-CPU IRQ counters independently prove delivery, not the requested mask.
    for(unsigned c=0;c<2;++c){pin(c);affinity(dma_irq,c);for(unsigned i=0;i<2;++i){uint64_t before[2],after[2];irq_counts("vzlab-dma",before);struct record job=transfer(fd,c,32+i,16);irq_counts("vzlab-dma",after);check(after[c]==before[c]+1&&after[1-c]==before[1-c],"DMA_IRQ_CPU_affinity");check(job.irq==17+c*2+i,"DMA_repeated_IRQ_rearm");print_record(job);}}
    check(!ioctl(fd,VZLAB_DMA_STATS,&st)&&st.admitted==20&&st.retired==20&&!st.active&&st.max_active==1&&st.admitted_cpu[0]==10&&st.admitted_cpu[1]==10&&st.irq_cpu[0]==18&&st.irq_cpu[1]==2,"DMA_exact_totals_and_IRQ_CPUs");
    uint64_t unused[2];unsigned uio_irq=irq_counts("vzlab-rtl",unused);uint32_t event=8,enable=1;struct pollfd p={uio,POLLIN,0};
    for(unsigned c=0;c<2;++c){pin(c);affinity(uio_irq,c);for(unsigned i=0;i<2;++i){uint64_t before[2],after[2];irq_counts("vzlab-rtl",before);wr(r,LAB_CONTROL,0);wr(r,LAB_IRQ_ENABLE,0);wr(r,LAB_IRQ_ACK,1);wr(r,LAB_COUNTER,0);wr(r,LAB_IRQ_COMPARE,256);check(write(uio,&enable,4)==4,"UIO_unmask");wr(r,LAB_IRQ_ENABLE,1);wr(r,LAB_CONTROL,1);check(poll(&p,1,20)==1,"UIO_irq_wait");uint32_t n;check(read(uio,&n,4)==4&&n==++event,"UIO_exact_event");wr(r,LAB_CONTROL,0);wr(r,LAB_IRQ_ENABLE,0);wr(r,LAB_IRQ_ACK,1);check(rd(r,LAB_IRQ_STATUS)==0,"UIO_ack");check(write(uio,&enable,4)==4&&poll(&p,1,0)==0,"UIO_no_duplicate");irq_counts("vzlab-rtl",after);check(after[c]==before[c]+1&&after[1-c]==before[1-c],"UIO_IRQ_CPU_affinity");}}
    printf("VZLAB SMP PASS {\"online\":2,\"progress0\":%u,\"progress1\":%u,\"dma_jobs\":20,\"max_active\":%u,\"contentions\":%u,\"dma_irq0\":%u,\"dma_irq1\":%u,\"uio_affinity_jobs\":4}\n",atomic_load(&s->progress[0]),atomic_load(&s->progress[1]),st.max_active,st.contentions,st.irq_cpu[0],st.irq_cpu[1]);
    munmap(s,sizeof(*s));munmap((void*)r,4096);close(uio);close(fd);pin(0);
}
