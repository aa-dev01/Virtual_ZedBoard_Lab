#include "model/loader.hpp"
#include "common/logic.hpp"
#include <cstring>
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
        void* sym = dlsym(library_, "vzlab_model_entry_v1");
        if (const char* e = dlerror()) throw Error(e);
        if (!sym) throw Error("missing vzlab_model_entry_v1: null symbol");
        vzlab_model_entry_fn entry = nullptr;
        std::memcpy(&entry, &sym, sizeof(entry));
        api_ = entry();
        if (!api_ || api_->abi_major != 2 || api_->struct_bytes < offsetof(vzlab_model_api, create_seeded) ||
            !api_->identity || !api_->create || !api_->eval || !api_->destroy)
            throw Error("incompatible private compiled-model ABI");
        dlerror();
        void* ext_sym = dlsym(library_, "vzlab_model_ext_entry_v1");
        dlerror();
        if (ext_sym != nullptr) {
            vzlab_model_ext_entry_fn ext_entry = nullptr;
            std::memcpy(&ext_entry, &ext_sym, sizeof(ext_entry));
            const vzlab_model_ext_api* ext_api = ext_entry ? ext_entry() : nullptr;
            if (!ext_api || ext_api->abi_major != VZLAB_MODEL_EXT_ABI_MAJOR ||
                ext_api->struct_bytes < sizeof(vzlab_model_ext_api) || !ext_api->eval_ext) {
                throw Error("incompatible private model extension ABI");
            }
            ext_ = ext_api;
        }
        dlerror();
        void* batch_sym = dlsym(library_, "vzlab_model_batch_entry_v1");
        dlerror();
        if (batch_sym != nullptr) {
            vzlab_model_batch_entry_fn batch_entry = nullptr;
            std::memcpy(&batch_entry, &batch_sym, sizeof(batch_entry));
            const vzlab_model_batch_api* batch_api = batch_entry ? batch_entry() : nullptr;
            if (!batch_api || batch_api->abi_major != VZLAB_MODEL_BATCH_ABI_MAJOR ||
                batch_api->struct_bytes < sizeof(vzlab_model_batch_api) || !batch_api->step_batch) {
                throw Error("incompatible private model batch ABI");
            }
            batch_ = batch_api;
        }
        char error[512];
        error[0] = '\0';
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
    // Teardown only. Replacement always starts a fresh OS process.
    if (library_) dlclose(library_);
}
vzlab_model_outputs CompiledModel::eval(uint64_t time, const vzlab_model_inputs& inputs) {
    char error[512];
    error[0] = '\0';
    vzlab_model_outputs out{};
    if (api_->eval(instance_, time, &inputs, &out, error, sizeof(error)))
        throw Error("compiled model evaluation failed: " + std::string(error));
    return out;
}
void CompiledModel::eval_ext(uint64_t time_ps,
                             const vzlab_model_inputs& in,
                             const vzlab_model_ext_inputs& ext_in,
                             vzlab_model_outputs& out,
                             vzlab_model_ext_outputs& ext_out) const {
    if (ext_ && ext_->eval_ext) {
        char error[512];
        error[0] = '\0';
        if (ext_->eval_ext(instance_, time_ps, &in, &ext_in, &out, &ext_out, error, sizeof(error)) != 0)
            throw Error("compiled model evaluation failed: " + std::string(error));
    }
}
void CompiledModel::step_batch(uint64_t t_start_ps,
                               uint64_t half_period_ps,
                               uint64_t max_cycles,
                               uint32_t flags,
                               const vzlab_model_inputs& in,
                               const vzlab_model_ext_inputs* ext_in,
                               vzlab_model_outputs& out,
                               vzlab_model_ext_outputs* ext_out,
                               vzlab_vga_bulk_state* vga_bulk,
                               vzlab_vga_edge_cb vga_cb,
                               void* vga_ctx,
                               vzlab_pmod_change_cb pmod_cb,
                               void* pmod_ctx,
                               vzlab_model_batch_result& result) const {
    if (!batch_ || !batch_->step_batch) {
        throw Error("compiled model does not support batch evaluation");
    }
    char error[512];
    error[0] = '\0';
    const int rc = batch_->step_batch(instance_, t_start_ps, half_period_ps, max_cycles, flags,
                                      &in, ext_in, &out, ext_out, vga_bulk, vga_cb, vga_ctx,
                                      pmod_cb, pmod_ctx, &result, error, sizeof(error));
    if (rc != 0) {
        throw Error("compiled model batch evaluation failed: " + std::string(error));
    }
}
} // namespace vzlab
