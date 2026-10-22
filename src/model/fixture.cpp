#include "model/private_abi.h"
#ifndef VZLAB_MODEL_HEADER
#define VZLAB_MODEL_HEADER "Vsemantic_top.h"
#define VZLAB_MODEL_CLASS Vsemantic_top
#define VZLAB_MODEL_IDENTITY "semantic_top/verilator-5.052/private-v2"
#endif
#include VZLAB_MODEL_HEADER
#include "verilated.h"
#include <cstdio>
#include <exception>
#include <memory>

namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<VZLAB_MODEL_CLASS> rtl;
    Model(uint32_t mode = 1, uint32_t seed = 1) {
        context.threads(1);
        // Deliberately hostile known power-up state. Correctness must come from
        // the fixture's explicit initialization/reset, not default zero filling.
        context.randReset(static_cast<int>(mode));
        context.randSeed(static_cast<int>(seed));
        rtl = std::make_unique<VZLAB_MODEL_CLASS>(&context);
    }
    ~Model() { rtl->final(); }
};
void message(char* out, size_t n, const char* text) { if (out && n) std::snprintf(out, n, "%s", text); }
void* create(char* error, size_t n) {
    try { return new Model; }
    catch (const std::exception& e) { message(error, n, e.what()); return nullptr; }
    catch (...) { message(error, n, "unknown model construction failure"); return nullptr; }
}
void* create_seeded(uint32_t mode, uint32_t seed, char* error, size_t n) {
    try {
        if (mode > 2 || seed > INT32_MAX) { message(error, n, "invalid initialization mode/seed"); return nullptr; }
        return new Model(mode, seed);
    } catch (const std::exception& e) { message(error, n, e.what()); return nullptr; }
    catch (...) { message(error, n, "unknown seeded model construction failure"); return nullptr; }
}
void destroy(void* opaque) { delete static_cast<Model*>(opaque); }
int eval(void* opaque, uint64_t t, const vzlab_model_inputs* in, vzlab_model_outputs* out,
         char* error, size_t n) {
    try {
        auto& m = *static_cast<Model*>(opaque);
        auto& r = *m.rtl;
        m.context.time(t);
        r.clk = in->clk; r.reset_n = in->reset_n; r.rom_data = in->rom_data;
        r.external_ff = in->external_ff; r.stimulus = in->stimulus;
        r.sda_i = in->sda_i; r.pull_low = in->pull_low;
#ifdef VZLAB_BENCH_MODEL
        r.switches = in->switches; r.buttons = in->buttons;
#endif
        r.eval();
        *out = {r.addr, r.comb, r.captured, r.cross_capture, r.stim_capture,
                r.sda_o, r.sda_oe, r.sda_read, r.sync_count, 0, 0, 0};
#ifdef VZLAB_BENCH_MODEL
        out->leds = r.leds; out->segments_lo = r.segments_lo; out->segments_hi = r.segments_hi;
#endif
        return 0;
    } catch (const std::exception& e) { message(error, n, e.what()); return -1; }
    catch (...) { message(error, n, "unknown model evaluation failure"); return -1; }
}
const vzlab_model_api api{2, sizeof(vzlab_model_api), VZLAB_MODEL_IDENTITY, create, destroy, eval, create_seeded};
}
extern "C" __attribute__((visibility("default"))) const vzlab_model_api* vzlab_model_entry_v1() { return &api; }
