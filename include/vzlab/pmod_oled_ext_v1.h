#ifndef VZLAB_PMOD_OLED_EXT_V1_H
#define VZLAB_PMOD_OLED_EXT_V1_H

#include "vzlab/plugin_v1.h"

#ifdef __cplusplus
extern "C" {
#define VZLAB_OLED_ASSERT(c, m) static_assert(c, m)
#else
#define VZLAB_OLED_ASSERT(c, m) _Static_assert(c, m)
#endif

#define VZLAB_PMOD_OLED_EXT_V1 "vzlab.pmod.oled.state/1"

#define VZLAB_OLED_WIDTH 128u
#define VZLAB_OLED_HEIGHT 32u
#define VZLAB_OLED_PAGES 4u
#define VZLAB_OLED_GDDRAM_BYTES 512u

#define VZLAB_OLED_FAULT_VBAT_BEFORE_VDD (1u << 0)
#define VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT (1u << 1)

typedef struct vzlab_pmod_oled_state_v1 {
    uint32_t struct_bytes;
    uint32_t width;
    uint32_t height;
    uint32_t display_on;
    uint32_t inverted;
    uint32_t entire_on;
    uint32_t contrast;
    uint32_t addr_mode;
    uint32_t page;
    uint32_t col;
    uint32_t vdd_on;
    uint32_t vbat_on;
    uint32_t charge_pump;
    uint32_t power_seq_faults;
    uint32_t fault_count;
    uint8_t start_line;
    uint8_t com_scan_desc;
    uint8_t display_offset;
    uint8_t seg_remap;
    uint64_t frame_seq;
    uint8_t gddram[VZLAB_OLED_GDDRAM_BYTES];
} vzlab_pmod_oled_state_v1;

typedef struct vzlab_pmod_oled_ext_v1 {
    uint32_t struct_bytes;
    uint32_t abi_major;
    vzlab_status (*read_state)(void* instance, vzlab_pmod_oled_state_v1* out);
} vzlab_pmod_oled_ext_v1;

VZLAB_OLED_ASSERT(sizeof(vzlab_pmod_oled_state_v1) == 584, "OLED state v1 layout");
VZLAB_OLED_ASSERT(offsetof(vzlab_pmod_oled_state_v1, frame_seq) == 64, "OLED frame_seq offset");
VZLAB_OLED_ASSERT(offsetof(vzlab_pmod_oled_state_v1, gddram) == 72, "OLED gddram offset");
VZLAB_OLED_ASSERT(sizeof(vzlab_pmod_oled_ext_v1) == 16, "OLED ext v1 layout");

#ifdef __cplusplus
}
#endif
#undef VZLAB_OLED_ASSERT

#endif
