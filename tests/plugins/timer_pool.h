#ifndef VZLAB_TEST_TIMER_POOL_H
#define VZLAB_TEST_TIMER_POOL_H
#include <vzlab/plugin_v1.h>
/* Fresh test-only inspection extension; never a production ABI capability. */
typedef struct timer_pool_stats {
    uint64_t accepted, fired, last_time;
    int32_t status;
    uint32_t reserved;
} timer_pool_stats;
typedef struct timer_pool_totals {
    uint64_t created, destroyed, stops, retired_callbacks;
} timer_pool_totals;
typedef struct timer_pool_api {
    vzlab_header header;
    void (*snapshot)(void*, timer_pool_stats*);
    void (*totals)(timer_pool_totals*);
} timer_pool_api;
#endif
