/* Fresh C11 fault-injection fixtures, intentionally not production devices. */
#include "probe.h"
#include <stdlib.h>
#include <string.h>

typedef struct probe {
    const vzlab_host_v1* h;
    char mode[40];
    vzlab_pin pin, reset, trigger;
    vzlab_driver driver, sda, foreign;
    const vzlab_host_v1* foreign_host;
    probe_stats stats;
} probe;
static probe_stats total;
static vzlab_driver previous, retired;
static const vzlab_host_v1* previous_host;
static int mode(probe* p, const char* text) { return strcmp(p->mode, text) == 0; }
static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* descriptor, void** out) {
    probe* p;
    if (!h || h->header.abi_major != 1 || h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES || !descriptor || !out) return VZLAB_E_ABI;
    if (descriptor->configuration && strcmp(descriptor->configuration, "fail-create") == 0) return VZLAB_E_PLUGIN;
    if (descriptor->configuration && strcmp(descriptor->configuration, "empty-create") == 0) return VZLAB_OK;
    p = (probe*)calloc(1, sizeof(*p)); if (!p) return VZLAB_E_CAPACITY;
    p->h = h;
    if (descriptor->configuration) {
        strncpy(p->mode, descriptor->configuration, sizeof(p->mode) - 1);
    }
    ++total.created; p->stats.created = 1; *out = p; return VZLAB_OK;
}
static vzlab_status connect(void* state) {
    probe* p = (probe*)state; const vzlab_host_v1* h = p->h; vzlab_status s;
    vzlab_pin untouched = UINT64_C(0x12345678);
    p->stats.codes[0] = h->resolve(h->context, "reset_n", 8, VZLAB_READ, &untouched);
    p->stats.codes[1] = h->resolve(h->context, "reset_n", 1, VZLAB_READ | VZLAB_SUBSCRIBE, &untouched);
    if (untouched != UINT64_C(0x12345678)) return VZLAB_E_PLUGIN;
    s = h->bind(h->context, "probe", 1, VZLAB_PUSH_PULL, &p->driver); if (s) return s;
    p->stats.driver = p->driver;
    if (mode(p, "fail-connect")) { retired = p->driver; return h->resolve(h->context, "missing", 1, VZLAB_READ, &untouched); }
    s = h->resolve(h->context, "probe", 1, VZLAB_READ | VZLAB_SUBSCRIBE, &p->pin); if (s) return s;
    p->stats.pin = p->pin;
    s = h->resolve(h->context, "reset_n", 1, VZLAB_READ, &p->reset); if (s) return s;
    if (mode(p, "dynamic-timer") || mode(p, "dynamic-zero")) {
        s = h->resolve(h->context, "trigger", 1, VZLAB_READ | VZLAB_SUBSCRIBE, &p->trigger); if (s) return s;
    }
    s = h->bind(h->context, "sda", 1, (mode(p, "unknown") || mode(p, "released") || mode(p, "contention")) ? VZLAB_PUSH_PULL : VZLAB_OPEN_DRAIN, &p->sda);
    if (s) return s;
    p->foreign = previous; p->foreign_host = previous_host;
    previous = p->driver; previous_host = h;
    ++total.connected; p->stats.connected = 1;
    return VZLAB_OK;
}
static vzlab_status stage_failure(probe* p) {
    vzlab_logic64 one = {1, 0, 0, 1, 0}, low = {0, 0, 0, 1, 0}; vzlab_message m = {0}; vzlab_status s;
    s = p->h->drive(p->h->context, p->driver, &one); if (s) return s;
    s = p->h->drive(p->h->context, p->sda, &low); if (s) return s;
    if (mode(p, "fail-dispatch")) { s = p->h->timer_cancel(p->h->context, 99); if (s) return s; }
    s = p->h->timer_set(p->h->context, 88, 9); if (s) return s;
    m.cookie = 999; s = p->h->publish(p->h->context, &m); if (s) return s;
    ++p->stats.mutations;
    return VZLAB_E_PLUGIN;
}
static vzlab_status reset(void* state) {
    probe* p = (probe*)state; vzlab_logic64 value;
    vzlab_status s = p->h->read(p->h->context, p->reset, &value); if (s) return s;
    ++p->stats.resets; p->stats.observed_reset = value.bits;
    if (value.bits || value.x_mask || value.z_mask) return VZLAB_E_PLUGIN;
    if (mode(p, "fail-reset")) return stage_failure(p);
    return VZLAB_OK;
}
static vzlab_status start(void* state) {
    probe* p = (probe*)state; const vzlab_host_v1* h = p->h; vzlab_status s;
    vzlab_logic64 value = {0, 0, 0, 1, 0}; vzlab_pin untouched = 123;
    ++p->stats.starts;
    if (mode(p, "checks")) {
        p->stats.codes[2] = h->drive(h->context, 0, &value);
        p->stats.codes[3] = h->drive(h->context, p->driver ^ (UINT64_C(1) << 32), &value);
        p->stats.codes[4] = h->drive(h->context, p->pin, &value);
        p->stats.codes[5] = h->read(h->context, p->driver, &value);
        value.width = 8; p->stats.codes[6] = h->drive(h->context, p->driver, &value);
        value.width = 1; value.x_mask = value.z_mask = 1;
        p->stats.codes[7] = h->drive(h->context, p->driver, &value);
        value.x_mask = value.z_mask = 0; value.bits = 1;
        p->stats.codes[8] = h->drive(h->context, p->sda, &value);
        p->stats.codes[9] = h->resolve(h->context, "probe", 1, VZLAB_READ, &untouched);
        p->stats.codes[10] = h->timer_set(h->context, 1, UINT64_MAX);
        if (untouched != 123) return VZLAB_E_PLUGIN;
        return VZLAB_OK;
    }
    if (mode(p, "stale")) { p->stats.codes[2] = h->drive(h->context, retired, &value); return VZLAB_OK; }
    if (mode(p, "foreign")) {
        p->stats.codes[2] = h->drive(h->context, p->foreign, &value);
        p->stats.codes[3] = p->foreign_host->drive(p->foreign_host->context, p->foreign, &value);
        return VZLAB_OK;
    }
    if (mode(p, "fail-start")) return stage_failure(p);
    if (mode(p, "timers")) {
        s = h->timer_set(h->context, 11, 5); if (s) return s;
        s = h->timer_set(h->context, 22, 5); if (s) return s;
        s = h->timer_set(h->context, 33, 10); if (s) return s;
        s = h->timer_cancel(h->context, 33); if (s) return s;
        p->stats.codes[2] = h->timer_cancel(h->context, 999);
        return h->timer_set(h->context, 44, 0);
    }
    if (mode(p, "timer-limit")) {
        s = h->timer_set(h->context, 1, 3); if (s) return s;
        p->stats.codes[2] = h->timer_set(h->context, 2, 4);
        s = h->timer_cancel(h->context, 1); if (s) return s;
        return h->timer_set(h->context, 2, 4);
    }
    if (mode(p, "publication-limit")) {
        vzlab_message m = {0}; m.cookie = 101;
        s = h->publish(h->context, &m); if (s) return s;
        m.cookie = 102; p->stats.codes[2] = h->publish(h->context, &m); return VZLAB_OK;
    }
    if (mode(p, "fail-dispatch")) { s = h->timer_set(h->context, 99, 20); if (s) return s; }
    if (mode(p, "quiet") || mode(p, "batch") || mode(p, "stop-failure") || mode(p, "dynamic-timer") || mode(p, "dynamic-zero")) return VZLAB_OK;
    return h->timer_set(h->context, 11, mode(p, "postedge") ? 5 : 3);
}
static vzlab_status dispatch(void* state, const vzlab_batch_v1* batch) {
    probe* p = (probe*)state; const vzlab_host_v1* h = p->h; uint32_t n;
    if (!batch || batch->header.abi_major != 1 || batch->header.flags || batch->header.struct_bytes < sizeof(*batch) ||
        batch->stride < sizeof(vzlab_event) || batch->stride % 8 || batch->count > 4096 ||
        (batch->count && (!batch->events || (uintptr_t)batch->events % 8))) return VZLAB_E_ABI;
    ++p->stats.dispatches;
    for (n = 0; n < batch->count; ++n) {
        const vzlab_event* e = (const vzlab_event*)((const unsigned char*)batch->events + (size_t)n * batch->stride);
        vzlab_status s; vzlab_logic64 value = {1, 0, 0, 1, 0}, readback; vzlab_message m = {0};
        if (mode(p, "batch")) { ++p->stats.records; p->stats.checksum += e->cookie; continue; }
        if (e->kind != VZLAB_EVENT_TIMER) {
            if (e->target == p->trigger && e->value.logic.bits == 1) {
                s = h->timer_set(h->context, 77, mode(p, "dynamic-zero") ? 0 : 2); if (s) return s;
            }
            continue;
        }
        if (p->stats.timer_count < 16) {
            p->stats.timer_cookies[p->stats.timer_count] = e->cookie;
            p->stats.timer_times[p->stats.timer_count++] = e->time_ps;
        }
        if (mode(p, "fail-dispatch")) return stage_failure(p);
        if (mode(p, "oscillate")) return h->timer_set(h->context, 11, 0);
        if (mode(p, "unknown") || mode(p, "released") || mode(p, "contention")) {
            value.bits = mode(p, "contention") ? 1 : 0;
            value.x_mask = mode(p, "unknown") ? 1 : 0;
            value.z_mask = mode(p, "released") ? 1 : 0;
            return h->drive(h->context, p->sda, &value);
        }
        if (mode(p, "reads") && e->cookie == 11) {
            s = h->drive(h->context, p->driver, &value); if (s) return s;
            s = h->read(h->context, p->pin, &readback); if (s) return s;
            p->stats.before = readback.bits;
            return h->timer_set(h->context, 22, 0);
        }
        if (mode(p, "reads")) { s = h->read(h->context, p->pin, &readback); if (s) return s; p->stats.after = readback.bits; }
        if (mode(p, "capacity") && e->cookie == 11) {
            s = h->drive(h->context, p->driver, &value); if (s) return s;
            s = h->timer_set(h->context, 99, 9); if (s) return s;
            p->stats.codes[2] = h->publish(h->context, &m); return VZLAB_OK;
        }
        if (mode(p, "postedge") || mode(p, "dynamic-zero")) return h->drive(h->context, p->driver, &value);
        if (mode(p, "timers") && e->cookie == 11) { s = h->drive(h->context, p->driver, &value); if (s) return s; }
        if (!mode(p, "capacity")) {
            s = h->read(h->context, p->pin, &readback); if (s) return s;
            m.cookie = e->cookie; m.value.logic = readback;
            s = h->publish(h->context, &m); if (s) return s;
        }
    }
    return VZLAB_OK;
}
static vzlab_status stop(void* state) {
    probe* p = (probe*)state; ++p->stats.stops; ++total.stops;
    return mode(p, "stop-failure") ? VZLAB_E_PLUGIN : VZLAB_OK;
}
static void destroy(void* state) { ++total.destroyed; free(state); }
static void snapshot(void* state, probe_stats* out) { *out = ((probe*)state)->stats; }
static void totals(probe_stats* out) { *out = total; }
static vzlab_status outside_read(void* state) { probe* p = (probe*)state; vzlab_logic64 value; return p->h->read(p->h->context, p->pin, &value); }
static const probe_api inspect = {VZLAB_HEADER(probe_api), snapshot, totals, outside_read};
static const void* extension(const char* name) { return strcmp(name, "vzlab.test.probe/1") == 0 ? &inspect : NULL; }
#ifdef PROBE_PREFIX
#define PROBE_HEADER {1, 77, VZLAB_PLUGIN_REQUIRED_BYTES, 0}
#else
#define PROBE_HEADER VZLAB_HEADER(vzlab_plugin_v1)
#endif
static const vzlab_plugin_v1 api = {PROBE_HEADER, "vzlab.test.probe/1", create, connect,
    reset, start, dispatch, stop, destroy, extension};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
