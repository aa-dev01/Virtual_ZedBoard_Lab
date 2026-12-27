#include "model/loader.hpp"
#include "common/logic.hpp"
#include "model/dso_bridge.hpp"
#include <dlfcn.h>

namespace vzlab {
CompiledModel::CompiledModel(const std::filesystem::path& path, std::optional<ModelInitialization> initialization) {
    library_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library_) {
        const char* err = dlerror();
        throw Error("cannot load compiled model " + path.string() + ": " + (err ? err : "unknown dlopen error"));
    }
    try {
        dlerror();
        auto entry = dso::load_sym<vzlab_model_entry_fn>(library_, "vzlab_model_entry_v1");
        if (const char* e = dlerror()) throw Error(e);
        if (!entry) throw Error("missing vzlab_model_entry_v1: null symbol");
        api_ = entry();
        if (!api_ || api_->abi_major != 2 || api_->struct_bytes < offsetof(vzlab_model_api, create_seeded) ||
            !api_->identity || !api_->create || !api_->eval || !api_->destroy)
            throw Error("incompatible private compiled-model ABI");
        if (auto ext_entry = dso::load_sym<vzlab_model_ext_entry_fn>(library_, "vzlab_model_ext_entry_v1")) {
            ext_ = ext_entry();
            if (!ext_ || ext_->abi_major != VZLAB_MODEL_EXT_ABI_MAJOR || ext_->struct_bytes < sizeof(vzlab_model_ext_api) || !ext_->eval_ext)
                throw Error("incompatible private model extension ABI");
        }
        if (auto batch_entry = dso::load_sym<vzlab_model_batch_entry_fn>(library_, "vzlab_model_batch_entry_v1")) {
            batch_ = batch_entry();
            if (!batch_ || batch_->abi_major != VZLAB_MODEL_BATCH_ABI_MAJOR || batch_->struct_bytes < sizeof(vzlab_model_batch_api) || !batch_->step_batch)
                throw Error("incompatible private model batch ABI");
        }
        char error[512]{};
        if (initialization) {
            if (api_->struct_bytes < sizeof(vzlab_model_api) || !api_->create_seeded)
                throw Error("compiled model does not support seeded creation");
            if (initialization->mode > 2 || initialization->seed > INT32_MAX)
                throw Error("invalid model initialization mode/seed");
            instance_ = api_->create_seeded(initialization->mode, initialization->seed, error, sizeof(error));
        } else instance_ = api_->create(error, sizeof(error));
        if (!instance_) throw Error("compiled model construction failed: " + std::string(error));
    } catch (...) { dlclose(library_); library_ = nullptr; throw; }
}
CompiledModel::~CompiledModel() {
    if (instance_) api_->destroy(instance_);
    if (library_) dlclose(library_);
}
vzlab_model_outputs CompiledModel::eval(uint64_t time, const vzlab_model_inputs& inputs) {
    char error[512];
    error[0] = '\0';
    vzlab_model_outputs out{};
    if (api_->eval(instance_, time, &inputs, &out, error, sizeof(error))) {
        error[sizeof(error) - 1] = '\0';
        throw Error("compiled model evaluation failed: " + std::string(error));
    }
    return out;
}
void CompiledModel::eval_ext(uint64_t time_ps, const vzlab_model_inputs& in, const vzlab_model_ext_inputs& ext_in,
                             vzlab_model_outputs& out, vzlab_model_ext_outputs& ext_out) const {
    if (!ext_ || !ext_->eval_ext) return;
    char error[512];
    error[0] = '\0';
    if (ext_->eval_ext(instance_, time_ps, &in, &ext_in, &out, &ext_out, error, sizeof(error)) != 0) {
        error[sizeof(error) - 1] = '\0';
        throw Error("compiled model evaluation failed: " + std::string(error));
    }
}
void CompiledModel::step_batch(uint64_t t_start_ps, uint64_t half_period_ps, uint64_t max_cycles, uint32_t flags,
                               const vzlab_model_inputs& in, const vzlab_model_ext_inputs* ext_in,
                               vzlab_model_outputs& out, vzlab_model_ext_outputs* ext_out,
                               vzlab_vga_bulk_state* vga_bulk, vzlab_vga_edge_cb vga_cb, void* vga_ctx,
                               vzlab_pmod_change_cb pmod_cb, void* pmod_ctx, vzlab_model_batch_result& result) const {
    if (!batch_ || !batch_->step_batch) throw Error("compiled model does not support batch evaluation");
    char error[512]{};
    if (batch_->step_batch(instance_, t_start_ps, half_period_ps, max_cycles, flags, &in, ext_in, &out, ext_out,
                           vga_bulk, vga_cb, vga_ctx, pmod_cb, pmod_ctx, &result, error, sizeof(error)) != 0)
        throw Error("compiled model batch evaluation failed: " + std::string(error));
}
} // namespace vzlab
