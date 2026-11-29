/* SPDX-License-Identifier: MIT */
#include "vzlab_bare.h"

int main(void) {
    vzlab_uart_init();
    vzlab_pl_init();
    vzlab_puts("VZLAB BARE EXAMPLE BLINK READY\n");

    uint8_t last = 0u;
    int first = 1;
    for (;;) {
        uint32_t inputs = vzlab_pl_read(VZLAB_PL_INPUTS);
        uint8_t sw = (uint8_t)(inputs & 0xFFu);
        uint8_t btn = (uint8_t)((inputs >> 8u) & 0x1Fu);
        uint8_t out = (uint8_t)(sw ^ btn);
        if (first || out != last) {
            vzlab_set_leds(out);
            last = out;
            first = 0;
        }
        __asm__ volatile("nop");
    }
    return 0;
}
