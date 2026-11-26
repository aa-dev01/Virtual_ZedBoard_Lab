#include "model/loader.hpp"
#include "common/logic.hpp"
#include <cstring>
#include <dlfcn.h>

namespace vzlab {
CompiledModel::CompiledModel(const std::filesystem::path& path, std::optional<ModelInitialization> initialization) {
    library_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library_) throw Error("cannot load compiled model " + path.string() + ": " + dlerror());
    try {
        dlerror();
        auto entry = reinterpret_cast<vzlab_model_entry_fn>(dlsym(library_, "vzlab_model_entry_v1"));
        if (const char* e = dlerror()) throw Error(e);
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
    // Teardown only. Replacement always starts a fresh OS process.
    if (library_) dlclose(library_);
}
vzlab_model_outputs CompiledModel::eval(uint64_t time, const vzlab_model_inputs& inputs) {
    char error[512]{};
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
        char error[512]{};
        if (ext_->eval_ext(instance_, time_ps, &in, &ext_in, &out, &ext_out, error, sizeof(error)) != 0)
            throw Error("compiled model evaluation failed: " + std::string(error));
    }
}
} // namespace vzlab
