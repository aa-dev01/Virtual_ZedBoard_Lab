/* Digilent Pmod ACL (ADXL345 3-axis accelerometer) SPI Mode 3 + I2C plugin.
 * Strict C11, public ABI only. */
#include <vzlab/pmod_acl_ext_v1.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    ACL_REG_DEVID          = 0x00u,
    ACL_REG_THRESH_TAP     = 0x1Du,
    ACL_REG_OFSX           = 0x1Eu,
    ACL_REG_OFSY           = 0x1Fu,
    ACL_REG_OFSZ           = 0x20u,
    ACL_REG_DUR            = 0x21u,
    ACL_REG_LATENT         = 0x22u,
    ACL_REG_WINDOW         = 0x23u,
    ACL_REG_THRESH_ACT     = 0x24u,
    ACL_REG_THRESH_INACT   = 0x25u,
    ACL_REG_TIME_INACT     = 0x26u,
    ACL_REG_ACT_INACT_CTL  = 0x27u,
    ACL_REG_THRESH_FF      = 0x28u,
    ACL_REG_TIME_FF        = 0x29u,
    ACL_REG_TAP_AXES       = 0x2Au,
    ACL_REG_ACT_TAP_STATUS = 0x2Bu,
    ACL_REG_BW_RATE        = 0x2Cu,
    ACL_REG_POWER_CTL      = 0x2Du,
    ACL_REG_INT_ENABLE     = 0x2Eu,
    ACL_REG_INT_MAP        = 0x2Fu,
    ACL_REG_INT_SOURCE     = 0x30u,
    ACL_REG_DATA_FORMAT    = 0x31u,
    ACL_REG_DATAX0         = 0x32u,
    ACL_REG_DATAX1         = 0x33u,
    ACL_REG_DATAY0         = 0x34u,
    ACL_REG_DATAY1         = 0x35u,
    ACL_REG_DATAZ0         = 0x36u,
    ACL_REG_DATAZ1         = 0x37u,
    ACL_REG_FIFO_CTL       = 0x38u,
    ACL_REG_FIFO_STATUS    = 0x39u
};

enum {
    ACL_INT_OVERRUN    = 0x01u,
    ACL_INT_WATERMARK  = 0x02u,
    ACL_INT_FREE_FALL  = 0x04u,
    ACL_INT_INACTIVITY = 0x08u,
    ACL_INT_ACTIVITY   = 0x10u,
    ACL_INT_DOUBLE_TAP = 0x20u,
    ACL_INT_SINGLE_TAP = 0x40u,
    ACL_INT_DATA_READY = 0x80u
};

enum {
    I2C_IGNORE = 0u,
    I2C_RX,
    I2C_SLAVE_ACK,
    I2C_TX,
    I2C_MASTER_ACK
};

enum {
    ACL_FIFO_CAP = 32u
};

typedef struct acl_sample {
    int16_t x;
    int16_t y;
    int16_t z;
    uint64_t seq;
} acl_sample;

typedef struct acl_device {
    const vzlab_host_v1* h;

    /* Resolved input pins */
    vzlab_pin pin_reset;
    vzlab_pin pin_cs;
    vzlab_pin pin_sdo;
    vzlab_pin pin_sda_sdi;
    vzlab_pin pin_scl_sclk;

    /* Bound output drivers */
    vzlab_driver drv_sdo;
    vzlab_driver drv_sda_sdi;
    vzlab_driver drv_int1;
    vzlab_driver drv_int2;

    /* Configuration */
    uint8_t i2c_addr_forced;
    uint8_t i2c_addr_cfg;

    /* ADXL345 registers */
    uint8_t thresh_tap;
    uint8_t ofsx;
    uint8_t ofsy;
    uint8_t ofsz;
    uint8_t dur;
    uint8_t latent;
    uint8_t window;
    uint8_t thresh_act;
    uint8_t thresh_inact;
    uint8_t time_inact;
    uint8_t act_inact_ctl;
    uint8_t thresh_ff;
    uint8_t time_ff;
    uint8_t tap_axes;
    uint8_t act_tap_status;
    uint8_t bw_rate;
    uint8_t power_ctl;
    uint8_t int_enable;
    uint8_t int_map;
    uint8_t int_source;
    uint8_t data_format;
    uint8_t fifo_ctl;

    /* Output interrupt levels */
    uint8_t int1_level;
    uint8_t int2_level;

    /* 32-level FIFO and coherent read snapshot */
    acl_sample fifo[ACL_FIFO_CAP];
    uint32_t fifo_head;
    uint32_t fifo_count;
    uint8_t fifo_triggered;
    uint64_t next_sample_seq;
    int16_t raw_x;
    int16_t raw_y;
    int16_t raw_z;
    int16_t read_latch_x;
    int16_t read_latch_y;
    int16_t read_latch_z;
    unsigned data_read_active;
    unsigned data_read_from_fifo;
    unsigned data_byte_completed;
    uint64_t read_latch_seq;

    /* Kinematic engine state */
    vzlab_pmod_acl_kinematics_v1 kin;
    double current_ax_g;
    double current_ay_g;
    double current_az_g;
    double sim_time_s;
    uint32_t sample_count;

    /* Event detector state */
    double ff_accum_s;
    double inact_accum_s;
    double prev_ax_g;
    double prev_ay_g;
    double prev_az_g;
    double inact_ref_x;
    double inact_ref_y;
    double inact_ref_z;
    uint8_t have_prev_sample;
    uint8_t tap_in_pulse;
    uint8_t tap_pulse_invalid;
    uint8_t tap_pulse_axes;
    uint8_t tap_waiting_second;
    double tap_pulse_s;
    double tap_since_first_s;
    double tap_start_since_first_s;

    /* Periodic timer state */
    uint8_t timer_armed;
    uint8_t timer_dirty;

    /* Bus edge tracking */
    uint32_t last_cs;
    uint32_t last_scl;
    uint32_t last_sda;

    /* SPI Mode 3 state */
    uint32_t spi_in_bits;
    uint32_t spi_in_shift;
    uint32_t spi_byte_idx;
    uint32_t spi_tx_bit;
    uint8_t spi_tx;
    uint8_t spi_need_tx;
    uint8_t spi_rw;
    uint8_t spi_mb;
    uint8_t spi_addr;

    /* I2C 7-bit open-drain state */
    uint8_t i2c_started;
    uint8_t i2c_active_addr;
    uint32_t i2c_phase;
    uint32_t i2c_next_phase;
    uint32_t i2c_kind;
    uint32_t i2c_bits;
    uint32_t i2c_shift;
    uint32_t i2c_ack;
    uint32_t i2c_ack_stage;
    uint32_t i2c_pending;
    uint8_t i2c_reg;
    uint8_t i2c_pending_reg;
    uint8_t i2c_pending_data;
    uint8_t i2c_tx;
} acl_device;

static const double kTwoPi = 6.28318530717958647692;

static int pin_is_known(const vzlab_logic64* v) {
    return v->x_mask == 0u && v->z_mask == 0u;
}

static int pin_is_high(const vzlab_logic64* v) {
    return pin_is_known(v) && (v->bits & 1u) != 0u;
}

static int pin_is_low(const vzlab_logic64* v) {
    return pin_is_known(v) && (v->bits & 1u) == 0u;
}

static vzlab_status drive_sdo(acl_device* s, uint32_t bit, uint32_t release) {
    vzlab_logic64 v;
    v.bits = release ? 0u : (uint64_t)(bit & 1u);
    v.x_mask = 0u;
    v.z_mask = release ? 1u : 0u;
    v.width = 1u;
    v.reserved = 0u;
    return s->h->drive(s->h->context, s->drv_sdo, &v);
}

static vzlab_status drive_sda_low(acl_device* s, uint32_t pull_low) {
    vzlab_logic64 v;
    v.bits = 0u;
    v.x_mask = 0u;
    v.z_mask = pull_low ? 0u : 1u;
    v.width = 1u;
    v.reserved = 0u;
    return s->h->drive(s->h->context, s->drv_sda_sdi, &v);
}

static vzlab_status drive_int(acl_device* s, vzlab_driver drv, uint8_t level) {
    vzlab_logic64 v;
    v.bits = level ? 1u : 0u;
    v.x_mask = 0u;
    v.z_mask = 0u;
    v.width = 1u;
    v.reserved = 0u;
    return s->h->drive(s->h->context, drv, &v);
}

static uint64_t bw_rate_period_ps(uint8_t bw_rate) {
    uint32_t code = (uint32_t)(bw_rate & 0x0Fu);
    return 312500000ULL << (15u - code);
}

static void compute_int_levels(acl_device* s) {
    uint8_t active_irqs = (uint8_t)(s->int_source & s->int_enable);
    uint8_t int1_active = ((active_irqs & (uint8_t)(~s->int_map)) != 0u) ? 1u : 0u;
    uint8_t int2_active = ((active_irqs & s->int_map) != 0u) ? 1u : 0u;
    uint8_t invert = ((s->data_format & 0x20u) != 0u) ? 1u : 0u;
    s->int1_level = (uint8_t)(int1_active ^ invert);
    s->int2_level = (uint8_t)(int2_active ^ invert);
}

static void refresh_live_int_bits(acl_device* s) {
    uint8_t mode = (uint8_t)((s->fifo_ctl >> 6u) & 0x03u);
    uint8_t samples = (uint8_t)(s->fifo_ctl & 0x1Fu);
    if (s->fifo_count > 0u) {
        s->int_source |= ACL_INT_DATA_READY;
    } else {
        s->int_source &= (uint8_t)~ACL_INT_DATA_READY;
    }
    if (mode != 0u && (samples == 0u || s->fifo_count >= samples)) {
        s->int_source |= ACL_INT_WATERMARK;
    } else {
        s->int_source &= (uint8_t)~ACL_INT_WATERMARK;
    }
    compute_int_levels(s);
}

static uint8_t trigger_pin_active(const acl_device* s) {
    uint8_t active_irqs = (uint8_t)(s->int_source & s->int_enable);
    if ((s->fifo_ctl & 0x20u) != 0u) {
        return ((active_irqs & s->int_map) != 0u) ? 1u : 0u;
    }
    return ((active_irqs & (uint8_t)(~s->int_map)) != 0u) ? 1u : 0u;
}

static uint8_t get_fifo_status(const acl_device* s) {
    uint8_t mode = (uint8_t)((s->fifo_ctl >> 6u) & 0x03u);
    uint8_t entries = (mode == 0u) ? 0u : (uint8_t)(s->fifo_count & 0x3Fu);
    return (uint8_t)((s->fifo_triggered ? 0x80u : 0x00u) | entries);
}

static void reset_spi_state(acl_device* s) {
    s->spi_in_bits = 0u;
    s->spi_in_shift = 0u;
    s->spi_byte_idx = 0u;
    s->spi_tx_bit = 0u;
    s->spi_tx = 0u;
    s->spi_need_tx = 0u;
    s->spi_rw = 0u;
    s->spi_mb = 0u;
    s->spi_addr = 0u;
}

static void reset_i2c_state(acl_device* s) {
    s->i2c_started = 0u;
    s->i2c_phase = I2C_IGNORE;
    s->i2c_next_phase = I2C_IGNORE;
    s->i2c_kind = 0u;
    s->i2c_bits = 0u;
    s->i2c_shift = 0u;
    s->i2c_ack = 0u;
    s->i2c_ack_stage = 0u;
    s->i2c_pending = 0u;
    s->i2c_pending_reg = 0u;
    s->i2c_pending_data = 0u;
    s->i2c_tx = 0u;
}

static void reset_default_kinematics(acl_device* s) {
    memset(&s->kin, 0, sizeof(s->kin));
    s->kin.struct_bytes = (uint32_t)sizeof(s->kin);
    s->kin.ax_g = 0.0;
    s->kin.ay_g = 0.0;
    s->kin.az_g = 1.0;
    s->current_ax_g = 0.0;
    s->current_ay_g = 0.0;
    s->current_az_g = 1.0;
    s->sim_time_s = 0.0;
}

static void reset_device_regs(acl_device* s) {
    s->thresh_tap = 0u;
    s->ofsx = 0u;
    s->ofsy = 0u;
    s->ofsz = 0u;
    s->dur = 0u;
    s->latent = 0u;
    s->window = 0u;
    s->thresh_act = 0u;
    s->thresh_inact = 0u;
    s->time_inact = 0u;
    s->act_inact_ctl = 0u;
    s->thresh_ff = 0u;
    s->time_ff = 0u;
    s->tap_axes = 0u;
    s->act_tap_status = 0u;
    s->bw_rate = 0x0Au;
    s->power_ctl = 0x00u;
    s->int_enable = 0x00u;
    s->int_map = 0x00u;
    s->int_source = 0x00u;
    s->data_format = 0x00u;
    s->fifo_ctl = 0x00u;

    memset(s->fifo, 0, sizeof(s->fifo));
    s->fifo_head = 0u;
    s->fifo_count = 0u;
    s->fifo_triggered = 0u;
    s->next_sample_seq = 1u;
    s->raw_x = 0;
    s->raw_y = 0;
    s->raw_z = 0;
    s->read_latch_x = 0;
    s->read_latch_y = 0;
    s->read_latch_z = 0;
    s->data_read_active = 0u;
    s->data_read_from_fifo = 0u;
    s->data_byte_completed = 0u;
    s->read_latch_seq = 0u;

    s->sample_count = 0u;
    s->ff_accum_s = 0.0;
    s->inact_accum_s = 0.0;
    s->prev_ax_g = 0.0;
    s->prev_ay_g = 0.0;
    s->prev_az_g = 0.0;
    s->inact_ref_x = 0.0;
    s->inact_ref_y = 0.0;
    s->inact_ref_z = 0.0;
    s->have_prev_sample = 0u;
    s->tap_in_pulse = 0u;
    s->tap_pulse_invalid = 0u;
    s->tap_pulse_axes = 0u;
    s->tap_waiting_second = 0u;
    s->tap_pulse_s = 0.0;
    s->tap_since_first_s = 0.0;
    s->tap_start_since_first_s = 0.0;

    s->timer_dirty = 0u;
    s->i2c_reg = 0u;

    reset_spi_state(s);
    reset_i2c_state(s);
    compute_int_levels(s);
}

static int16_t quantize_axis(const acl_device* s, double a_g, uint8_t ofs_u8) {
    uint32_t range = (uint32_t)(s->data_format & 0x03u);
    uint32_t full_res = ((s->data_format & 0x08u) != 0u) ? 1u : 0u;
    uint32_t justify = ((s->data_format & 0x04u) != 0u) ? 1u : 0u;
    int8_t ofs = (int8_t)ofs_u8;
    double lsb_per_g;
    int32_t min_raw;
    int32_t max_raw;
    double raw_d;
    int32_t clamped;

    if (full_res != 0u) {
        lsb_per_g = 256.0;
        min_raw = -(512 << range);
        max_raw = (512 << range) - 1;
    } else {
        lsb_per_g = 256.0 / (double)(1u << range);
        min_raw = -512;
        max_raw = 511;
    }

    raw_d = a_g * lsb_per_g + (double)ofs * (lsb_per_g / 64.0);
    if (isnan(raw_d)) {
        clamped = 0;
    } else if (raw_d >= (double)max_raw) {
        clamped = max_raw;
    } else if (raw_d <= (double)min_raw) {
        clamped = min_raw;
    } else {
        long long rounded = llround(raw_d);
        if (rounded > (long long)max_raw) {
            clamped = max_raw;
        } else if (rounded < (long long)min_raw) {
            clamped = min_raw;
        } else {
            clamped = (int32_t)rounded;
        }
    }

    if (justify != 0u) {
        uint32_t shift = 6u - (full_res ? range : 0u);
        uint16_t uval = (uint16_t)(int16_t)clamped;
        return (int16_t)(uint16_t)(uval << shift);
    }
    return (int16_t)clamped;
}

static void evaluate_detectors(acl_device* s, double ax, double ay, double az, double dt_s) {
    /* 1. FREE_FALL detector (per-axis logical AND: |ax|, |ay|, |az| < THRESH_FF) */
    if (s->thresh_ff > 0u) {
        double thresh_ff_g = (double)s->thresh_ff * 0.0625;
        if (fabs(ax) < thresh_ff_g && fabs(ay) < thresh_ff_g && fabs(az) < thresh_ff_g) {
            double req_s = (double)s->time_ff * 0.005;
            s->ff_accum_s += dt_s;
            if (s->time_ff == 0u || s->ff_accum_s >= req_s - 1e-12) {
                s->int_source |= ACL_INT_FREE_FALL;
            }
        } else {
            s->ff_accum_s = 0.0;
        }
    } else {
        s->ff_accum_s = 0.0;
    }

    /* 2. SINGLE_TAP / DOUBLE_TAP detector */
    if (s->tap_waiting_second != 0u) {
        if (s->latent == 0u || s->window == 0u) {
            s->tap_waiting_second = 0u;
        } else {
            double latent_s = (double)s->latent * 0.00125;
            double window_s = (double)s->window * 0.00125;
            s->tap_since_first_s += dt_s;
            if (s->tap_in_pulse == 0u && s->tap_since_first_s > latent_s + window_s + 1e-12) {
                s->tap_waiting_second = 0u;
            }
        }
    }

    if (s->thresh_tap > 0u && s->dur > 0u && (s->tap_axes & 0x07u) != 0u) {
        double thresh_tap_g = (double)s->thresh_tap * 0.0625;
        double dur_s = (double)s->dur * 0.000625;
        uint8_t hit_axes = 0u;

        if ((s->tap_axes & 0x04u) != 0u && fabs(ax) >= thresh_tap_g) {
            hit_axes |= 0x04u;
        }
        if ((s->tap_axes & 0x02u) != 0u && fabs(ay) >= thresh_tap_g) {
            hit_axes |= 0x02u;
        }
        if ((s->tap_axes & 0x01u) != 0u && fabs(az) >= thresh_tap_g) {
            hit_axes |= 0x01u;
        }

        if (hit_axes != 0u) {
            if (s->tap_in_pulse == 0u) {
                s->tap_in_pulse = 1u;
                s->tap_pulse_invalid = 0u;
                s->tap_pulse_s = dt_s;
                s->tap_pulse_axes = hit_axes;
                if (s->tap_waiting_second != 0u) {
                    s->tap_start_since_first_s = s->tap_since_first_s;
                }
            } else {
                s->tap_pulse_s += dt_s;
                s->tap_pulse_axes |= hit_axes;
            }
            if (s->tap_pulse_s > dur_s + 1e-12) {
                s->tap_pulse_invalid = 1u;
            }
        } else if (s->tap_in_pulse != 0u) {
            if (s->tap_pulse_invalid == 0u) {
                s->int_source |= ACL_INT_SINGLE_TAP;
                s->act_tap_status = (uint8_t)((s->act_tap_status & 0xF8u) | (s->tap_pulse_axes & 0x07u));
                if (s->tap_waiting_second != 0u && s->latent > 0u && s->window > 0u) {
                    double latent_s = (double)s->latent * 0.00125;
                    double window_s = (double)s->window * 0.00125;
                    if (s->tap_start_since_first_s >= latent_s - 1e-12 &&
                        s->tap_start_since_first_s <= latent_s + window_s + 1e-12) {
                        s->int_source |= ACL_INT_DOUBLE_TAP;
                        s->tap_waiting_second = 0u;
                    } else if (s->tap_start_since_first_s < latent_s - 1e-12 &&
                               (s->tap_axes & 0x08u) != 0u) {
                        s->tap_waiting_second = 0u;
                    }
                } else if (s->latent > 0u && s->window > 0u) {
                    s->tap_waiting_second = 1u;
                    s->tap_since_first_s = 0.0;
                } else {
                    s->tap_waiting_second = 0u;
                }
            }
            s->tap_in_pulse = 0u;
            s->tap_pulse_invalid = 0u;
            s->tap_pulse_s = 0.0;
            s->tap_pulse_axes = 0u;
        }
    } else {
        s->tap_in_pulse = 0u;
        s->tap_pulse_invalid = 0u;
        s->tap_waiting_second = 0u;
    }

    /* 3. ACTIVITY detector */
    if (s->thresh_act > 0u && (s->act_inact_ctl & 0x70u) != 0u) {
        double thresh_act_g = (double)s->thresh_act * 0.0625;
        uint32_t ac = ((s->act_inact_ctl & 0x80u) != 0u) ? 1u : 0u;
        double rx = (ac != 0u && s->have_prev_sample != 0u) ? s->prev_ax_g : 0.0;
        double ry = (ac != 0u && s->have_prev_sample != 0u) ? s->prev_ay_g : 0.0;
        double rz = (ac != 0u && s->have_prev_sample != 0u) ? s->prev_az_g : 0.0;
        uint8_t act_axes = 0u;

        if ((s->act_inact_ctl & 0x40u) != 0u && fabs(ax - rx) >= thresh_act_g) {
            act_axes |= 0x40u;
        }
        if ((s->act_inact_ctl & 0x20u) != 0u && fabs(ay - ry) >= thresh_act_g) {
            act_axes |= 0x20u;
        }
        if ((s->act_inact_ctl & 0x10u) != 0u && fabs(az - rz) >= thresh_act_g) {
            act_axes |= 0x10u;
        }
        if (act_axes != 0u) {
            s->int_source |= ACL_INT_ACTIVITY;
            s->act_tap_status = (uint8_t)((s->act_tap_status & 0x8Fu) | act_axes);
        }
    }

    /* 4. INACTIVITY detector */
    if (s->thresh_inact > 0u && (s->act_inact_ctl & 0x07u) != 0u) {
        double thresh_inact_g = (double)s->thresh_inact * 0.0625;
        uint32_t ac = ((s->act_inact_ctl & 0x08u) != 0u) ? 1u : 0u;
        double rx = (ac != 0u && s->have_prev_sample != 0u) ? s->inact_ref_x : 0.0;
        double ry = (ac != 0u && s->have_prev_sample != 0u) ? s->inact_ref_y : 0.0;
        double rz = (ac != 0u && s->have_prev_sample != 0u) ? s->inact_ref_z : 0.0;
        int quiet = 1;

        if ((s->act_inact_ctl & 0x04u) != 0u && fabs(ax - rx) >= thresh_inact_g) {
            quiet = 0;
        }
        if ((s->act_inact_ctl & 0x02u) != 0u && fabs(ay - ry) >= thresh_inact_g) {
            quiet = 0;
        }
        if ((s->act_inact_ctl & 0x01u) != 0u && fabs(az - rz) >= thresh_inact_g) {
            quiet = 0;
        }
        if (quiet != 0) {
            s->inact_accum_s += dt_s;
            if (s->time_inact == 0u || s->inact_accum_s >= (double)s->time_inact - 1e-12) {
                s->int_source |= ACL_INT_INACTIVITY;
            }
        } else {
            s->inact_accum_s = 0.0;
            s->inact_ref_x = ax;
            s->inact_ref_y = ay;
            s->inact_ref_z = az;
        }
    } else {
        s->inact_accum_s = 0.0;
    }

    if (s->have_prev_sample == 0u) {
        s->inact_ref_x = ax;
        s->inact_ref_y = ay;
        s->inact_ref_z = az;
        s->have_prev_sample = 1u;
    }
    s->prev_ax_g = ax;
    s->prev_ay_g = ay;
    s->prev_az_g = az;
}

static void produce_sample(acl_device* s, double dt_s) {
    double ax, ay, az;
    acl_sample sample;
    uint8_t mode;
    uint8_t samples;

    s->sim_time_s += dt_s;

    if ((s->kin.flags & VZLAB_ACL_KIN_FREE_FALL) != 0u) {
        ax = 0.0;
        ay = 0.0;
        az = 0.0;
    } else {
        ax = s->kin.ax_g;
        ay = s->kin.ay_g;
        az = s->kin.az_g;
        if ((s->kin.flags & VZLAB_ACL_KIN_VIBRATION) != 0u) {
            az += s->kin.vib_amp_g * sin(kTwoPi * s->kin.vib_freq_hz * s->sim_time_s);
        }
        if (s->kin.shock_samples > 0u) {
            ax += s->kin.shock_ax_g;
            ay += s->kin.shock_ay_g;
            az += s->kin.shock_az_g;
            s->kin.shock_samples -= 1u;
        }
    }

    s->current_ax_g = ax;
    s->current_ay_g = ay;
    s->current_az_g = az;
    s->sample_count += 1u;

    sample.x = quantize_axis(s, ax, s->ofsx);
    sample.y = quantize_axis(s, ay, s->ofsy);
    sample.z = quantize_axis(s, az, s->ofsz);
    sample.seq = s->next_sample_seq++;

    evaluate_detectors(s, ax, ay, az, dt_s);

    mode = (uint8_t)((s->fifo_ctl >> 6u) & 0x03u);
    samples = (uint8_t)(s->fifo_ctl & 0x1Fu);

    if (mode == 0u) {
        /* Bypass mode */
        if (s->fifo_count > 0u) {
            s->int_source |= ACL_INT_OVERRUN;
        }
        s->fifo[0] = sample;
        s->fifo_head = 0u;
        s->fifo_count = 1u;
        s->raw_x = sample.x;
        s->raw_y = sample.y;
        s->raw_z = sample.z;
    } else if (mode == 1u) {
        /* FIFO mode: fill up to 32, then drop new samples and latch OVERRUN */
        if (s->fifo_count < 32u) {
            uint32_t tail = (s->fifo_head + s->fifo_count) & 31u;
            s->fifo[tail] = sample;
            s->fifo_count += 1u;
            if (s->fifo_count == 1u) {
                s->raw_x = sample.x;
                s->raw_y = sample.y;
                s->raw_z = sample.z;
            }
        } else {
            s->int_source |= ACL_INT_OVERRUN;
        }
    } else if (mode == 2u) {
        /* Stream mode: circular overwrite oldest on full */
        if (s->fifo_count < 32u) {
            uint32_t tail = (s->fifo_head + s->fifo_count) & 31u;
            s->fifo[tail] = sample;
            s->fifo_count += 1u;
            if (s->fifo_count == 1u) {
                s->raw_x = sample.x;
                s->raw_y = sample.y;
                s->raw_z = sample.z;
            }
        } else {
            s->fifo[s->fifo_head] = sample;
            s->fifo_head = (s->fifo_head + 1u) & 31u;
            s->int_source |= ACL_INT_OVERRUN;
            s->raw_x = s->fifo[s->fifo_head].x;
            s->raw_y = s->fifo[s->fifo_head].y;
            s->raw_z = s->fifo[s->fifo_head].z;
        }
    } else {
        /* Trigger mode */
        if (s->fifo_triggered == 0u && trigger_pin_active(s) != 0u) {
            s->fifo_triggered = 1u;
        }
        if (s->fifo_triggered == 0u) {
            uint32_t cap = (samples > 0u) ? (uint32_t)samples : ACL_FIFO_CAP;
            if (s->fifo_count < cap) {
                const uint32_t tail = (s->fifo_head + s->fifo_count) % ACL_FIFO_CAP;
                s->fifo[tail] = sample;
                s->fifo_count += 1u;
            } else {
                const uint32_t tail = (s->fifo_head + s->fifo_count) % ACL_FIFO_CAP;
                s->fifo[tail] = sample;
                s->fifo_head = (s->fifo_head + 1u) % ACL_FIFO_CAP;
            }
            s->raw_x = s->fifo[s->fifo_head].x;
            s->raw_y = s->fifo[s->fifo_head].y;
            s->raw_z = s->fifo[s->fifo_head].z;
        } else {
            if (s->fifo_count < 32u) {
                uint32_t tail = (s->fifo_head + s->fifo_count) & 31u;
                s->fifo[tail] = sample;
                s->fifo_count += 1u;
                if (s->fifo_count == 1u) {
                    s->raw_x = sample.x;
                    s->raw_y = sample.y;
                    s->raw_z = sample.z;
                }
            } else {
                s->int_source |= ACL_INT_OVERRUN;
            }
        }
    }

    refresh_live_int_bits(s);
    if (mode == 3u && s->fifo_triggered == 0u && trigger_pin_active(s) != 0u) {
        s->fifo_triggered = 1u;
    }
}

static void latch_head_sample_if_needed(acl_device* s) {
    uint8_t mode;
    if (s->data_read_active != 0u) {
        return;
    }
    mode = (uint8_t)((s->fifo_ctl >> 6u) & 0x03u);
    if (s->fifo_count > 0u) {
        s->read_latch_x = s->fifo[s->fifo_head].x;
        s->read_latch_y = s->fifo[s->fifo_head].y;
        s->read_latch_z = s->fifo[s->fifo_head].z;
        s->read_latch_seq = s->fifo[s->fifo_head].seq;
        s->data_read_from_fifo = (mode != 0u) ? 1u : 0u;
    } else {
        s->read_latch_x = s->raw_x;
        s->read_latch_y = s->raw_y;
        s->read_latch_z = s->raw_z;
        s->read_latch_seq = 0u;
        s->data_read_from_fifo = 0u;
    }
    s->data_read_active = 1u;
    s->data_byte_completed = 0u;
}

static void commit_data_read_pop(acl_device* s) {
    uint8_t mode;
    if (s->data_read_active == 0u) {
        return;
    }
    mode = (uint8_t)((s->fifo_ctl >> 6u) & 0x03u);
    if (s->data_byte_completed != 0u) {
        if (s->data_read_from_fifo != 0u && mode != 0u && s->fifo_count > 0u &&
            s->fifo[s->fifo_head].seq == s->read_latch_seq) {
            s->fifo_head = (s->fifo_head + 1u) % ACL_FIFO_CAP;
            s->fifo_count -= 1u;
            if (s->fifo_count > 0u) {
                s->raw_x = s->fifo[s->fifo_head].x;
                s->raw_y = s->fifo[s->fifo_head].y;
                s->raw_z = s->fifo[s->fifo_head].z;
            }
            refresh_live_int_bits(s);
        } else if (s->data_read_from_fifo == 0u && mode == 0u && s->fifo_count > 0u &&
                   s->read_latch_seq != 0u && s->fifo[s->fifo_head].seq == s->read_latch_seq) {
            s->fifo_count = 0u;
            refresh_live_int_bits(s);
        }
    }
    s->data_read_active = 0u;
    s->data_read_from_fifo = 0u;
    s->data_byte_completed = 0u;
    s->read_latch_seq = 0u;
}

static uint8_t read_reg_byte(acl_device* s, uint8_t addr) {
    switch (addr & 0x3Fu) {
        case ACL_REG_DEVID:          return 0xE5u;
        case ACL_REG_THRESH_TAP:     return s->thresh_tap;
        case ACL_REG_OFSX:           return s->ofsx;
        case ACL_REG_OFSY:           return s->ofsy;
        case ACL_REG_OFSZ:           return s->ofsz;
        case ACL_REG_DUR:            return s->dur;
        case ACL_REG_LATENT:         return s->latent;
        case ACL_REG_WINDOW:         return s->window;
        case ACL_REG_THRESH_ACT:     return s->thresh_act;
        case ACL_REG_THRESH_INACT:   return s->thresh_inact;
        case ACL_REG_TIME_INACT:     return s->time_inact;
        case ACL_REG_ACT_INACT_CTL:  return s->act_inact_ctl;
        case ACL_REG_THRESH_FF:      return s->thresh_ff;
        case ACL_REG_TIME_FF:        return s->time_ff;
        case ACL_REG_TAP_AXES:       return s->tap_axes;
        case ACL_REG_ACT_TAP_STATUS: return s->act_tap_status;
        case ACL_REG_BW_RATE:        return s->bw_rate;
        case ACL_REG_POWER_CTL:      return s->power_ctl;
        case ACL_REG_INT_ENABLE:     return s->int_enable;
        case ACL_REG_INT_MAP:        return s->int_map;
        case ACL_REG_INT_SOURCE: {
            uint8_t val = s->int_source;
            s->int_source &= (uint8_t)~(ACL_INT_SINGLE_TAP | ACL_INT_DOUBLE_TAP |
                                        ACL_INT_ACTIVITY | ACL_INT_INACTIVITY |
                                        ACL_INT_FREE_FALL | ACL_INT_OVERRUN);
            refresh_live_int_bits(s);
            return val;
        }
        case ACL_REG_DATA_FORMAT:    return s->data_format;
        case ACL_REG_DATAX0:
            latch_head_sample_if_needed(s);
            return (uint8_t)((uint16_t)s->read_latch_x & 0xFFu);
        case ACL_REG_DATAX1:
            latch_head_sample_if_needed(s);
            return (uint8_t)(((uint16_t)s->read_latch_x >> 8u) & 0xFFu);
        case ACL_REG_DATAY0:
            latch_head_sample_if_needed(s);
            return (uint8_t)((uint16_t)s->read_latch_y & 0xFFu);
        case ACL_REG_DATAY1:
            latch_head_sample_if_needed(s);
            return (uint8_t)(((uint16_t)s->read_latch_y >> 8u) & 0xFFu);
        case ACL_REG_DATAZ0:
            latch_head_sample_if_needed(s);
            return (uint8_t)((uint16_t)s->read_latch_z & 0xFFu);
        case ACL_REG_DATAZ1:
            latch_head_sample_if_needed(s);
            return (uint8_t)(((uint16_t)s->read_latch_z >> 8u) & 0xFFu);
        case ACL_REG_FIFO_CTL:       return s->fifo_ctl;
        case ACL_REG_FIFO_STATUS:    return get_fifo_status(s);
        default:                     return 0x00u;
    }
}

static void write_reg(acl_device* s, uint8_t addr, uint8_t val) {
    switch (addr & 0x3Fu) {
        case ACL_REG_THRESH_TAP:    s->thresh_tap = val; break;
        case ACL_REG_OFSX:          s->ofsx = val; break;
        case ACL_REG_OFSY:          s->ofsy = val; break;
        case ACL_REG_OFSZ:          s->ofsz = val; break;
        case ACL_REG_DUR:           s->dur = val; break;
        case ACL_REG_LATENT:        s->latent = val; break;
        case ACL_REG_WINDOW:        s->window = val; break;
        case ACL_REG_THRESH_ACT:    s->thresh_act = val; break;
        case ACL_REG_THRESH_INACT:  s->thresh_inact = val; break;
        case ACL_REG_TIME_INACT:    s->time_inact = val; break;
        case ACL_REG_ACT_INACT_CTL: s->act_inact_ctl = val; break;
        case ACL_REG_THRESH_FF:     s->thresh_ff = val; break;
        case ACL_REG_TIME_FF:       s->time_ff = val; break;
        case ACL_REG_TAP_AXES:      s->tap_axes = (uint8_t)(val & 0x0Fu); break;
        case ACL_REG_BW_RATE:
            s->bw_rate = (uint8_t)(val & 0x1Fu);
            s->timer_dirty = 1u;
            break;
        case ACL_REG_POWER_CTL:
            s->power_ctl = (uint8_t)(val & 0x3Fu);
            s->timer_dirty = 1u;
            break;
        case ACL_REG_INT_ENABLE:
            s->int_enable = val;
            compute_int_levels(s);
            break;
        case ACL_REG_INT_MAP:
            s->int_map = val;
            compute_int_levels(s);
            break;
        case ACL_REG_DATA_FORMAT:
            s->data_format = val;
            compute_int_levels(s);
            break;
        case ACL_REG_FIFO_CTL:
            if ((val & 0xC0u) == 0u || ((val ^ s->fifo_ctl) & 0xC0u) != 0u) {
                s->fifo_head = 0u;
                s->fifo_count = 0u;
                s->fifo_triggered = 0u;
                s->data_read_active = 0u;
                s->data_read_from_fifo = 0u;
                s->data_byte_completed = 0u;
                s->read_latch_seq = 0u;
            }
            s->fifo_ctl = val;
            refresh_live_int_bits(s);
            break;
        default:
            /* Read-only or reserved register */
            break;
    }
}

static vzlab_status parse_config(acl_device* s, const char* cfg) {
    const char* p;
    if (!cfg || cfg[0] == '\0') {
        return VZLAB_OK;
    }
    p = strstr(cfg, "i2c_addr=");
    if (p) {
        const char* val = p + 9;
        char* end = NULL;
        unsigned long parsed = strtoul(val, &end, 0);
        if (end == val || (parsed != 0x1Dul && parsed != 0x53ul)) {
            return VZLAB_E_ARGUMENT;
        }
        if (*end != '\0' && *end != ',' && *end != ';' && *end != ' ' && *end != '\t') {
            return VZLAB_E_ARGUMENT;
        }
        s->i2c_addr_forced = 1u;
        s->i2c_addr_cfg = (uint8_t)parsed;
    }
    return VZLAB_OK;
}

static vzlab_status cancel_sample_timer(acl_device* s) {
    if (s->timer_armed != 0u) {
        vzlab_status st = s->h->timer_cancel(s->h->context, 1u);
        s->timer_armed = 0u;
        s->timer_dirty = 0u;
        if (st != VZLAB_OK && st != VZLAB_E_NOT_FOUND) {
            return st;
        }
    }
    s->timer_dirty = 0u;
    return VZLAB_OK;
}

static vzlab_status sync_sample_timer(acl_device* s) {
    if ((s->power_ctl & 0x08u) != 0u) {
        if (s->timer_armed == 0u || s->timer_dirty != 0u) {
            vzlab_status st = s->h->timer_set(
                s->h->context, 1u, bw_rate_period_ps(s->bw_rate));
            if (st != VZLAB_OK) {
                return st;
            }
            s->timer_armed = 1u;
            s->timer_dirty = 0u;
        }
        return VZLAB_OK;
    }
    return cancel_sample_timer(s);
}

static vzlab_status drive_interrupt_pins(acl_device* s) {
    vzlab_status st;
    compute_int_levels(s);
    st = drive_int(s, s->drv_int1, s->int1_level);
    if (st != VZLAB_OK) {
        return st;
    }
    return drive_int(s, s->drv_int2, s->int2_level);
}

static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    acl_device* s;
    vzlab_status st;
    if (!out) {
        return VZLAB_E_ABI;
    }
    *out = NULL;
    if (!h || !d ||
        h->header.abi_major != 1u ||
        h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        h->header.flags != 0u ||
        !h->resolve || !h->bind || !h->read || !h->drive ||
        !h->timer_set || !h->timer_cancel ||
        d->header.abi_major != 1u ||
        d->header.struct_bytes < sizeof(*d) ||
        d->header.flags != 0u) {
        return VZLAB_E_ABI;
    }
    s = (acl_device*)calloc(1u, sizeof(*s));
    if (!s) {
        return VZLAB_E_CAPACITY;
    }
    s->h = h;
    st = parse_config(s, d->configuration);
    if (st != VZLAB_OK) {
        free(s);
        return st;
    }
    reset_default_kinematics(s);
    reset_device_regs(s);
    s->last_cs = 1u;
    s->last_scl = 1u;
    s->last_sda = 1u;
    *out = s;
    return VZLAB_OK;
}

static vzlab_status connect(void* p) {
    acl_device* s = (acl_device*)p;
    const char* in_names[5] = {"reset", "cs", "sdo", "sda_sdi", "scl_sclk"};
    vzlab_pin* in_pins[5];
    unsigned i;
    vzlab_status st;

    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    in_pins[0] = &s->pin_reset;
    in_pins[1] = &s->pin_cs;
    in_pins[2] = &s->pin_sdo;
    in_pins[3] = &s->pin_sda_sdi;
    in_pins[4] = &s->pin_scl_sclk;

    for (i = 0u; i < 5u; ++i) {
        st = s->h->resolve(
            s->h->context, in_names[i], 1u, VZLAB_READ | VZLAB_SUBSCRIBE, in_pins[i]);
        if (st != VZLAB_OK) {
            return st;
        }
    }

    st = s->h->bind(s->h->context, "sdo", 1u, VZLAB_PUSH_PULL, &s->drv_sdo);
    if (st != VZLAB_OK) {
        return st;
    }
    st = s->h->bind(s->h->context, "sda_sdi", 1u, VZLAB_OPEN_DRAIN, &s->drv_sda_sdi);
    if (st != VZLAB_OK) {
        return st;
    }
    st = s->h->bind(s->h->context, "int1", 1u, VZLAB_PUSH_PULL, &s->drv_int1);
    if (st != VZLAB_OK) {
        return st;
    }
    st = s->h->bind(s->h->context, "int2", 1u, VZLAB_PUSH_PULL, &s->drv_int2);
    if (st != VZLAB_OK) {
        return st;
    }
    return VZLAB_OK;
}

static vzlab_status reset(void* p) {
    acl_device* s = (acl_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    st = cancel_sample_timer(s);
    if (st != VZLAB_OK) {
        return st;
    }
    reset_default_kinematics(s);
    reset_device_regs(s);
    s->last_cs = 1u;
    s->last_scl = 1u;
    s->last_sda = 1u;

    st = drive_sdo(s, 0u, 1u);
    if (st != VZLAB_OK) {
        return st;
    }
    st = drive_sda_low(s, 0u);
    if (st != VZLAB_OK) {
        return st;
    }
    return drive_interrupt_pins(s);
}

static vzlab_status start(void* p) {
    acl_device* s = (acl_device*)p;
    vzlab_status st;
    if (!s) {
        return VZLAB_E_ARGUMENT;
    }
    st = drive_sdo(s, 0u, 1u);
    if (st != VZLAB_OK) {
        return st;
    }
    st = drive_sda_low(s, 0u);
    if (st != VZLAB_OK) {
        return st;
    }
    return drive_interrupt_pins(s);
}

static vzlab_status handle_spi_mode3(
    acl_device* s, const vzlab_logic64* v_scl, const vzlab_logic64* v_sda) {
    vzlab_status st;
    uint32_t scl;
    uint32_t rise;
    uint32_t fall;

    /* Ensure I2C driver is released and I2C FSM reset while CS# == 0 */
    if (s->last_cs != 0u) {
        reset_spi_state(s);
        reset_i2c_state(s);
        st = drive_sda_low(s, 0u);
        if (st != VZLAB_OK) {
            return st;
        }
        st = drive_sdo(s, 0u, 0u);
        if (st != VZLAB_OK) {
            return st;
        }
    }

    if (!pin_is_known(v_scl)) {
        return VZLAB_OK;
    }
    scl = (uint32_t)(v_scl->bits & 1u);
    rise = (scl != 0u && s->last_scl == 0u) ? 1u : 0u;
    fall = (scl == 0u && s->last_scl != 0u) ? 1u : 0u;

    /* SPI Mode 3 (CPOL=1, CPHA=1): shift MISO out on falling SCLK */
    if (fall != 0u) {
        if (s->spi_byte_idx >= 1u && s->spi_rw != 0u) {
            uint32_t bit;
            if (s->spi_need_tx != 0u) {
                s->spi_tx = read_reg_byte(s, s->spi_addr);
                s->spi_need_tx = 0u;
            }
            bit = ((uint32_t)s->spi_tx >> (7u - s->spi_tx_bit)) & 1u;
            st = drive_sdo(s, bit, 0u);
            if (st != VZLAB_OK) {
                return st;
            }
        } else {
            st = drive_sdo(s, 0u, 0u);
            if (st != VZLAB_OK) {
                return st;
            }
        }
    }

    /* SPI Mode 3 (CPOL=1, CPHA=1): sample SDI on rising SCLK */
    if (rise != 0u && pin_is_known(v_sda)) {
        s->spi_in_shift = ((s->spi_in_shift << 1u) | (uint32_t)(v_sda->bits & 1u)) & 0xFFu;
        s->spi_in_bits += 1u;
        if (s->spi_byte_idx >= 1u && s->spi_rw != 0u) {
            s->spi_tx_bit += 1u;
        }
        if (s->spi_in_bits == 8u) {
            uint8_t byte = (uint8_t)s->spi_in_shift;
            s->spi_in_bits = 0u;
            s->spi_in_shift = 0u;
            s->spi_tx_bit = 0u;
            if (s->spi_byte_idx == 0u) {
                s->spi_rw = (uint8_t)((byte >> 7u) & 1u);
                s->spi_mb = (uint8_t)((byte >> 6u) & 1u);
                s->spi_addr = (uint8_t)(byte & 0x3Fu);
                s->spi_byte_idx = 1u;
                if (s->spi_rw != 0u) {
                    s->spi_need_tx = 1u;
                }
            } else {
                if (s->spi_rw == 0u) {
                    write_reg(s, s->spi_addr, byte);
                    if (s->spi_mb != 0u) {
                        s->spi_addr = (uint8_t)((s->spi_addr + 1u) & 0x3Fu);
                    }
                } else {
                    if ((s->spi_addr & 0x3Fu) >= ACL_REG_DATAX0 &&
                        (s->spi_addr & 0x3Fu) <= ACL_REG_DATAZ1) {
                        s->data_byte_completed = 1u;
                    }
                    if ((s->spi_addr & 0x3Fu) == ACL_REG_DATAZ1) {
                        commit_data_read_pop(s);
                    }
                    if (s->spi_mb != 0u) {
                        s->spi_addr = (uint8_t)((s->spi_addr + 1u) & 0x3Fu);
                        if (s->data_read_active != 0u &&
                            (s->spi_addr < ACL_REG_DATAX0 || s->spi_addr > ACL_REG_DATAZ1)) {
                            commit_data_read_pop(s);
                        }
                    }
                    s->spi_need_tx = 1u;
                }
                s->spi_byte_idx += 1u;
            }
        }
    }

    return VZLAB_OK;
}

static vzlab_status handle_i2c_bus(
    acl_device* s,
    const vzlab_logic64* v_sdo,
    const vzlab_logic64* v_scl,
    const vzlab_logic64* v_sda) {
    vzlab_status st;
    uint32_t scl;
    uint32_t sda;
    uint32_t rise;
    uint32_t fall;

    /* Release SDO to high-Z whenever CS# == 1 */
    if (s->last_cs == 0u) {
        commit_data_read_pop(s);
        reset_spi_state(s);
    }
    st = drive_sdo(s, 0u, 1u);
    if (st != VZLAB_OK) {
        return st;
    }

    if (!pin_is_known(v_scl) || !pin_is_known(v_sda)) {
        reset_i2c_state(s);
        return drive_sda_low(s, 0u);
    }

    scl = (uint32_t)(v_scl->bits & 1u);
    sda = (uint32_t)(v_sda->bits & 1u);
    rise = (scl != 0u && s->last_scl == 0u) ? 1u : 0u;
    fall = (scl == 0u && s->last_scl != 0u) ? 1u : 0u;

    /* START / Repeated START / STOP detection */
    if (scl != 0u && s->last_scl != 0u && sda != s->last_sda) {
        st = drive_sda_low(s, 0u);
        if (st != VZLAB_OK) {
            return st;
        }
        commit_data_read_pop(s);
        if (sda == 0u) {
            /* START / Repeated START */
            s->i2c_started = 1u;
            s->i2c_phase = I2C_RX;
            s->i2c_next_phase = I2C_IGNORE;
            s->i2c_kind = 0u;
            s->i2c_bits = 0u;
            s->i2c_shift = 0u;
            s->i2c_ack = 0u;
            s->i2c_ack_stage = 0u;
            s->i2c_pending = 0u;
            if (s->i2c_addr_forced != 0u) {
                s->i2c_active_addr = s->i2c_addr_cfg;
            } else {
                s->i2c_active_addr = pin_is_high(v_sdo) ? 0x1Du : 0x53u;
            }
        } else {
            /* STOP */
            reset_i2c_state(s);
        }
        return VZLAB_OK;
    }

    if (s->i2c_started == 0u) {
        return VZLAB_OK;
    }

    if (rise != 0u) {
        if (s->i2c_phase == I2C_RX) {
            s->i2c_shift = ((s->i2c_shift << 1u) | sda) & 0xFFu;
            s->i2c_bits += 1u;
            if (s->i2c_bits == 8u) {
                uint8_t val = (uint8_t)s->i2c_shift;
                s->i2c_bits = 0u;
                s->i2c_shift = 0u;
                s->i2c_pending = 0u;
                s->i2c_ack_stage = 0u;
                if (s->i2c_kind == 0u) {
                    s->i2c_ack = ((uint32_t)(val >> 1u) == (uint32_t)s->i2c_active_addr) ? 1u : 0u;
                    s->i2c_kind = 1u;
                    if (s->i2c_ack == 0u) {
                        s->i2c_next_phase = I2C_IGNORE;
                    } else if ((val & 1u) != 0u) {
                        s->i2c_next_phase = I2C_TX;
                    } else {
                        s->i2c_next_phase = I2C_RX;
                    }
                } else if (s->i2c_kind == 1u) {
                    s->i2c_ack = 1u;
                    s->i2c_pending = 1u;
                    s->i2c_pending_reg = (uint8_t)(val & 0x3Fu);
                    s->i2c_kind = 2u;
                    s->i2c_next_phase = I2C_RX;
                } else {
                    s->i2c_ack = 1u;
                    s->i2c_pending = 2u;
                    s->i2c_pending_reg = s->i2c_reg;
                    s->i2c_pending_data = val;
                    s->i2c_next_phase = I2C_RX;
                }
                s->i2c_phase = I2C_SLAVE_ACK;
            }
        } else if (s->i2c_phase == I2C_SLAVE_ACK && s->i2c_ack_stage == 1u) {
            s->i2c_ack_stage = 2u;
            if (s->i2c_ack != 0u && s->i2c_pending == 1u) {
                s->i2c_reg = s->i2c_pending_reg;
            } else if (s->i2c_ack != 0u && s->i2c_pending == 2u) {
                write_reg(s, s->i2c_pending_reg, s->i2c_pending_data);
                s->i2c_reg = (uint8_t)((s->i2c_reg + 1u) & 0x3Fu);
            }
            s->i2c_pending = 0u;
        } else if (s->i2c_phase == I2C_TX) {
            s->i2c_bits += 1u;
            if (s->i2c_bits == 8u) {
                if ((s->i2c_reg & 0x3Fu) >= ACL_REG_DATAX0 &&
                    (s->i2c_reg & 0x3Fu) <= ACL_REG_DATAZ1) {
                    s->data_byte_completed = 1u;
                }
                if ((s->i2c_reg & 0x3Fu) == ACL_REG_DATAZ1) {
                    commit_data_read_pop(s);
                }
                s->i2c_phase = I2C_MASTER_ACK;
                s->i2c_ack_stage = 0u;
            }
        } else if (s->i2c_phase == I2C_MASTER_ACK && s->i2c_ack_stage == 1u) {
            s->i2c_ack_stage = 2u;
            s->i2c_ack = (sda == 0u) ? 1u : 0u;
            if (s->i2c_ack == 0u) {
                commit_data_read_pop(s);
            }
            s->i2c_reg = (uint8_t)((s->i2c_reg + 1u) & 0x3Fu);
            if (s->data_read_active != 0u &&
                (s->i2c_reg < ACL_REG_DATAX0 || s->i2c_reg > ACL_REG_DATAZ1)) {
                commit_data_read_pop(s);
            }
        }
    }

    if (fall != 0u) {
        if (s->i2c_phase == I2C_SLAVE_ACK) {
            if (s->i2c_ack_stage == 0u) {
                st = drive_sda_low(s, s->i2c_ack);
                if (st != VZLAB_OK) {
                    return st;
                }
                s->i2c_ack_stage = 1u;
            } else if (s->i2c_ack_stage == 2u) {
                st = drive_sda_low(s, 0u);
                if (st != VZLAB_OK) {
                    return st;
                }
                s->i2c_phase = s->i2c_next_phase;
                if (s->i2c_phase == I2C_TX) {
                    s->i2c_tx = read_reg_byte(s, s->i2c_reg);
                    s->i2c_bits = 0u;
                    st = drive_sda_low(s, ((s->i2c_tx & 0x80u) == 0u) ? 1u : 0u);
                    if (st != VZLAB_OK) {
                        return st;
                    }
                }
            }
        } else if (s->i2c_phase == I2C_TX) {
            uint32_t bit = ((uint32_t)s->i2c_tx >> (7u - s->i2c_bits)) & 1u;
            st = drive_sda_low(s, (bit == 0u) ? 1u : 0u);
            if (st != VZLAB_OK) {
                return st;
            }
        } else if (s->i2c_phase == I2C_MASTER_ACK) {
            if (s->i2c_ack_stage == 0u) {
                st = drive_sda_low(s, 0u);
                if (st != VZLAB_OK) {
                    return st;
                }
                s->i2c_ack_stage = 1u;
            } else if (s->i2c_ack_stage == 2u) {
                if (s->i2c_ack != 0u) {
                    s->i2c_tx = read_reg_byte(s, s->i2c_reg);
                    s->i2c_bits = 0u;
                    s->i2c_phase = I2C_TX;
                    st = drive_sda_low(s, ((s->i2c_tx & 0x80u) == 0u) ? 1u : 0u);
                    if (st != VZLAB_OK) {
                        return st;
                    }
                } else {
                    s->i2c_phase = I2C_IGNORE;
                    st = drive_sda_low(s, 0u);
                    if (st != VZLAB_OK) {
                        return st;
                    }
                }
            }
        }
    }

    return VZLAB_OK;
}

static vzlab_status dispatch(void* p, const vzlab_batch_v1* b) {
    acl_device* s = (acl_device*)p;
    vzlab_logic64 v_reset, v_cs, v_sdo, v_sda, v_scl;
    vzlab_status st;
    uint32_t i;
    uint32_t timer_fired = 0u;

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
            if (e->cookie != 1u) {
                return VZLAB_E_ARGUMENT;
            }
            timer_fired = 1u;
        } else if (e->kind == VZLAB_EVENT_PIN) {
            if (e->target != s->pin_reset && e->target != s->pin_cs &&
                e->target != s->pin_sdo && e->target != s->pin_sda_sdi &&
                e->target != s->pin_scl_sclk) {
                return VZLAB_E_ARGUMENT;
            }
        } else {
            return VZLAB_E_ARGUMENT;
        }
    }

    st = s->h->read(s->h->context, s->pin_reset, &v_reset); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->pin_cs, &v_cs); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->pin_sdo, &v_sdo); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->pin_sda_sdi, &v_sda); if (st != VZLAB_OK) return st;
    st = s->h->read(s->h->context, s->pin_scl_sclk, &v_scl); if (st != VZLAB_OK) return st;

    if (timer_fired != 0u) {
        s->timer_armed = 0u;
    }

    /* Active-low reset */
    if (!pin_is_high(&v_reset)) {
        st = cancel_sample_timer(s);
        if (st != VZLAB_OK) {
            return st;
        }
        reset_device_regs(s);
        s->last_cs = pin_is_low(&v_cs) ? 0u : 1u;
        s->last_scl = pin_is_high(&v_scl) ? 1u : 0u;
        s->last_sda = pin_is_high(&v_sda) ? 1u : 0u;
        st = drive_sdo(s, 0u, 1u); if (st != VZLAB_OK) return st;
        st = drive_sda_low(s, 0u); if (st != VZLAB_OK) return st;
        return drive_interrupt_pins(s);
    }

    /* Periodic sampling tick */
    if (timer_fired != 0u && (s->power_ctl & 0x08u) != 0u) {
        double dt_s = (double)bw_rate_period_ps(s->bw_rate) * 1e-12;
        produce_sample(s, dt_s);
    }

    /* Dual-bus dispatch: CS# == 0 -> SPI Mode 3; CS# == 1 -> I2C */
    if (pin_is_low(&v_cs)) {
        st = handle_spi_mode3(s, &v_scl, &v_sda);
        if (st != VZLAB_OK) {
            return st;
        }
        s->last_cs = 0u;
    } else {
        st = handle_i2c_bus(s, &v_sdo, &v_scl, &v_sda);
        if (st != VZLAB_OK) {
            return st;
        }
        s->last_cs = 1u;
    }

    if (pin_is_known(&v_scl)) {
        s->last_scl = (uint32_t)(v_scl.bits & 1u);
    }
    if (pin_is_known(&v_sda)) {
        s->last_sda = (uint32_t)(v_sda.bits & 1u);
    }

    st = sync_sample_timer(s);
    if (st != VZLAB_OK) {
        return st;
    }

    return drive_interrupt_pins(s);
}

static vzlab_status stop(void* p) {
    (void)p;
    return VZLAB_OK;
}

static void destroy(void* p) {
    free(p);
}

/* Extension API (NEVER invokes host drive/timer/read callbacks!) */
static vzlab_status ext_set_kinematics(void* instance, const vzlab_pmod_acl_kinematics_v1* in) {
    acl_device* s = (acl_device*)instance;
    if (!s || !in) {
        return VZLAB_E_ARGUMENT;
    }
    if (in->struct_bytes < sizeof(*in)) {
        return VZLAB_E_ABI;
    }
    if (!isfinite(in->ax_g) || !isfinite(in->ay_g) || !isfinite(in->az_g) ||
        !isfinite(in->vib_amp_g) || !isfinite(in->vib_freq_hz) ||
        !isfinite(in->shock_ax_g) || !isfinite(in->shock_ay_g) || !isfinite(in->shock_az_g)) {
        return VZLAB_E_ARGUMENT;
    }
    s->kin = *in;
    s->kin.struct_bytes = (uint32_t)sizeof(s->kin);
    return VZLAB_OK;
}

static vzlab_status ext_step_sample(void* instance, double dt_s) {
    acl_device* s = (acl_device*)instance;
    if (!s || !isfinite(dt_s) || dt_s < 0.0) {
        return VZLAB_E_ARGUMENT;
    }
    produce_sample(s, dt_s);
    return VZLAB_OK;
}

static vzlab_status ext_read_state(void* instance, vzlab_pmod_acl_state_v1* out) {
    const acl_device* s = (const acl_device*)instance;
    if (!s || !out) {
        return VZLAB_E_ARGUMENT;
    }
    if (out->struct_bytes < sizeof(*out)) {
        return VZLAB_E_ABI;
    }
    out->struct_bytes = (uint32_t)sizeof(*out);
    out->raw_x = s->raw_x;
    out->raw_y = s->raw_y;
    out->raw_z = s->raw_z;
    out->reserved0 = 0u;
    out->devid = 0xE5u;
    out->power_ctl = s->power_ctl;
    out->data_format = s->data_format;
    out->bw_rate = s->bw_rate;
    out->int_enable = s->int_enable;
    out->int_map = s->int_map;
    out->int_source = s->int_source;
    out->fifo_ctl = s->fifo_ctl;
    out->fifo_status = get_fifo_status(s);
    out->act_tap_status = s->act_tap_status;
    out->int1_level = s->int1_level;
    out->int2_level = s->int2_level;
    out->sample_count = s->sample_count;
    out->current_ax_g = s->current_ax_g;
    out->current_ay_g = s->current_ay_g;
    out->current_az_g = s->current_az_g;
    return VZLAB_OK;
}

static const vzlab_pmod_acl_ext_v1 acl_ext_v1 = {
    (uint32_t)sizeof(vzlab_pmod_acl_ext_v1),
    1u,
    ext_set_kinematics,
    ext_step_sample,
    ext_read_state
};

static const void* extension(const char* name) {
    if (!name) {
        return NULL;
    }
    return strcmp(name, VZLAB_PMOD_ACL_EXT_V1) == 0 ? &acl_ext_v1 : NULL;
}

static const vzlab_plugin_v1 api = {
    VZLAB_HEADER(vzlab_plugin_v1),
    "vzlab.pmod.acl/1",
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
