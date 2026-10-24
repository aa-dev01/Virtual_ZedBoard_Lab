/* SPDX-License-Identifier: MIT */
#ifndef VZLAB_DMA_UAPI_H
#define VZLAB_DMA_UAPI_H
#include <linux/types.h>
#include <linux/ioctl.h>
#define VZLAB_DMA_BUFFER 4096
/* Fixed-width ABI, no addresses/pointers/mmap. Whole buffers include sentinels. */
struct vzlab_dma_job {
    __u32 source_offset,destination_offset,length,tag;
    __u32 status,bytes,error,interrupts;
    __u64 elapsed_ns;
    __u8 source[VZLAB_DMA_BUFFER],destination[VZLAB_DMA_BUFFER];
};
#define VZLAB_DMA_RUN _IOWR('V', 0x21, struct vzlab_dma_job)
#endif
