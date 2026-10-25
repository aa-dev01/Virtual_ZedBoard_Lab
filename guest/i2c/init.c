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
#include <unistd.h>
#include "i2c_registers.h"
#include "registers.h"
static volatile uint32_t *regs,*gpio;
static unsigned char expected[32];
static void check(int value,const char* what){if(!value){printf("VZLAB FAIL LINUX-UIO {\"assertion\":\"%s\",\"errno\":%d}\n",what,errno);for(;;)pause();}}
static uint32_t rd(unsigned r){__asm__ volatile("dmb sy":::"memory");uint32_t v=regs[r/4];__asm__ volatile("dmb sy":::"memory");return v;}
static void wr(unsigned r,uint32_t v){regs[r/4]=v;__asm__ volatile("dsb sy":::"memory");}
static unsigned command(unsigned op,unsigned error){
 unsigned before=rd(I2C_COUNT);wr(I2C_COMMAND,op);unsigned s;do{s=rd(I2C_STATUS);}while(s&I2C_BUSY);
 check((s&15)==(error?I2C_FAILED:I2C_DONE),"i2c_terminal");check(rd(I2C_ERROR)==error,"i2c_error");if(op>=I2C_WRITE&&op<=I2C_READ_NACK)check(rd(I2C_COUNT)==before+(error?0:1),"i2c_completed_bytes");return rd(I2C_RX);
}
static void send(unsigned data,unsigned error){wr(I2C_TX,data);command(I2C_WRITE,error);}
static void select_register(unsigned r){command(I2C_START,0);send(0xa4,0);send(r,0);}
static unsigned read_register(unsigned r){select_register(r);command(I2C_START,0);send(0xa5,0);unsigned value=command(I2C_READ_NACK,0);command(I2C_STOP,0);return value;}
static void verify(void){for(unsigned n=0;n<32;++n)check(read_register(n)==expected[n],"i2c_complete_data_and_guards");}
__attribute__((noinline)) void vzlab_i2c_active(void){__asm__ volatile("nop":::"memory");}
int main(void){
 setvbuf(stdout,0,_IONBF,0);mkdir("/proc",0755);mkdir("/sys",0755);mkdir("/dev",0755);
 check(!mount("proc","/proc","proc",0,0),"proc");check(!mount("sysfs","/sys","sysfs",0,0),"sysfs");check(!mount("devtmpfs","/dev","devtmpfs",0,0),"dev");
 int fd=-1;for(unsigned n=0;n<8;++n){char path[100],name[80]={0};snprintf(path,sizeof(path),"/sys/class/uio/uio%u/name",n);FILE*f=fopen(path,"r");if(!f)continue;fgets(name,sizeof(name),f);fclose(f);snprintf(path,sizeof(path),"/dev/uio%u",n);
  if(strncmp(name,"vzlab-i2c",9)==0)fd=open(path,O_RDWR|O_CLOEXEC);
  if(strncmp(name,"vzlab-rtl",9)==0){int g=open(path,O_RDWR|O_CLOEXEC);check(g>=0,"gpio_uio");gpio=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,g,0);check(gpio!=MAP_FAILED,"gpio_map");}
 }
 check(fd>=0,"i2c_uio");regs=mmap(0,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);check(regs!=MAP_FAILED,"i2c_map");
 check(rd(I2C_ID)==I2C_ID_VALUE&&rd(I2C_STATUS)==0&&rd(I2C_COUNT)==0,"i2c_reset");
 for(unsigned n=0;n<32;++n)expected[n]=n<16?(unsigned char)(n*17+3):0;
 expected[0]=0xa7;expected[1]=1;verify();
 for(unsigned round=0;round<3;++round){
  select_register(16);for(unsigned n=16;n<32;++n){expected[n]=(unsigned char)(round*71+n*13);send(expected[n],0);}command(I2C_STOP,0);verify();
 }
 /* Sequential reads use ACK for continuation and NACK for the final byte. */
 select_register(16);command(I2C_START,0);send(0xa5,0);for(unsigned n=16;n<32;++n)check(command(n==31?I2C_READ_NACK:I2C_READ_ACK,0)==expected[n],"i2c_read_ack_nack");command(I2C_STOP,0);
 command(I2C_START,0);send(0xa2,I2C_ERR_NACK);wr(I2C_COMMAND,I2C_ACK);
 select_register(0);send(0x11,I2C_ERR_NACK);wr(I2C_COMMAND,I2C_ACK);check(read_register(0)==0xa7,"i2c_readonly_guard");
 command(I2C_START,0);send(0xa4,0);send(32,I2C_ERR_NACK);wr(I2C_COMMAND,I2C_ACK);
 select_register(31);command(I2C_START,0);send(0xa5,0);check(command(I2C_READ_ACK,0)==expected[31],"i2c_last_register");check(command(I2C_READ_NACK,0)==255,"i2c_no_wrap");command(I2C_STOP,0);
 wr(I2C_COMMAND,I2C_RESET);verify();check(gpio!=0,"gpio_missing");gpio[LAB_GPIO/4]=0xa5;__asm__ volatile("dsb sy":::"memory");
 printf("VZLAB PASS LINUX-UIO {\"result\":\"PASS\",\"i2c\":1,\"registers\":32,\"write_frames\":3,\"address\":82}\n");
 unsigned last=0;
 for(;;){
  __asm__ volatile("dmb sy":::"memory");unsigned input=gpio[LAB_INPUTS/4];
  if(input!=last){unsigned out=(input&255)^((input>>8)&31);gpio[LAB_GPIO/4]=out;__asm__ volatile("dsb sy":::"memory");check((gpio[LAB_GPIO/4]&255)==out,"monitor_gpio");last=input;}
  wr(I2C_DIVIDER,128);wr(I2C_TIMEOUT,65535);command(I2C_START,0);wr(I2C_TX,0xa4);wr(I2C_COMMAND,I2C_WRITE);vzlab_i2c_active();
  while(rd(I2C_STATUS)&I2C_BUSY){}check(rd(I2C_STATUS)==(I2C_ACTIVE|I2C_DONE),"i2c_slow_byte");command(I2C_STOP,0);wr(I2C_COMMAND,I2C_ACK);
 }
}
