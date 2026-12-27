#include "worker/worker.hpp"
#include "worker/worker_common.hpp"
#include "plugin/host.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <poll.h>
#ifdef __linux__
#include <sched.h>
#endif
#include <string_view>
#include <unistd.h>
#include <vector>

namespace vzlab {
namespace {
constexpr uint64_t kLedCoalesceWindowNs = 1'000'000ULL, kFastChunkMinCycles = 16'384ULL,
                   kFastChunkMaxCycles = 4'000'000ULL, kFastTargetSliceNs = 2'000'000ULL,
                   kSlowChunkMinCycles = 32ULL, kSlowChunkMaxCycles = 2048ULL,
                   kMaxPacingTargetHz = 10'000'000'000ULL;
constexpr uint32_t kLedCoalesceEdgeThreshold = 8u;

void pin_to_best_pcore() noexcept {
#ifdef __linux__
    if (const char* na = std::getenv("VZLAB_NO_AFFINITY"); na && std::string_view(na) == "1") return;
    cpu_set_t mask; CPU_ZERO(&mask);
    if (::sched_getaffinity(0, sizeof(mask), &mask) != 0) return;
    int remaining = CPU_COUNT(&mask), best_rank = -1;
    if (remaining <= 1) return;
    std::vector<int> best;
    auto read_int = [](const char* path, int& out) -> bool {
        if (auto* fp = std::fopen(path, "r")) { const int ok = std::fscanf(fp, "%d", &out); std::fclose(fp); return ok == 1; }
        return false;
    };
    for (int cpu = 0; cpu < CPU_SETSIZE && remaining > 0; ++cpu) {
        if (!CPU_ISSET(cpu, &mask)) continue;
        --remaining;
        char path[128]{}; int rank = -1, online = 1;
        std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/amd_pstate_prefcore_ranking", cpu);
        if (!read_int(path, rank) || rank < 0) continue;
        if (cpu > 0) {
            std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/online", cpu);
            if (read_int(path, online) && online == 0) continue;
        }
        if (rank > best_rank) { best_rank = rank; best.assign(1, cpu); }
        else if (rank == best_rank) best.push_back(cpu);
    }
    if (best.empty()) return;
    cpu_set_t target; CPU_ZERO(&target);
    CPU_SET(best[static_cast<std::size_t>(::getpid()) % best.size()], &target);
    (void)::sched_setaffinity(0, sizeof(target), &target);
#endif
}

struct PacingConfig {
    ipc::SimPacingMode mode{ipc::SimPacingMode::MaxSpeed};
    uint64_t target_hz{100'000'000ULL};
    static PacingConfig from_env() {
        PacingConfig cfg{};
        const char* env = std::getenv("VZLAB_PL_PACING");
        if (!env || !*env) return cfg;
        const std::string_view v(env);
        if (v == "max") return cfg;
        if (v == "realtime" || v == "1x") { cfg.mode = ipc::SimPacingMode::RealTime1x; return cfg; }
        uint64_t hz = 0u;
        const auto r = std::from_chars(v.data(), v.data() + v.size(), hz);
        if (r.ec == std::errc{} && r.ptr == v.data() + v.size() && hz > 0u) {
            cfg.mode = ipc::SimPacingMode::TargetHz; cfg.target_hz = hz; return cfg;
        }
        throw ipc::Error("invalid VZLAB_PL_PACING (expected max, realtime, or positive Hz): " + std::string(v));
    }
};

struct FastVgaCtx { worker::VgaCapture* capture{nullptr}; vzlab_vga_bulk_state* bulk{nullptr}; };
int fast_vga_edge_trampoline(void* ctx, uint64_t t_ps, uint32_t rgb, uint8_t hs, uint8_t vs) noexcept {
    auto& v = *static_cast<FastVgaCtx*>(ctx);
    v.capture->handle_bulk_edge(*v.bulk, t_ps, rgb, hs, vs);
    return 0;
}

struct FastPmodCtx {
    worker::PmodCardRuntime* cards{nullptr};
    uint32_t last_out{0u}, last_oe{0u}, toggled_mask{0u};
    bool any_changed{false};
};
int fast_pmod_change_trampoline(void* ctx, uint64_t t_ps, uint32_t out, uint32_t oe, uint32_t* in_inout) noexcept {
    auto& p = *static_cast<FastPmodCtx*>(ctx);
    const uint32_t changed = (out ^ p.last_out) | (oe ^ p.last_oe);
    p.last_out = out; p.last_oe = oe;
    if (changed) {
        p.toggled_mask |= changed; p.any_changed = true;
        if (p.cards) p.cards->on_pmod_pins_changed_bits(out, oe, t_ps, changed);
    }
    if (in_inout) *in_inout = (*in_inout & ~oe) | (out & oe);
    return 0;
}

uint16_t read_pl_led_mask(const Net& leds_net) noexcept {
    return static_cast<uint16_t>((leds_net.read().bits & 0xFFu) | worker::kStaticBoardLedMask);
}

struct PlLedPwmObserver final : sc_core::sc_module {
    SC_HAS_PROCESS(PlLedPwmObserver);
    PlLedPwmObserver(sc_core::sc_module_name name, const Net& leds_net) : sc_module(name), leds_net_(leds_net) {
        SC_METHOD(on_leds_changed); sensitive << leds_net_.changed_event(); dont_initialize();
    }
    void sync_to(uint64_t t) noexcept { tracker_.sync_to(t, read_pl_led_mask(leds_net_)); }
    void begin_batch(uint64_t t) noexcept { tracker_.begin_batch(t); }
    void commit_batch(uint64_t end_ps, uint64_t cyc, uint64_t cyc_ps, const uint64_t (&hi)[8], uint16_t m) noexcept {
        tracker_.commit_batch(end_ps, cyc, cyc_ps, hi, m);
    }
    void cancel_batch() noexcept { tracker_.cancel_batch(); }
    void update_after_fault(uint64_t t, uint16_t mask, uint16_t aff = 0u) noexcept { tracker_.update_after_fault(t, mask, aff); }
    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t t, uint16_t m) noexcept { return tracker_.consume_window(t, m); }
private:
    void on_leds_changed() { if (!tracker_.in_batch()) tracker_.on_edge(now_ps(), read_pl_led_mask(leds_net_)); }
    const Net& leds_net_;
    worker::LedPwmTracker tracker_{};
};
} // namespace

int worker_main(int socket, const std::filesystem::path& model, const std::filesystem::path& rom,
                const std::filesystem::path& od, int visual_fd, int vga_fd) {
    pin_to_best_pcore();
    PacingConfig pacing = PacingConfig::from_env();
    ipc::Fd parent(socket), raw_visual(visual_fd), raw_vga(vga_fd);
    ipc::Message hello;
    auto shared = ipc::receive_shared(socket, 1, hello);
    auto& region = shared.region();
    const uint32_t visual_gen = ipc::visual_generation_tag(hello.generation);

    worker::VisualPublisher visual_pub{}; visual_pub.map_fd(raw_visual, visual_gen, "vzlab-plsim: ");
    ipc::VgaMapping vga_mapping; worker::map_vga_fd(raw_vga, visual_gen, "vzlab-plsim: ", vga_mapping);

    Config config; config.half_period_ps = 5000; config.reset_release_ps = 2000; config.builtin_rom = false;
    auto init_env = [](const char* name, uint32_t fallback) {
        const char* text = std::getenv(name);
        if (!text) return fallback;
        uint32_t value{};
        const auto p = std::from_chars(text, text + std::strlen(text), value);
        if (p.ec != std::errc{} || *p.ptr) throw ipc::Error("invalid worker initialization profile");
        return value;
    };
    config.initialization = ModelInitialization{init_env("VZLAB_INIT_MODE", 1), init_env("VZLAB_INIT_SEED", 1)};
    Session session(model, config);

    auto vga = worker::create_vga_capture(vga_mapping, session.has_vga());
    worker::VgaCapture* const vga_capture = vga.get();

    ActivityGuard pmod_guard(4096);
    uint32_t rtl_pmod_out = 0u, rtl_pmod_oe = 0u, rtl_pmod_in_cached = 0u;
    bool rtl_pmod_have_eval = false;
    const bool rtl_pmod_active = session.has_pmod();
    worker::PmodSourceWiring pmod_wiring{};
    if (rtl_pmod_active) {
        pmod_wiring.rtl_pmod_active = true;
        pmod_wiring.rtl_pmod_state = [&](uint32_t& out, uint32_t& oe) { out = rtl_pmod_out; oe = rtl_pmod_oe; };
    } else {
        pmod_wiring.leds_net = &session.net(NetId::leds);
        pmod_wiring.buttons_net = &session.net(NetId::buttons);
        pmod_wiring.i2c_sda = &session.net(NetId::sda);
    }
    sim::PmodMux pmod_mux(pmod_guard, session.capture(), worker::pmod_pulls_for_wiring(pmod_wiring));
    worker::PmodVisualBridge pmod_bridge("pl_pmod_bridge", pmod_mux, pmod_wiring);

    auto sample_pmod_in_bits = [&pmod_mux]() noexcept -> uint32_t {
        uint32_t bits = 0u;
        for (std::size_t i = 0u; i < sim::kPinCount; ++i) {
            const Logic lv = pmod_mux.net_by_index(i).read();
            if (!lv.x && !lv.z && (lv.bits & 1ULL)) bits |= (1u << i);
        }
        return bits;
    };
    struct ExtIoHookGuard { Session& s; ~ExtIoHookGuard() { s.set_ext_io_hooks({}, {}); } } ext_io_hook_guard{session};

    const Net& clk_net = session.net(NetId::clk);
    const Net& leds_net = session.net(NetId::leds);
    if (rtl_pmod_active || session.has_vga()) {
        std::function<uint32_t()> read_in_hook;
        if (rtl_pmod_active) read_in_hook = [&]() -> uint32_t { return (rtl_pmod_in_cached = sample_pmod_in_bits()); };
        session.set_ext_io_hooks(std::move(read_in_hook), [&](const vzlab_model_ext_outputs& eo) {
            if (vga_capture) vga_capture->on_eval((clk_net.read().bits & 1ULL) != 0u, eo.vga_rgb, eo.vga_hsync, eo.vga_vsync, now_ps());
            if (rtl_pmod_active) {
                const bool changed = !rtl_pmod_have_eval || eo.pmod_out != rtl_pmod_out || eo.pmod_oe != rtl_pmod_oe;
                rtl_pmod_out = eo.pmod_out; rtl_pmod_oe = eo.pmod_oe; rtl_pmod_have_eval = true;
                if (changed) pmod_bridge.notify_async_source();
            }
        });
    }

    std::unique_ptr<PlLedPwmObserver> led_pwm_observer;
    if (visual_pub.active()) led_pwm_observer = std::make_unique<PlLedPwmObserver>("pl_led_pwm_observer", leds_net);
    trace::Analyzer analyzer;
    analyzer.bind_region(&region, &ipc::append_analyzer_event, &ipc::publish_analyzer_status);
    session.capture().attach_analyzer(&analyzer);
    session.devices().add(rom, "", {{"addr", NetId::addr, VZLAB_READ | VZLAB_SUBSCRIBE},
                                    {"reset_n", NetId::reset_n, VZLAB_READ}, {"rom_data", NetId::rom_data, VZLAB_DRIVE}});
    session.devices().add(od, "", {{"sda", NetId::sda, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE, VZLAB_OPEN_DRAIN}});

    auto boundary = session.initialize();
    pmod_bridge.reset_activity();
    if (led_pwm_observer) led_pwm_observer->sync_to(boundary.stamp.time_ps);
    session.seed_analyzer(analyzer); pmod_mux.seed_analyzer(analyzer);

    bool running = false, in_batch_pmod_sync = false, pacing_anchor_valid = false, led_pwm_coalesce = false;
    uint64_t serial = 0u, pacing_anchor_ns = 0u, pacing_anchor_cycles = 0u, adaptive_chunk_cycles = 250'000ULL,
             slow_chunk_cycles = kSlowChunkMinCycles, led_window_start_ns = 0u;
    uint32_t batch_pmod_toggled_mask = 0u, led_edges_in_window = 0u;
    const uint64_t start = ipc::monotonic_ns();
    ipc::Snapshot snapshot; snapshot.generation = hello.generation; snapshot.worker_pid = ::getpid();
    ipc::OledVisualFrame disp1_oled{};
    ipc::PmodPinActivityTracker pmod_activity_tracker{};
    worker::PmodCardRuntime pmod_cards{};
    pmod_bridge.set_pin_change_observer([&](uint64_t t_ps, uint32_t mask) {
        if (in_batch_pmod_sync) return;
        pmod_cards.on_pmod_pins_changed(pmod_mux, t_ps, mask);
        if (rtl_pmod_active && mask && sample_pmod_in_bits() != rtl_pmod_in_cached) session.notify_ext_input_changed();
    });
    worker::PmodObserverGuard pmod_observer_guard{pmod_bridge};

    uint64_t last_visual_time_ps = boundary.stamp.time_ps, last_publish_ns = start;
    auto last_published_analyzer_state = analyzer.status().state;
    uint32_t last_published_trigger_hit = analyzer.status().trigger_hit;
    uint8_t last_published_leds = static_cast<uint8_t>(leds_net.read().bits & 0xFFu);
    uint32_t last_published_pmod_out = rtl_pmod_out, last_published_pmod_oe = rtl_pmod_oe;

    auto publish = [&](bool force_visual = false) {
        if (analyzer.consume_pause_trigger()) { running = false; pacing_anchor_valid = false; }
        const uint64_t pub_now_ns = ipc::monotonic_ns();
        if (vga_capture) vga_capture->poll(pub_now_ns);
        snapshot.serial = ++serial; snapshot.time_ps = boundary.stamp.time_ps; snapshot.delta = boundary.stamp.local_delta;
        snapshot.boundary = boundary.boundary;
        snapshot.state = session.faulted() ? ipc::State::faulted : running ? ipc::State::running : ipc::State::paused;
        snapshot.wall_ns = pub_now_ns - start; snapshot.cycles = snapshot.time_ps / (2 * config.half_period_ps);
        snapshot.telemetry = session.devices().publications().size();
        snapshot.sda_o = boundary.sda_o; snapshot.sda_oe = boundary.sda_oe;
        static_assert(net_count == ipc::signal_count);
        for (unsigned n = 0; !session.faulted() && n < net_count; ++n) {
            const auto v = session.net(static_cast<NetId>(n)).read();
            snapshot.signals[n] = {v.bits, v.x, v.z, v.width, 0};
        }
        std::snprintf(snapshot.diagnostic, sizeof(snapshot.diagnostic), "%s", session.diagnostic().c_str());
        if (visual_pub.active()) {
            const bool progressed = snapshot.time_ps > last_visual_time_ps;
            if (progressed) last_visual_time_ps = snapshot.time_ps;
            const uint16_t active_mask = static_cast<uint16_t>((snapshot.signals[18].bits & 0xFFu) | worker::kStaticBoardLedMask);
            const auto duty_q16 = led_pwm_observer ? led_pwm_observer->consume_window(snapshot.time_ps, active_mask) : std::array<uint16_t, ipc::kBoardLedCount>{};
            worker::render_disp1_from_snapshot(disp1_oled, 0u, snapshot, duty_q16);
            ipc::BoardVisualState vst{};
            vst.sim_time_ps = snapshot.time_ps; vst.sim_cycles = snapshot.cycles; vst.generation = visual_gen; vst.mode = 0u;
            vst.flags = ipc::kVisualFlagValid | ipc::kVisualFlagPwmActive | ipc::kVisualFlagOled0Valid | ipc::kVisualFlagPmodValid;
            vst.led_x_mask = static_cast<uint16_t>(snapshot.signals[18].x & 0xFFu);
            vst.led_z_mask = static_cast<uint16_t>(snapshot.signals[18].z & 0xFFu);
            vst.led_fault_mask = worker::current_led_fault_mask(analyzer, static_cast<uint32_t>(NetId::leds));
            vst.led_duty_q16 = duty_q16; vst.oled[0] = disp1_oled; vst.pmod_pins = pmod_bridge.sample_visual();
            const uint32_t toggled = pmod_bridge.consume_toggled_mask() | std::exchange(batch_pmod_toggled_mask, 0u);
            pmod_activity_tracker.update(vst.pmod_pins, progressed, toggled);
            pmod_cards.step(pmod_mux, snapshot.time_ps); pmod_cards.populate_visual(vst);
            visual_pub.publish(vst, force_visual);
        } else batch_pmod_toggled_mask = 0u;
        last_publish_ns = pub_now_ns;
        last_published_analyzer_state = analyzer.status().state;
        last_published_trigger_hit = analyzer.status().trigger_hit;
        last_published_leds = static_cast<uint8_t>(snapshot.signals[18].bits & 0xFFu);
        last_published_pmod_out = rtl_pmod_out; last_published_pmod_oe = rtl_pmod_oe;
        ipc::publish(region, snapshot); ipc::notify(shared.response.value);
    };

    auto should_publish_live = [&](uint64_t now_ns, bool force_ev, bool pmod_chg = false) noexcept -> bool {
        if (force_ev || !running || session.faulted() ||
            analyzer.status().state != last_published_analyzer_state ||
            analyzer.status().trigger_hit != last_published_trigger_hit) return true;
        const uint64_t elapsed = now_ns >= last_publish_ns ? (now_ns - last_publish_ns) : 0u;
        if (elapsed >= worker::kPublishIntervalNs) return true;
        const bool vis = static_cast<uint8_t>(leds_net.read().bits & 0xFFu) != last_published_leds ||
                         rtl_pmod_out != last_published_pmod_out || rtl_pmod_oe != last_published_pmod_oe || pmod_chg;
        return vis && elapsed >= worker::kFastVisiblePublishNs;
    };

    auto post_fault_commit = [&](uint16_t affected) {
        if (now_ps() != UINT64_MAX) {
            boundary = session.run_until(now_ps() + 1);
            if (led_pwm_observer) led_pwm_observer->update_after_fault(boundary.stamp.time_ps, read_pl_led_mask(session.net(NetId::leds)), affected);
        }
        pacing_anchor_valid = false;
    };

    publish(true);
    for (;;) {
        ipc::Message command;
        while (!ipc::full(region.acks) && ipc::pop(region.commands, command)) {
            slow_chunk_cycles = kSlowChunkMinCycles;
            ipc::Message ack = command; ack.kind = ipc::Kind::completed; ack.status = ipc::ok;
            std::memset(ack.diagnostic, 0, sizeof(ack.diagnostic));
            bool shutdown = false;
            try {
                if (command.magic_value != ipc::magic || command.layout_version != ipc::version || command.kind != ipc::Kind::request)
                    ack.status = ipc::Status::invalid;
                else if (command.generation != hello.generation) ack.status = ipc::Status::stale;
                else if (command.op == ipc::Op::shutdown) { running = false; shutdown = true; }
                else if (command.op == ipc::Op::status) {}
                else if (session.faulted()) ack.status = ipc::Status::fault;
                else if (command.op == ipc::kOpPmodAclSet) worker::handle_pmod_acl_set(command, ack, pmod_cards, pmod_mux, now_ps());
                else if (command.op == ipc::kOpPmodSsdSet) worker::handle_pmod_ssd_set(command, ack, pmod_cards, pmod_mux, now_ps());
                else if (command.op == ipc::kOpSimPacingSet) {
                    ipc::SimPacingCommand cmd{};
                    if (!ipc::unpack_sim_pacing_set(command, cmd)) {
                        ack.status = ipc::Status::invalid; std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid SimPacingCommand payload");
                    } else {
                        pacing.mode = static_cast<ipc::SimPacingMode>(cmd.mode);
                        if (pacing.mode == ipc::SimPacingMode::RealTime1x) pacing.target_hz = 100'000'000ULL;
                        else if (pacing.mode == ipc::SimPacingMode::TargetHz) pacing.target_hz = cmd.target_hz;
                        pacing_anchor_valid = false;
                    }
                } else {
                    switch (command.op) {
                    case ipc::Op::inputs:
                        if (command.value > 255 || command.extra > 31 || now_ps() == UINT64_MAX) { ack.status = ipc::Status::invalid; break; }
                        session.schedule(now_ps() + 1, Input::stimulus, Logic::known(command.extra & 1));
                        session.schedule(now_ps() + 1, Input::switches, Logic::known(command.value, 8));
                        session.schedule(now_ps() + 1, Input::buttons, Logic::known(command.extra, 5));
                        boundary = session.run_until(now_ps() + 1); pacing_anchor_valid = false; break;
                    case ipc::Op::pause: running = false; boundary = session.pause(); pacing_anchor_valid = false; break;
                    case ipc::Op::sda_drive:
                        if (command.value > 3 || now_ps() == UINT64_MAX) { ack.status = ipc::Status::invalid; break; }
                        session.schedule(now_ps() + 1, Input::external_sda,
                                         command.value == 2 ? Logic::unknown() : command.value == 3 ? Logic::released() : Logic::known(command.value));
                        boundary = session.run_until(now_ps() + 1); pacing_anchor_valid = false; break;
                    case ipc::Op::resume: running = true; pacing_anchor_valid = false; break;
                    case ipc::Op::step: running = false; boundary = session.step_edge(); pacing_anchor_valid = false; break;
                    case ipc::Op::advance:
                        if (!command.value || command.value > 256 || now_ps() > UINT64_MAX - command.value * 10000) { ack.status = ipc::Status::invalid; break; }
                        running = false; boundary = session.run_until(now_ps() + command.value * 10000); pacing_anchor_valid = false; break;
                    case ipc::Op::analyzer_configure:
                        session.seed_analyzer(analyzer); pmod_mux.seed_analyzer(analyzer);
                        analyzer.configure(ipc::unpack_analyzer_configure(command)); break;
                    case ipc::Op::analyzer_control:
                        worker::handle_analyzer_control(command, analyzer, region, pmod_mux, [&]() { session.seed_analyzer(analyzer); });
                        pacing_anchor_valid = false; break;
                    case ipc::Op::fault_inject:
                        worker::handle_fault_inject(command, ack, analyzer, pmod_mux,
                            [&](uint32_t id, ipc::FaultKind k, uint64_t m) { return session.inject_fault(id, k, m); }, post_fault_commit); break;
                    case ipc::Op::fault_clear:
                        worker::handle_fault_clear(command, ack, analyzer, pmod_mux,
                            [&](uint32_t id) { return session.clear_fault(id); }, post_fault_commit); break;
                    default: ack.status = ipc::Status::invalid; break;
                    }
                }
            } catch (const std::exception& e) { session.fail(e.what()); running = false; ack.status = ipc::Status::fault; }
            publish();
            ack.value = snapshot.serial; ack.time_ps = now_ps(); ack.boundary = boundary.boundary; ack.extra = analyzer.status().status_seq;
            if (ack.status != ipc::Status::invalid || ack.diagnostic[0] == '\0' || !session.diagnostic().empty())
                std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", session.diagnostic().c_str());
            if (!ipc::push(region.acks, ack)) throw ipc::Error("reserved acknowledgement capacity changed");
            ipc::notify(shared.response.value);
            if (shutdown) return 0;
        }

        pollfd fds[]{{parent.value, POLLIN, 0}, {shared.notify.value, POLLIN, 0}};
        const bool can_run = running && !ipc::full(region.acks);
        const bool fast_ok = can_run && session.can_fast_batch() &&
                             analyzer.status().state == ipc::AnalyzerState::disarmed && analyzer.active_fault_mask() == 0ULL;
        const uint64_t cycle_ps = 2ULL * config.half_period_ps;
        uint64_t cycles_to_run = 0u;
        int timeout = can_run ? 0 : -1;

        if (fast_ok) {
            if (pacing.mode == ipc::SimPacingMode::MaxSpeed) { cycles_to_run = adaptive_chunk_cycles; timeout = 0; }
            else {
                const uint64_t now_ns = ipc::monotonic_ns(), cur_cycles = now_ps() / cycle_ps;
                const uint64_t target_hz = std::clamp<uint64_t>(pacing.target_hz ? pacing.target_hz : 100'000'000ULL, 1ULL, kMaxPacingTargetHz);
                if (!pacing_anchor_valid) { pacing_anchor_ns = now_ns; pacing_anchor_cycles = cur_cycles; pacing_anchor_valid = true; }
                const uint64_t elapsed_ns = now_ns >= pacing_anchor_ns ? (now_ns - pacing_anchor_ns) : 0u;
                const uint64_t sec = elapsed_ns / 1'000'000'000ULL, rem = elapsed_ns % 1'000'000'000ULL;
                const uint64_t rem_cyc = static_cast<uint64_t>((static_cast<long double>(rem) * static_cast<long double>(target_hz)) / 1.0e9L);
                const uint64_t target_delta = sec > (UINT64_MAX - rem_cyc) / target_hz ? UINT64_MAX : (sec * target_hz + rem_cyc);
                const uint64_t done_delta = cur_cycles >= pacing_anchor_cycles ? (cur_cycles - pacing_anchor_cycles) : 0u;
                const uint64_t quantum = std::max<uint64_t>(1ULL, target_hz / 1000ULL);
                if (done_delta <= target_delta) {
                    uint64_t deficit = target_delta - done_delta;
                    if (deficit > std::max<uint64_t>(quantum * 200ULL, 1000ULL)) {
                        pacing_anchor_ns = now_ns; pacing_anchor_cycles = cur_cycles; deficit = quantum;
                    }
                    cycles_to_run = std::min<uint64_t>(std::max<uint64_t>(deficit, quantum), adaptive_chunk_cycles); timeout = 0;
                } else {
                    const long double s_ld = (static_cast<long double>(done_delta - target_delta) * 1.0e9L) / static_cast<long double>(target_hz);
                    const uint64_t s_ns = s_ld >= 5'000'000.0L ? 5'000'000ULL : static_cast<uint64_t>(s_ld);
                    uint64_t s_ms = std::clamp<uint64_t>((s_ns + 999'999ULL) / 1'000'000ULL, 1ULL, 5ULL);
                    if (now_ns >= last_publish_ns && (now_ns - last_publish_ns) < worker::kPublishIntervalNs) {
                        const uint64_t pr = (worker::kPublishIntervalNs - (now_ns - last_publish_ns) + 999'999ULL) / 1'000'000ULL;
                        if (pr < s_ms) s_ms = std::max<uint64_t>(1ULL, pr);
                    }
                    if (vga_capture) {
                        const int vms = worker::vga_idle_timeout_ms(*vga_capture, now_ns);
                        if (vms >= 0 && static_cast<uint64_t>(vms) < s_ms) s_ms = static_cast<uint64_t>(vms);
                    }
                    timeout = static_cast<int>(s_ms); cycles_to_run = 0u;
                }
            }
        }
        if (timeout < 0 && vga_capture) timeout = worker::vga_idle_timeout_ms(*vga_capture, ipc::monotonic_ns());
        int result; do { result = ::poll(fds, 2, timeout); } while (result < 0 && errno == EINTR);
        if (result < 0) throw ipc::Error("worker poll failed");
        if (fds[0].revents) return 2;
        if (fds[1].revents) { slow_chunk_cycles = kSlowChunkMinCycles; ipc::drain(shared.notify.value); continue; }
        if (vga_capture) vga_capture->poll(ipc::monotonic_ns());
        if (!can_run) { slow_chunk_cycles = kSlowChunkMinCycles; continue; }

        if (fast_ok) {
            slow_chunk_cycles = kSlowChunkMinCycles;
            if (!cycles_to_run) { if (ipc::monotonic_ns() - last_publish_ns >= worker::kPublishIntervalNs) publish(); continue; }
            try {
                if (!session.is_fast_batch_aligned()) boundary = session.align_fast_batch();
                if (!session.is_fast_batch_aligned()) { publish(); continue; }
                const uint64_t slice_ns = ipc::monotonic_ns();
                if (!led_window_start_ns || slice_ns - led_window_start_ns >= kLedCoalesceWindowNs) {
                    led_window_start_ns = slice_ns; led_edges_in_window = 0u; led_pwm_coalesce = false;
                }
                const bool ja_mirrors = !rtl_pmod_active && (pmod_cards.oled_port() == 0u || pmod_cards.ssd_port() == 0u || pmod_cards.ssd_dual_port() == 0u);
                const uint32_t bflags = (!led_pwm_coalesce || ja_mirrors) ? static_cast<uint32_t>(VZLAB_BATCH_FLAG_BREAK_ON_LED) : 0u;
                vzlab_vga_bulk_state vga_bulk{}; FastVgaCtx vga_ctx{vga_capture, &vga_bulk};
                if (vga_capture) vga_capture->begin_bulk(vga_bulk);
                FastPmodCtx pmod_ctx{&pmod_cards, rtl_pmod_out, rtl_pmod_oe, 0u, false};
                struct LedBatchGuard {
                    PlLedPwmObserver* obs; bool active{false};
                    void engage(uint64_t t) noexcept { if (obs) { obs->begin_batch(t); active = true; } }
                    void commit(uint64_t e, uint64_t c, uint64_t cp, const uint64_t (&h)[8], uint16_t m) noexcept {
                        if (active && obs) { obs->commit_batch(e, c, cp, h, m); active = false; }
                    }
                    ~LedBatchGuard() { if (active && obs) obs->cancel_batch(); }
                } led_guard{led_pwm_observer.get()};
                led_guard.engage(now_ps());
                vzlab_model_batch_result res{}; vzlab_model_ext_outputs beo{};
                const uint64_t t0 = ipc::monotonic_ns();
                boundary = session.step_fast_batch(cycles_to_run, bflags,
                    vga_capture ? &vga_bulk : nullptr, vga_capture ? &fast_vga_edge_trampoline : nullptr, vga_capture ? &vga_ctx : nullptr,
                    rtl_pmod_active ? &fast_pmod_change_trampoline : nullptr, rtl_pmod_active ? &pmod_ctx : nullptr,
                    res, (rtl_pmod_active || vga_capture) ? &beo : nullptr);
                const uint64_t t1 = ipc::monotonic_ns();
                led_guard.commit(boundary.stamp.time_ps, res.cycles_run, cycle_ps, res.led_high_cycles, read_pl_led_mask(leds_net));
                if (vga_capture) { vga_capture->commit_bulk(vga_bulk); vga_capture->poll(t1); }
                if (rtl_pmod_active && (pmod_ctx.any_changed || !rtl_pmod_have_eval || beo.pmod_out != rtl_pmod_out || beo.pmod_oe != rtl_pmod_oe)) {
                    rtl_pmod_out = beo.pmod_out; rtl_pmod_oe = beo.pmod_oe; rtl_pmod_have_eval = true;
                    batch_pmod_toggled_mask |= pmod_ctx.toggled_mask;
                    in_batch_pmod_sync = true; pmod_bridge.sync_now();
                    while (sc_core::sc_pending_activity_at_current_time()) sc_core::sc_start(sc_core::SC_ZERO_TIME);
                    in_batch_pmod_sync = false; rtl_pmod_in_cached = sample_pmod_in_bits();
                }
                if (res.stop_reason == VZLAB_BATCH_STOP_LED && ++led_edges_in_window >= kLedCoalesceEdgeThreshold) led_pwm_coalesce = true;
                if (res.stop_reason == VZLAB_BATCH_STOP_LIMIT && res.cycles_run == cycles_to_run && pacing.mode == ipc::SimPacingMode::MaxSpeed) {
                    const uint64_t dt = t1 > t0 ? (t1 - t0) : 1u;
                    if (dt < kFastTargetSliceNs / 4u && adaptive_chunk_cycles < kFastChunkMaxCycles)
                        adaptive_chunk_cycles = std::min(kFastChunkMaxCycles, adaptive_chunk_cycles * 2u);
                    else if (dt > kFastTargetSliceNs * 2u && adaptive_chunk_cycles > kFastChunkMinCycles)
                        adaptive_chunk_cycles = std::max(kFastChunkMinCycles, adaptive_chunk_cycles / 2u);
                }
                if (should_publish_live(t1, false, pmod_ctx.any_changed)) publish();
            } catch (const std::exception& e) { in_batch_pmod_sync = false; session.fail(e.what()); running = false; publish(); }
        } else {
            const bool pause_armed = analyzer.pause_on_trigger_armed();
            if (pause_armed) {
                slow_chunk_cycles = kSlowChunkMinCycles;
                try { boundary = session.step_edge(); }
                catch (const std::exception& e) { session.fail(e.what()); running = false; }
                const bool trig = analyzer.consume_pause_trigger();
                if (trig) { running = false; pacing_anchor_valid = false; }
                if (should_publish_live(ipc::monotonic_ns(), trig)) publish();
            } else {
                uint64_t scyc = (pacing.mode == ipc::SimPacingMode::MaxSpeed) ? slow_chunk_cycles : kSlowChunkMinCycles;
                uint64_t chunk_ps = scyc * cycle_ps;
                if (now_ps() > UINT64_MAX - chunk_ps) {
                    scyc = kSlowChunkMinCycles;
                    chunk_ps = worker::kSlowChunkPs;
                    if (now_ps() > UINT64_MAX - chunk_ps) { running = false; boundary = session.pause(); publish(); continue; }
                }
                const auto prev_state = analyzer.status().state;
                const uint32_t prev_hit = analyzer.status().trigger_hit;
                const uint64_t prev_faults = analyzer.active_fault_mask();
                const uint64_t t0 = ipc::monotonic_ns();
                try { boundary = session.run_until(now_ps() + chunk_ps); }
                catch (const std::exception& e) { session.fail(e.what()); running = false; slow_chunk_cycles = kSlowChunkMinCycles; }
                const uint64_t t1 = ipc::monotonic_ns();
                const bool trig = analyzer.consume_pause_trigger();
                if (trig || session.faulted() || analyzer.status().state != prev_state ||
                    analyzer.status().trigger_hit != prev_hit || analyzer.active_fault_mask() != prev_faults) {
                    slow_chunk_cycles = kSlowChunkMinCycles;
                    if (trig) { running = false; pacing_anchor_valid = false; }
                } else if (pacing.mode == ipc::SimPacingMode::MaxSpeed) {
                    const uint64_t dt = t1 > t0 ? (t1 - t0) : 1u;
                    if (dt < kFastTargetSliceNs && slow_chunk_cycles < kSlowChunkMaxCycles)
                        slow_chunk_cycles = std::min(kSlowChunkMaxCycles, slow_chunk_cycles * 2u);
                    else if (dt > kFastTargetSliceNs * 2u && slow_chunk_cycles > kSlowChunkMinCycles)
                        slow_chunk_cycles = std::max(kSlowChunkMinCycles, slow_chunk_cycles / 2u);
                } else {
                    slow_chunk_cycles = kSlowChunkMinCycles;
                }
                if (should_publish_live(t1, trig)) publish();
            }
        }
    }
}
} // namespace vzlab
