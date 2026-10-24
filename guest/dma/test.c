// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include "uapi.h"
static void check(int ok,const char *what){if(!ok){printf("VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"DMA_%s\",\"errno\":%d}\n",what,errno);for(;;)pause();}}
void vzlab_dma_test(void){
 puts("VZLAB DMA BEGIN");
 int fd=open("/dev/vzlab-dma",O_RDWR|O_CLOEXEC);check(fd>=0,"open");
 errno=0;int other=open("/dev/vzlab-dma",O_RDWR|O_CLOEXEC);check(other<0 && errno==EBUSY,"exclusive_buffer_lifetime");
 struct vzlab_dma_job *j=calloc(1,sizeof(*j));check(j!=NULL,"allocate");
 uint8_t original[VZLAB_DMA_BUFFER],expected[VZLAB_DMA_BUFFER];uint32_t irq=0,random=0x1459a701;
 for(unsigned repeat=0;repeat<3;++repeat)for(unsigned n=4;n<=1024;n*=4){
  memset(j,0,sizeof(*j));j->length=n;j->source_offset=16+repeat*4;j->destination_offset=32+repeat*4;j->tag=0xc2000000u+irq;
  for(unsigned i=0;i<VZLAB_DMA_BUFFER;++i){random^=random<<13;random^=random>>17;random^=random<<5;j->source[i]=random&255;j->destination[i]=(i*37+0xa5)&255;}
  memcpy(original,j->source,sizeof(original));memcpy(expected,j->destination,sizeof(expected));memcpy(expected+j->destination_offset,j->source+j->source_offset,n);
  check(ioctl(fd,VZLAB_DMA_RUN,j)==0,"run");check(j->status==2 && j->bytes==n && j->error==0,"terminal");
  check(j->interrupts==++irq,"one_interrupt_per_transfer");
  check(!memcmp(j->source,original,sizeof(original)),"source_unchanged");check(!memcmp(j->destination,expected,sizeof(expected)),"whole_result_and_sentinels");
  printf("VZLAB DMA TRANSFER {\"bytes\":%u,\"tag\":%u,\"irqs\":%u,\"guest_ns\":%llu}\n",n,j->tag,irq,(unsigned long long)j->elapsed_ns);
 }
 for(unsigned bad=0;bad<6;++bad){j->source_offset=16;j->destination_offset=32;j->length=16;
  switch(bad){case 0:j->length=0;break;case 1:j->length=3;break;case 2:j->length=1028;break;case 3:j->source_offset=1;break;case 4:j->destination_offset=4092;break;default:j->source_offset=0xfffffffc;}
  errno=0;check(ioctl(fd,VZLAB_DMA_RUN,j)<0 && errno==EINVAL,"invalid_ioctl");
 }
 close(fd);free(j);puts("VZLAB DMA PASS whole-buffer comparison, guards, repeated IRQ rearm and DMA API ownership");
}
