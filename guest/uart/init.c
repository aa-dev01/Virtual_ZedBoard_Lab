// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <stdint.h>
#include <fcntl.h>
#include <stdio.h>
#include <termios.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/klog.h>
#include <unistd.h>
static int ttyfd;
static void die(void){const char s[]="VZLAB FAIL LINUX-UIO {\"assertion\":\"uart_guest_io\"}\n";write(1,s,sizeof(s)-1);for(;;)pause();}
static void tx(uint8_t b){while(write(ttyfd,&b,1)!=1){if(ttyfd<0)die();}}
static uint8_t rx(void){uint8_t b;while(read(ttyfd,&b,1)!=1){}return b;}
#include "protocol.h"
int main(void){
 mkdir("/dev",0755);if(mount("devtmpfs","/dev","devtmpfs",0,0))die();
 ttyfd=open("/dev/ttyPS0",O_RDWR|O_NOCTTY);if(ttyfd<0)die();struct termios raw;
 if(tcgetattr(ttyfd,&raw)){die();}cfmakeraw(&raw);if(cfsetispeed(&raw,B4000000)||cfsetospeed(&raw,B4000000))die();raw.c_cflag|=CLOCAL|CREAD;
 if(tcsetattr(ttyfd,TCSANOW,&raw)){die();}
 // The same UART is a kernel console. Keep errors/panics, suppress late INFO
 // notices while this finite fixture owns a binary payload protocol.
 if(klogctl(8,0,4)<0)die();
 uart_fixture();return 0;
}
