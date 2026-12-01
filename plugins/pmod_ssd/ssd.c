/* Digilent Pmod SSD (Dual 7-Segment Display) POV persistence plugin. Strict C11, public ABI only. */
#include <vzlab/pmod_ssd_ext_v1.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    SSD_DECAY_COOKIE = 1u
};

static const uint64_t kSsdDecayPeriodPs = 2000000000ULL; /* 2 ms */
static const double kTauRisePs = 100000.0;               /* 100 ns LED turn-on */
static const double kTauDecayPs = 16000000000.0;         /* 16 ms POV decay */
static const double kDecaySnapThreshold = 0.5 / 65535.0;
static const uint64_t kMuxActiveWindowPs = 64000000000ULL; /* 64 ms */

typedef struct ssd_device {
    const vzlab_host_v1* h;
    vzlab_pin seg_pins[7]; /* aa..ag */
    vzlab_pin cat_pin;
    vzlab_logic64 seg_val[7];
    vzlab_logic64 cat_val;

    uint8_t pins_synced;
    uint8_t active_cat;
    uint8_t cat_known;
    uint8_t prev_cat_known;
    uint8_t prev_cat;
    uint8_t timer_armed;
    uint8_t digit_seg_mask[2];

    uint8_t has_edge_time[2];
    uint64_t last_edge_time_ps[2];
    uint64_t last_cat_toggle_ps;
    uint64_t last_time_ps;
    uint64_t cat_toggle_count;
    uint64_t mux_period_ps;
    uint64_t frame_seq;

    double intensity[2][7];
    uint16_t cached_q16[2][7];
    uint32_t cached_flags;
    uint8_t cached_active_cat;
    uint8_t cached_digit_mask[2];
} ssd_device;

static int pin_is_known(const vzlab_logic64* v) {
    return v->x_mask == 0u && v->z_mask == 0u;
}

static int pin_is_high(const vzlab_logic64* v) {
    return pin_is_known(v) && (v->bits & 1u) != 0u;
}

static uint8_t current_seg_mask(const ssd_device* s) {
    uint8_t mask = 0u;
    unsigned i;
    for (i = 0u; i < 7u; ++i) {
        if (pin_is_high(&s->seg_val[i])) {
            mask |= (uint8_t)(1u << i);
        }
    }
    return mask;
}

static uint16_t quantize_intensity(double v) {
    long q;
    if (v <= 0.0) {
        return 0u;
    }
    if (v >= 1.0) {
        return 65535u;
    }
    q = lround(v * 65535.0);
    if (q < 0L) {
        q = 0L;
    }
    if (q > 65535L) {
        q = 65535L;
    }
    return (uint16_t)q;
}

static void refresh_snapshot_and_seq(ssd_device* s, int allow_seq_bump) {
    uint16_t q16[2][7];
    uint32_t flags = VZLAB_PMOD_SSD_STATE_VALID;
    unsigned d;
    unsigned seg;
    int changed = 0;

    for (d = 0u; d < 2u; ++d) {
        int any_digit_glow = 0;
        for (seg = 0u; seg < 7u; ++seg) {
            q16[d][seg] = quantize_intensity(s->intensity[d][seg]);
            if (q16[d][seg] != 0u) {
                any_digit_glow = 1;
            }
        }
        if (s->pins_synced != 0u && s->cat_known != 0u && d == s->active_cat) {
            s->digit_seg_mask[d] = current_seg_mask(s);
        } else if (!any_digit_glow) {
            s->digit_seg_mask[d] = 0u;
        }
    }

    if (s->cat_known != 0u && s->active_cat != 0u) {
        flags |= VZLAB_PMOD_SSD_STATE_CAT_HIGH;
    }
    if (s->cat_toggle_count >= 2u &&
        s->last_time_ps >= s->last_cat_toggle_ps &&
        (s->last_time_ps - s->last_cat_toggle_ps) <= kMuxActiveWindowPs) {
        flags |= VZLAB_PMOD_SSD_STATE_MUX_ACTIVE;
    }

    if (flags != s->cached_flags ||
        s->active_cat != s->cached_active_cat ||
        s->digit_seg_mask[0] != s->cached_digit_mask[0] ||
        s->digit_seg_mask[1] != s->cached_digit_mask[1] ||
        memcmp(q16, s->cached_q16, sizeof(q16)) != 0) {
        changed = 1;
    }

    s->cached_flags = flags;
    s->cached_active_cat = s->active_cat;
    s->cached_digit_mask[0] = s->digit_seg_mask[0];
    s->cached_digit_mask[1] = s->digit_seg_mask[1];
    memcpy(s->cached_q16, q16, sizeof(q16));

    if (allow_seq_bump && changed) {
        s->frame_seq += 1u;
    }
}

static void integrate_to(ssd_device* s, uint64_t target_time_ps) {
    uint64_t dt_ps;
    double x_rise;
    double decay_rise;
    double x_decay;
    double decay_fall;
    unsigned d;
    unsigned seg;

    if (target_time_ps <= s->last_time_ps) {
        return;
    }
    dt_ps = target_time_ps - s->last_time_ps;
    x_rise = (double)dt_ps / kTauRisePs;
    decay_rise = (x_rise > 60.0) ? 0.0 : exp(-x_rise);
    x_decay = (double)dt_ps / kTauDecayPs;
    decay_fall = (x_decay > 60.0) ? 0.0 : exp(-x_decay);

    for (d = 0u; d < 2u; ++d) {
        for (seg = 0u; seg < 7u; ++seg) {
            int charging = (s->pins_synced != 0u &&
                            s->cat_known != 0u &&
                            d == (unsigned)s->active_cat &&
                            pin_is_high(&s->seg_val[seg]));
            double v;
            if (charging) {
                v = 1.0 - (1.0 - s->intensity[d][seg]) * decay_rise;
                if (v < 0.0) {
                    v = 0.0;
                }
                if (v > 1.0) {
                    v = 1.0;
                }
            } else {
                v = s->intensity[d][seg] * decay_fall;
                if (v < kDecaySnapThreshold) {
                    v = 0.0;
                }
                if (v > 1.0) {
                    v = 1.0;
                }
            }
            s->intensity[d][seg] = v;
        }
    }
    s->last_time_ps = target_time_ps;
}

static void apply_cat_state(ssd_device* s, uint64_t event_time_ps, int count_toggle) {
    if (pin_is_known(&s->cat_val)) {
        uint8_t next_cat = (uint8_t)(s->cat_val.bits & 1u);
        s->active_cat = next_cat;
        s->cat_known = 1u;
        if (count_toggle && s->prev_cat_known != 0u && next_cat != s->prev_cat) {
            s->cat_toggle_count += 1u;
            s->last_cat_toggle_ps = event_time_ps;
            if (s->has_edge_time[next_cat] != 0u &&
                event_time_ps >= s->last_edge_time_ps[next_cat]) {
                s->mux_period_ps = event_time_ps - s->last_edge_time_ps[next_cat];
            }
            s->has_edge_time[next_cat] = 1u;
            s->last_edge_time_ps[next_cat] = event_time_ps;
        }
        s->prev_cat = next_cat;
        s->prev_cat_known = 1u;
    } else {
        s->cat_known = 0u;
        s->prev_cat_known = 0u;
    }
}

static vzlab_status sync_shadow_pins(ssd_device* s) {
    vzlab_status st;
    unsigned i;
    for (i = 0u; i < 7u; ++i) {
        st = s->h->read(s->h->context, s->seg_pins[i], &s->seg_val[i]);
        if (st != VZLAB_OK) {
            return st;
        }
    }
    st = s->h->read(s->h->context, s->cat_pin, &s->cat_val);
    if (st != VZLAB_OK) {
        return st;
    }
    s->pins_synced = 1u;
    return VZLAB_OK;
}

static vzlab_status sync_decay_timer(ssd_device* s) {
    int any_glow = 0;
    int any_active = (s->cat_known != 0u && current_seg_mask(s) != 0u);
    unsigned d;
    unsigned seg;
    vzlab_status st;

    for (d = 0u; d < 2u; ++d) {
        for (seg = 0u; seg < 7u; ++seg) {
            if (s->cached_q16[d][seg] != 0u) {
                any_glow = 1;
                break;
            }
        }
        if (any_glow) {
            break;
        }
    }

    if (any_glow || any_active) {
        if (s->timer_armed == 0u) {
            st = s->h->timer_set(s->h->context, SSD_DECAY_COOKIE, kSsdDecayPeriodPs);
            if (st != VZLAB_OK) {
                return st;
            }
            s->timer_armed = 1u;
        }
    } else if (s->timer_armed != 0u) {
        st = s->h->timer_cancel(s->h->context, SSD_DECAY_COOKIE);
        if (st != VZLAB_OK && st != VZLAB_E_NOT_FOUND) {
            return st;
        }
        s->timer_armed = 0u;
    }
    return VZLAB_OK;
}

static void reset_internal_state(ssd_device* s) {
    s->pins_synced = 0u;
    s->active_cat = 0u;
    s->cat_known = 0u;
    s->prev_cat_known = 0u;
    s->prev_cat = 0u;
    s->digit_seg_mask[0] = 0u;
    s->digit_seg_mask[1] = 0u;
    s->has_edge_time[0] = 0u;
    s->has_edge_time[1] = 0u;
    s->last_edge_time_ps[0] = 0u;
    s->last_edge_time_ps[1] = 0u;
    s->last_cat_toggle_ps = 0u;
    s->last_time_ps = 0u;
    s->cat_toggle_count = 0u;
    s->mux_period_ps = 0u;
    s->frame_seq = 0u;
    memset(s->intensity, 0, sizeof(s->intensity));
    memset(s->cached_q16, 0, sizeof(s->cached_q16));
    s->cached_flags = VZLAB_PMOD_SSD_STATE_VALID;
    s->cached_active_cat = 0u;
    s->cached_digit_mask[0] = 0u;
    s->cached_digit_mask[1] = 0u;
}

static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    ssd_device* s;
    if (!out) {
        return VZLAB_E_ABI;
    }
    *out = NULL;
    if (!h || !d ||
        h->header.abi_major != 1u ||
        h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        h->header.flags != 0u ||
        !h->resolve || !h->read || !h->timer_set || !h->timer_cancel ||
        d->header.abi_major != 1u ||
        d->header.struct_bytes < sizeof(*d) ||
        d->header.flags != 0u) {
        return VZLAB_E_ABI;
    }
    s = (ssd_device*)calloc(1u, sizeof(*s));
    if (!s) {
        return VZLAB_E_CAPACITY;
    }
    s->h = h;
    reset_internal_state(s);
    *out = s;
    return VZLAB_OK;
}

static vzlab_status connect(void* p) {
    ssd_device* s = (ssd_device*)p;
    static const char* const seg_names[7] = {"aa", "ab", "ac", "ad", "ae", "af", "ag"};
    unsigned i;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    for (i = 0u; i < 7u; ++i) {
        st = s->h->resolve(
            s->h->context, seg_names[i], 1u, VZLAB_READ | VZLAB_SUBSCRIBE, &s->seg_pins[i]);
        if (st != VZLAB_OK) {
            return st;
        }
    }
    st = s->h->resolve(s->h->context, "cat", 1u, VZLAB_READ | VZLAB_SUBSCRIBE, &s->cat_pin);
    if (st != VZLAB_OK) {
        return st;
    }
    return VZLAB_OK;
}

static vzlab_status reset(void* p) {
    ssd_device* s = (ssd_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    if (s->timer_armed != 0u) {
        st = s->h->timer_cancel(s->h->context, SSD_DECAY_COOKIE);
        if (st != VZLAB_OK && st != VZLAB_E_NOT_FOUND) {
            return st;
        }
        s->timer_armed = 0u;
    }
    reset_internal_state(s);
    st = sync_shadow_pins(s);
    if (st != VZLAB_OK) {
        return st;
    }
    apply_cat_state(s, 0u, 0);
    refresh_snapshot_and_seq(s, 0);
    return VZLAB_OK;
}

static vzlab_status start(void* p) {
    ssd_device* s = (ssd_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    st = sync_shadow_pins(s);
    if (st != VZLAB_OK) {
        return st;
    }
    apply_cat_state(s, s->last_time_ps, 0);
    refresh_snapshot_and_seq(s, 0);
    return sync_decay_timer(s);
}

static int is_valid_pin_target(const ssd_device* s, vzlab_pin target) {
    unsigned i;
    if (target == s->cat_pin) {
        return 1;
    }
    for (i = 0u; i < 7u; ++i) {
        if (target == s->seg_pins[i]) {
            return 1;
        }
    }
    return 0;
}

static vzlab_status dispatch(void* p, const vzlab_batch_v1* b) {
    ssd_device* s = (ssd_device*)p;
    vzlab_status st;
    uint32_t i;

    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    if (!b || b->header.abi_major != 1u || b->header.struct_bytes < sizeof(*b) ||
        b->header.flags != 0u || b->stride < sizeof(vzlab_event) || (b->stride % 8u) != 0u ||
        b->count > 4096u ||
        (b->count != 0u && (!b->events || ((uintptr_t)b->events % 8u) != 0u))) {
        return VZLAB_E_ABI;
    }
    for (i = 0u; i < b->count; ++i) {
        const vzlab_event* e = (const vzlab_event*)(
            (const unsigned char*)b->events + (size_t)i * b->stride);
        if (e->flags != 0u) {
            return VZLAB_E_ARGUMENT;
        }
        if (e->kind == VZLAB_EVENT_TIMER) {
            if (e->cookie != SSD_DECAY_COOKIE) {
                return VZLAB_E_ARGUMENT;
            }
        } else if (e->kind == VZLAB_EVENT_PIN) {
            if (!is_valid_pin_target(s, e->target)) {
                return VZLAB_E_ARGUMENT;
            }
        } else {
            return VZLAB_E_ARGUMENT;
        }
    }

    if (s->pins_synced == 0u) {
        st = sync_shadow_pins(s);
        if (st != VZLAB_OK) {
            return st;
        }
        apply_cat_state(s, s->last_time_ps, 0);
    }

    if (b->count == 0u) {
        st = sync_shadow_pins(s);
        if (st != VZLAB_OK) {
            return st;
        }
        apply_cat_state(s, s->last_time_ps, 1);
        refresh_snapshot_and_seq(s, 1);
        return sync_decay_timer(s);
    }

    for (i = 0u; i < b->count; ++i) {
        const vzlab_event* e = (const vzlab_event*)(
            (const unsigned char*)b->events + (size_t)i * b->stride);
        const int at_time_boundary =
            (i + 1u == b->count) ||
            (((const vzlab_event*)((const unsigned char*)b->events + (size_t)(i + 1u) * b->stride))->time_ps !=
             e->time_ps);
        integrate_to(s, e->time_ps);
        if (e->kind == VZLAB_EVENT_TIMER) {
            s->timer_armed = 0u;
        } else {
            unsigned j;
            if (e->target == s->cat_pin) {
                s->cat_val = e->value.logic;
                apply_cat_state(s, e->time_ps, 1);
            } else {
                for (j = 0u; j < 7u; ++j) {
                    if (e->target == s->seg_pins[j]) {
                        s->seg_val[j] = e->value.logic;
                        break;
                    }
                }
            }
        }
        if (at_time_boundary) {
            refresh_snapshot_and_seq(s, 1);
        }
    }

    return sync_decay_timer(s);
}

static vzlab_status stop(void* p) {
    ssd_device* s = (ssd_device*)p;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    /* Teardown callback: host invalidates timers; never invoke host services here. */
    s->timer_armed = 0u;
    return VZLAB_OK;
}

static void destroy(void* p) {
    free(p);
}

/* Extension API (NEVER invokes host callbacks!) */
static vzlab_status ext_read_state(void* instance, vzlab_pmod_ssd_state_v1* out) {
    const ssd_device* s = (const ssd_device*)instance;
    if (!s || !out) {
        return VZLAB_E_ARGUMENT;
    }
    if (out->struct_bytes < sizeof(*out)) {
        return VZLAB_E_ABI;
    }
    out->struct_bytes = (uint32_t)sizeof(*out);
    out->flags = s->cached_flags;
    out->digit_seg_mask[0] = s->cached_digit_mask[0];
    out->digit_seg_mask[1] = s->cached_digit_mask[1];
    out->active_cat = s->cached_active_cat;
    out->reserved0 = 0u;
    memcpy(out->seg_intensity_q16, s->cached_q16, sizeof(out->seg_intensity_q16));
    out->last_time_ps = s->last_time_ps;
    out->cat_toggle_count = s->cat_toggle_count;
    out->mux_period_ps = s->mux_period_ps;
    out->frame_seq = s->frame_seq;
    return VZLAB_OK;
}

static vzlab_status ext_advance_time(void* instance, uint64_t sim_time_ps) {
    ssd_device* s = (ssd_device*)instance;
    if (!s || sim_time_ps < s->last_time_ps) {
        return VZLAB_E_ARGUMENT;
    }
    if (sim_time_ps > s->last_time_ps) {
        integrate_to(s, sim_time_ps);
        refresh_snapshot_and_seq(s, 1);
    }
    return VZLAB_OK;
}

static const vzlab_pmod_ssd_ext_v1 ssd_ext_v1 = {
    (uint32_t)sizeof(vzlab_pmod_ssd_ext_v1),
    1u,
    ext_read_state,
    ext_advance_time
};

static const void* extension(const char* name) {
    if (!name) {
        return NULL;
    }
    return strcmp(name, VZLAB_PMOD_SSD_EXT_V1) == 0 ? &ssd_ext_v1 : NULL;
}

static const vzlab_plugin_v1 api = {
    VZLAB_HEADER(vzlab_plugin_v1),
    "vzlab.pmod.ssd/1",
    create,
    connect,
    reset,
    start,
    dispatch,
    stop,
    destroy,
    extension
};

VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) {
    return &api;
}
