#include "model/private_abi.h"
#include "Vsemantic_top.h"
#include "verilated.h"
#include <cstdio>
#include <exception>
#include <memory>

namespace {
struct Model {
    VerilatedContext context;
    std::unique_ptr<Vsemantic_top> rtl;
    Model() {
        context.threads(1);
        // Deliberately hostile known power-up state. Correctness must come from
        // the fixture's explicit initialization/reset, not default zero filling.
        context.randReset(1);
        context.randSeed(1);
        rtl = std::make_unique<Vsemantic_top>(&context);
    }
    ~Model() { rtl->final(); }
};
void message(char* out, size_t n, const char* text) { if (out && n) std::snprintf(out, n, "%s", text); }
void* create(char* error, size_t n) {
    try { return new Model; }
    catch (const std::exception& e) { message(error, n, e.what()); return nullptr; }
    catch (...) { message(error, n, "unknown model construction failure"); return nullptr; }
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
        r.eval();
        *out = {r.addr, r.comb, r.captured, r.cross_capture, r.stim_capture,
                r.sda_o, r.sda_oe, r.sda_read, r.sync_count};
        return 0;
    } catch (const std::exception& e) { message(error, n, e.what()); return -1; }
    catch (...) { message(error, n, "unknown model evaluation failure"); return -1; }
}
const vzlab_model_api api{1, sizeof(vzlab_model_api), "semantic_top/verilator-5.052/private-v1", create, destroy, eval};
}
extern "C" __attribute__((visibility("default"))) const vzlab_model_api* vzlab_model_entry_v1() { return &api; }
