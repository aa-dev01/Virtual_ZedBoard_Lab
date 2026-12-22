#pragma once
#include "model/loader.hpp"
#include "sim/net.hpp"
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace vzlab {
namespace plugin { class Host; }
namespace trace { class Analyzer; }
enum class NetId : unsigned {
    clk, reset_n, rom_data, external_ff, stimulus, pull_low, sda,
    addr, comb, captured, cross_capture, stim_capture, sda_read, sync_count, skew_clk, loop,
    switches, buttons, leds, segments_lo, segments_hi, count
};
constexpr unsigned net_count = static_cast<unsigned>(NetId::count);
enum class Input { stimulus, pull_low, external_sda, reset_n, switches, buttons };
enum class Broken { none, one_eval, skew_clock, pre_edge, no_async_reset };
struct Config {
    bool devices_first{false}, trace{false}, clock_enabled{true}, oscillate{false}, builtin_rom{true};
    uint64_t half_period_ps{5}, reset_release_ps{2}, activity_budget{4096};
    Pull sda_pull{Pull::up};
    Broken broken{Broken::none};
    std::optional<ModelInitialization> initialization;
};
struct Snapshot {
    Stamp stamp;
    uint64_t boundary{};
    uint8_t addr{}, rom_data{}, comb{}, captured{}, external_ff{}, cross_capture{}, stim_capture{};
    uint8_t reset_n{}, sync_count{}, sda{}, sda_read{};
    bool settled{}, paused{};
    uint8_t sda_o{}, sda_oe{};
};

class ClockReset;
class RtlAdapter;
class Rom;
class ExternalFlop;
class ClockHop;
class Inverter;

// One Session and one elaborated SystemC graph per worker process.
class Session {
public:
    Session(const std::filesystem::path& model, Config config = {});
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Snapshot initialize();
    void schedule(uint64_t time_ps, Input target, Logic value);
    Snapshot run_until(uint64_t target_ps);
    Snapshot step_edge();
    Snapshot pause();
    Snapshot snapshot() const;
    Net& net(NetId id) { return *nets_.at(static_cast<unsigned>(id)); }
    const Net& net(NetId id) const { return *nets_.at(static_cast<unsigned>(id)); }
    bool inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = 0xFFFFFFFFFFFFFFFFULL);
    bool clear_fault(uint32_t net_id = 0xFFFFFFFFu);
    Capture& capture() { return capture_; }
    void seed_analyzer(trace::Analyzer& analyzer);
    uint64_t max_activity() const { return guard_.max_activity(); }
    uint64_t eval_count() const;
    bool faulted() const { return faulted_; }
    plugin::Host& devices() { return *plugins_; }
    const std::string& diagnostic() const { return diagnostic_; }
    void fail(std::string diagnostic) { faulted_ = true; if (diagnostic_.empty()) diagnostic_ = std::move(diagnostic); }
    const char* model_identity() const { return model_.identity(); }
    bool has_pmod() const noexcept { return model_.has_pmod(); }
    bool has_vga() const noexcept { return model_.has_vga(); }
    bool has_batch() const noexcept { return model_.has_batch(); }
    uint32_t batch_tier() const noexcept { return model_.batch_tier(); }
    uint64_t half_period_ps() const noexcept { return config_.half_period_ps; }
    bool can_fast_batch() const noexcept;
    bool is_fast_batch_aligned() const noexcept;
    Snapshot align_fast_batch();
    Snapshot step_fast_batch(uint64_t max_cycles,
                             uint32_t flags,
                             vzlab_vga_bulk_state* vga_bulk,
                             vzlab_vga_edge_cb vga_cb,
                             void* vga_ctx,
                             vzlab_pmod_change_cb pmod_cb,
                             void* pmod_ctx,
                             vzlab_model_batch_result& result,
                             vzlab_model_ext_outputs* ext_out = nullptr);
    void set_ext_io_hooks(std::function<uint32_t()> read_pmod_in,
                          std::function<void(const vzlab_model_ext_outputs&)> on_ext_eval);
    void notify_ext_input_changed();
private:
    using RomLookup = uint8_t (*)(uint8_t);
    struct Command { Input target; Logic value; };
    RomLookup fixture_rom() const noexcept;
    uint64_t run_fixture_batch(uint64_t t_start, uint64_t max_cycles, uint32_t flags, vzlab_model_inputs& in,
                               vzlab_model_outputs& out, vzlab_model_batch_result& result);
    void check_live() const;
    void settle();
    void advance_to(uint64_t horizon);
    void apply(const Command& command);
    Snapshot publish();
    Config config_;
    Capture capture_;
    ActivityGuard guard_;
    CompiledModel model_;
    std::vector<std::unique_ptr<Net>> nets_;
    DriverHandle stimulus_driver_{}, pull_driver_{}, external_sda_driver_{};
    DriverHandle switches_driver_{}, buttons_driver_{};
    std::unique_ptr<ClockReset> sources_;
    std::unique_ptr<RtlAdapter> adapter_;
    std::unique_ptr<Rom> rom_;
    std::unique_ptr<ExternalFlop> flop_;
    std::unique_ptr<ClockHop> hop_;
    std::unique_ptr<Inverter> inverter_;
    std::unique_ptr<plugin::Host> plugins_;
    std::map<uint64_t, std::vector<Command>> commands_; // Admission horizons, never a time engine.
    bool initialized_{false}, faulted_{false};
    uint64_t boundary_{};
    Snapshot snapshot_{};
    std::string diagnostic_;
};
} // namespace vzlab
