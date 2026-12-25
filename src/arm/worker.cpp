#include "arm/worker.hpp"
#include "arm/platform.hpp"
#include "worker/worker_common.hpp"
#include "sim/net.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <poll.h>
#include <unistd.h>

namespace vzlab::arm {
namespace {

Logic apply_arm_gpio_fault(const Platform& platform, const trace::Analyzer& analyzer) noexcept {
    return worker::apply_fault_logic(
        Logic::known(platform.values.gpio & 0xFFu, 8),
        analyzer.net_fault_kind(18u),
        analyzer.net_fault_mask(18u),
        0xFFu);
}

// Unified GPIO/LED observer for ARM/PL: checks Platform::evaluations to sample in delta 0
// when Platform::evaluate() already ran, and skips PmodVisualBridge/PWM updates whenever
// GPIO output bits and net-18 fault state are unchanged (eliminates the 100 MHz delta storm).
struct ArmGpioObserver final : sc_core::sc_module {
    SC_HAS_PROCESS(ArmGpioObserver);
    ArmGpioObserver(sc_core::sc_module_name name,
                    const Platform& platform,
                    const trace::Analyzer& analyzer,
                    worker::PmodVisualBridge& bridge,
                    bool track_pwm)
        : sc_module(name), platform_(platform), analyzer_(analyzer), bridge_(bridge), track_pwm_(track_pwm) {
        SC_METHOD(on_eval_edge);
        sensitive << platform_.fclk0
                  << platform_.fabric_reset[0]
                  << platform_.pins.awvalid
                  << platform_.pins.wvalid
                  << platform_.pins.bvalid
                  << platform_.pins.wready;
        dont_initialize();

        SC_METHOD(on_sample);
        sensitive << sample_event_;
        dont_initialize();
    }

    void sync_to(uint64_t time_ps) noexcept {
        last_eval_ = platform_.evaluations;
        last_raw_gpio_ = platform_.values.gpio & 0xFFu;
        last_fault_kind_ = analyzer_.net_fault_kind(18u);
        last_fault_mask_ = analyzer_.net_fault_mask(18u) & 0xFFu;
        initialized_ = true;
        if (track_pwm_) {
            const Logic g = apply_arm_gpio_fault(platform_, analyzer_);
            tracker_.sync_to(time_ps, static_cast<uint16_t>((g.bits & 0xFFu) | worker::kStaticBoardLedMask));
        }
    }

    void update_after_fault(uint64_t time_ps, uint16_t faulted_led_mask, uint16_t affected = 0u) noexcept {
        last_eval_ = platform_.evaluations;
        last_raw_gpio_ = platform_.values.gpio & 0xFFu;
        last_fault_kind_ = analyzer_.net_fault_kind(18u);
        last_fault_mask_ = analyzer_.net_fault_mask(18u) & 0xFFu;
        initialized_ = true;
        if (track_pwm_) {
            tracker_.update_after_fault(time_ps, faulted_led_mask, affected);
        }
    }

    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t time_ps, uint16_t full_active_mask) noexcept {
        return track_pwm_ ? tracker_.consume_window(time_ps, full_active_mask)
                          : std::array<uint16_t, ipc::kBoardLedCount>{};
    }

private:
    void on_eval_edge() {
        if (platform_.evaluations != last_eval_) {
            check_and_update();
        } else {
            sample_event_.notify(sc_core::SC_ZERO_TIME);
        }
    }

    void on_sample() { check_and_update(); }

    void check_and_update() noexcept {
        last_eval_ = platform_.evaluations;
        const uint32_t raw_gpio = platform_.values.gpio & 0xFFu;
        const ipc::FaultKind fk = analyzer_.net_fault_kind(18u);
        const uint64_t fm = analyzer_.net_fault_mask(18u) & 0xFFu;
        if (initialized_ && raw_gpio == last_raw_gpio_ && fk == last_fault_kind_ && fm == last_fault_mask_) {
            return;
        }
        initialized_ = true;
        last_raw_gpio_ = raw_gpio;
        last_fault_kind_ = fk;
        last_fault_mask_ = fm;
        if (track_pwm_) {
            const Logic g = worker::apply_fault_logic(Logic::known(raw_gpio, 8), fk, fm, 0xFFu);
            tracker_.on_edge(sc_time_stamp().value(),
                             static_cast<uint16_t>((g.bits & 0xFFu) | worker::kStaticBoardLedMask));
        }
        bridge_.notify_async_source();
    }

    const Platform& platform_;
    const trace::Analyzer& analyzer_;
    worker::PmodVisualBridge& bridge_;
    bool track_pwm_{false};
    sc_core::sc_event sample_event_{};
    worker::LedPwmTracker tracker_{};
    uint64_t last_eval_{0u};
    uint32_t last_raw_gpio_{0u};
    ipc::FaultKind last_fault_kind_{ipc::FaultKind::none};
    uint64_t last_fault_mask_{0u};
    bool initialized_{false};
};

struct Inputs : sc_module {
    Platform& platform;
    Net& sw;
    Net& buttons;
    SC_HAS_PROCESS(Inputs);
    Inputs(sc_module_name name, Platform& p, Net& s, Net& b) : sc_module(name), platform(p), sw(s), buttons(b) {
        SC_METHOD(update);
        sensitive << sw.changed_event() << buttons.changed_event();
        dont_initialize();
    }
    void update() {
        platform.switches = sw.binary();
        platform.buttons = buttons.binary();
    }
};

void settle(Platform* platform = nullptr) {
    for (;;) {
        while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
#ifdef VZLAB_SPI_ENABLED
        if (platform && platform->spi && platform->spi->devices.drain_due()) continue;
#else
        (void)platform;
#endif
#ifdef VZLAB_I2C_ENABLED
        if (platform && platform->i2c && platform->i2c->devices.drain_due()) continue;
#endif
        break;
    }
}

} // namespace

int worker_main(int control, int remote, const std::filesystem::path& model, int visual_fd, int vga_fd) {
    ipc::Fd parent(control), rp_socket(remote), raw_visual(visual_fd), raw_vga(vga_fd);
    ipc::Message hello;
    auto shared = ipc::receive_shared(control, 1, hello);
    auto& region = shared.region();
    const uint32_t visual_gen = ipc::visual_generation_tag(hello.generation);

    worker::VisualPublisher visual_pub{};
    visual_pub.map_fd(raw_visual, visual_gen, "vzlab-plsim: ARM ");
    ipc::VgaMapping vga_mapping;
    worker::map_vga_fd(raw_vga, visual_gen, "vzlab-plsim: ARM ", vga_mapping);

    tlm_utils::tlm_quantumkeeper::set_global_quantum(sc_time(1000, SC_NS));
    const char* evidence = std::getenv("VZLAB_ARM_BUS_LOG");
    const char* dma_model = std::getenv("VZLAB_DMA_MODEL");
    const char* spi_model = std::getenv("VZLAB_SPI_MODEL");
    const char* spi_device = std::getenv("VZLAB_SPI_DEVICE");
    const char* i2c_model = std::getenv("VZLAB_I2C_MODEL");
    const char* i2c_device = std::getenv("VZLAB_I2C_DEVICE");
    const char* gem_enable_env = std::getenv("VZLAB_GEM_ENABLE");
    const char* gem_mode_env = std::getenv("VZLAB_GEM_MODE");
    const char* gem_echo_env = std::getenv("VZLAB_GEM_ECHO");
    const bool gem_enabled = gem_enable_env && std::string(gem_enable_env) == "1";
    const std::string gem_mode = (gem_mode_env && *gem_mode_env) ? gem_mode_env : "auto";
    const bool gem_echo = gem_echo_env && std::string(gem_echo_env) == "1";

    Capture capture(false);
    trace::Analyzer analyzer;
    analyzer.bind_region(&region, &ipc::append_analyzer_event, &ipc::publish_analyzer_status);
    capture.attach_analyzer(&analyzer);

    Platform platform("arm_pl", remote, model, evidence ? evidence : "", 1, 1,
                      dma_model ? dma_model : "", spi_model ? spi_model : "", spi_device ? spi_device : "",
                      i2c_model ? i2c_model : "", i2c_device ? i2c_device : "", &capture,
                      gem_enabled, gem_mode, gem_echo);
    auto vga = worker::create_vga_capture(vga_mapping, platform.has_vga());
    struct VgaCaptureGuard {
        Platform& platform;
        ~VgaCaptureGuard() { platform.set_vga_capture(nullptr); }
    } vga_capture_guard{platform};
    platform.set_vga_capture(vga.get());

    ActivityGuard guard(4096);
    Net switches("arm_switches", 16, 8, Pull::none, guard, capture);
    Net buttons("arm_buttons", 17, 5, Pull::none, guard, capture);
    const auto sw = switches.bind(1, DriveMode::push_pull, Logic::known(0, 8));
    const auto btn = buttons.bind(1, DriveMode::push_pull, Logic::known(0, 5));
    Inputs adapter("external_input_admission", platform, switches, buttons);

    worker::PmodSourceWiring pmod_wiring{};
    pmod_wiring.leds_override = [&platform, &analyzer]() -> Logic { return apply_arm_gpio_fault(platform, analyzer); };
    pmod_wiring.buttons_net = &buttons;
#ifdef VZLAB_SPI_ENABLED
    if (platform.spi) {
        pmod_wiring.spi_cs_n = &platform.spi->cs;
        pmod_wiring.spi_mosi = &platform.spi->mosi;
        pmod_wiring.spi_miso = &platform.spi->miso;
        pmod_wiring.spi_sclk = &platform.spi->sclk;
    }
#endif
#ifdef VZLAB_I2C_ENABLED
    if (platform.i2c) {
        pmod_wiring.i2c_scl = &platform.i2c->scl;
        pmod_wiring.i2c_sda = &platform.i2c->sda;
    }
#endif
    sim::PmodMux pmod_mux(guard, capture, worker::pmod_pulls_for_wiring(pmod_wiring));
    worker::PmodVisualBridge pmod_bridge("arm_pmod_bridge", pmod_mux, pmod_wiring);
    ArmGpioObserver gpio_observer("arm_gpio_observer", platform, analyzer, pmod_bridge, visual_pub.active());

    platform.register_input_nets(&switches, &buttons);
    platform.endpoint_reset = true;
    sc_start(1, SC_PS);
#ifdef VZLAB_SPI_ENABLED
    if (platform.spi) { settle(&platform); platform.spi->cold_start(); settle(&platform); }
#endif
#ifdef VZLAB_I2C_ENABLED
    if (platform.i2c) { settle(&platform); platform.i2c->cold_start(); settle(&platform); }
#endif
    platform.endpoint_reset = false;
    sc_start(320, SC_NS);
    pmod_bridge.sync_now();
    settle(&platform);
    pmod_bridge.reset_activity();
    pmod_mux.seed_analyzer(analyzer);
    gpio_observer.sync_to(sc_time_stamp().value());

    bool running = false;
    ipc::Snapshot snapshot;
    snapshot.generation = hello.generation;
    snapshot.worker_pid = ::getpid();
    snapshot.mode = (dma_model && *dma_model) ? 2 : 1;
    const char* cpus = std::getenv("VZLAB_ARM_CPUS");
    if (cpus && std::string(cpus) != "1" && std::string(cpus) != "2") {
        throw ipc::Error("invalid configured ARM CPU count");
    }
    if (cpus && std::string(cpus) == "2") {
        if (snapshot.mode != 2) throw ipc::Error("SMP requires managed DMA profile");
        snapshot.mode = 3;
    }

    uint64_t serial = 0u, boundary = 0u;
    const uint64_t start = ipc::monotonic_ns();
    ipc::OledVisualFrame disp1_oled{};
    ipc::PmodPinActivityTracker pmod_activity_tracker{};
    worker::PmodCardRuntime pmod_cards{};
    pmod_bridge.set_pin_change_observer([&](uint64_t t_ps, uint32_t changed_mask) {
        pmod_cards.on_pmod_pins_changed(pmod_mux, t_ps, changed_mask);
    });
    worker::PmodObserverGuard pmod_observer_guard{pmod_bridge};

    uint64_t last_visual_time_ps = sc_time_stamp().value();
    uint64_t last_publish_ns = start;
    uint64_t last_published_time_ps = sc_time_stamp().value();
    uint64_t last_published_analyzer_seq = analyzer.status().status_seq;
    uint8_t last_published_gpio = static_cast<uint8_t>(platform.values.gpio & 0xFFu);
    uint64_t phy_tx_frames = 0u, phy_rx_frames = 0u;
    uint8_t phy_activity_q8 = 0u;
#ifdef VZLAB_GEM_ENABLED
    uint64_t last_tap_tx_frames = 0u, last_tap_rx_frames = 0u;
    ipc::GemNonTapTxCounter gem0_tx_counter{};
    uint32_t last_gem0_rxsr = 0u;
    uint64_t pending_gem_rx_frames = 0u;
    bool pending_gem_activity = false;
#endif

    auto publish = [&](bool force_visual = false) {
        const uint64_t pub_now_ns = ipc::monotonic_ns();
        if (vga) vga->poll(pub_now_ns);
        guard.check_owner();
        pmod_bridge.sync_now();
        settle(&platform);
        capture.commit();
        snapshot.serial = ++serial;
        snapshot.boundary = ++boundary;
        snapshot.time_ps = sc_time_stamp().value();
        snapshot.delta = sc_delta_count_at_current_time();
        snapshot.state = running ? ipc::running : ipc::paused;
        snapshot.cycles = snapshot.time_ps / 10000;
        snapshot.wall_ns = pub_now_ns - start;
        auto set_sig = [&](unsigned n, uint64_t value, unsigned width) { snapshot.signals[n] = {value, 0, 0, width, 0}; };
        set_sig(0, platform.fclk0.read(), 1);
        set_sig(1, platform.fabric_reset[0].read(), 1);
        set_sig(7, platform.values.ticks, 32);
        set_sig(13, platform.values.count, 32);
        const Logic irq_logic = worker::apply_fault_logic(
            Logic::known(platform.values.irq ? 1 : 0, 1),
            analyzer.net_fault_kind(12u), analyzer.net_fault_mask(12u), 1u);
        snapshot.signals[12] = {irq_logic.bits, irq_logic.x, irq_logic.z, 1, 0};
        const auto sw_val = switches.read();
        snapshot.signals[16] = {sw_val.bits, sw_val.x, sw_val.z, 8, 0};
        const auto btn_val = buttons.read();
        snapshot.signals[17] = {btn_val.bits, btn_val.x, btn_val.z, 5, 0};
        const Logic gpio_logic = apply_arm_gpio_fault(platform, analyzer);
        snapshot.signals[18] = {gpio_logic.bits, gpio_logic.x, gpio_logic.z, 8, 0};
#ifdef VZLAB_DMA_ENABLED
        if (platform.dma) {
            set_sig(19, platform.dma->values.status | (platform.dma->active() ? 16 : 0) | (platform.dma->irq.read() ? 32 : 0), 32);
            set_sig(20, platform.dma->values.bytes, 32);
        }
#endif
#ifdef VZLAB_SPI_ENABLED
        if (platform.spi) { set_sig(14, platform.spi->values.status, 32); set_sig(15, platform.spi->values.count, 32); }
#endif
#ifdef VZLAB_I2C_ENABLED
        if (platform.i2c) {
            set_sig(8, platform.i2c->values.status, 32);
            set_sig(9, platform.i2c->values.count, 32);
            const auto c = platform.i2c->scl.read(), d = platform.i2c->sda.read();
            snapshot.signals[10] = {c.bits, c.x, c.z, 1, 0};
            snapshot.signals[11] = {d.bits, d.x, d.z, 1, 0};
        }
#endif
        std::snprintf(snapshot.diagnostic, sizeof(snapshot.diagnostic),
                      "ARM/PL: fixed FCLK0 100 MHz; reset_seen=%d release_seen=%d; cold restart loses firmware/RAM",
                      platform.reset_observed, platform.release_observed);

        if (visual_pub.active()) {
            const uint64_t dt_ps = (snapshot.time_ps > last_visual_time_ps) ? (snapshot.time_ps - last_visual_time_ps) : 0u;
            if (dt_ps > 0u) last_visual_time_ps = snapshot.time_ps;
            bool phy_link = false, phy_act_now = false;
#ifdef VZLAB_GEM_ENABLED
            if (platform.gem0) {
                phy_link = platform.gem0->phy().link_up();
                bool saw_tx = false, saw_rx = false;
                if (const auto* tb = platform.gem0->tap_bridge()) {
                    const uint64_t cur_tx = tb->tx_frames(), cur_rx = tb->rx_frames();
                    if (cur_tx > last_tap_tx_frames) { phy_tx_frames += (cur_tx - last_tap_tx_frames); last_tap_tx_frames = cur_tx; saw_tx = true; }
                    if (cur_rx > last_tap_rx_frames) { phy_rx_frames += (cur_rx - last_tap_rx_frames); last_tap_rx_frames = cur_rx; saw_rx = true; }
                } else {
                    const uint32_t txsr = platform.gem0->read_reg(gem::reg::TXSR);
                    const uint32_t rxsr = platform.gem0->read_reg(gem::reg::RXSR);
                    const bool comp_now = (txsr & gem::txsr::COMP) != 0u;
                    const bool tgo_now = (txsr & gem::txsr::TGO) != 0u;
                    const bool prev_comp = gem0_tx_counter.prev_comp;
                    if (gem0_tx_counter.sample(tgo_now, comp_now)) { ++phy_tx_frames; saw_tx = true; }
                    else if (tgo_now || (comp_now && !prev_comp)) saw_tx = true;
                    if ((rxsr & gem::rxsr::REC) != 0u && (last_gem0_rxsr & gem::rxsr::REC) == 0u) { ++phy_rx_frames; saw_rx = true; }
                    last_gem0_rxsr = rxsr;
                    if (pending_gem_rx_frames > 0u) { phy_rx_frames += pending_gem_rx_frames; saw_rx = true; }
                }
                if (pending_gem_rx_frames > 0u) saw_rx = true;
                if (saw_tx || saw_rx || pending_gem_activity || platform.gem0->has_pending_work()) phy_act_now = true;
            }
            pending_gem_rx_frames = 0u;
            pending_gem_activity = false;
#endif
            if (phy_act_now) phy_activity_q8 = 255u;
            else if (dt_ps > 0u && phy_activity_q8 > 0u) phy_activity_q8 = static_cast<uint8_t>((static_cast<unsigned>(phy_activity_q8) * 3u) / 4u);

            uint16_t active_mask = static_cast<uint16_t>((snapshot.signals[18].bits & 0xFFu) | worker::kStaticBoardLedMask);
            if (phy_link) active_mask |= static_cast<uint16_t>(1u << ipc::kBoardLedEthLink);
            if (phy_act_now || phy_activity_q8 >= 64u) active_mask |= static_cast<uint16_t>(1u << ipc::kBoardLedEthAct);
            const auto duty_q16 = gpio_observer.consume_window(snapshot.time_ps, active_mask);

            const uint8_t link_u8 = phy_link ? 1u : 0u;
            const uint8_t speed_u8 = phy_link ? 2u : 0u;
            worker::render_disp1_from_snapshot(disp1_oled, snapshot.mode, snapshot, duty_q16, link_u8, speed_u8);

            ipc::BoardVisualState vst{};
            vst.sim_time_ps = snapshot.time_ps;
            vst.sim_cycles = snapshot.cycles;
            vst.generation = visual_gen;
            vst.mode = snapshot.mode;
            vst.flags = ipc::kVisualFlagValid | ipc::kVisualFlagPwmActive | ipc::kVisualFlagPhyValid |
                        ipc::kVisualFlagOled0Valid | ipc::kVisualFlagPmodValid;
            vst.led_x_mask = static_cast<uint16_t>(snapshot.signals[18].x & 0xFFu);
            vst.led_z_mask = static_cast<uint16_t>(snapshot.signals[18].z & 0xFFu);
            vst.led_fault_mask = worker::current_led_fault_mask(analyzer, 18u);
            vst.led_duty_q16 = duty_q16;
            vst.phy_link_up = link_u8;
            vst.phy_speed_code = speed_u8;
            vst.phy_full_duplex = link_u8;
            vst.phy_activity_q8 = phy_activity_q8;
            vst.phy_tx_frames = phy_tx_frames;
            vst.phy_rx_frames = phy_rx_frames;
            vst.oled[0] = disp1_oled;
            vst.pmod_pins = pmod_bridge.sample_visual();
            pmod_activity_tracker.update(vst.pmod_pins, dt_ps > 0u, pmod_bridge.consume_toggled_mask());
            pmod_cards.step(pmod_mux, snapshot.time_ps);
            pmod_cards.populate_visual(vst);
            visual_pub.publish(vst, force_visual);
        }
#ifdef VZLAB_GEM_ENABLED
        else {
            pending_gem_rx_frames = 0u;
            pending_gem_activity = false;
        }
#endif
        last_publish_ns = pub_now_ns;
        last_published_time_ps = snapshot.time_ps;
        last_published_analyzer_seq = analyzer.status().status_seq;
        last_published_gpio = static_cast<uint8_t>(platform.values.gpio & 0xFFu);
        ipc::publish(region, snapshot);
        ipc::notify(shared.response.value);
    };

    auto post_fault_commit = [&](uint16_t affected_fault_bits) {
        pmod_bridge.sync_now();
        settle(&platform);
        const Logic faulted_gpio = apply_arm_gpio_fault(platform, analyzer);
        gpio_observer.update_after_fault(
            sc_time_stamp().value(), static_cast<uint16_t>(faulted_gpio.bits & 0xFFu), affected_fault_bits);
    };

    publish(true);
    for (;;) {
        ipc::Message command;
        while (!ipc::full(region.acks) && ipc::pop(region.commands, command)) {
            ipc::Message ack = command;
            ack.kind = ipc::Kind::completed;
            ack.status = ipc::ok;
            std::memset(ack.diagnostic, 0, sizeof(ack.diagnostic));
            bool shutdown = false;

            if (command.generation != hello.generation) {
                ack.status = ipc::stale;
            } else if (command.kind != ipc::Kind::request || command.layout_version != ipc::version ||
                       command.magic_value != ipc::magic) {
                ack.status = ipc::invalid;
            } else if (command.op == ipc::kOpPmodAclSet) {
                worker::handle_pmod_acl_set(command, ack, pmod_cards, pmod_mux, sc_time_stamp().value());
            } else if (command.op == ipc::kOpPmodSsdSet) {
                worker::handle_pmod_ssd_set(command, ack, pmod_cards, pmod_mux, sc_time_stamp().value());
            } else {
                switch (command.op) {
                case ipc::Op::status: break;
                case ipc::Op::pause: running = false; break;
                case ipc::Op::resume: running = true; break;
                case ipc::Op::shutdown: running = false; shutdown = true; break;
                case ipc::Op::inputs:
                    if (command.value > 255 || command.extra > 31 || sc_time_stamp().value() == UINT64_MAX) {
                        ack.status = ipc::invalid;
                        break;
                    }
                    {
                        const auto target = sc_time_stamp() + sc_time(1, SC_PS);
                        do { sc_start(target - sc_time_stamp()); settle(&platform); } while (sc_time_stamp() < target);
                        switches.drive(sw, 1, Logic::known(command.value, 8));
                        buttons.drive(btn, 1, Logic::known(command.extra, 5));
                        settle(&platform);
                    }
                    break;
                case ipc::Op::analyzer_configure: {
                    const auto cfg = ipc::unpack_analyzer_configure(command);
                    if (cfg.pause_on_trigger != 0) {
                        ack.status = ipc::Status::invalid;
                        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic),
                                      "pause_on_trigger is not supported in ARM asynchronous mode");
                        break;
                    }
                    pmod_mux.seed_analyzer(analyzer);
                    analyzer.configure(cfg);
                    break;
                }
                case ipc::Op::analyzer_control:
                    worker::handle_analyzer_control(command, analyzer, region, pmod_mux, []() {});
                    break;
                case ipc::Op::fault_inject:
                    worker::handle_fault_inject(
                        command, ack, analyzer, pmod_mux,
                        [&](uint32_t id, ipc::FaultKind k, uint64_t m) { return platform.inject_fault(id, k, m); },
                        post_fault_commit);
                    break;
                case ipc::Op::fault_clear:
                    worker::handle_fault_clear(
                        command, ack, analyzer, pmod_mux,
                        [&](uint32_t id) { return platform.clear_fault(id); },
                        post_fault_commit);
                    break;
                default:
                    ack.status = ipc::invalid;
                    std::snprintf(ack.diagnostic, sizeof(ack.diagnostic),
                                  "ARM/PL supports pause/resume and cold restart; PL-only step/advance/SDA controls are unavailable");
                    break;
                }
            }
            publish();
            ack.value = snapshot.serial;
            ack.time_ps = snapshot.time_ps;
            ack.boundary = snapshot.boundary;
            ack.extra = analyzer.status().status_seq;
            if (!ipc::push(region.acks, ack)) throw ipc::Error("ARM reserved acknowledgement capacity changed");
            ipc::notify(shared.response.value);
            if (shutdown) return 0;
        }

        const bool can_run = running && !ipc::full(region.acks);
        int gem0_fd = -1, gem1_fd = -1, echo_fd = -1;
        bool gem_pending = false;
#ifdef VZLAB_GEM_ENABLED
        if (can_run) {
            if (platform.gem0 && platform.gem0->rx_enabled()) gem0_fd = platform.gem0->host_fd();
            if (platform.gem1 && platform.gem1->rx_enabled()) gem1_fd = platform.gem1->host_fd();
            if (platform.gem_echo) echo_fd = platform.gem_echo->peer_fd();
            gem_pending = (platform.gem0 && platform.gem0->has_pending_work()) ||
                          (platform.gem1 && platform.gem1->has_pending_work());
        }
#endif
        pollfd fds[]{{parent.value, POLLIN, 0}, {shared.notify.value, POLLIN, 0},
                     {can_run && platform.rp.waiting ? remote : -1, platform.rp.poll_events(), 0},
                     {gem0_fd, POLLIN, 0}, {gem1_fd, POLLIN, 0}, {echo_fd, POLLIN, 0}};
        const uint64_t poll_now_ns = ipc::monotonic_ns();
        int idle_timeout = can_run && (!platform.rp.waiting || gem_pending) ? 0 : -1;
        const bool has_unpublished = (sc_time_stamp().value() != last_published_time_ps)
#ifdef VZLAB_GEM_ENABLED
                                     || pending_gem_activity
#endif
            ;
        if (idle_timeout < 0 && has_unpublished) {
            const uint64_t elapsed = poll_now_ns >= last_publish_ns ? (poll_now_ns - last_publish_ns) : 0u;
            if (elapsed >= worker::kPublishIntervalNs) {
                idle_timeout = 0;
            } else {
                const uint64_t rem_ms = (worker::kPublishIntervalNs - elapsed + 999'999ULL) / 1'000'000ULL;
                idle_timeout = static_cast<int>(std::min<uint64_t>(rem_ms, 60'000ULL));
            }
        }
        if (vga) {
            const int vga_ms = worker::vga_idle_timeout_ms(*vga, poll_now_ns);
            if (vga_ms >= 0 && (idle_timeout < 0 || vga_ms < idle_timeout)) idle_timeout = vga_ms;
        }
        int rc;
        do { rc = ::poll(fds, 6, idle_timeout); } while (rc < 0 && errno == EINTR);
        if (rc < 0) throw ipc::Error("ARM owner poll failed");
        if (fds[0].revents) return 2;
        if (fds[1].revents) { ipc::drain(shared.notify.value); continue; }
        const uint64_t after_poll_ns = ipc::monotonic_ns();
        if (vga) vga->poll(after_poll_ns);
        if (has_unpublished && after_poll_ns - last_publish_ns >= worker::kPublishIntervalNs) {
            publish();
        }
        if (!can_run) continue;

        [[maybe_unused]] bool gem_activity = false;
#ifdef VZLAB_GEM_ENABLED
        if (fds[5].revents && platform.gem_echo && platform.gem_echo->poll() > 0) {
            gem_activity = true;
            pending_gem_activity = true;
            if (platform.gem0 && platform.gem0->rx_enabled()) pending_gem_rx_frames += platform.gem0->poll_host_rx();
        }
        if (fds[3].revents && platform.gem0) {
            const auto rx_n = platform.gem0->poll_host_rx();
            if (rx_n > 0) { gem_activity = true; pending_gem_activity = true; pending_gem_rx_frames += rx_n; }
        }
        if (fds[4].revents && platform.gem1 && platform.gem1->poll_host_rx() > 0) gem_activity = true;
#endif
        if (platform.rp.waiting) {
            if (!fds[2].revents && !gem_activity && !gem_pending) continue;
            if (fds[2].revents) platform.rp.ready.notify(SC_ZERO_TIME);
        }
        if (sc_time_stamp().value() > UINT64_MAX - worker::kSlowChunkPs) {
            running = false;
            publish();
            continue;
        }
        sc_start(320, SC_NS);
#ifdef VZLAB_GEM_ENABLED
        if (platform.gem_echo && platform.gem_echo->poll() > 0) pending_gem_activity = true;
        if (platform.gem0 && platform.gem0->rx_enabled()) {
            const auto rx_n = platform.gem0->poll_host_rx();
            if (rx_n > 0) { pending_gem_activity = true; pending_gem_rx_frames += rx_n; }
        }
        if (platform.gem1 && platform.gem1->rx_enabled()) (void)platform.gem1->poll_host_rx();
#endif
        const uint64_t step_now_ns = ipc::monotonic_ns();
        const uint8_t cur_gpio = static_cast<uint8_t>(platform.values.gpio & 0xFFu);
        const bool vis_changed = (cur_gpio != last_published_gpio);
        const bool an_changed = (analyzer.status().status_seq != last_published_analyzer_seq);
        if (an_changed ||
            (step_now_ns - last_publish_ns >= worker::kPublishIntervalNs) ||
            (vis_changed && step_now_ns - last_publish_ns >= worker::kFastVisiblePublishNs)) {
            publish();
        }
    }
}

} // namespace vzlab::arm
