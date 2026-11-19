/* Digilent Pmod OLED (SSD1306 128x32) 4-wire SPI plugin. Strict C11, public ABI only. */
#include <vzlab/pmod_oled_ext_v1.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct oled_device {
    const vzlab_host_v1* h;
    vzlab_pin reset;
    vzlab_pin cs;
    vzlab_pin mosi;
    vzlab_pin sclk;
    vzlab_pin dc;
    vzlab_pin res;
    vzlab_pin vbat;
    vzlab_pin vdd;

    uint32_t display_on;
    uint32_t inverted;
    uint32_t entire_on;
    uint32_t contrast;
    uint32_t addr_mode;
    uint32_t col_start;
    uint32_t col_end;
    uint32_t page_start;
    uint32_t page_end;
    uint32_t page;
    uint32_t col;
    uint32_t start_line;
    uint32_t display_offset;
    uint32_t seg_remap;
    uint32_t com_scan_dec;
    uint32_t charge_pump;
    uint32_t vdd_on;
    uint32_t vbat_on;
    uint32_t power_seq_faults;
    uint32_t fault_count;
    uint32_t published_faults;
    uint64_t frame_seq;

    uint32_t cmd_opcode;
    uint32_t cmd_expect;
    uint32_t cmd_have;
    uint8_t cmd_args[2];

    uint32_t bits;
    uint32_t shift;
    uint32_t last_sclk;
    uint32_t last_sclk_valid;
    uint32_t last_cs;
    uint32_t pins_synced;

    vzlab_logic64 pin_reset;
    vzlab_logic64 pin_cs;
    vzlab_logic64 pin_mosi;
    vzlab_logic64 pin_sclk;
    vzlab_logic64 pin_dc;
    vzlab_logic64 pin_res;
    vzlab_logic64 pin_vbat;
    vzlab_logic64 pin_vdd;

    uint8_t gddram[VZLAB_OLED_GDDRAM_BYTES];
} oled_device;

static int pin_is_known(const vzlab_logic64* v) {
    return v->x_mask == 0u && v->z_mask == 0u;
}

static int pin_is_high(const vzlab_logic64* v) {
    return pin_is_known(v) && (v->bits & 1u) != 0u;
}

static int pin_is_low(const vzlab_logic64* v) {
    return pin_is_known(v) && (v->bits & 1u) == 0u;
}

static void reset_controller_regs(oled_device* s) {
    int visual_changed = (s->display_on != 0u || s->inverted != 0u ||
                          s->entire_on != 0u || s->contrast != 0x7Fu ||
                          s->charge_pump != 0u || s->start_line != 0u ||
                          s->display_offset != 0u || s->seg_remap != 0u ||
                          s->com_scan_dec != 0u);
    s->display_on = 0u;
    s->inverted = 0u;
    s->entire_on = 0u;
    s->contrast = 0x7Fu;
    s->addr_mode = 2u;
    s->col_start = 0u;
    s->col_end = VZLAB_OLED_WIDTH - 1u;
    s->page_start = 0u;
    s->page_end = VZLAB_OLED_PAGES - 1u;
    s->page = 0u;
    s->col = 0u;
    s->start_line = 0u;
    s->display_offset = 0u;
    s->seg_remap = 0u;
    s->com_scan_dec = 0u;
    s->charge_pump = 0u;
    s->cmd_opcode = 0u;
    s->cmd_expect = 0u;
    s->cmd_have = 0u;
    s->bits = 0u;
    s->shift = 0u;
    if (visual_changed) {
        s->frame_seq += 1u;
    }
}

static vzlab_status publish_power_fault(oled_device* s, uint32_t fault_bit) {
    s->power_seq_faults |= fault_bit;
    s->fault_count += 1u;
    if (s->published_faults < 64u) {
        vzlab_message msg;
        vzlab_status st;
        memset(&msg, 0, sizeof(msg));
        msg.type = 1u;
        msg.flags = 0u;
        msg.cookie = (uint64_t)fault_bit;
        msg.value.u64 = (uint64_t)s->fault_count;
        st = s->h->publish(s->h->context, &msg);
        if (st != VZLAB_OK) {
            return st;
        }
        s->published_faults += 1u;
    }
    return VZLAB_OK;
}

static void handle_command_byte(oled_device* s, uint8_t byte) {
    if (s->cmd_expect > 0u) {
        s->cmd_args[s->cmd_have] = byte;
        s->cmd_have += 1u;
        if (s->cmd_have < s->cmd_expect) {
            return;
        }
        s->cmd_expect = 0u;
        s->cmd_have = 0u;
        switch (s->cmd_opcode) {
            case 0x81u:
                s->contrast = (uint32_t)s->cmd_args[0];
                s->frame_seq += 1u;
                break;
            case 0x20u:
                s->addr_mode = (s->cmd_args[0] <= 2u) ? (uint32_t)s->cmd_args[0] : 2u;
                break;
            case 0x21u: {
                uint32_t cs = (uint32_t)(s->cmd_args[0] & 0x7Fu);
                uint32_t ce = (uint32_t)(s->cmd_args[1] & 0x7Fu);
                if (cs > ce) {
                    uint32_t tmp = cs;
                    cs = ce;
                    ce = tmp;
                }
                s->col_start = cs;
                s->col_end = ce;
                s->col = cs;
                break;
            }
            case 0x22u: {
                uint32_t ps = (uint32_t)(s->cmd_args[0] & 0x03u);
                uint32_t pe = (uint32_t)(s->cmd_args[1] & 0x03u);
                if (ps > pe) {
                    uint32_t tmp = ps;
                    ps = pe;
                    pe = tmp;
                }
                s->page_start = ps;
                s->page_end = pe;
                s->page = ps;
                break;
            }
            case 0x8Du:
                s->charge_pump = (s->cmd_args[0] == 0x14u) ? 1u : 0u;
                s->frame_seq += 1u;
                break;
            case 0xD3u:
                s->display_offset = (uint32_t)(s->cmd_args[0] & 0x3Fu);
                s->frame_seq += 1u;
                break;
            case 0xA8u:
            case 0xD5u:
            case 0xD9u:
            case 0xDAu:
            case 0xDBu:
                break;
            default:
                break;
        }
        return;
    }

    if (byte <= 0x0Fu) {
        s->col = (s->col & 0x70u) | (uint32_t)(byte & 0x0Fu);
        return;
    }
    if (byte >= 0x10u && byte <= 0x1Fu) {
        s->col = (s->col & 0x0Fu) | ((uint32_t)(byte & 0x07u) << 4u);
        return;
    }
    if (byte >= 0x40u && byte <= 0x7Fu) {
        s->start_line = (uint32_t)(byte & 0x3Fu);
        s->frame_seq += 1u;
        return;
    }
    if (byte >= 0xB0u && byte <= 0xB3u) {
        s->page = (uint32_t)(byte & 0x03u);
        return;
    }

    switch (byte) {
        case 0xAEu:
            s->display_on = 0u;
            s->frame_seq += 1u;
            break;
        case 0xAFu:
            s->display_on = 1u;
            s->frame_seq += 1u;
            break;
        case 0xA4u:
            s->entire_on = 0u;
            s->frame_seq += 1u;
            break;
        case 0xA5u:
            s->entire_on = 1u;
            s->frame_seq += 1u;
            break;
        case 0xA6u:
            s->inverted = 0u;
            s->frame_seq += 1u;
            break;
        case 0xA7u:
            s->inverted = 1u;
            s->frame_seq += 1u;
            break;
        case 0xA0u:
        case 0xA1u:
            s->seg_remap = (uint32_t)(byte & 1u);
            s->frame_seq += 1u;
            break;
        case 0xC0u:
            s->com_scan_dec = 0u;
            s->frame_seq += 1u;
            break;
        case 0xC8u:
            s->com_scan_dec = 1u;
            s->frame_seq += 1u;
            break;
        case 0x81u:
        case 0x20u:
        case 0x8Du:
        case 0xA8u:
        case 0xD3u:
        case 0xD5u:
        case 0xD9u:
        case 0xDAu:
        case 0xDBu:
            s->cmd_opcode = (uint32_t)byte;
            s->cmd_expect = 1u;
            s->cmd_have = 0u;
            break;
        case 0x21u:
        case 0x22u:
            s->cmd_opcode = (uint32_t)byte;
            s->cmd_expect = 2u;
            s->cmd_have = 0u;
            break;
        case 0xE3u:
        default:
            break;
    }
}

static void handle_data_byte(oled_device* s, uint8_t byte) {
    const uint32_t p = s->page & 0x03u;
    const uint32_t phys_col = s->seg_remap ? (127u - (s->col & 0x7Fu)) : (s->col & 0x7Fu);
    s->cmd_expect = 0u;
    s->cmd_have = 0u;
    s->gddram[p * VZLAB_OLED_WIDTH + phys_col] = byte;
    s->frame_seq += 1u;

    if (s->addr_mode == 0u) {
        if (s->col >= s->col_end) {
            s->col = s->col_start;
            s->page = (s->page >= s->page_end) ? s->page_start : (s->page + 1u);
        } else {
            s->col += 1u;
        }
    } else if (s->addr_mode == 1u) {
        if (s->page >= s->page_end) {
            s->page = s->page_start;
            s->col = (s->col >= s->col_end) ? s->col_start : (s->col + 1u);
        } else {
            s->page += 1u;
        }
    } else {
        s->col = (s->col + 1u) & 0x7Fu;
    }
}

static void update_sclk_state(oled_device* s) {
    if (pin_is_known(&s->pin_sclk)) {
        s->last_sclk = (uint32_t)(s->pin_sclk.bits & 1u);
        s->last_sclk_valid = 1u;
    } else {
        s->bits = 0u;
        s->shift = 0u;
        s->last_sclk = 0u;
        s->last_sclk_valid = 0u;
    }
}

static vzlab_status sync_shadow_pins(oled_device* s) {
    vzlab_status st;
    st = s->h->read(s->h->context, s->reset, &s->pin_reset); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->cs, &s->pin_cs); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->mosi, &s->pin_mosi); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->sclk, &s->pin_sclk); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->dc, &s->pin_dc); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->res, &s->pin_res); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->vbat, &s->pin_vbat); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->vdd, &s->pin_vdd); if (st != VZLAB_OK) return st;
    s->pins_synced = 1u;
    return VZLAB_OK;
}

static vzlab_status process_pin_state(oled_device* s) {
    vzlab_status st;
    uint32_t old_vdd = s->vdd_on;
    uint32_t old_vbat = s->vbat_on;
    uint32_t new_vdd = pin_is_known(&s->pin_vdd) ? (pin_is_low(&s->pin_vdd) ? 1u : 0u) : old_vdd;
    uint32_t new_vbat = pin_is_known(&s->pin_vbat) ? (pin_is_low(&s->pin_vbat) ? 1u : 0u) : old_vbat;
    uint32_t fault_vbat_before_vdd = (!old_vbat && new_vbat && !old_vdd) ? 1u : 0u;
    uint32_t fault_vdd_off_before_vbat = (old_vdd && !new_vdd && old_vbat) ? 1u : 0u;

    /* Commit updated rail levels before any publish() call so capacity/error returns
     * never double-count the same rail edge. */
    s->vdd_on = new_vdd;
    s->vbat_on = new_vbat;

    if (fault_vbat_before_vdd) {
        st = publish_power_fault(s, VZLAB_OLED_FAULT_VBAT_BEFORE_VDD);
        if (st != VZLAB_OK) {
            return st;
        }
    }
    if (fault_vdd_off_before_vbat) {
        st = publish_power_fault(s, VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT);
        if (st != VZLAB_OK) {
            return st;
        }
    }

    /* Active-low RES# resets SSD1306 controller registers while preserving GDDRAM & faults */
    if (pin_is_low(&s->pin_res)) {
        reset_controller_regs(s);
        s->last_cs = pin_is_low(&s->pin_cs) ? 0u : 1u;
        update_sclk_state(s);
        return VZLAB_OK;
    }

    /* SSD1306 4-wire SPI controller active only when reset==1, res==1, vdd_on==1 */
    if (!pin_is_high(&s->pin_reset) || !pin_is_high(&s->pin_res) || s->vdd_on == 0u) {
        s->bits = 0u;
        s->shift = 0u;
        s->last_cs = pin_is_low(&s->pin_cs) ? 0u : 1u;
        update_sclk_state(s);
        return VZLAB_OK;
    }

    if (!pin_is_low(&s->pin_cs)) {
        s->bits = 0u;
        s->shift = 0u;
        s->last_cs = 1u;
        update_sclk_state(s);
        return VZLAB_OK;
    }

    if (s->last_cs != 0u) {
        s->bits = 0u;
        s->shift = 0u;
    }

    if (!pin_is_known(&s->pin_sclk)) {
        s->bits = 0u;
        s->shift = 0u;
        s->last_cs = 0u;
        s->last_sclk = 0u;
        s->last_sclk_valid = 0u;
        return VZLAB_OK;
    }

    if (pin_is_high(&s->pin_sclk) && s->last_sclk_valid != 0u && s->last_sclk == 0u) {
        if (pin_is_known(&s->pin_mosi) && pin_is_known(&s->pin_dc)) {
            s->shift = ((s->shift << 1u) | (uint32_t)(s->pin_mosi.bits & 1u)) & 0xFFu;
            s->bits += 1u;
            if (s->bits == 8u) {
                uint8_t byte = (uint8_t)s->shift;
                s->bits = 0u;
                s->shift = 0u;
                if ((s->pin_dc.bits & 1u) == 0u) {
                    handle_command_byte(s, byte);
                } else {
                    handle_data_byte(s, byte);
                }
            }
        }
    }

    s->last_cs = 0u;
    s->last_sclk = (uint32_t)(s->pin_sclk.bits & 1u);
    s->last_sclk_valid = 1u;
    return VZLAB_OK;
}

static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    oled_device* s;
    if (!out) {
        return VZLAB_E_ABI;
    }
    *out = NULL;
    if (!h || !d ||
        h->header.abi_major != 1u ||
        h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        h->header.flags != 0u ||
        !h->resolve || !h->read || !h->publish ||
        d->header.abi_major != 1u ||
        d->header.struct_bytes < sizeof(*d) ||
        d->header.flags != 0u) {
        return VZLAB_E_ABI;
    }
    s = (oled_device*)calloc(1u, sizeof(*s));
    if (!s) {
        return VZLAB_E_CAPACITY;
    }
    s->h = h;
    reset_controller_regs(s);
    s->frame_seq = 0u;
    s->last_cs = 1u;
    s->last_sclk = 0u;
    s->last_sclk_valid = 0u;
    s->pins_synced = 0u;
    *out = s;
    return VZLAB_OK;
}

static vzlab_status connect(void* p) {
    oled_device* s = (oled_device*)p;
    const char* names[8] = {"reset", "cs", "mosi", "sclk", "dc", "res", "vbat", "vdd"};
    vzlab_pin* pins[8];
    unsigned i;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    pins[0] = &s->reset;
    pins[1] = &s->cs;
    pins[2] = &s->mosi;
    pins[3] = &s->sclk;
    pins[4] = &s->dc;
    pins[5] = &s->res;
    pins[6] = &s->vbat;
    pins[7] = &s->vdd;
    for (i = 0u; i < 8u; ++i) {
        vzlab_status st = s->h->resolve(
            s->h->context, names[i], 1u, VZLAB_READ | VZLAB_SUBSCRIBE, pins[i]);
        if (st != VZLAB_OK) {
            return st;
        }
    }
    return VZLAB_OK;
}

static vzlab_status reset(void* p) {
    oled_device* s = (oled_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    reset_controller_regs(s);
    memset(s->gddram, 0, sizeof(s->gddram));
    s->vdd_on = 0u;
    s->vbat_on = 0u;
    s->power_seq_faults = 0u;
    s->fault_count = 0u;
    s->published_faults = 0u;
    s->frame_seq = 0u;
    st = sync_shadow_pins(s);
    if (st != VZLAB_OK) {
        return st;
    }
    s->last_cs = pin_is_low(&s->pin_cs) ? 0u : 1u;
    update_sclk_state(s);
    return VZLAB_OK;
}

static vzlab_status start(void* p) {
    oled_device* s = (oled_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    st = sync_shadow_pins(s);
    if (st != VZLAB_OK) {
        return st;
    }
    if (pin_is_known(&s->pin_vdd)) {
        s->vdd_on = pin_is_low(&s->pin_vdd) ? 1u : 0u;
    }
    if (pin_is_known(&s->pin_vbat)) {
        s->vbat_on = pin_is_low(&s->pin_vbat) ? 1u : 0u;
    }
    s->last_cs = pin_is_low(&s->pin_cs) ? 0u : 1u;
    update_sclk_state(s);
    return VZLAB_OK;
}

static vzlab_status dispatch(void* p, const vzlab_batch_v1* b) {
    oled_device* s = (oled_device*)p;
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
        if (e->kind != VZLAB_EVENT_PIN || e->flags != 0u ||
            (e->target != s->reset && e->target != s->cs && e->target != s->mosi &&
             e->target != s->sclk && e->target != s->dc && e->target != s->res &&
             e->target != s->vbat && e->target != s->vdd)) {
            return VZLAB_E_ARGUMENT;
        }
    }

    if (s->pins_synced == 0u) {
        st = sync_shadow_pins(s);
        if (st != VZLAB_OK) {
            return st;
        }
        s->last_cs = pin_is_low(&s->pin_cs) ? 0u : 1u;
        update_sclk_state(s);
    }

    if (b->count == 0u) {
        st = sync_shadow_pins(s);
        if (st != VZLAB_OK) {
            return st;
        }
        return process_pin_state(s);
    }

    for (i = 0u; i < b->count; ++i) {
        const vzlab_event* e = (const vzlab_event*)(
            (const unsigned char*)b->events + (size_t)i * b->stride);
        if (e->target == s->reset) {
            s->pin_reset = e->value.logic;
        } else if (e->target == s->cs) {
            s->pin_cs = e->value.logic;
        } else if (e->target == s->mosi) {
            s->pin_mosi = e->value.logic;
        } else if (e->target == s->sclk) {
            s->pin_sclk = e->value.logic;
        } else if (e->target == s->dc) {
            s->pin_dc = e->value.logic;
        } else if (e->target == s->res) {
            s->pin_res = e->value.logic;
        } else if (e->target == s->vbat) {
            s->pin_vbat = e->value.logic;
        } else if (e->target == s->vdd) {
            s->pin_vdd = e->value.logic;
        }

        st = process_pin_state(s);
        if (st != VZLAB_OK) {
            return st;
        }
    }

    return VZLAB_OK;
}

static vzlab_status stop(void* p) {
    (void)p;
    return VZLAB_OK;
}

static void destroy(void* p) {
    free(p);
}

static vzlab_status read_state(void* instance, vzlab_pmod_oled_state_v1* out) {
    const oled_device* s = (const oled_device*)instance;
    if (!s || !out) {
        return VZLAB_E_ARGUMENT;
    }
    if (out->struct_bytes < sizeof(*out)) {
        return VZLAB_E_ABI;
    }
    out->struct_bytes = (uint32_t)sizeof(*out);
    out->width = VZLAB_OLED_WIDTH;
    out->height = VZLAB_OLED_HEIGHT;
    out->display_on = s->display_on;
    out->inverted = s->inverted;
    out->entire_on = s->entire_on;
    out->contrast = s->contrast;
    out->addr_mode = s->addr_mode;
    out->page = s->page;
    out->col = s->col;
    out->vdd_on = s->vdd_on;
    out->vbat_on = s->vbat_on;
    out->charge_pump = s->charge_pump;
    out->power_seq_faults = s->power_seq_faults;
    out->fault_count = s->fault_count;
    out->start_line = (uint8_t)(s->start_line & 0x3Fu);
    out->com_scan_desc = (uint8_t)(s->com_scan_dec ? 1u : 0u);
    out->display_offset = (uint8_t)(s->display_offset & 0x3Fu);
    out->seg_remap = (uint8_t)(s->seg_remap ? 1u : 0u);
    out->frame_seq = s->frame_seq;
    memcpy(out->gddram, s->gddram, VZLAB_OLED_GDDRAM_BYTES);
    return VZLAB_OK;
}

static const vzlab_pmod_oled_ext_v1 oled_ext_v1 = {
    (uint32_t)sizeof(vzlab_pmod_oled_ext_v1),
    1u,
    read_state
};

static const void* extension(const char* name) {
    if (!name) {
        return NULL;
    }
    return strcmp(name, VZLAB_PMOD_OLED_EXT_V1) == 0 ? &oled_ext_v1 : NULL;
}

static const vzlab_plugin_v1 api = {
    VZLAB_HEADER(vzlab_plugin_v1),
    "vzlab.pmod.oled/1",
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
