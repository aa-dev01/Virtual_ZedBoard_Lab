#include "sim/session.hpp"
#include "plugin/host.hpp"
#include "trace/analyzer.hpp"
#include <algorithm>
#include <limits>

namespace vzlab {
namespace {
constexpr ActorId host_id = 1, source_id = 2, rtl_id = 3, rom_id = 4, flop_id = 5, hop_id = 6, loop_id = 7;
sc_core::sc_time ps(uint64_t ticks) { return sc_core::sc_time::from_value(ticks); }
void require_time_add(uint64_t a, uint64_t b) { if (b > UINT64_MAX - a) throw Error("simulation time overflow"); }
}

class ClockReset final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ClockReset);
    ClockReset(sc_core::sc_module_name name, Net& clock, Net& reset, const Config& cfg)
        : sc_module(name), clock_(clock), reset_(reset), config_(cfg) {
        clock_driver_ = clock_.bind(source_id, DriveMode::push_pull, Logic::known(0));
        reset_driver_ = reset_.bind(source_id, DriveMode::push_pull, Logic::known(1));
        SC_THREAD(clock_thread); SC_THREAD(reset_thread);
    }
    void start() { start_.notify(sc_core::SC_ZERO_TIME); }
    void reset(Logic value) { reset_.drive(reset_driver_, source_id, value); }
    uint64_t next_edge() const { return next_edge_; }
    void park() { if (!config_.clock_enabled || parked_) return; clock_tick_.cancel(); parked_ = true; next_edge_ = UINT64_MAX; }
    void unpark(uint64_t adv = 0u) {
        if (!config_.clock_enabled || !parked_) return;
        parked_ = false; require_time_add(now_ps(), adv);
        const uint64_t base = now_ps() + adv; require_time_add(base, config_.half_period_ps);
        next_edge_ = base + config_.half_period_ps; clock_tick_.notify(ps(adv + config_.half_period_ps));
    }
    bool parked() const noexcept { return parked_; }
private:
    void clock_thread() {
        wait(start_); if (!config_.clock_enabled) return;
        for (bool high = false;;) {
            if (!parked_) {
                require_time_add(now_ps(), config_.half_period_ps);
                next_edge_ = now_ps() + config_.half_period_ps; clock_tick_.notify(ps(config_.half_period_ps));
            }
            wait(clock_tick_); high = !high; clock_.drive(clock_driver_, source_id, Logic::known(high));
        }
    }
    void reset_thread() { wait(start_); wait(ps(config_.reset_release_ps)); reset(Logic::known(1)); }
    Net& clock_; Net& reset_; Config config_; sc_core::sc_event start_, clock_tick_;
    DriverHandle clock_driver_{}, reset_driver_{}; uint64_t next_edge_{UINT64_MAX}; bool parked_{false};
};

class Rom final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(Rom);
    Rom(sc_core::sc_module_name name, Net& address, Net& data) : sc_module(name), address_(address), data_(data) {
        driver_ = data_.bind(rom_id, DriveMode::push_pull, Logic::known(0, 8));
        SC_METHOD(evaluate); sensitive << address_.changed_event(); dont_initialize();
    }
private:
    void evaluate() { data_.drive(driver_, rom_id, Logic::known((address_.binary() * 13 + 7) & 255, 8)); }
    Net& address_; Net& data_; DriverHandle driver_{};
};

class ExternalFlop final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ExternalFlop);
    ExternalFlop(sc_core::sc_module_name name, Net& clk, Net& rst, Net& addr, Net& out)
        : sc_module(name), clock_(clk), reset_(rst), address_(addr), output_(out) {
        driver_ = output_.bind(flop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << clock_.changed_event() << reset_.changed_event(); dont_initialize();
    }
private:
    void evaluate() {
        const bool high = clock_.binary();
        if (!reset_.binary()) output_.drive(driver_, flop_id, Logic::known(0));
        else if (high && !previous_high_) output_.drive(driver_, flop_id, Logic::known(address_.binary() & 1));
        previous_high_ = high;
    }
    Net& clock_; Net& reset_; Net& address_; Net& output_; DriverHandle driver_{}; bool previous_high_{};
};

class ClockHop final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(ClockHop);
    ClockHop(sc_core::sc_module_name name, Net& src, Net& dst) : sc_module(name), src_(src), dst_(dst) {
        driver_ = dst_.bind(hop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << src_.changed_event(); dont_initialize();
    }
private:
    void evaluate() { dst_.drive(driver_, hop_id, src_.read()); }
    Net& src_; Net& dst_; DriverHandle driver_{};
};

class RtlAdapter final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(RtlAdapter);
    RtlAdapter(sc_core::sc_module_name name, Session& s, CompiledModel& m, const Config& cfg)
        : sc_module(name), s_(s), model_(m), config_(cfg) {
        for (size_t i = 0; i < kOut.size(); ++i)
            drivers_[i] = s_.net(kOut[i]).bind(rtl_id, DriveMode::push_pull, Logic::known(0, s_.net(kOut[i]).read().width));
        sda_driver_ = s_.net(NetId::sda).bind(rtl_id, DriveMode::open_drain, Logic::released());
        SC_METHOD(evaluate);
        for (auto id : {clock_id(), NetId::reset_n, NetId::rom_data, NetId::external_ff,
                        NetId::stimulus, NetId::sda, NetId::pull_low, NetId::switches, NetId::buttons})
            sensitive << s_.net(id).changed_event();
        sensitive << ext_input_event_; dont_initialize();
    }
    uint64_t evaluations() const { return evaluations_; }
    const vzlab_model_outputs& outputs() const { return outputs_; }
    void set_ext_io_hooks(std::function<uint32_t()> r, std::function<void(const vzlab_model_ext_outputs&)> cb) {
        read_pmod_in_ = std::move(r); on_ext_eval_ = std::move(cb);
    }
    void notify_ext_input_changed() { ext_input_event_.notify(sc_core::SC_ZERO_TIME); }
    vzlab_model_inputs sample_inputs(uint8_t clk) const {
        auto g = [this](NetId id) { return static_cast<uint8_t>(s_.net(id).binary()); };
        return {clk, g(NetId::reset_n), g(NetId::rom_data), g(NetId::external_ff),
                g(NetId::stimulus), g(NetId::sda), g(NetId::pull_low), g(NetId::switches), g(NetId::buttons)};
    }
    uint32_t sample_pmod_in() const { return read_pmod_in_ ? read_pmod_in_() : 0u; }
    void sync_after_batch(const vzlab_model_outputs& out, uint64_t cycles) {
        outputs_ = out; evaluations_ += 2ULL * cycles; last_time_ = now_ps(); previous_clk_ = 0u;
        previous_reset_ = static_cast<uint8_t>(s_.net(NetId::reset_n).binary()); drive_outputs(out);
    }
private:
    static constexpr std::array<NetId, 10> kOut{
        NetId::addr, NetId::comb, NetId::captured, NetId::cross_capture, NetId::stim_capture,
        NetId::sda_read, NetId::sync_count, NetId::leds, NetId::segments_lo, NetId::segments_hi};
    void drive_outputs(const vzlab_model_outputs& o) {
        const std::array<uint8_t, 10> vals{o.addr, o.comb, o.captured, o.cross_capture, o.stim_capture,
                                           o.sda_read, o.sync_count, o.leds, o.segments_lo, o.segments_hi};
        for (size_t i = 0; i < kOut.size(); ++i)
            s_.net(kOut[i]).drive(drivers_[i], rtl_id, Logic::known(vals[i], s_.net(kOut[i]).read().width));
        s_.net(NetId::sda).drive(sda_driver_, rtl_id, o.sda_oe ? Logic::known(o.sda_o) : Logic::released());
    }
    NetId clock_id() const { return config_.broken == Broken::skew_clock ? NetId::skew_clk : NetId::clk; }
    void evaluate() {
        if (config_.broken == Broken::one_eval && last_time_ == now_ps()) return;
        last_time_ = now_ps();
        const auto clk = static_cast<uint8_t>(s_.net(clock_id()).binary());
        const auto rst = static_cast<uint8_t>(s_.net(NetId::reset_n).binary());
        if (config_.broken == Broken::no_async_reset && now_ps() > 0 && clk == previous_clk_ && !rst && previous_reset_) return;
        previous_clk_ = clk; previous_reset_ = rst;
        const auto in = sample_inputs(clk);
        vzlab_model_outputs out{};
        if (model_.has_ext()) {
            vzlab_model_ext_inputs ein{sample_pmod_in()}; vzlab_model_ext_outputs eout{};
            model_.eval_ext(now_ps(), in, ein, out, eout);
            if (on_ext_eval_) on_ext_eval_(eout);
        } else out = model_.eval(now_ps(), in);
        outputs_ = out; ++evaluations_; drive_outputs(out);
    }
    Session& s_; CompiledModel& model_; Config config_;
    std::array<DriverHandle, 10> drivers_{}; DriverHandle sda_driver_{};
    sc_core::sc_event ext_input_event_{};
    std::function<uint32_t()> read_pmod_in_{};
    std::function<void(const vzlab_model_ext_outputs&)> on_ext_eval_{};
    uint64_t last_time_{UINT64_MAX}, evaluations_{}; uint8_t previous_clk_{}, previous_reset_{};
    vzlab_model_outputs outputs_{};
};

class Inverter final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(Inverter);
    Inverter(sc_core::sc_module_name name, Net& w, bool osc) : sc_module(name), wire_(w), osc_(osc) {
        driver_ = wire_.bind(loop_id, DriveMode::push_pull, Logic::known(0));
        SC_METHOD(evaluate); sensitive << wire_.changed_event(); dont_initialize();
    }
private:
    void evaluate() { wire_.drive(driver_, loop_id, Logic::known(osc_ ? !wire_.binary() : 0)); }
    Net& wire_; bool osc_; DriverHandle driver_{};
};

Session::Session(const std::filesystem::path& path, Config config)
    : config_(config), capture_(config.trace), guard_(config.activity_budget), model_(path, config.initialization) {
    if (sc_core::sc_start_of_simulation_invoked()) throw Error("SystemC graph replacement requires a fresh worker process");
    if (sc_core::sc_get_time_resolution() != sc_core::sc_time(1, sc_core::SC_PS))
        throw Error("set 1 ps SystemC resolution before constructing Session");
    if (config_.half_period_ps < 2 || !config_.reset_release_ps || config_.reset_release_ps >= config_.half_period_ps || !config_.activity_budget)
        throw Error("invalid clock/reset/activity configuration");
    const char* names[]{"clk", "reset_n", "rom_data", "external_ff", "stimulus", "pull_low", "sda",
        "addr", "comb", "captured", "cross_capture", "stim_capture", "sda_read", "sync_count", "skew_clk", "loop",
        "switches", "buttons", "leds", "segments_lo", "segments_hi"};
    static_assert(std::size(names) == net_count);
    for (unsigned i = 0; i < std::size(names); ++i) {
        const uint8_t w = (i == 2 || i == 7 || i == 8 || i == 9 || i == 13 || i == 16 || i == 18) ? 8 : i == 17 ? 5 : i >= 19 ? 7 : 1;
        nets_.push_back(std::make_unique<Net>(names[i], static_cast<uint16_t>(i), w, i == 6 ? config_.sda_pull : Pull::none, guard_, capture_));
    }
    stimulus_driver_ = net(NetId::stimulus).bind(host_id, DriveMode::push_pull, Logic::known(0));
    pull_driver_ = net(NetId::pull_low).bind(host_id, DriveMode::push_pull, Logic::known(0));
    external_sda_driver_ = net(NetId::sda).bind(host_id, DriveMode::push_pull, Logic::released());
    switches_driver_ = net(NetId::switches).bind(host_id, DriveMode::push_pull, Logic::known(0, 8));
    buttons_driver_ = net(NetId::buttons).bind(host_id, DriveMode::push_pull, Logic::known(0, 5));
    sources_ = std::make_unique<ClockReset>("sources", net(NetId::clk), net(NetId::reset_n), config_);
    if (config_.broken == Broken::skew_clock) hop_ = std::make_unique<ClockHop>("broken_clock_hop", net(NetId::clk), net(NetId::skew_clk));
    auto devices = [this] {
        if (config_.builtin_rom) rom_ = std::make_unique<Rom>("external_rom", net(NetId::addr), net(NetId::rom_data));
        flop_ = std::make_unique<ExternalFlop>("external_flop", net(NetId::clk), net(NetId::reset_n), net(NetId::addr), net(NetId::external_ff));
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
        sc_core::sc_start(sc_core::SC_ZERO_TIME); settle();
        sources_->reset(Logic::known(0)); settle();
        plugins_->cold_start(); settle();
        sources_->start(); settle();
        initialized_ = true;
        return publish();
    } catch (const std::exception& e) { fail(e.what()); throw; }
    catch (...) { fail("unknown initialization failure"); throw; }
}
void Session::schedule(uint64_t time, Input target, Logic value) {
    check_live(); value.validate();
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
        if (now_ps() < horizon) settle();
    }
}
Snapshot Session::run_until(uint64_t target) {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (target < now_ps()) throw Error("cannot run backwards");
    try {
        for (;;) {
            const auto cmd_t = commands_.empty() ? UINT64_MAX : commands_.begin()->first;
            const auto horizon = std::min(cmd_t, plugins_->next_deadline());
            if (horizon == UINT64_MAX || horizon > target) break;
            advance_to(horizon);
            if (config_.broken != Broken::pre_edge) settle();
            if (cmd_t == horizon) {
                auto batch = std::move(commands_.begin()->second); commands_.erase(commands_.begin());
                for (const auto& c : batch) apply(c);
            }
            settle();
        }
        advance_to(target); settle();
        return publish();
    } catch (const std::exception& e) { fail(e.what()); throw; }
    catch (...) { fail("unknown simulation failure"); throw; }
}
Snapshot Session::publish() {
    if (!plugins_->idle() || sc_core::sc_pending_activity_at_current_time()) throw Error("attempt to publish an unsettled boundary");
    capture_.commit();
    auto g = [this](NetId id) { return static_cast<uint8_t>(net(id).binary()); };
    snapshot_ = {{now_ps(), local_delta(), 0}, ++boundary_, g(NetId::addr), g(NetId::rom_data), g(NetId::comb),
                 g(NetId::captured), g(NetId::external_ff), g(NetId::cross_capture), g(NetId::stim_capture),
                 g(NetId::reset_n), g(NetId::sync_count), g(NetId::sda), g(NetId::sda_read), true, true};
    snapshot_.sda_o = adapter_->outputs().sda_o; snapshot_.sda_oe = adapter_->outputs().sda_oe;
    return snapshot_;
}
Snapshot Session::snapshot() const { check_live(); if (!initialized_) throw Error("no settled snapshot yet"); return snapshot_; }
Snapshot Session::pause() { check_live(); if (!initialized_) throw Error("not initialized"); return publish(); }
Snapshot Session::step_edge() { check_live(); if (!config_.clock_enabled) throw Error("clock is disabled"); return run_until(sources_->next_edge()); }
uint64_t Session::eval_count() const { return adapter_->evaluations(); }
bool Session::inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask) {
    check_live(); if (net_id >= net_count) return false;
    nets_[net_id]->set_fault(kind, bit_mask); return true;
}
bool Session::clear_fault(uint32_t net_id) {
    check_live();
    if (net_id == 0xFFFFFFFFu) { for (auto& n : nets_) n->clear_fault(); return true; }
    if (net_id >= net_count) return false;
    nets_[net_id]->clear_fault(); return true;
}
void Session::seed_analyzer(trace::Analyzer& a) { for (unsigned i = 0; i < net_count; ++i) a.seed_net(i, nets_[i]->read()); }
void Session::set_ext_io_hooks(std::function<uint32_t()> r, std::function<void(const vzlab_model_ext_outputs&)> cb) {
    adapter_->set_ext_io_hooks(std::move(r), std::move(cb));
}
void Session::notify_ext_input_changed() { adapter_->notify_ext_input_changed(); }
bool Session::can_fast_batch() const noexcept {
    return initialized_ && !faulted_ && model_.has_batch() && config_.clock_enabled && !config_.trace &&
           !config_.oscillate && config_.broken == Broken::none && plugins_->next_deadline() == UINT64_MAX && commands_.empty();
}
bool Session::is_fast_batch_aligned() const noexcept {
    if (!can_fast_batch()) return false;
    const uint64_t t = now_ps();
    if (t <= config_.reset_release_ps || (t % (2ULL * config_.half_period_ps)) != 0u) return false;
    const Logic c = net(NetId::clk).read();
    return !c.x && !c.z && !(c.bits & 1ULL);
}
Snapshot Session::align_fast_batch() {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (!can_fast_batch()) throw Error("fast batch preconditions not met");
    if (is_fast_batch_aligned()) return snapshot_;
    const uint64_t cycle_ps = 2ULL * config_.half_period_ps, t = now_ps(), rem = cycle_ps - (t % cycle_ps);
    require_time_add(t, rem);
    uint64_t target = t + rem;
    if (target <= config_.reset_release_ps) { require_time_add(target, cycle_ps); target += cycle_ps; }
    return run_until(target);
}
Snapshot Session::step_fast_batch(uint64_t max_cycles, uint32_t flags, vzlab_vga_bulk_state* vga_bulk,
                                  vzlab_vga_edge_cb vga_cb, void* vga_ctx, vzlab_pmod_change_cb pmod_cb,
                                  void* pmod_ctx, vzlab_model_batch_result& result, vzlab_model_ext_outputs* ext_out) {
    check_live();
    if (!initialized_) throw Error("initialize the session before running");
    if (!can_fast_batch()) throw Error("fast batch preconditions not met");
    result = {};
    if (!is_fast_batch_aligned()) {
        if (vga_bulk) throw Error("session must be aligned before starting VGA bulk fast batch");
        align_fast_batch();
        if (!is_fast_batch_aligned()) return snapshot_;
    }
    const uint64_t cycle_ps = 2ULL * config_.half_period_ps, t_start = now_ps();
    const uint64_t headroom = (UINT64_MAX - t_start > config_.half_period_ps) ? (UINT64_MAX - t_start - config_.half_period_ps) : 0u;
    const uint64_t capped = std::min(max_cycles, headroom / cycle_ps);
    if (!capped) { result.stop_reason = VZLAB_BATCH_STOP_LIMIT; return snapshot_; }
    try {
        const auto in = adapter_->sample_inputs(0u);
        vzlab_model_ext_inputs ein{model_.has_ext() ? adapter_->sample_pmod_in() : 0u};
        vzlab_model_outputs out{};
        struct ParkGuard {
            ClockReset& clk; bool active{false};
            void engage() { clk.park(); active = true; }
            void release(uint64_t adv = 0u) { if (active) { active = false; clk.unpark(adv); } }
            ~ParkGuard() { if (active) try { clk.unpark(); } catch (...) {} }
        } pg{*sources_};
        pg.engage();
        model_.step_batch(t_start, config_.half_period_ps, capped, flags, in, model_.has_ext() ? &ein : nullptr,
                          out, ext_out, vga_bulk, vga_cb, vga_ctx, pmod_cb, pmod_ctx, result);
        if (result.cycles_run > capped) throw Error("compiled model batch step exceeded requested cycle limit");
        const uint64_t adv = result.cycles_run * cycle_ps;
        pg.release(adv);
        if (adv) sc_core::sc_start(ps(adv), sc_core::SC_RUN_TO_TIME);
        adapter_->sync_after_batch(out, result.cycles_run); settle();
        return publish();
    } catch (const std::exception& e) { fail(e.what()); throw; }
    catch (...) { fail("unknown fast-batch simulation failure"); throw; }
}
} // namespace vzlab
