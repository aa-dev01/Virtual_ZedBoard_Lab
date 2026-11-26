/* SPDX-License-Identifier: MIT */
#include "vzlab_bare.h"

int main(void) {
    vzlab_uart_init();
    vzlab_pl_init();
    vzlab_puts("VZLAB BARE EXAMPLE BLINK READY\n");

    uint8_t last = 0u;
    int first = 1;
    for (;;) {
        uint8_t sw = vzlab_get_switches();
        uint8_t btn = vzlab_get_buttons();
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
