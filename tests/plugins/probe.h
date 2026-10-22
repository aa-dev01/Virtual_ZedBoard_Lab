#ifndef VZLAB_TEST_PROBE_H
#define VZLAB_TEST_PROBE_H
#include <vzlab/plugin_v1.h>
/* Test-only optional extension, not a production ABI capability. */
typedef struct probe_stats {
    uint64_t created, destroyed, connected, resets, starts, dispatches, stops;
    uint64_t mutations, before, after, observed_reset, checksum, records;
    uint64_t driver, pin, timer_cookies[16], timer_times[16], timer_count;
    int32_t codes[16];
} probe_stats;
typedef struct probe_api {
    vzlab_header header;
    void (*snapshot)(void*, probe_stats*);
    void (*totals)(probe_stats*);
    vzlab_status (*outside_read)(void*);
} probe_api;
#endif
