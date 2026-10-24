// SPDX-License-Identifier: MIT
// Reuse the original UIO/bench monitor; substitute the explicitly two-CPU test.
#define VZLAB_DMA 1
#define vzlab_dma_test vzlab_smp_test
#define main vzlab_uio_main
#include "../linux/init.c"
#undef main
#include <sched.h>
int main(void){
    cpu_set_t mask;CPU_ZERO(&mask);CPU_SET(0,&mask);
    if(sched_setaffinity(0,sizeof(mask),&mask))fail("SMP_primary_affinity");
    return vzlab_uio_main();
}
