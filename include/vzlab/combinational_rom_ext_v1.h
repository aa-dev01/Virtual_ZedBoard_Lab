/* Optional plugin extension: a ROM whose data pins depend only on its address pins. */
#ifndef VZLAB_COMBINATIONAL_ROM_EXT_V1_H
#define VZLAB_COMBINATIONAL_ROM_EXT_V1_H
#include <vzlab/plugin_v1.h>
#ifdef __cplusplus
extern "C" {
#endif
#define VZLAB_COMBINATIONAL_ROM_EXT "vzlab.combinational-rom/1"

typedef struct vzlab_combinational_rom_ext_v1 {
    vzlab_header header;
    /* Same result as a dispatch for this address; no state, no time, no other effect. */
    uint8_t (*lookup)(uint8_t address);
} vzlab_combinational_rom_ext_v1;
#ifdef __cplusplus
}
#endif
#endif
