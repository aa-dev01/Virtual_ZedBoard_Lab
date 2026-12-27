#pragma once
#include "model/private_abi.h"
#include <cstdint>
#include <filesystem>
#include <optional>

namespace vzlab {
struct ModelInitialization { uint32_t mode{1}, seed{1}; };
class CompiledModel {
public:
    explicit CompiledModel(const std::filesystem::path& path, std::optional<ModelInitialization> initialization = {});
    ~CompiledModel();
    CompiledModel(const CompiledModel&) = delete;
    CompiledModel& operator=(const CompiledModel&) = delete;
    vzlab_model_outputs eval(uint64_t time, const vzlab_model_inputs& inputs);
    int eval_raw(uint64_t time, const vzlab_model_inputs& in, vzlab_model_outputs& out,
                 char* err, size_t cap) const noexcept {
        return api_->eval(instance_, time, &in, &out, err, cap);
    }
    bool has_ext() const noexcept { return ext_ != nullptr; }
    bool has_pmod() const noexcept { return ext_ && (ext_->capabilities & VZLAB_MODEL_CAP_PMOD) != 0u; }
    bool has_vga() const noexcept { return ext_ && (ext_->capabilities & VZLAB_MODEL_CAP_VGA) != 0u; }
    bool has_batch() const noexcept { return batch_ != nullptr; }
    const vzlab_model_batch_api* batch_api() const noexcept { return batch_; }
    uint32_t batch_tier() const noexcept { return batch_ ? batch_->tier : static_cast<uint32_t>(VZLAB_BATCH_TIER_NONE); }
    void eval_ext(uint64_t time_ps, const vzlab_model_inputs& in, const vzlab_model_ext_inputs& ext_in,
                  vzlab_model_outputs& out, vzlab_model_ext_outputs& ext_out) const;
    int eval_ext_raw(uint64_t time_ps, const vzlab_model_inputs& in, const vzlab_model_ext_inputs& ext_in,
                     vzlab_model_outputs& out, vzlab_model_ext_outputs& ext_out,
                     char* err, size_t cap) const noexcept {
        return ext_->eval_ext(instance_, time_ps, &in, &ext_in, &out, &ext_out, err, cap);
    }
    void step_batch(uint64_t t_start_ps, uint64_t half_period_ps, uint64_t max_cycles, uint32_t flags,
                    const vzlab_model_inputs& in, const vzlab_model_ext_inputs* ext_in,
                    vzlab_model_outputs& out, vzlab_model_ext_outputs* ext_out,
                    vzlab_vga_bulk_state* vga_bulk, vzlab_vga_edge_cb vga_cb, void* vga_ctx,
                    vzlab_pmod_change_cb pmod_cb, void* pmod_ctx, vzlab_model_batch_result& result) const;
    const char* identity() const { return api_->identity; }
private:
    void* library_{};
    const vzlab_model_api* api_{};
    const vzlab_model_ext_api* ext_{};
    const vzlab_model_batch_api* batch_{};
    void* instance_{};
};
} // namespace vzlab
