#pragma once
#include "model/private_abi.h"
#include <cstdint>
#include <filesystem>

namespace vzlab {
class CompiledModel {
public:
    explicit CompiledModel(const std::filesystem::path& path);
    ~CompiledModel();
    CompiledModel(const CompiledModel&) = delete;
    CompiledModel& operator=(const CompiledModel&) = delete;
    vzlab_model_outputs eval(uint64_t time, const vzlab_model_inputs& inputs);
    const char* identity() const { return api_->identity; }
private:
    void* library_{};
    const vzlab_model_api* api_{};
    void* instance_{};
};
} // namespace vzlab
