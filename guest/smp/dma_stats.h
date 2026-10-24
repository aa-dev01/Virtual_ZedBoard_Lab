/* SPDX-License-Identifier: MIT */
#ifndef VZLAB_SMP_DMA_STATS_H
#define VZLAB_SMP_DMA_STATS_H
#include <linux/types.h>
#include <linux/ioctl.h>
/* SMP qualification only, fixed-width read-only counters; no RAM addresses. */
struct vzlab_dma_stats {
    __u32 admitted,retired,active,max_active,contentions;
    __u32 irq_cpu[2],admitted_cpu[2];
};
#define VZLAB_DMA_STATS _IOR('V',0x22,struct vzlab_dma_stats)
#endif
