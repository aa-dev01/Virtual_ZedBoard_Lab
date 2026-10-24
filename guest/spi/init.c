#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "spi_registers.h"
#include "registers.h"
static volatile uint32_t* regs;
static volatile uint32_t* gpio;
static void check(int v,const char*s){if(!v){printf("VZLAB FAIL LINUX-UIO {\"assertion\":\"%s\",\"errno\":%d}\n",s,errno);for(;;)pause();}}
static uint32_t rd(unsigned r){__asm__ volatile("dmb sy":::"memory");uint32_t v=regs[r/4];__asm__ volatile("dmb sy":::"memory");return v;}
static void wr(unsigned r,uint32_t v){regs[r/4]=v;__asm__ volatile("dsb sy":::"memory");}
static unsigned byte(unsigned v){wr(SPI_TX,v);wr(SPI_COMMAND,SPI_START);unsigned s;do{s=rd(SPI_STATUS);}while(s&SPI_BUSY);check((s&(SPI_DONE|SPI_FAILED|SPI_CANCELLED))==SPI_DONE,"spi_byte_terminal");return rd(SPI_RX);}
static void select_frame(unsigned op,unsigned addr,unsigned n){wr(SPI_COMMAND,SPI_SELECT);byte(op);byte(addr);byte(n);}
static void end_frame(void){wr(SPI_COMMAND,SPI_DESELECT);}
static unsigned char memory[256];
static void verify(void){for(unsigned a=0;a<256;a+=16){select_frame(3,a,16);for(unsigned i=0;i<16;++i)check(byte(0)==memory[a+i],"spi_complete_data_and_guards");end_frame();}}
__attribute__((noinline)) void vzlab_spi_active(void){__asm__ volatile("nop":::"memory");}
int main(void){
 setvbuf(stdout,0,_IONBF,0);mkdir("/proc",0755);mkdir("/sys",0755);mkdir("/dev",0755);
 check(!mount("proc","/proc","proc",0,0),"proc");check(!mount("sysfs","/sys","sysfs",0,0),"sysfs");check(!mount("devtmpfs","/dev","devtmpfs",0,0),"dev");
 int fd=-1;for(unsigned n=0;n<8;++n){char path[100],name[80]={0};snprintf(path,sizeof(path),"/sys/class/uio/uio%u/name",n);FILE*f=fopen(path,"r");if(!f)continue;fgets(name,sizeof(name),f);fclose(f);
  snprintf(path,sizeof(path),"/dev/uio%u",n);
  if(strncmp(name,"vzlab-spi",9)==0)fd=open(path,O_RDWR|O_CLOEXEC);
  if(strncmp(name,"vzlab-rtl",9)==0){int g=open(path,O_RDWR|O_CLOEXEC);check(g>=0,"gpio_uio");gpio=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,g,0);check(gpio!=MAP_FAILED,"gpio_map");}
 }
 check(fd>=0,"spi_uio");regs=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);check(regs!=MAP_FAILED,"spi_map");
 check(rd(SPI_ID)==SPI_ID_VALUE&&rd(SPI_STATUS)==0&&rd(SPI_COUNT)==0&&rd(SPI_DIVIDER)==2,"spi_reset");
 for(unsigned i=0;i<256;++i){memory[i]=(unsigned char)(i*29+7);}
 verify();
 for(unsigned round=0;round<4;++round){unsigned addr=round==3?240:round*57;select_frame(2,addr,16);for(unsigned i=0;i<16;++i){memory[addr+i]=(unsigned char)(round*73+i*37);byte(memory[addr+i]);}end_frame();verify();}
 /* Incomplete and invalid crossing frames must leave every byte unchanged. */
 select_frame(2,250,16);for(unsigned i=0;i<16;++i)byte(0);end_frame();verify();
 select_frame(2,7,4);byte(0x99);end_frame();verify();
 check(gpio!=0,"gpio_missing");gpio[LAB_GPIO/4]=0xa5;__asm__ volatile("dsb sy":::"memory");unsigned last=0;
 printf("VZLAB PASS LINUX-UIO {\"result\":\"PASS\",\"spi\":1,\"memory_bytes\":256,\"write_frames\":4}\n");
 for(;;){
  __asm__ volatile("dmb sy":::"memory");unsigned value=gpio[LAB_INPUTS/4];
  if(value!=last){unsigned out=(value&255)^((value>>8)&31);gpio[LAB_GPIO/4]=out;__asm__ volatile("dsb sy":::"memory");check((gpio[LAB_GPIO/4]&255)==out,"monitor_gpio");last=value;}
  wr(SPI_DIVIDER,1024);wr(SPI_COMMAND,SPI_SELECT);wr(SPI_TX,3);wr(SPI_COMMAND,SPI_START);vzlab_spi_active();
  while(rd(SPI_STATUS)&SPI_BUSY){}check(rd(SPI_STATUS)==(SPI_SELECTED|SPI_DONE),"spi_repeated_slow_byte");end_frame();wr(SPI_COMMAND,SPI_ACK);
 }
}
