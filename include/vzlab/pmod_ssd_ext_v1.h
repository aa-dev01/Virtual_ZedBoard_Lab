#ifndef VZLAB_PMOD_SSD_EXT_V1_H
#define VZLAB_PMOD_SSD_EXT_V1_H

#include "vzlab/plugin_v1.h"

#ifdef __cplusplus
extern "C" {
#define VZLAB_SSD_ASSERT(c, m) static_assert(c, m)
#else
#define VZLAB_SSD_ASSERT(c, m) _Static_assert(c, m)
#endif

/*
 * Digilent Pmod SSD (Dual 7-Segment Common-Cathode Display) extension ABI.
 *
 * Supported ZedBoard pinouts (active-high segments AA..AG, digit select CAT):
 *   1. Single-header 8-pin snap-on pinout (JA, JB, JC, or JD):
 *        Pin 1  -> AA (segment a)      Pin 7  -> AE (segment e)
 *        Pin 2  -> AB (segment b)      Pin 8  -> AF (segment f)
 *        Pin 3  -> AC (segment c)      Pin 9  -> AG (segment g)
 *        Pin 4  -> AD (segment d)      Pin 10 -> CAT (0 = Digit 0, 1 = Digit 1)
 *   2. Classic dual-header top-row Digilent Pmod SSD pinout (JA+JB or JC+JD):
 *        Primary   header (JA or JC) pins 1..4 -> AA, AB, AC, AD
 *        Secondary header (JB or JD) pins 1..4 -> AE, AF, AG, CAT
 */
#define VZLAB_PMOD_SSD_EXT_V1 "vzlab.pmod.ssd.state/1"

#define VZLAB_PMOD_SSD_STATE_VALID (1u << 0u)
#define VZLAB_PMOD_SSD_STATE_MUX_ACTIVE (1u << 1u)
#define VZLAB_PMOD_SSD_STATE_CAT_HIGH (1u << 2u)

typedef struct vzlab_pmod_ssd_state_v1 {
    uint32_t struct_bytes;
    uint32_t flags;
    uint8_t digit_seg_mask[2];
    uint8_t active_cat;
    uint8_t reserved0;
    uint16_t seg_intensity_q16[2][7];
    uint64_t last_time_ps;
    uint64_t cat_toggle_count;
    uint64_t mux_period_ps;
    uint64_t frame_seq;
} vzlab_pmod_ssd_state_v1;

typedef struct vzlab_pmod_ssd_ext_v1 {
    uint32_t struct_bytes;
    uint32_t abi_major;
    vzlab_status (*read_state)(void* instance, vzlab_pmod_ssd_state_v1* out);
    vzlab_status (*advance_time)(void* instance, uint64_t sim_time_ps);
} vzlab_pmod_ssd_ext_v1;

VZLAB_SSD_ASSERT(sizeof(vzlab_pmod_ssd_state_v1) == 72, "SSD state v1 layout");
VZLAB_SSD_ASSERT(offsetof(vzlab_pmod_ssd_state_v1, seg_intensity_q16) == 12, "SSD seg_intensity_q16 offset");
VZLAB_SSD_ASSERT(offsetof(vzlab_pmod_ssd_state_v1, last_time_ps) == 40, "SSD last_time_ps offset");
VZLAB_SSD_ASSERT(offsetof(vzlab_pmod_ssd_state_v1, frame_seq) == 64, "SSD frame_seq offset");
VZLAB_SSD_ASSERT(sizeof(vzlab_pmod_ssd_ext_v1) == 24, "SSD ext v1 layout");

#ifdef __cplusplus
}
#endif
#undef VZLAB_SSD_ASSERT

#endif
