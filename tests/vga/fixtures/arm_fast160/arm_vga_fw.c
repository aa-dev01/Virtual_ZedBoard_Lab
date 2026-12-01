/* Phase 7 M4 ARM VGA fixture firmware: probe the AXI-Lite ID/scratch registers,
 * report PASS, then spin while the PL keeps scanning the VGA raster. */
#include "vzlab_bare.h"

int main(void) {
    vzlab_uart_init();
    vzlab_pl_init();
    if (vzlab_pl_read(0x00u) != 0x56474131u) {
        vzlab_puts("VZLAB FAIL VGA_BAD_ID\n");
        for (;;) __asm__ volatile("wfi");
    }
    vzlab_pl_write(0x04u, 0x0000C0DEu);
    if (vzlab_pl_read(0x04u) != 0x0000C0DEu) {
        vzlab_puts("VZLAB FAIL VGA_SCRATCH\n");
        for (;;) __asm__ volatile("wfi");
    }
    vzlab_puts("VZLAB PASS ARM-VGA\n");
    for (;;) __asm__ volatile("nop"); /* keep the CPU busy so co-simulated time advances */
    return 0;
}
