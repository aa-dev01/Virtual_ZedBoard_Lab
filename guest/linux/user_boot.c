// SPDX-License-Identifier: MIT
#include <stdint.h>

static inline void wr(uint32_t a, uint32_t v) {
    *(volatile uint32_t *)(uintptr_t)a = v;
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline uint32_t rd(uint32_t a) {
    uint32_t v = *(volatile uint32_t *)(uintptr_t)a;
    __asm__ volatile("dmb sy" ::: "memory");
    return v;
}

static void puts_uart(const char *s) {
    while (*s != '\0') {
        while ((rd(0xe000002cu) & 16u) != 0u) {
        }
        wr(0xe0000030u, (uint32_t)(unsigned char)*s++);
    }
}

static void check(int ok) {
    if (!ok) {
        puts_uart("VZLAB FAIL LINUX-UIO bootshim SLCR reset\n");
        for (;;) {
            __asm__ volatile("wfi");
        }
    }
}

void boot_main(void) {
    wr(0xe0000000u, 0x17u);
    puts_uart("VZLAB LINUX BOOT zedboard-linux-user-v1\n");
    check(rd(0xf800000cu) == 1u && (rd(0xf8000240u) & 15u) == 15u);
    wr(0xf8000008u, 0xdf0du);
    wr(0xf8000900u, 15u);
    wr(0xf8000108u, 0x1e008u);
    wr(0xf8000170u, 0x100a00u);
    wr(0xf8000240u, 0u);
    check(rd(0xf8000108u) == 0x1e008u &&
          rd(0xf8000170u) == 0x100a00u &&
          (rd(0xf8000900u) & 15u) == 15u &&
          (rd(0xf8000240u) & 15u) == 0u);
    puts_uart("VZLAB LINUX USER-BOOT PL READY\n");
}
