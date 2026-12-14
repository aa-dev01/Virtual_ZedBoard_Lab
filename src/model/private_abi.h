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

/* Additive optional fast-batch ABI for high-throughput PL simulation.
 * Built-in DSOs need not define or export vzlab_model_batch_entry_v1. */
enum {
    VZLAB_MODEL_BATCH_ABI_MAJOR = 1u,
    VZLAB_BATCH_FLAG_BREAK_ON_LED = 1u << 0u,
    VZLAB_BATCH_FLAG_BREAK_ON_PMOD = 1u << 1u
};
enum {
    VZLAB_BATCH_STOP_LIMIT = 0u,
    VZLAB_BATCH_STOP_LED = 1u,
    VZLAB_BATCH_STOP_PMOD = 2u,
    VZLAB_BATCH_STOP_VGA_EDGE = 3u,
    VZLAB_BATCH_STOP_FATAL = 4u
};
enum {
    VZLAB_BATCH_TIER_NONE = 0u,
    VZLAB_BATCH_TIER_1 = 10u,
    VZLAB_BATCH_TIER_1_5 = 15u,
    VZLAB_BATCH_TIER_3A = 30u,
    VZLAB_BATCH_TIER_3B = 31u
};
typedef struct vzlab_vga_bulk_state {
    uint16_t* row_buf;
    const uint16_t* sample_clks;
    uint32_t sample_count;
    uint32_t px_idx;
    uint32_t clk_in_line;
    uint32_t max_clk_in_line;
    uint32_t held_rgb12;
    uint32_t prev_rgb12;
    uint8_t held_hs;
    uint8_t held_vs;
    uint8_t expected_hs;
    uint8_t expected_vs;
    uint8_t row_nonblack;
    uint8_t active;
    uint16_t reserved;
} vzlab_vga_bulk_state;
typedef int (*vzlab_vga_edge_cb)(void* ctx,
                                 uint64_t rise_time_ps,
                                 uint32_t held_rgb12,
                                 uint8_t held_hs,
                                 uint8_t held_vs);
typedef int (*vzlab_pmod_change_cb)(void* ctx,
                                    uint64_t rise_time_ps,
                                    uint32_t pmod_out,
                                    uint32_t pmod_oe,
                                    uint32_t* pmod_in_inout);
typedef struct vzlab_model_batch_result {
    uint64_t cycles_run;
    uint64_t led_high_cycles[8];
    uint32_t stop_reason;
    uint32_t reserved;
} vzlab_model_batch_result;
typedef struct vzlab_model_batch_api {
    uint32_t abi_major;    /* VZLAB_MODEL_BATCH_ABI_MAJOR (1) */
    uint32_t struct_bytes; /* sizeof(struct vzlab_model_batch_api) */
    uint32_t tier;         /* VZLAB_BATCH_TIER_* */
    uint32_t reserved;
    int (*step_batch)(void* instance,
                      uint64_t t_start_ps,
                      uint64_t half_period_ps,
                      uint64_t max_cycles,
                      uint32_t flags,
                      const struct vzlab_model_inputs* in,
                      const struct vzlab_model_ext_inputs* ext_in,
                      struct vzlab_model_outputs* out,
                      struct vzlab_model_ext_outputs* ext_out,
                      struct vzlab_vga_bulk_state* vga_bulk,
                      vzlab_vga_edge_cb vga_cb,
                      void* vga_ctx,
                      vzlab_pmod_change_cb pmod_cb,
                      void* pmod_ctx,
                      struct vzlab_model_batch_result* result,
                      char* error,
                      size_t capacity);
} vzlab_model_batch_api;
typedef const struct vzlab_model_batch_api* (*vzlab_model_batch_entry_fn)(void);
#ifdef __cplusplus
}
#endif
#endif
