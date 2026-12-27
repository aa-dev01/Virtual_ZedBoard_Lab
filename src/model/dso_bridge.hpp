#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

namespace vzlab::dso {

template <class Fn>
inline Fn load_sym(void* lib, const char* sym) noexcept {
    static_assert(sizeof(Fn) == sizeof(void*));
    if (!lib) return nullptr;
    void* p = dlsym(lib, sym);
    Fn fn{};
    if (p) std::memcpy(&fn, &p, sizeof(fn));
    return fn;
}

template <class Api, class Err = std::runtime_error>
class ModelHandle {
    struct Deleter {
        void (*destroy)(void*){nullptr};
        void operator()(void* p) const noexcept { if (p && destroy) destroy(p); }
    };
    void* lib_{};
    const Api* api_{};
    std::unique_ptr<void, Deleter> inst_{nullptr, Deleter{}};

public:
    ModelHandle() = default;
    void open(const std::filesystem::path& path, const char* entry_sym, const char* label,
              unsigned mode, unsigned seed) {
        lib_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!lib_) { const char* e = dlerror(); throw Err(e ? e : "dlopen failed"); }
        auto entry = load_sym<const Api* (*)()>(lib_, entry_sym);
        if (!entry || !(api_ = entry()) || api_->version != 1 || api_->bytes != sizeof(Api) ||
            !api_->create || !api_->destroy || !api_->eval)
            throw Err(std::string("incompatible private ") + label + " model");
        inst_ = {api_->create(mode, seed), Deleter{api_->destroy}};
        if (!inst_) throw Err(std::string(label) + " model creation failed");
    }
    template <class Fn> Fn optional_sym(const char* sym) const noexcept { return load_sym<Fn>(lib_, sym); }
    void* raw() const noexcept { return inst_.get(); }
    template <class Pins, class Values>
    void eval(uint64_t time_ps, const Pins& in, Values& out) const {
        char error[256]{};
        if (api_->eval(inst_.get(), time_ps, &in, &out, error, sizeof(error))) throw Err(error);
    }
};

} // namespace vzlab::dso

#ifdef VZLAB_VERILATED_DSO
namespace vzlab::dso {
template <class Rtl>
struct VerilatedInstance {
    VerilatedContext context;
    std::unique_ptr<Rtl> rtl;
    VerilatedInstance(uint32_t mode, uint32_t seed) {
        context.threads(1);
        context.randReset(mode);
        context.randSeed(seed);
        rtl = std::make_unique<Rtl>(&context);
    }
    ~VerilatedInstance() { if (rtl) rtl->final(); }
};
} // namespace vzlab::dso

#define VZLAB_VERILATED_MODEL(Rtl, Api, Pins, Values, EntrySym, Label, ...) \
namespace { \
using VzInst = ::vzlab::dso::VerilatedInstance<Rtl>; \
void* vz_create(uint32_t mode, uint32_t seed) { try { return new VzInst(mode, seed); } catch (...) { return nullptr; } } \
void vz_destroy(void* p) { delete static_cast<VzInst*>(p); } \
int vz_eval(void* p, uint64_t time, const Pins* in, Values* out, char* error, size_t size) { \
    try { auto& m = *static_cast<VzInst*>(p); auto& r = *m.rtl; m.context.time(time); __VA_ARGS__ return 0; } \
    catch (const std::exception& e) { std::snprintf(error, size, "%s", e.what()); return -1; } \
    catch (...) { std::snprintf(error, size, "%s model exception", Label); return -1; } \
} \
const Api vz_api{1, sizeof(Api), vz_create, vz_destroy, vz_eval}; \
} \
extern "C" __attribute__((visibility("default"))) const Api* EntrySym() { return &vz_api; }
#endif
