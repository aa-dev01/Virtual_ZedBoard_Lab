// ARM-mode user-RTL shim: the private AXI4-Lite model table on top of one Verilated design.
//
// tools/user_rtl.py generates the design-specific half before including this file:
//   struct Design {
//     static void apply(Vvzlab_user&, const vzlab_arm_pins&);
//     static vzlab_arm_values values(const Vvzlab_user&);
//     static vzlab_arm_vga_values vga(const Vvzlab_user&);
//   };
#pragma once
#include "arm/model_abi.h"
#include "model/user_shim_common.hpp"

namespace {

void* create(uint32_t mode, uint32_t seed) {
    void* model = nullptr;
    guarded(nullptr, 0u, "", [&] {
        if (valid_seed(mode, seed)) model = std::make_unique<Model>(mode, seed).release();
    }, [] {});
    return model;
}
void destroy(void* opaque) { std::unique_ptr<Model>{static_cast<Model*>(opaque)}.reset(); }

int eval(void* opaque, uint64_t t, const vzlab_arm_pins* in, vzlab_arm_values* out, char* error, size_t capacity) {
    return guarded(error, capacity, "arm model exception", [&] {
        if (opaque == nullptr || in == nullptr || out == nullptr) throw std::runtime_error("null arm model pointer");
        auto& m = *static_cast<Model*>(opaque);
        m.require_healthy("model is in fatal error state");
        m.context.time(t);
        Design::apply(*m.rtl, *in);
        m.rtl->eval();
        *out = Design::values(*m.rtl);
    }, [&] { clear(out); });
}

[[maybe_unused]] int read_vga(void* opaque, vzlab_arm_vga_values* out) {
    if (opaque == nullptr || out == nullptr) return -1;
    *out = Design::vga(*static_cast<Model*>(opaque)->rtl);
    return 0;
}

const vzlab_arm_api api{1u, sizeof(vzlab_arm_api), create, destroy, eval};
[[maybe_unused]] const vzlab_arm_ext_api ext_api{VZLAB_ARM_EXT_VERSION, sizeof(vzlab_arm_ext_api), VZLAB_ARM_CAP_VGA,
                                                 0u, read_vga};

} // namespace

extern "C" __attribute__((visibility("default"))) const vzlab_arm_api* vzlab_arm_model_entry_v1() { return &api; }
#ifdef VZLAB_SHIM_ARM_VGA
extern "C" __attribute__((visibility("default"))) const vzlab_arm_ext_api* vzlab_arm_model_ext_entry_v1() {
    return &ext_api;
}
#endif
