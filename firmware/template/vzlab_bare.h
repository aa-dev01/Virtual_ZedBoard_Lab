/* SPDX-License-Identifier: MIT */
#ifndef VZLAB_BARE_H
#define VZLAB_BARE_H

#include <stdint.h>

#define VZLAB_UART0_BASE        0xE0000000u
#define VZLAB_UART0_CTRL        (VZLAB_UART0_BASE + 0x00u)
#define VZLAB_UART0_STATUS      (VZLAB_UART0_BASE + 0x2Cu)
#define VZLAB_UART0_TXFULL_MASK 0x10u
#define VZLAB_UART0_FIFO        (VZLAB_UART0_BASE + 0x30u)

#define VZLAB_SLCR_UNLOCK       0xF8000008u
#define VZLAB_SLCR_LOCKSTA      0xF800000Cu
#define VZLAB_SLCR_IO_PLL_CTRL  0xF8000108u
#define VZLAB_SLCR_FPGA0_CLK    0xF8000170u
#define VZLAB_SLCR_FPGA_RST     0xF8000240u
#define VZLAB_SLCR_LVL_SHFTR_EN 0xF8000900u

#define VZLAB_PL_BASE           0x43C00000u
#define VZLAB_PL_ID             0x00u
#define VZLAB_PL_VERSION        0x04u
#define VZLAB_PL_GPIO           0x08u
#define VZLAB_PL_COUNTER        0x0Cu
#define VZLAB_PL_CONTROL        0x10u
#define VZLAB_PL_IRQ_COMPARE    0x14u
#define VZLAB_PL_IRQ_STATUS     0x18u
#define VZLAB_PL_IRQ_ENABLE     0x1Cu
#define VZLAB_PL_IRQ_ACK        0x20u
#define VZLAB_PL_TIME_LO        0x24u
#define VZLAB_PL_INPUTS         0x28u

#define VZLAB_PL_ID_VALUE       0x565A4C32u
#define VZLAB_PL_VERSION_VALUE  0x00020001u

static inline void vzlab_mmio_write32(uint32_t addr, uint32_t value) {
    *(volatile uint32_t *)(uintptr_t)addr = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline uint32_t vzlab_mmio_read32(uint32_t addr) {
    uint32_t value = *(volatile uint32_t *)(uintptr_t)addr;
    __asm__ volatile("dmb sy" ::: "memory");
    return value;
}

static inline void vzlab_pl_write(uint32_t offset, uint32_t value) {
    vzlab_mmio_write32(VZLAB_PL_BASE + offset, value);
}

static inline uint32_t vzlab_pl_read(uint32_t offset) {
    return vzlab_mmio_read32(VZLAB_PL_BASE + offset);
}

static inline void vzlab_uart_init(void) {
    vzlab_mmio_write32(VZLAB_UART0_CTRL, 0x17u);
}

static inline void vzlab_putc(char c) {
    while ((vzlab_mmio_read32(VZLAB_UART0_STATUS) & VZLAB_UART0_TXFULL_MASK) != 0u) {
    }
    vzlab_mmio_write32(VZLAB_UART0_FIFO, (uint32_t)(unsigned char)c);
}

static inline void vzlab_puts(const char *s) {
    while (*s != '\0') {
        vzlab_putc(*s++);
    }
}

static inline void vzlab_pl_init(void) {
    if ((vzlab_mmio_read32(VZLAB_UART0_CTRL) & 0x14u) != 0x14u) {
        vzlab_uart_init();
    }
    vzlab_mmio_write32(VZLAB_SLCR_UNLOCK, 0xDF0Du);
    vzlab_mmio_write32(VZLAB_SLCR_LVL_SHFTR_EN, 0xFu);
    vzlab_mmio_write32(VZLAB_SLCR_IO_PLL_CTRL, 0x0001E008u);
    vzlab_mmio_write32(VZLAB_SLCR_FPGA0_CLK, 0x00100A00u);
    vzlab_mmio_write32(VZLAB_SLCR_FPGA_RST, 0x0u);
}

static inline void vzlab_set_leds(uint8_t mask) {
    vzlab_pl_write(VZLAB_PL_GPIO, (uint32_t)mask);
}

static inline uint8_t vzlab_get_switches(void) {
    return (uint8_t)(vzlab_pl_read(VZLAB_PL_INPUTS) & 0xFFu);
}

static inline uint8_t vzlab_get_buttons(void) {
    return (uint8_t)((vzlab_pl_read(VZLAB_PL_INPUTS) >> 8u) & 0x1Fu);
}

#endif /* VZLAB_BARE_H */
