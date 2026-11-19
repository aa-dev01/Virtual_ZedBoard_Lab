#ifndef VZLAB_PMOD_ACL_EXT_V1_H
#define VZLAB_PMOD_ACL_EXT_V1_H

#include "vzlab/plugin_v1.h"

#ifdef __cplusplus
extern "C" {
#define VZLAB_ACL_ASSERT(c, m) static_assert(c, m)
#else
#define VZLAB_ACL_ASSERT(c, m) _Static_assert(c, m)
#endif

#define VZLAB_PMOD_ACL_EXT_V1 "vzlab.pmod.acl.kinematics/1"

#define VZLAB_ACL_KIN_FREE_FALL (1u << 0)
#define VZLAB_ACL_KIN_VIBRATION (1u << 1)

typedef struct vzlab_pmod_acl_kinematics_v1 {
    uint32_t struct_bytes;
    uint32_t flags;
    double ax_g;
    double ay_g;
    double az_g;
    double vib_amp_g;
    double vib_freq_hz;
    double shock_ax_g;
    double shock_ay_g;
    double shock_az_g;
    uint32_t shock_samples;
    uint32_t reserved;
} vzlab_pmod_acl_kinematics_v1;

typedef struct vzlab_pmod_acl_state_v1 {
    uint32_t struct_bytes;
    int16_t raw_x;
    int16_t raw_y;
    int16_t raw_z;
    uint16_t reserved0;
    uint8_t devid;
    uint8_t power_ctl;
    uint8_t data_format;
    uint8_t bw_rate;
    uint8_t int_enable;
    uint8_t int_map;
    uint8_t int_source;
    uint8_t fifo_ctl;
    uint8_t fifo_status;
    uint8_t act_tap_status;
    uint8_t int1_level;
    uint8_t int2_level;
    uint32_t sample_count;
    double current_ax_g;
    double current_ay_g;
    double current_az_g;
} vzlab_pmod_acl_state_v1;

typedef struct vzlab_pmod_acl_ext_v1 {
    uint32_t struct_bytes;
    uint32_t abi_major;
    vzlab_status (*set_kinematics)(void* instance, const vzlab_pmod_acl_kinematics_v1* in);
    vzlab_status (*step_sample)(void* instance, double dt_s);
    vzlab_status (*read_state)(void* instance, vzlab_pmod_acl_state_v1* out);
} vzlab_pmod_acl_ext_v1;

VZLAB_ACL_ASSERT(sizeof(vzlab_pmod_acl_kinematics_v1) == 80, "ACL kinematics v1 layout");
VZLAB_ACL_ASSERT(offsetof(vzlab_pmod_acl_kinematics_v1, ax_g) == 8, "ACL ax_g offset");
VZLAB_ACL_ASSERT(offsetof(vzlab_pmod_acl_kinematics_v1, shock_samples) == 72, "ACL shock_samples offset");
VZLAB_ACL_ASSERT(sizeof(vzlab_pmod_acl_state_v1) == 56, "ACL state v1 layout");
VZLAB_ACL_ASSERT(offsetof(vzlab_pmod_acl_state_v1, devid) == 12, "ACL devid offset");
VZLAB_ACL_ASSERT(offsetof(vzlab_pmod_acl_state_v1, sample_count) == 24, "ACL sample_count offset");
VZLAB_ACL_ASSERT(offsetof(vzlab_pmod_acl_state_v1, current_ax_g) == 32, "ACL current_ax_g offset");
VZLAB_ACL_ASSERT(sizeof(vzlab_pmod_acl_ext_v1) == 32, "ACL ext v1 layout");

#ifdef __cplusplus
}
#endif
#undef VZLAB_ACL_ASSERT

#endif
