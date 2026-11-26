#ifndef VZLAB_PRIVATE_MODEL_ABI_H
#define VZLAB_PRIVATE_MODEL_ABI_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Private fixture-specific table major 2; not the public device plugin API.
 * The historical entry_v1 bootstrap name stays, but major-1 DSOs are rejected.
 * The host owns input/output/error storage. No generated C++ type crosses it. */
typedef struct vzlab_model_inputs {
    uint8_t clk, reset_n, rom_data, external_ff, stimulus, sda_i, pull_low;
    uint8_t switches, buttons;
} vzlab_model_inputs;
typedef struct vzlab_model_outputs {
    uint8_t addr, comb, captured, cross_capture, stim_capture;
    uint8_t sda_o, sda_oe, sda_read, sync_count;
    uint8_t leds, segments_lo, segments_hi;
} vzlab_model_outputs;
typedef struct vzlab_model_api {
    uint32_t abi_major, struct_bytes;
    const char* identity;
    void* (*create)(char* error, size_t capacity);
    void (*destroy)(void* instance);
    int (*eval)(void* instance, uint64_t time_ps, const vzlab_model_inputs* inputs,
                vzlab_model_outputs* outputs, char* error, size_t capacity);
    /* Optional appended private-v1 capability. rand_reset: 0=zeros, 1=ones,
     * 2=recorded random initialization. Seed is set before model construction. */
    void* (*create_seeded)(uint32_t rand_reset, uint32_t seed, char* error, size_t capacity);
} vzlab_model_api;
typedef const vzlab_model_api* (*vzlab_model_entry_fn)(void);
const vzlab_model_api* vzlab_model_entry_v1(void);

/* Additive optional extension ABI for custom user RTL (Pmod / VGA).
 * Built-in DSOs need not define or export vzlab_model_ext_entry_v1. */
enum {
    VZLAB_MODEL_EXT_ABI_MAJOR = 1u,
    VZLAB_MODEL_CAP_PMOD = 1u << 0u,
    VZLAB_MODEL_CAP_VGA = 1u << 1u
};
typedef struct vzlab_model_ext_inputs {
    uint32_t pmod_in;
} vzlab_model_ext_inputs;
typedef struct vzlab_model_ext_outputs {
    uint32_t pmod_out;
    uint32_t pmod_oe;
    uint32_t vga_rgb;   /* 12-bit R[11:8], G[7:4], B[3:0] */
    uint8_t vga_hsync;
    uint8_t vga_vsync;
    uint8_t has_pmod;
    uint8_t has_vga;
} vzlab_model_ext_outputs;
typedef struct vzlab_model_ext_api {
    uint32_t abi_major;      /* VZLAB_MODEL_EXT_ABI_MAJOR (1) */
    uint32_t struct_bytes;   /* sizeof(struct vzlab_model_ext_api) */
    uint32_t capabilities;   /* bitmask of VZLAB_MODEL_CAP_* */
    uint32_t reserved;
    int (*eval_ext)(void* instance, uint64_t time_ps,
                    const struct vzlab_model_inputs* in,
                    const struct vzlab_model_ext_inputs* ext_in,
                    struct vzlab_model_outputs* out,
                    struct vzlab_model_ext_outputs* ext_out,
                    char* error, size_t capacity);
} vzlab_model_ext_api;
typedef const struct vzlab_model_ext_api* (*vzlab_model_ext_entry_fn)(void);
#ifdef __cplusplus
}
#endif
#endif
