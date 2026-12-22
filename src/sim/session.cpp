#include "sim/session.hpp"
#include "trace/analyzer.hpp"
#include "plugin/host.hpp"
#include <algorithm>
#include <limits>

namespace vzlab {
namespace {
constexpr ActorId host_id = 1, source_id = 2, rtl_id = 3, rom_id = 4, flop_id = 5, hop_id = 6, loop_id = 7;
sc_core::sc_time ps(uint64_t ticks) { return sc_core::sc_time::from_value(ticks); }
void require_time_add(uint64_t a, uint64_t b) {
    if (b > UINT64_MAX - a) throw Error("simulation time overflow");
}
}

class ClockReset final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ClockReset);
    ClockReset(sc_core::sc_module_name name, Net& clock, Net& reset, const Config& config)
        : sc_module(name), clock_(clock), reset_(reset), config_(config) {
        clock_driver_ = clock_.bind(source_id, DriveMode::push_pull, Logic::known(0));
        // Establish an inactive level before explicitly asserting reset in the
        // t=0 setup barrier. Verilator's first eval is not itself a reset edge.
        reset_driver_ = reset_.bind(source_id, DriveMode::push_pull, Logic::known(1));
        SC_METHOD(clock_edge); sensitive << start_ << clock_tick_; dont_initialize();
        SC_THREAD(reset_thread);
    }
    void start() { start_.notify(sc_core::SC_ZERO_TIME); }
    void reset(Logic value) { reset_.drive(reset_driver_, source_id, value); }
    uint64_t next_edge() const { return next_edge_; }
    void park() {
        if (!config_.clock_enabled || parked_) return;
        clock_tick_.cancel();
        parked_ = true;
        next_edge_ = UINT64_MAX;
    }
    void unpark(uint64_t advance_ps = 0u) {
        if (!config_.clock_enabled || !parked_) return;
        parked_ = false;
        require_time_add(now_ps(), advance_ps);
        const uint64_t base_ps = now_ps() + advance_ps;
        require_time_add(base_ps, config_.half_period_ps);
        const uint64_t delay_ps = advance_ps + config_.half_period_ps;
        next_edge_ = base_ps + config_.half_period_ps;
        clock_tick_.notify(ps(delay_ps));
    }
    bool parked() const noexcept { return parked_; }
private:
    void clock_edge() { // A method: a thread would switch stacks twice per edge.
        if (!config_.clock_enabled) return;
        if (started_) clock_.drive(clock_driver_, source_id, Logic::known(high_ = !high_));
        started_ = true;
        require_time_add(now_ps(), config_.half_period_ps);
        next_edge_ = now_ps() + config_.half_period_ps;
        clock_tick_.notify(ps(config_.half_period_ps));
    }
    void reset_thread() { wait(start_); wait(ps(config_.reset_release_ps)); reset(Logic::known(1)); }
    Net& clock_;
    Net& reset_;
    Config config_;
    sc_core::sc_event start_;
    sc_core::sc_event clock_tick_;
    DriverHandle clock_driver_{}, reset_driver_{};
    uint64_t next_edge_{UINT64_MAX};
    bool parked_{false}, started_{false}, high_{false};
};

class Rom final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(Rom);
    Rom(sc_core::sc_module_name name, Net& address, Net& data)
        : sc_module(name), address_(address), data_(data) {
        driver_ = data_.bind(rom_id, DriveMode::push_pull, Logic::known(0, 8));
        SC_METHOD(evaluate); sensitive << address_.changed_event(); dont_initialize();
    }
    static uint8_t lookup(uint8_t address) { return static_cast<uint8_t>(address * 13 + 7); }
private:
    void evaluate() {
        data_.drive(driver_, rom_id, Logic::known(lookup(static_cast<uint8_t>(address_.binary())), 8));
    }
    Net& address_; Net& data_; DriverHandle driver_{};
};

class ExternalFlop final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ExternalFlop);
    ExternalFlop(sc_core::sc_module_name name, Net& clock, Net& reset, Net& address, Net& output)
        : sc_module(name), clock_(clock), reset_(reset), address_(address), output_(output) {
        driver_ = output_.bind(flop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << clock_.changed_event() << reset_.changed_event(); dont_initialize();
    }
    void sync_after_batch(uint8_t value) { output_.drive(driver_, flop_id, Logic::known(value)); }
private:
    void evaluate() {
        const bool high = clock_.binary();
        if (!reset_.binary()) output_.drive(driver_, flop_id, Logic::known(0));
        else if (high && !previous_high_)
            output_.drive(driver_, flop_id, Logic::known(address_.binary() & 1));
        previous_high_ = high;
    }
    Net& clock_; Net& reset_; Net& address_; Net& output_;
    DriverHandle driver_{}; bool previous_high_{};
};

class ClockHop final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ClockHop);
    ClockHop(sc_core::sc_module_name name, Net& source, Net& destination)
        : sc_module(name), source_(source), destination_(destination) {
        driver_ = destination_.bind(hop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << source_.changed_event(); dont_initialize();
    }
private:
    void evaluate() { destination_.drive(driver_, hop_id, source_.read()); }
    Net& source_; Net& destination_; DriverHandle driver_{};
};

class RtlAdapter final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(RtlAdapter);
    RtlAdapter(sc_core::sc_module_name name, Session& session, CompiledModel& model, const Config& config)
        : sc_module(name), s_(session), model_(model), config_(config) {
        for (size_t i = 0; i < std::size(output_nets); ++i) {
            const auto id = output_nets[i];
            drivers_[i] = s_.net(id).bind(rtl_id, DriveMode::push_pull,
                                         Logic::known(0, s_.net(id).read().width));
        }
        sda_driver_ = s_.net(NetId::sda).bind(rtl_id, DriveMode::open_drain, Logic::released());
        SC_METHOD(evaluate);
        for (auto id : {clock_id(), NetId::reset_n, NetId::rom_data, NetId::external_ff,
                        NetId::stimulus, NetId::sda, NetId::pull_low, NetId::switches, NetId::buttons})
            sensitive << s_.net(id).changed_event();
        sensitive << ext_input_event_;
        dont_initialize();
    }
    uint64_t evaluations() const { return evaluations_; }
    const vzlab_model_outputs& outputs() const { return outputs_; }
    void set_ext_io_hooks(std::function<uint32_t()> read_pmod_in,
                          std::function<void(const vzlab_model_ext_outputs&)> on_ext_eval) {
        read_pmod_in_ = std::move(read_pmod_in);
        on_ext_eval_ = std::move(on_ext_eval);
    }
    void notify_ext_input_changed() {
        ext_input_event_.notify(sc_core::SC_ZERO_TIME);
    }
    vzlab_model_inputs sample_inputs(uint8_t clk_level) const {
        auto get = [this](NetId id) { return static_cast<uint8_t>(s_.net(id).binary()); };
        return vzlab_model_inputs{clk_level, get(NetId::reset_n), get(NetId::rom_data), get(NetId::external_ff),
            get(NetId::stimulus), get(NetId::sda), get(NetId::pull_low), get(NetId::switches), get(NetId::buttons)};
    }
    uint32_t sample_pmod_in() const {
        return read_pmod_in_ ? read_pmod_in_() : 0u;
    }
    void sync_after_batch(const vzlab_model_outputs& out, uint64_t evaluations) {
        outputs_ = out;
        evaluations_ += evaluations;
        last_time_ = now_ps();
        previous_clk_ = 0u;
        previous_reset_ = static_cast<uint8_t>(s_.net(NetId::reset_n).binary());
        drive_outputs(out);
    }
private:
    static constexpr NetId output_nets[]{NetId::addr, NetId::comb, NetId::captured, NetId::cross_capture,
        NetId::stim_capture, NetId::sda_read, NetId::sync_count, NetId::leds, NetId::segments_lo, NetId::segments_hi};
    void drive_outputs(const vzlab_model_outputs& out) {
        const std::array<uint8_t, std::size(output_nets)> values{out.addr, out.comb, out.captured, out.cross_capture,
            out.stim_capture, out.sda_read, out.sync_count, out.leds, out.segments_lo, out.segments_hi};
        for (size_t i = 0; i < values.size(); ++i) {
            if (values[i] == driven_[i]) continue; // These drivers are ours alone and start at known 0.
            driven_[i] = values[i];
            auto& net = s_.net(output_nets[i]);
            net.drive(drivers_[i], rtl_id, Logic::known(values[i], net.read().width));
        }
        const auto sda = out.sda_oe ? Logic::known(out.sda_o) : Logic::released();
        if (sda == driven_sda_) return;
        driven_sda_ = sda;
        s_.net(NetId::sda).drive(sda_driver_, rtl_id, sda);
    }
    NetId clock_id() const { return config_.broken == Broken::skew_clock ? NetId::skew_clk : NetId::clk; }
    void evaluate() {
        if (config_.broken == Broken::one_eval && last_time_ == now_ps()) return;
        last_time_ = now_ps();
        auto get = [this](NetId id) { return static_cast<uint8_t>(s_.net(id).binary()); };
        const auto clk = get(clock_id());
        auto reset = get(NetId::reset_n);
        // Negative control: suppress only the mid-cycle asynchronous reset activation.
        if (config_.broken == Broken::no_async_reset && now_ps() > 0 && clk == previous_clk_ && !reset && previous_reset_)
            return;
        previous_clk_ = clk; previous_reset_ = reset;
        vzlab_model_inputs in{clk, reset, get(NetId::rom_data), get(NetId::external_ff),
            get(NetId::stimulus), get(NetId::sda), get(NetId::pull_low), get(NetId::switches), get(NetId::buttons)};
        vzlab_model_outputs out{};
        if (model_.has_ext()) {
            vzlab_model_ext_inputs ext_in{};
            ext_in.pmod_in = read_pmod_in_ ? read_pmod_in_() : 0u;
            vzlab_model_ext_outputs ext_out{};
            model_.eval_ext(now_ps(), in, ext_in, out, ext_out);
            if (on_ext_eval_) {
                on_ext_eval_(ext_out);
            }
        } else {
            out = model_.eval(now_ps(), in);
        }
        outputs_ = out;
        ++evaluations_;
        drive_outputs(out);
    }
    Session& s_; CompiledModel& model_; Config config_;
    std::array<DriverHandle, std::size(output_nets)> drivers_{};
    std::array<uint8_t, std::size(output_nets)> driven_{};
    DriverHandle sda_driver_{};
    Logic driven_sda_{Logic::released()};
    sc_core::sc_event ext_input_event_{};
    std::function<uint32_t()> read_pmod_in_{};
    std::function<void(const vzlab_model_ext_outputs&)> on_ext_eval_{};
    uint64_t last_time_{UINT64_MAX}, evaluations_{};
    uint8_t previous_clk_{}, previous_reset_{};
    vzlab_model_outputs outputs_{};
};

class Inverter final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(Inverter);
    Inverter(sc_core::sc_module_name name, Net& wire, bool oscillate)
        : sc_module(name), wire_(wire), oscillate_(oscillate) {
        driver_ = wire_.bind(loop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << wire_.changed_event(); dont_initialize();
    }
private:
    void evaluate() { wire_.drive(driver_, loop_id, Logic::known(oscillate_ ? !wire_.binary() : 0)); }
    Net& wire_; bool oscillate_; DriverHandle driver_{};
};

Session::Session(const std::filesystem::path& path, Config config)
    : config_(config), capture_(config.trace), guard_(config.activity_budget), model_(path, config.initialization) {
    if (sc_core::sc_start_of_simulation_invoked())
        throw Error("SystemC graph replacement requires a fresh worker process");
    if (sc_core::sc_get_time_resolution() != sc_core::sc_time(1, sc_core::SC_PS))
        throw Error("set 1 ps SystemC resolution before constructing Session");
    if (config_.half_period_ps < 2 || config_.reset_release_ps == 0 ||
        config_.reset_release_ps >= config_.half_period_ps || config_.activity_budget == 0)
        throw Error("invalid clock/reset/activity configuration");
    const char* names[]{"clk", "reset_n", "rom_data", "external_ff", "stimulus", "pull_low", "sda",
        "addr", "comb", "captured", "cross_capture", "stim_capture", "sda_read", "sync_count", "skew_clk", "loop",
        "switches", "buttons", "leds", "segments_lo", "segments_hi"};
    static_assert(std::size(names) == net_count);
    for (unsigned i = 0; i < std::size(names); ++i) {
        const bool wide = i == 2 || i == 7 || i == 8 || i == 9 || i == 13 || i == 16 || i == 18;
        const uint8_t width = wide ? 8 : i == 17 ? 5 : i >= 19 ? 7 : 1;
        const auto pull = i == 6 ? config_.sda_pull : Pull::none;
        nets_.push_back(std::make_unique<Net>(names[i], static_cast<uint16_t>(i), width, pull, guard_, capture_));
    }
    stimulus_driver_ = net(NetId::stimulus).bind(host_id, DriveMode::push_pull, Logic::known(0));
    pull_driver_ = net(NetId::pull_low).bind(host_id, DriveMode::push_pull, Logic::known(0));
    external_sda_driver_ = net(NetId::sda).bind(host_id, DriveMode::push_pull, Logic::released());
    switches_driver_ = net(NetId::switches).bind(host_id, DriveMode::push_pull, Logic::known(0,8));
    buttons_driver_ = net(NetId::buttons).bind(host_id, DriveMode::push_pull, Logic::known(0,5));
    sources_ = std::make_unique<ClockReset>("sources", net(NetId::clk), net(NetId::reset_n), config_);
    if (config_.broken == Broken::skew_clock)
        hop_ = std::make_unique<ClockHop>("broken_clock_hop", net(NetId::clk), net(NetId::skew_clk));
    auto devices = [this] {
        if (config_.builtin_rom) rom_ = std::make_unique<Rom>("external_rom", net(NetId::addr), net(NetId::rom_data));
        flop_ = std::make_unique<ExternalFlop>("external_flop", net(NetId::clk), net(NetId::reset_n),
                                             net(NetId::addr), net(NetId::external_ff));
        plugins_ = std::make_unique<plugin::Host>("device_host", *this, config_.activity_budget);
    };
    if (config_.devices_first) devices();
    adapter_ = std::make_unique<RtlAdapter>("rtl_adapter", *this, model_, config_);
    if (!config_.devices_first) devices();
    inverter_ = std::make_unique<Inverter>("loop_probe", net(NetId::loop), config_.oscillate);
}
Session::~Session() { plugins_->shutdown(); }
void Session::check_live() const {
    guard_.check_owner();
    if (faulted_) throw Error("simulation session is faulted; restart the worker process: " + diagnostic_);
}
void Session::settle() {
    for (;;) {
        while (sc_core::sc_pending_activity_at_current_time()) sc_core::sc_start(sc_core::SC_ZERO_TIME);
        if (!plugins_->drain_due()) break;
    }
}
Snapshot Session::initialize() {
    check_live();
    if (initialized_) throw Error("session is already initialized");
    try {
        // All actors and initial drives exist before entering the kernel.
        sc_core::sc_start(sc_core::SC_ZERO_TIME);
        settle();
        sources_->reset(Logic::known(0));
        settle(); // Explicit reset edge, with clocks still disabled.
        plugins_->cold_start();
        settle(); // Plugin reset/start establish drives under asserted RTL reset.
        sources_->start();
        settle();
        initialized_ = true;
        return publish();
    } catch (const std::exception& e) { fail(e.what()); throw; }
    catch (...) { fail("unknown initialization failure"); throw; }
}
void Session::schedule(uint64_t time, Input target, Logic value) {
    check_live();
    value.validate();
    const unsigned width = target == Input::switches ? 8 : target == Input::buttons ? 5 : 1;
    if (value.width != width) throw Error("external fixture input width mismatch");
    if (time <= now_ps()) throw Error("external admission must be scheduled after the committed boundary");
    commands_[time].push_back({target, value});
}
void Session::apply(const Command& c) {
    switch (c.target) {
    case Input::stimulus: net(NetId::stimulus).drive(stimulus_driver_, host_id, c.value); break;
    case Input::pull_low: net(NetId::pull_low).drive(pull_driver_, host_id, c.value); break;
    case Input::external_sda: net(NetId::sda).drive(external_sda_driver_, host_id, c.value); break;
    case Input::reset_n: sources_->reset(c.value); break;
    case Input::switches: net(NetId::switches).drive(switches_driver_, host_id, c.value); break;
    case Input::buttons: net(NetId::buttons).drive(buttons_driver_, host_id, c.value); break;
    }
}
void Session::advance_to(uint64_t horizon) {
    if (horizon < now_ps()) throw Error("cannot run backwards");
    while (horizon > now_ps()) {
        sc_core::sc_start(ps(horizon - now_ps()), sc_core::SC_RUN_TO_TIME);
        // Real timer wakeups can pause early after a pin callback arms work.
        // Only this owner re-enters the kernel; first finish current clock work.
        if (now_ps() < horizon) settle();
    }
}
Snapshot Session::run_until(uint64_t target) {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (target < now_ps()) throw Error("cannot run backwards");
    try {
        for (;;) {
            const auto command_time = commands_.empty() ? UINT64_MAX : commands_.begin()->first;
            const auto horizon = std::min(command_time, plugins_->next_deadline());
            if (horizon == UINT64_MAX || horizon > target) break;
            advance_to(horizon);
            if (config_.broken != Broken::pre_edge) settle();
            // Operational post-edge barrier: kernel clock work has finished BEFORE any drive is staged.
            if (command_time == horizon) {
                auto batch = std::move(commands_.begin()->second);
                commands_.erase(commands_.begin());
                for (const auto& c : batch) apply(c);
            }
            settle();
        }
        advance_to(target);
        settle();
        return publish();
    } catch (const std::exception& e) { fail(e.what()); throw; }
    catch (...) { fail("unknown simulation failure"); throw; }
}
Snapshot Session::publish() {
    if (!plugins_->idle() || sc_core::sc_pending_activity_at_current_time()) throw Error("attempt to publish an unsettled boundary");
    capture_.commit();
    auto get = [this](NetId id) { return static_cast<uint8_t>(net(id).binary()); };
    snapshot_ = {{now_ps(), local_delta(), 0}, ++boundary_, get(NetId::addr), get(NetId::rom_data),
        get(NetId::comb), get(NetId::captured), get(NetId::external_ff), get(NetId::cross_capture),
        get(NetId::stim_capture), get(NetId::reset_n), get(NetId::sync_count), get(NetId::sda),
        get(NetId::sda_read), true, true};
    snapshot_.sda_o = adapter_->outputs().sda_o;
    snapshot_.sda_oe = adapter_->outputs().sda_oe;
    return snapshot_;
}
Snapshot Session::snapshot() const { check_live(); if (!initialized_) throw Error("no settled snapshot yet"); return snapshot_; }
Snapshot Session::pause() { check_live(); if (!initialized_) throw Error("not initialized"); return publish(); }
Snapshot Session::step_edge() {
    check_live();
    if (!config_.clock_enabled) throw Error("clock is disabled");
    return run_until(sources_->next_edge());
}
uint64_t Session::eval_count() const { return adapter_->evaluations(); }
bool Session::inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask) {
    check_live();
    if (net_id >= net_count) return false;
    nets_[net_id]->set_fault(kind, bit_mask);
    return true;
}
bool Session::clear_fault(uint32_t net_id) {
    check_live();
    if (net_id == 0xFFFFFFFFu) {
        for (auto& n : nets_) n->clear_fault();
        return true;
    }
    if (net_id >= net_count) return false;
    nets_[net_id]->clear_fault();
    return true;
}
void Session::seed_analyzer(trace::Analyzer& analyzer) {
    for (unsigned id = 0; id < net_count; ++id) {
        analyzer.seed_net(id, nets_[id]->read());
    }
}
void Session::set_ext_io_hooks(std::function<uint32_t()> read_pmod_in,
                               std::function<void(const vzlab_model_ext_outputs&)> on_ext_eval) {
    adapter_->set_ext_io_hooks(std::move(read_pmod_in), std::move(on_ext_eval));
}
void Session::notify_ext_input_changed() {
    adapter_->notify_ext_input_changed();
}
bool Session::can_fast_batch() const noexcept {
    return initialized_ && !faulted_ && config_.clock_enabled && !config_.trace && !config_.oscillate &&
           config_.broken == Broken::none && commands_.empty() &&
           plugins_->next_deadline() == UINT64_MAX &&
           std::all_of(nets_.begin(), nets_.end(), [](const auto& n) { return n->fault_kind() == ipc::FaultKind::none; }) &&
           (model_.has_batch() || (!model_.has_ext() && fixture_rom() != nullptr));
}
Session::RomLookup Session::fixture_rom() const noexcept {
    if (!config_.builtin_rom) return plugins_->combinational_rom();
    return plugins_->active_bindings() == 0u ? Rom::lookup : nullptr;
}
bool Session::is_fast_batch_aligned() const noexcept {
    if (!can_fast_batch()) return false;
    const uint64_t t = now_ps();
    if (t <= config_.reset_release_ps) return false;
    const uint64_t cycle_ps = 2ULL * config_.half_period_ps;
    if ((t % cycle_ps) != 0u) return false;
    const Logic clk_lv = net(NetId::clk).read();
    return clk_lv.x == 0u && clk_lv.z == 0u && (clk_lv.bits & 1ULL) == 0ULL;
}
Snapshot Session::align_fast_batch() {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (!can_fast_batch()) throw Error("fast batch preconditions not met");
    if (is_fast_batch_aligned()) return snapshot_;
    const uint64_t cycle_ps = 2ULL * config_.half_period_ps;
    const uint64_t t = now_ps();
    const uint64_t rem = cycle_ps - (t % cycle_ps);
    require_time_add(t, rem);
    uint64_t target = t + rem;
    if (target <= config_.reset_release_ps) {
        require_time_add(target, cycle_ps);
        target += cycle_ps;
    }
    return run_until(target);
}
// Batch for the built-in models. Their external ROM and flop close a loop around the RTL, so a cycle
// is not one call into the model. This runs the very delta cycles the kernel would: processes see the
// nets as they were, then all changes become visible together.
uint64_t Session::run_fixture_batch(uint64_t t_start, uint64_t max_cycles, uint32_t flags, vzlab_model_inputs& in,
                                    vzlab_model_outputs& out, vzlab_model_batch_result& result) {
    const auto lookup = fixture_rom();
    out = adapter_->outputs();
    const auto sda_drive = std::pair{out.sda_o, out.sda_oe};
    uint8_t address = out.addr;
    uint64_t evaluations = 0;
    const auto edge = [&](uint64_t time, uint8_t clk) {
        uint8_t flop = in.external_ff;
        if (!in.reset_n) flop = 0;
        else if (clk) flop = address & 1;
        in.clk = clk;
        bool model_due = true, rom_due = false;
        for (uint64_t delta = 0; model_due || rom_due; ++delta) {
            if (delta > config_.activity_budget) throw Error("zero-time oscillation in the built-in fixture batch");
            const uint8_t data = rom_due ? lookup(address) : in.rom_data;
            if (model_due) { out = model_.eval(time, in); ++evaluations; }
            // SDA has further drivers and listeners outside this loop.
            if (std::pair{out.sda_o, out.sda_oe} != sda_drive) throw Error("built-in model moved SDA during a clock batch");
            model_due = data != in.rom_data || flop != in.external_ff;
            rom_due = out.addr != address;
            in.rom_data = data; in.external_ff = flop; address = out.addr;
        }
    };
    const uint8_t initial_leds = out.leds;
    uint8_t leds = initial_leds;
    uint64_t led_run = 0;
    const auto count_leds = [&] {
        for (unsigned bit = 0; bit < 8; ++bit) if ((leds >> bit) & 1u) result.led_high_cycles[bit] += led_run;
        led_run = 0;
    };
    while (result.cycles_run < max_cycles) {
        const uint64_t start = t_start + result.cycles_run * 2 * config_.half_period_ps;
        edge(start + config_.half_period_ps, 1);
        edge(start + 2 * config_.half_period_ps, 0);
        ++result.cycles_run;
        if (out.leds != leds) { count_leds(); leds = out.leds; }
        ++led_run;
        if ((flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) && leds != initial_leds) {
            result.stop_reason = VZLAB_BATCH_STOP_LED;
            break;
        }
    }
    count_leds();
    return evaluations;
}
Snapshot Session::step_fast_batch(uint64_t max_cycles,
                                  uint32_t flags,
                                  vzlab_vga_bulk_state* vga_bulk,
                                  vzlab_vga_edge_cb vga_cb,
                                  void* vga_ctx,
                                  vzlab_pmod_change_cb pmod_cb,
                                  void* pmod_ctx,
                                  vzlab_model_batch_result& result,
                                  vzlab_model_ext_outputs* ext_out) {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (!can_fast_batch()) throw Error("fast batch preconditions not met");
    result = vzlab_model_batch_result{};
    if (!is_fast_batch_aligned()) {
        if (vga_bulk != nullptr) {
            throw Error("session must be aligned before starting VGA bulk fast batch");
        }
        align_fast_batch();
        if (!is_fast_batch_aligned()) {
            return snapshot_;
        }
    }
    const uint64_t cycle_ps = 2ULL * config_.half_period_ps;
    const uint64_t t_start = now_ps();
    // Reserve one half_period_ps for unpark() so next_edge_ never overflows.
    const uint64_t headroom_ps = (UINT64_MAX - t_start > config_.half_period_ps)
        ? (UINT64_MAX - t_start - config_.half_period_ps)
        : 0u;
    const uint64_t max_safe_cycles = headroom_ps / cycle_ps;
    const uint64_t capped_cycles = std::min(max_cycles, max_safe_cycles);
    if (capped_cycles == 0u) {
        result.stop_reason = VZLAB_BATCH_STOP_LIMIT;
        return snapshot_;
    }
    try {
        vzlab_model_inputs in = adapter_->sample_inputs(0u);
        vzlab_model_ext_inputs ext_in{};
        if (model_.has_ext()) {
            ext_in.pmod_in = adapter_->sample_pmod_in();
        }
        vzlab_model_outputs out{};
        struct ParkGuard {
            ClockReset& clk;
            bool active{false};
            void engage() { clk.park(); active = true; }
            void release(uint64_t advance_ps = 0u) {
                if (active) {
                    active = false;
                    clk.unpark(advance_ps);
                }
            }
            ~ParkGuard() {
                if (active) {
                    try { clk.unpark(); } catch (...) {}
                }
            }
        } park_guard{*sources_};
        park_guard.engage();
        uint64_t evaluations = 0;
        if (model_.has_batch()) {
            model_.step_batch(t_start, config_.half_period_ps, capped_cycles, flags, in,
                              model_.has_ext() ? &ext_in : nullptr, out, ext_out, vga_bulk, vga_cb, vga_ctx,
                              pmod_cb, pmod_ctx, result);
            evaluations = 2 * result.cycles_run;
        } else {
            evaluations = run_fixture_batch(t_start, capped_cycles, flags, in, out, result);
        }
        const uint64_t advance_ps = result.cycles_run * cycle_ps;
        // Reschedule clock_tick_ past the batch horizon BEFORE sc_start so the
        // SystemC timed-event queue is never empty (which would enter async_suspend).
        park_guard.release(advance_ps);
        if (advance_ps > 0u) {
            sc_core::sc_start(ps(advance_ps), sc_core::SC_RUN_TO_TIME);
        }
        if (!model_.has_batch()) flop_->sync_after_batch(in.external_ff);
        adapter_->sync_after_batch(out, evaluations);
        settle();
        return publish();
    } catch (const std::exception& e) {
        fail(e.what());
        throw;
    } catch (...) {
        fail("unknown fast-batch simulation failure");
        throw;
    }
}
} // namespace vzlab
