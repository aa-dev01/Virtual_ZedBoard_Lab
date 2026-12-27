/* Digilent Pmod SSD (Dual 7-Segment Display) POV persistence plugin. Strict C11, public ABI only. */
#include <vzlab/pmod_ssd_ext_v1.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { SSD_DECAY_COOKIE = 1u, SSD_CAT_IDX = 7u, SSD_PIN_COUNT = 8u };

static const uint64_t kSsdDecayPeriodPs = 2000000000ULL;
static const double kTauRisePs = 100000.0;
static const double kTauDecayPs = 16000000000.0;
static const double kDecaySnapThreshold = 0.5 / 65535.0;
static const uint64_t kMuxActiveWindowPs = 64000000000ULL;
static const char* const kPinNames[SSD_PIN_COUNT] = {"aa", "ab", "ac", "ad", "ae", "af", "ag", "cat"};

typedef struct ssd_state {
    uint8_t pins_synced, active_cat, cat_known, prev_cat_known, prev_cat;
    uint8_t digit_seg_mask[2], has_edge_time[2], cached_active_cat, cached_digit_mask[2];
    uint32_t cached_flags;
    uint64_t last_edge_time_ps[2], last_cat_toggle_ps, last_time_ps, cat_toggle_count, mux_period_ps, frame_seq;
    double intensity[2][7];
    uint16_t cached_q16[2][7];
} ssd_state;

typedef struct ssd_device {
    const vzlab_host_v1* h;
    vzlab_pin pins[SSD_PIN_COUNT];
    vzlab_logic64 vals[SSD_PIN_COUNT];
    uint8_t timer_armed;
    ssd_state st;
} ssd_device;

static int pin_known(const vzlab_logic64* v) { return v->x_mask == 0u && v->z_mask == 0u; }
static int pin_high(const vzlab_logic64* v) { return pin_known(v) && (v->bits & 1u) != 0u; }

static uint8_t current_seg_mask(const ssd_device* s) {
    uint8_t mask = 0u;
    for (unsigned i = 0u; i < 7u; ++i)
        if (pin_high(&s->vals[i])) mask |= (uint8_t)(1u << i);
    return mask;
}

static uint16_t quantize_intensity(double v) {
    if (v <= 0.0) return 0u;
    if (v >= 1.0) return 65535u;
    long q = lround(v * 65535.0);
    return (uint16_t)(q < 0L ? 0L : (q > 65535L ? 65535L : q));
}

static void refresh_snapshot(ssd_device* s, int allow_seq_bump) {
    ssd_state* st = &s->st;
    uint16_t q16[2][7];
    uint32_t flags = VZLAB_PMOD_SSD_STATE_VALID;
    for (unsigned d = 0u; d < 2u; ++d) {
        int glow = 0;
        for (unsigned seg = 0u; seg < 7u; ++seg) {
            q16[d][seg] = quantize_intensity(st->intensity[d][seg]);
            glow |= (q16[d][seg] != 0u);
        }
        if (st->pins_synced && st->cat_known && d == st->active_cat) st->digit_seg_mask[d] = current_seg_mask(s);
        else if (!glow) st->digit_seg_mask[d] = 0u;
    }
    if (st->cat_known && st->active_cat) flags |= VZLAB_PMOD_SSD_STATE_CAT_HIGH;
    if (st->cat_toggle_count >= 2u && st->last_time_ps >= st->last_cat_toggle_ps &&
        (st->last_time_ps - st->last_cat_toggle_ps) <= kMuxActiveWindowPs)
        flags |= VZLAB_PMOD_SSD_STATE_MUX_ACTIVE;

    int changed = (flags != st->cached_flags || st->active_cat != st->cached_active_cat ||
                   memcmp(st->digit_seg_mask, st->cached_digit_mask, 2u) != 0 ||
                   memcmp(q16, st->cached_q16, sizeof(q16)) != 0);
    st->cached_flags = flags;
    st->cached_active_cat = st->active_cat;
    memcpy(st->cached_digit_mask, st->digit_seg_mask, 2u);
    memcpy(st->cached_q16, q16, sizeof(q16));
    if (allow_seq_bump && changed) st->frame_seq += 1u;
}

static void integrate_to(ssd_device* s, uint64_t target_ps) {
    ssd_state* st = &s->st;
    if (target_ps <= st->last_time_ps) return;
    double dt = (double)(target_ps - st->last_time_ps);
    double decay_rise = (dt / kTauRisePs > 60.0) ? 0.0 : exp(-dt / kTauRisePs);
    double decay_fall = (dt / kTauDecayPs > 60.0) ? 0.0 : exp(-dt / kTauDecayPs);
    for (unsigned d = 0u; d < 2u; ++d) {
        for (unsigned seg = 0u; seg < 7u; ++seg) {
            int on = st->pins_synced && st->cat_known && d == st->active_cat && pin_high(&s->vals[seg]);
            double v = on ? (1.0 - (1.0 - st->intensity[d][seg]) * decay_rise)
                          : (st->intensity[d][seg] * decay_fall);
            if (!on && v < kDecaySnapThreshold) v = 0.0;
            st->intensity[d][seg] = (v < 0.0) ? 0.0 : (v > 1.0 ? 1.0 : v);
        }
    }
    st->last_time_ps = target_ps;
}

static void apply_cat(ssd_device* s, uint64_t time_ps, int count_toggle) {
    ssd_state* st = &s->st;
    if (!pin_known(&s->vals[SSD_CAT_IDX])) { st->cat_known = 0u; st->prev_cat_known = 0u; return; }
    uint8_t next = (uint8_t)(s->vals[SSD_CAT_IDX].bits & 1u);
    st->active_cat = next;
    st->cat_known = 1u;
    if (count_toggle && st->prev_cat_known && next != st->prev_cat) {
        st->cat_toggle_count += 1u;
        st->last_cat_toggle_ps = time_ps;
        if (st->has_edge_time[next] && time_ps >= st->last_edge_time_ps[next])
            st->mux_period_ps = time_ps - st->last_edge_time_ps[next];
        st->has_edge_time[next] = 1u;
        st->last_edge_time_ps[next] = time_ps;
    }
    st->prev_cat = next;
    st->prev_cat_known = 1u;
}

static vzlab_status sync_pins(ssd_device* s) {
    for (unsigned i = 0u; i < SSD_PIN_COUNT; ++i) {
        vzlab_status r = s->h->read(s->h->context, s->pins[i], &s->vals[i]);
        if (r != VZLAB_OK) return r;
    }
    s->st.pins_synced = 1u;
    return VZLAB_OK;
}

static vzlab_status sync_timer(ssd_device* s) {
    int need = (s->st.cat_known && current_seg_mask(s) != 0u);
    for (unsigned d = 0u; !need && d < 2u; ++d)
        for (unsigned seg = 0u; seg < 7u; ++seg)
            if (s->st.cached_q16[d][seg] != 0u) need = 1;
    if (need && !s->timer_armed) {
        vzlab_status r = s->h->timer_set(s->h->context, SSD_DECAY_COOKIE, kSsdDecayPeriodPs);
        if (r != VZLAB_OK) return r;
        s->timer_armed = 1u;
    } else if (!need && s->timer_armed) {
        vzlab_status r = s->h->timer_cancel(s->h->context, SSD_DECAY_COOKIE);
        if (r != VZLAB_OK && r != VZLAB_E_NOT_FOUND) return r;
        s->timer_armed = 0u;
    }
    return VZLAB_OK;
}

static int find_pin(const ssd_device* s, vzlab_pin target) {
    for (int i = 0; i < (int)SSD_PIN_COUNT; ++i)
        if (s->pins[i] == target) return i;
    return -1;
}

static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    if (!out) return VZLAB_E_ABI;
    *out = NULL;
    if (!h || !d || h->header.abi_major != 1u || h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        h->header.flags != 0u || !h->resolve || !h->read || !h->timer_set || !h->timer_cancel ||
        d->header.abi_major != 1u || d->header.struct_bytes < sizeof(*d) || d->header.flags != 0u)
        return VZLAB_E_ABI;
    ssd_device* s = (ssd_device*)calloc(1u, sizeof(*s));
    if (!s) return VZLAB_E_CAPACITY;
    s->h = h;
    s->st.cached_flags = VZLAB_PMOD_SSD_STATE_VALID;
    *out = s;
    return VZLAB_OK;
}

static vzlab_status connect(void* p) {
    ssd_device* s = (ssd_device*)p;
    if (!s) return VZLAB_E_ARGUMENT;
    for (unsigned i = 0u; i < SSD_PIN_COUNT; ++i) {
        vzlab_status r = s->h->resolve(s->h->context, kPinNames[i], 1u, VZLAB_READ | VZLAB_SUBSCRIBE, &s->pins[i]);
        if (r != VZLAB_OK) return r;
    }
    return VZLAB_OK;
}

static vzlab_status reset(void* p) {
    ssd_device* s = (ssd_device*)p;
    if (!s) return VZLAB_E_ARGUMENT;
    if (s->timer_armed) {
        vzlab_status r = s->h->timer_cancel(s->h->context, SSD_DECAY_COOKIE);
        if (r != VZLAB_OK && r != VZLAB_E_NOT_FOUND) return r;
        s->timer_armed = 0u;
    }
    memset(&s->st, 0, sizeof(s->st));
    s->st.cached_flags = VZLAB_PMOD_SSD_STATE_VALID;
    vzlab_status r = sync_pins(s);
    if (r != VZLAB_OK) return r;
    apply_cat(s, 0u, 0);
    refresh_snapshot(s, 0);
    return VZLAB_OK;
}

static vzlab_status start(void* p) {
    ssd_device* s = (ssd_device*)p;
    if (!s) return VZLAB_E_ARGUMENT;
    vzlab_status r = sync_pins(s);
    if (r != VZLAB_OK) return r;
    apply_cat(s, s->st.last_time_ps, 0);
    refresh_snapshot(s, 0);
    return sync_timer(s);
}

static const vzlab_event* batch_at(const vzlab_batch_v1* b, uint32_t i) {
    return (const vzlab_event*)((const unsigned char*)b->events + (size_t)i * b->stride);
}

static vzlab_status dispatch(void* p, const vzlab_batch_v1* b) {
    ssd_device* s = (ssd_device*)p;
    if (!s) return VZLAB_E_ARGUMENT;
    if (!b || b->header.abi_major != 1u || b->header.struct_bytes < sizeof(*b) || b->header.flags != 0u ||
        b->stride < sizeof(vzlab_event) || (b->stride % 8u) != 0u || b->count > 4096u ||
        (b->count != 0u && (!b->events || ((uintptr_t)b->events % 8u) != 0u)))
        return VZLAB_E_ABI;
    for (uint32_t i = 0u; i < b->count; ++i) {
        const vzlab_event* e = batch_at(b, i);
        if (e->flags != 0u) return VZLAB_E_ARGUMENT;
        if (e->kind == VZLAB_EVENT_TIMER ? (e->cookie != SSD_DECAY_COOKIE)
                                         : (e->kind != VZLAB_EVENT_PIN || find_pin(s, e->target) < 0))
            return VZLAB_E_ARGUMENT;
    }
    if (!s->st.pins_synced) {
        vzlab_status r = sync_pins(s);
        if (r != VZLAB_OK) return r;
        apply_cat(s, s->st.last_time_ps, 0);
    }
    if (b->count == 0u) {
        vzlab_status r = sync_pins(s);
        if (r != VZLAB_OK) return r;
        apply_cat(s, s->st.last_time_ps, 1);
        refresh_snapshot(s, 1);
        return sync_timer(s);
    }
    for (uint32_t i = 0u; i < b->count; ++i) {
        const vzlab_event* e = batch_at(b, i);
        integrate_to(s, e->time_ps);
        if (e->kind == VZLAB_EVENT_TIMER) s->timer_armed = 0u;
        else {
            int idx = find_pin(s, e->target);
            if (idx >= 0) {
                s->vals[idx] = e->value.logic;
                if (idx == (int)SSD_CAT_IDX) apply_cat(s, e->time_ps, 1);
            }
        }
        if (i + 1u == b->count || batch_at(b, i + 1u)->time_ps != e->time_ps) refresh_snapshot(s, 1);
    }
    return sync_timer(s);
}

static vzlab_status stop(void* p) {
    ssd_device* s = (ssd_device*)p;
    if (!s) return VZLAB_E_ARGUMENT;
    s->timer_armed = 0u;
    return VZLAB_OK;
}

static void destroy(void* p) { free(p); }

static vzlab_status ext_read_state(void* instance, vzlab_pmod_ssd_state_v1* out) {
    const ssd_device* s = (const ssd_device*)instance;
    if (!s || !out) return VZLAB_E_ARGUMENT;
    if (out->struct_bytes < sizeof(*out)) return VZLAB_E_ABI;
    out->struct_bytes = (uint32_t)sizeof(*out);
    out->flags = s->st.cached_flags;
    memcpy(out->digit_seg_mask, s->st.cached_digit_mask, 2u);
    out->active_cat = s->st.cached_active_cat;
    out->reserved0 = 0u;
    memcpy(out->seg_intensity_q16, s->st.cached_q16, sizeof(out->seg_intensity_q16));
    out->last_time_ps = s->st.last_time_ps;
    out->cat_toggle_count = s->st.cat_toggle_count;
    out->mux_period_ps = s->st.mux_period_ps;
    out->frame_seq = s->st.frame_seq;
    return VZLAB_OK;
}

static vzlab_status ext_advance_time(void* instance, uint64_t sim_time_ps) {
    ssd_device* s = (ssd_device*)instance;
    if (!s || sim_time_ps < s->st.last_time_ps) return VZLAB_E_ARGUMENT;
    if (sim_time_ps > s->st.last_time_ps) { integrate_to(s, sim_time_ps); refresh_snapshot(s, 1); }
    return VZLAB_OK;
}

static const vzlab_pmod_ssd_ext_v1 ssd_ext_v1 = {
    (uint32_t)sizeof(vzlab_pmod_ssd_ext_v1), 1u, ext_read_state, ext_advance_time
};
static const void* extension(const char* name) {
    return (name && strcmp(name, VZLAB_PMOD_SSD_EXT_V1) == 0) ? &ssd_ext_v1 : NULL;
}
static const vzlab_plugin_v1 api = {
    VZLAB_HEADER(vzlab_plugin_v1), "vzlab.pmod.ssd/1",
    create, connect, reset, start, dispatch, stop, destroy, extension
};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
