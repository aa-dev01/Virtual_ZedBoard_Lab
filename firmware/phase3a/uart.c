#include <stdint.h>
static volatile uint32_t*const uart=(volatile uint32_t*)0xe0000000;
static void tx(uint8_t b){while(uart[0x2c/4]&16){}uart[0x30/4]=b;}
static uint8_t rx(void){while(uart[0x2c/4]&2){}return(uint8_t)uart[0x30/4];}
#include "protocol.h"
void exception_fail(void){text("VZLAB UART EXCEPTION\n");for(;;)__asm__ volatile("wfi");}
void irq_handler(void){exception_fail();}
void firmware_main(void){uart[0]=0x17;uart_fixture();}
