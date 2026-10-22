/* Fresh C11 regression fixture derived from the PR #2 retirement contract.
 * Two independent instances share a DSO, not their host contexts or state. */
#include "timer_pool.h"
#include <stdlib.h>
#include <string.h>

typedef struct state {
    const vzlab_host_v1* h;
    vzlab_pin clk;
    int fill, zero, full;
    timer_pool_stats stats;
} state;
static timer_pool_totals total;
static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    state* s = (state*)calloc(1, sizeof(*s));
    if (!s) return VZLAB_E_CAPACITY;
    s->h = h;
    s->fill = strcmp(d->configuration, "fill") == 0;
    s->zero = strcmp(d->configuration, "observe-zero") == 0;
    s->full = strcmp(d->configuration, "observe-full") == 0;
    ++total.created; *out = s; return VZLAB_OK;
}
static vzlab_status connect(void* p) {
    state* s = (state*)p;
    return s->fill ? VZLAB_OK : s->h->resolve(s->h->context, "clk", 1, VZLAB_READ | VZLAB_SUBSCRIBE, &s->clk);
}
static vzlab_status reset(void* p) { (void)p; return VZLAB_OK; }
static vzlab_status start(void* p) {
    state* s = (state*)p; unsigned n;
    if (s->fill) for (n = 0; n < 64; ++n) {
        vzlab_status result = s->h->timer_set(s->h->context, n, 1000 + n);
        if (result) return result;
        ++s->stats.accepted;
    }
    return VZLAB_OK;
}
static vzlab_status dispatch(void* p, const vzlab_batch_v1* batch) {
    state* s = (state*)p; uint32_t n;
    if (s->fill) { ++total.retired_callbacks; return VZLAB_E_PLUGIN; }
    for (n = 0; n < batch->count; ++n) {
        const vzlab_event* e = (const vzlab_event*)((const unsigned char*)batch->events + (size_t)n * batch->stride);
        if (e->kind == VZLAB_EVENT_PIN && e->target == s->clk && e->value.logic.bits == 1 && !s->stats.accepted) {
            unsigned k, count = s->full ? 64 : 1;
            for (k = 0; k < count; ++k) {
                s->stats.status = s->h->timer_set(s->h->context, 99 + k, s->zero ? 0 : 2);
                if (s->stats.status) return s->stats.status;
                ++s->stats.accepted;
            }
        } else if (e->kind == VZLAB_EVENT_TIMER) {
            vzlab_message message = {0}; vzlab_status result;
            ++s->stats.fired; s->stats.last_time = e->time_ps;
            message.cookie = e->cookie;
            message.value.logic.bits = e->time_ps; message.value.logic.width = 64;
            result = s->h->publish(s->h->context, &message);
            if (result) return result;
        }
    }
    return VZLAB_OK;
}
static vzlab_status stop(void* p) { (void)p; ++total.stops; return VZLAB_OK; }
static void destroy(void* p) { ++total.destroyed; free(p); }
static void snapshot(void* p, timer_pool_stats* out) { *out = ((state*)p)->stats; }
static void totals(timer_pool_totals* out) { *out = total; }
static const timer_pool_api inspect = {VZLAB_HEADER(timer_pool_api), snapshot, totals};
static const void* extension(const char* name) { return strcmp(name, "vzlab.test.timer-pool/1") == 0 ? &inspect : NULL; }
static const vzlab_plugin_v1 api = {VZLAB_HEADER(vzlab_plugin_v1), "vzlab.test.timer-pool/1", create,
    connect, reset, start, dispatch, stop, destroy, extension};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
