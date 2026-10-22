#include <vzlab/plugin_v1.h>
#include <stdlib.h>

typedef struct sink { const vzlab_host_v1* h; vzlab_pin input; vzlab_driver output; uint32_t phase; } sink;
static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    sink* s;
    if (!h || !d || !out || h->header.abi_major != 1 || h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        d->header.abi_major != 1 || d->header.struct_bytes < sizeof(*d)) return VZLAB_E_ABI;
    s = (sink*)calloc(1, sizeof(*s)); if (!s) return VZLAB_E_CAPACITY;
    s->h = h; *out = s; return VZLAB_OK;
}
static vzlab_status connect(void* state) {
    sink* s = (sink*)state;
    vzlab_status status = s->h->resolve(s->h->context, "sda", 1, VZLAB_READ | VZLAB_SUBSCRIBE, &s->input);
    if (status) return status;
    return s->h->bind(s->h->context, "sda", 1, VZLAB_OPEN_DRAIN, &s->output);
}
static vzlab_status output(sink* s, uint32_t enable) {
#ifdef VZLAB_STUCK_LOW
    enable = 1; /* Deliberately broken test build. */
#endif
    /* Explicit o=0, oe=enable, i=resolved input. OE zero contributes Z. */
    vzlab_logic64 value = {0, 0, enable ? 0 : 1, 1, 0};
    return s->h->drive(s->h->context, s->output, &value);
}
static vzlab_status reset(void* state) { sink* s = (sink*)state; s->phase = 0; return output(s, 0); }
static vzlab_status start(void* state) { sink* s = (sink*)state; return s->h->timer_set(s->h->context, 1, 7); }
static vzlab_status dispatch(void* state, const vzlab_batch_v1* batch) {
    sink* s = (sink*)state; uint32_t n;
    if (!batch || batch->header.abi_major != 1 || batch->header.struct_bytes < sizeof(*batch) ||
        batch->header.flags || batch->stride < sizeof(vzlab_event) || batch->stride % 8 || batch->count > 4096 ||
        (batch->count && (!batch->events || (uintptr_t)batch->events % 8))) return VZLAB_E_ABI;
    for (n = 0; n < batch->count; ++n) {
        const vzlab_event* e = (const vzlab_event*)((const unsigned char*)batch->events + (size_t)n * batch->stride);
        if (e->flags) return VZLAB_E_ARGUMENT;
        if (e->kind == VZLAB_EVENT_TIMER) {
            vzlab_logic64 input; vzlab_message message = {0}; vzlab_status status;
            if (e->cookie != 1) return VZLAB_E_ARGUMENT;
            status = s->h->read(s->h->context, s->input, &input); if (status) return status;
            ++s->phase;
            status = output(s, s->phase & 1); if (status) return status;
            message.type = 1; message.cookie = s->phase; message.value.logic = input;
            status = s->h->publish(s->h->context, &message); if (status) return status;
            if (s->phase < 4) { status = s->h->timer_set(s->h->context, 1, 5); if (status) return status; }
        } else if (e->kind != VZLAB_EVENT_PIN || e->target != s->input) return VZLAB_E_ARGUMENT;
    }
    return VZLAB_OK;
}
static vzlab_status stop(void* state) { (void)state; return VZLAB_OK; }
static void destroy(void* state) { free(state); }
static const vzlab_plugin_v1 api = {VZLAB_HEADER(vzlab_plugin_v1), "vzlab.sample.open-drain/1", create, connect,
    reset, start, dispatch, stop, destroy, NULL};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
