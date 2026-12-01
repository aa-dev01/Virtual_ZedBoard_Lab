#include "worker/worker.hpp"
#include "worker/pmod_card_runtime.hpp"
#include "worker/pmod_visual_bridge.hpp"
#include "worker/vga_capture.hpp"
#include "trace/analyzer.hpp"
#include "ipc/transport.hpp"
#include "plugin/host.hpp"
#include <cstdio>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <poll.h>
#include <unistd.h>

namespace vzlab {
namespace {
constexpr uint16_t kPlStaticLedMask =
    static_cast<uint16_t>((1u << ipc::kBoardLedPower) | (1u << ipc::kBoardLedDone));

uint16_t current_pl_led_fault_mask(const trace::Analyzer& analyzer) noexcept {
    return (analyzer.net_fault_kind(static_cast<uint32_t>(NetId::leds)) != ipc::FaultKind::none)
        ? static_cast<uint16_t>(analyzer.net_fault_mask(static_cast<uint32_t>(NetId::leds)) & 0xFFu)
        : static_cast<uint16_t>(0u);
}

uint16_t read_pl_led_mask(const Net& leds_net) noexcept {
    return static_cast<uint16_t>((leds_net.read().bits & 0xFFu) | kPlStaticLedMask);
}

struct PlLedPwmObserver final : sc_core::sc_module {
    SC_HAS_PROCESS(PlLedPwmObserver);
    PlLedPwmObserver(sc_core::sc_module_name name, const Net& leds_net)
        : sc_module(name), leds_net_(leds_net) {
        SC_METHOD(on_leds_changed);
        sensitive << leds_net_.changed_event();
        dont_initialize();
    }

    void sync_to(uint64_t time_ps) noexcept {
        acc_.reset();
        held_since_ps_ = time_ps;
        held_mask_ = read_pl_led_mask(leds_net_);
        last_published_mask_ = held_mask_;
        has_last_duty_.fill(false);
    }

    void update_after_fault(uint64_t time_ps, uint16_t faulted_led_mask, uint16_t affected_fault_bits = 0u) noexcept {
        acc_.reset();
        held_since_ps_ = time_ps;
        const uint16_t next_mask = static_cast<uint16_t>((faulted_led_mask & 0xFFu) | kPlStaticLedMask);
        const uint16_t refresh_mask = static_cast<uint16_t>(
            ((next_mask ^ held_mask_) | (next_mask ^ last_published_mask_) | affected_fault_bits) & 0xFFu);
        for (uint32_t ch = 0u; ch < 8u; ++ch) {
            if (((refresh_mask >> ch) & 1u) != 0u) {
                last_duty_q16_[ch] = (((next_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
                has_last_duty_[ch] = true;
            }
        }
        held_mask_ = next_mask;
        last_published_mask_ = next_mask;
    }

    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t time_ps, uint16_t active_mask) noexcept {
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        std::array<uint16_t, ipc::kBoardLedCount> duty{};
        if (acc_.total_ps() == 0u) {
            for (uint32_t ch = 0u; ch < 8u; ++ch) {
                const bool bit_now = (((active_mask >> ch) & 1u) != 0u);
                const bool bit_prev = (((last_published_mask_ >> ch) & 1u) != 0u);
                if (has_last_duty_[ch] && bit_now == bit_prev) {
                    duty[ch] = last_duty_q16_[ch];
                } else {
                    duty[ch] = bit_now ? 65535u : 0u;
                }
            }
            for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch) {
                duty[ch] = (((active_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
            }
            acc_.reset();
        } else {
            duty = acc_.consume_window_q16(active_mask);
        }
        held_mask_ = active_mask;
        last_published_mask_ = active_mask;
        last_duty_q16_ = duty;
        has_last_duty_.fill(true);
        return duty;
    }

private:
    void on_leds_changed() {
        const uint64_t t_ps = now_ps();
        if (t_ps > held_since_ps_) {
            acc_.accumulate(t_ps - held_since_ps_, held_mask_);
            held_since_ps_ = t_ps;
        }
        held_mask_ = read_pl_led_mask(leds_net_);
    }

    const Net& leds_net_;
    ipc::PwmDutyAccumulator acc_{};
    uint64_t held_since_ps_{0};
    uint16_t held_mask_{kPlStaticLedMask};
    uint16_t last_published_mask_{kPlStaticLedMask};
    std::array<uint16_t, ipc::kBoardLedCount> last_duty_q16_{};
    std::array<bool, ipc::kBoardLedCount> has_last_duty_{};
};
} // namespace

int worker_main(int socket,const std::filesystem::path& model,const std::filesystem::path& rom,const std::filesystem::path& od,int visual_fd,int vga_fd) {
    ipc::Fd parent(socket); ipc::Fd raw_visual(visual_fd); ipc::Fd raw_vga(vga_fd); ipc::Message hello;
    auto shared=ipc::receive_shared(socket,1,hello); auto& region=shared.region();
    const uint32_t visual_gen=ipc::visual_generation_tag(hello.generation);
    ipc::VisualMapping visual_mapping;
    if(raw_visual) {
        std::string visual_err;
        if(!ipc::map_board_visual_fd(raw_visual.value,visual_gen,ipc::kBoardVisualRoleWorker,visual_mapping,visual_err)) {
            std::cerr<<"vzlab-plsim: board visual map failed (continuing without visual telemetry): "<<visual_err<<'\n';
        }
        raw_visual=ipc::Fd{};
    }
    ipc::VgaMapping vga_mapping;
    if(raw_vga) {
        std::string vga_err;
        if(!ipc::map_vga_visual_fd(raw_vga.value,visual_gen,false,vga_mapping,vga_err)) {
            std::cerr<<"vzlab-plsim: VGA map failed (continuing without VGA): "<<vga_err<<'\n';
        }
        raw_vga=ipc::Fd{};
    }
    Config config; config.half_period_ps=5000; config.reset_release_ps=2000; config.builtin_rom=false;
    auto initialization=[](const char* name,uint32_t fallback) {
        const char* text=std::getenv(name); if(!text) return fallback;
        uint32_t value{}; const auto parsed=std::from_chars(text,text+std::strlen(text),value);
        if(parsed.ec!=std::errc{} || *parsed.ptr) throw ipc::Error("invalid worker initialization profile");
        return value;
    };
    config.initialization=ModelInitialization{initialization("VZLAB_INIT_MODE",1),initialization("VZLAB_INIT_SEED",1)};
    Session session(model,config);
    // Declared before the extension-hook guard so the hook is cleared first.
    std::unique_ptr<worker::VgaCapture> vga;
    if(auto* vga_region=vga_mapping.rw()) {
        if(session.has_vga()) {
            vga=std::make_unique<worker::VgaCapture>(*vga_region,worker::VgaCaptureConfig::from_env());
            ipc::set_vga_source_state(*vga_region,ipc::VgaSource::Live);
        } else {
            ipc::set_vga_source_state(*vga_region,ipc::VgaSource::NoVgaPorts);
        }
    }
    worker::VgaCapture* const vga_capture=vga.get();
    ActivityGuard pmod_guard(4096);
    uint32_t rtl_pmod_out = 0u;
    uint32_t rtl_pmod_oe = 0u;
    uint32_t rtl_pmod_in_cached = 0u;
    bool rtl_pmod_have_eval = false;
    const bool rtl_pmod_active = session.has_pmod();
    worker::PmodSourceWiring pmod_wiring{};
    if (rtl_pmod_active) {
        pmod_wiring.rtl_pmod_active = true;
        pmod_wiring.rtl_pmod_state = [&](uint32_t& out, uint32_t& oe) {
            out = rtl_pmod_out;
            oe = rtl_pmod_oe;
        };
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
            if (lv.x == 0u && lv.z == 0u && (lv.bits & 1ULL) != 0ULL) {
                bits |= (1u << i);
            }
        }
        return bits;
    };
    struct ExtIoHookGuard {
        Session& session;
        ~ExtIoHookGuard() { session.set_ext_io_hooks({}, {}); }
    } ext_io_hook_guard{session};
    if (session.has_pmod() || session.has_vga()) {
        session.set_ext_io_hooks(
            [&]() -> uint32_t {
                rtl_pmod_in_cached = sample_pmod_in_bits();
                return rtl_pmod_in_cached;
            },
            [&](const vzlab_model_ext_outputs& ext_out) {
                if (vga_capture != nullptr) {
                    vga_capture->on_eval(session.net(NetId::clk).binary() != 0u, ext_out.vga_rgb,
                                         ext_out.vga_hsync, ext_out.vga_vsync, now_ps());
                }
                if (rtl_pmod_active) {
                    const bool changed = !rtl_pmod_have_eval ||
                                         ext_out.pmod_out != rtl_pmod_out ||
                                         ext_out.pmod_oe != rtl_pmod_oe;
                    rtl_pmod_out = ext_out.pmod_out;
                    rtl_pmod_oe = ext_out.pmod_oe;
                    rtl_pmod_have_eval = true;
                    if (changed) {
                        pmod_bridge.notify_async_source();
                    }
                }
            });
    }
    std::unique_ptr<PlLedPwmObserver> led_pwm_observer;
    if(visual_mapping.region!=nullptr) {
        led_pwm_observer=std::make_unique<PlLedPwmObserver>("pl_led_pwm_observer", session.net(NetId::leds));
    }
    trace::Analyzer analyzer;
    analyzer.bind_region(&region, &ipc::append_analyzer_event, &ipc::publish_analyzer_status);
    session.capture().attach_analyzer(&analyzer);
    session.devices().add(rom,"",{{"addr",NetId::addr,VZLAB_READ|VZLAB_SUBSCRIBE},{"reset_n",NetId::reset_n,VZLAB_READ},{"rom_data",NetId::rom_data,VZLAB_DRIVE}});
    session.devices().add(od,"",{{"sda",NetId::sda,VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE,VZLAB_OPEN_DRAIN}});
    auto boundary=session.initialize();
    pmod_bridge.reset_activity();
    if(led_pwm_observer) {
        led_pwm_observer->sync_to(boundary.stamp.time_ps);
    }
    session.seed_analyzer(analyzer);
    pmod_mux.seed_analyzer(analyzer);
    bool running=false; uint64_t serial=0; const auto start=ipc::monotonic_ns();
    ipc::Snapshot snapshot; snapshot.generation=hello.generation; snapshot.worker_pid=getpid();
    ipc::OledVisualFrame disp1_oled{};
    ipc::PmodPinActivityTracker pmod_activity_tracker{};
    worker::PmodCardRuntime pmod_cards{};
    pmod_bridge.set_pin_change_observer([&](uint64_t t_ps, uint32_t changed_mask) {
        pmod_cards.on_pmod_pins_changed(pmod_mux, t_ps, changed_mask);
        if (rtl_pmod_active && changed_mask != 0u) {
            const uint32_t now_in = sample_pmod_in_bits();
            if (now_in != rtl_pmod_in_cached) {
                session.notify_ext_input_changed();
            }
        }
    });
    struct PmodObserverGuard {
        worker::PmodVisualBridge& bridge;
        ~PmodObserverGuard() { bridge.set_pin_change_observer({}); }
    } pmod_observer_guard{pmod_bridge};
    uint64_t last_visual_time_ps=boundary.stamp.time_ps;
    auto publish=[&](bool force_visual=false) {
        if(vga_capture!=nullptr) vga_capture->poll(ipc::monotonic_ns());
        snapshot.serial=++serial; snapshot.time_ps=boundary.stamp.time_ps; snapshot.delta=boundary.stamp.local_delta;
        snapshot.boundary=boundary.boundary; snapshot.state=session.faulted()?ipc::State::faulted:running?ipc::State::running:ipc::State::paused;
        snapshot.wall_ns=ipc::monotonic_ns()-start; snapshot.cycles=(snapshot.time_ps+5000)/10000;
        snapshot.telemetry=session.devices().publications().size();
        snapshot.sda_o=boundary.sda_o; snapshot.sda_oe=boundary.sda_oe;
        static_assert(net_count==ipc::signal_count);
        for(unsigned n=0;!session.faulted() && n<net_count;++n) {
            const auto value=session.net(static_cast<NetId>(n)).read(); snapshot.signals[n]={value.bits,value.x,value.z,value.width,0};
        }
        std::snprintf(snapshot.diagnostic,sizeof(snapshot.diagnostic),"%s",session.diagnostic().c_str());
        if(visual_mapping.region!=nullptr) {
            const bool sim_progressed=snapshot.time_ps>last_visual_time_ps;
            if(sim_progressed) {
                last_visual_time_ps=snapshot.time_ps;
            }
            uint16_t active_mask=static_cast<uint16_t>((snapshot.signals[18].bits & 0xFFu) | kPlStaticLedMask);
            const auto duty_q16=led_pwm_observer
                ? led_pwm_observer->consume_window(snapshot.time_ps,active_mask)
                : std::array<uint16_t,ipc::kBoardLedCount>{};

            ipc::Disp1StatusInput oled_in{};
            oled_in.mode=0u;
            oled_in.state=snapshot.state;
            oled_in.cycles=snapshot.cycles;
            oled_in.switches=static_cast<uint8_t>(snapshot.signals[16].bits & 0xFFu);
            oled_in.leds=static_cast<uint8_t>(snapshot.signals[18].bits & 0xFFu);
            oled_in.buttons=static_cast<uint8_t>(snapshot.signals[17].bits & 0x1Fu);
            oled_in.phy_link_up=0u;
            oled_in.phy_speed_code=0u;
            for(uint32_t i=0u;i<8u;++i) {
                oled_in.led_duty_q16[i]=duty_q16[i];
            }
            ipc::render_worker_disp1_oled(disp1_oled,oled_in);

            ipc::BoardVisualState vst{};
            vst.sim_time_ps=snapshot.time_ps;
            vst.sim_cycles=snapshot.cycles;
            vst.generation=visual_gen;
            vst.mode=0u;
            vst.flags=ipc::kVisualFlagValid|ipc::kVisualFlagPwmActive|ipc::kVisualFlagOled0Valid|ipc::kVisualFlagPmodValid;
            vst.led_x_mask=static_cast<uint16_t>(snapshot.signals[18].x & 0xFFu);
            vst.led_z_mask=static_cast<uint16_t>(snapshot.signals[18].z & 0xFFu);
            vst.led_fault_mask=(analyzer.net_fault_kind(18u)!=ipc::FaultKind::none)
                ? static_cast<uint16_t>(analyzer.net_fault_mask(18u) & 0xFFu)
                : static_cast<uint16_t>(0u);
            vst.led_duty_q16=duty_q16;
            vst.oled[0]=disp1_oled;
            vst.pmod_pins=pmod_bridge.sample_visual();
            pmod_activity_tracker.update(vst.pmod_pins,sim_progressed,pmod_bridge.consume_toggled_mask());
            pmod_cards.step(pmod_mux,snapshot.time_ps);
            pmod_cards.populate_visual(vst);
            ipc::publish_board_visual(*visual_mapping.region,vst,force_visual);
        }
        ipc::publish(region,snapshot); ipc::notify(shared.response.value);
    };
    publish(true);
    for(;;) {
        ipc::Message command;
        while(!ipc::full(region.acks) && ipc::pop(region.commands,command)) {
            ipc::Message ack=command; ack.kind=ipc::Kind::completed; ack.status=ipc::ok;
            std::memset(ack.diagnostic, 0, sizeof(ack.diagnostic));
            bool shutdown=false;
            try {
                if(command.magic_value!=ipc::magic || command.layout_version!=ipc::version || command.kind!=ipc::Kind::request) ack.status=ipc::Status::invalid;
                else if(command.generation!=hello.generation) ack.status=ipc::Status::stale;
                else if(command.op==ipc::Op::shutdown) { running=false; shutdown=true; }
                else if(command.op==ipc::Op::status) {}
                else if(session.faulted()) ack.status=ipc::Status::fault;
                else if(command.op==ipc::kOpPmodAclSet) {
                    ipc::PmodAclCommand cmd{};
                    if (!ipc::unpack_pmod_acl_set(command, cmd)) {
                        ack.status = ipc::Status::invalid;
                        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodAclCommand payload");
                    } else {
                        std::string pmod_err;
                        if (!pmod_cards.apply_command(cmd, pmod_err)) {
                            ack.status = ipc::Status::invalid;
                            std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", pmod_err.c_str());
                        } else {
                            pmod_cards.step(pmod_mux, now_ps());
                        }
                    }
                }
                else if(command.op==ipc::kOpPmodSsdSet) {
                    ipc::PmodSsdCommand cmd{};
                    if (!ipc::unpack_pmod_ssd_set(command, cmd)) {
                        ack.status = ipc::Status::invalid;
                        std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "invalid PmodSsdCommand payload");
                    } else {
                        std::string pmod_err;
                        if (!pmod_cards.apply_ssd_command(cmd, pmod_err)) {
                            ack.status = ipc::Status::invalid;
                            std::snprintf(ack.diagnostic, sizeof(ack.diagnostic), "%s", pmod_err.c_str());
                        } else {
                            pmod_cards.step(pmod_mux, now_ps());
                        }
                    }
                }
                else switch(command.op) {
                    case ipc::Op::inputs:
                        if(command.value>255 || command.extra>31 || now_ps()==UINT64_MAX) { ack.status=ipc::Status::invalid; break; }
                        session.schedule(now_ps()+1,Input::stimulus,Logic::known(command.extra&1));
                        session.schedule(now_ps()+1,Input::switches,Logic::known(command.value,8));
                        session.schedule(now_ps()+1,Input::buttons,Logic::known(command.extra,5));
                        boundary=session.run_until(now_ps()+1);
                        break;
                    case ipc::Op::pause: running=false; boundary=session.pause(); break;
                    case ipc::Op::sda_drive:
                        if(command.value>3 || now_ps()==UINT64_MAX) { ack.status=ipc::invalid; break; }
                        session.schedule(now_ps()+1,Input::external_sda,command.value==2?Logic::unknown():command.value==3?Logic::released():Logic::known(command.value));
                        boundary=session.run_until(now_ps()+1); break;
                    case ipc::Op::resume: running=true; break;
                    case ipc::Op::step: running=false; boundary=session.step_edge(); break;
                    case ipc::Op::advance:
                        if(!command.value || command.value>256 || now_ps()>UINT64_MAX-command.value*10000) { ack.status=ipc::Status::invalid; break; }
                        running=false; boundary=session.run_until(now_ps()+command.value*10000); break;
                    case ipc::Op::analyzer_configure: {
                        const auto cfg = ipc::unpack_analyzer_configure(command);
                        session.seed_analyzer(analyzer);
                        pmod_mux.seed_analyzer(analyzer);
                        analyzer.configure(cfg);
                        break;
                    }
                    case ipc::Op::analyzer_control: {
                        const auto [subop, ch_mask] = ipc::unpack_analyzer_control(command);
                        session.seed_analyzer(analyzer);
                        pmod_mux.seed_analyzer(analyzer);
                        if(subop == ipc::AnalyzerSubop::clear) {
                            analyzer.control(subop, ch_mask);
                            ipc::clear_analyzer_events(region);
                        } else {
                            analyzer.control(subop, ch_mask);
                        }
                        break;
                    }
                    case ipc::Op::fault_inject: {
                        const auto cfg = ipc::unpack_fault_inject(command);
                        const uint16_t prev_led_fault_mask = current_pl_led_fault_mask(analyzer);
                        if (worker::is_pmod_canonical_net(cfg.net_id)) {
                            if (!pmod_mux.inject_fault(cfg.net_id, cfg.kind, cfg.bit_mask, &analyzer)) {
                                ack.status = ipc::Status::invalid;
                                break;
                            }
                        } else {
                            if (!session.inject_fault(cfg.net_id, cfg.kind, cfg.bit_mask)) {
                                ack.status = ipc::Status::invalid;
                                break;
                            }
                            analyzer.set_fault_state(cfg.net_id, cfg.kind, cfg.bit_mask);
                        }
                        const uint16_t new_led_fault_mask = current_pl_led_fault_mask(analyzer);
                        const uint16_t affected_fault_bits = static_cast<uint16_t>(
                            ((prev_led_fault_mask ^ new_led_fault_mask) |
                             (cfg.net_id == static_cast<uint32_t>(NetId::leds) ? new_led_fault_mask : 0u)) & 0xFFu);
                        if (now_ps() != UINT64_MAX) {
                            boundary = session.run_until(now_ps() + 1);
                            if (led_pwm_observer) {
                                led_pwm_observer->update_after_fault(
                                    boundary.stamp.time_ps,
                                    read_pl_led_mask(session.net(NetId::leds)),
                                    affected_fault_bits);
                            }
                        }
                        break;
                    }
                    case ipc::Op::fault_clear: {
                        const auto net_id = ipc::unpack_fault_clear(command);
                        const uint16_t prev_led_fault_mask = current_pl_led_fault_mask(analyzer);
                        if (net_id == 0xFFFFFFFFu) {
                            (void)session.clear_fault(0xFFFFFFFFu);
                            (void)pmod_mux.clear_fault(0xFFFFFFFFu, nullptr);
                            analyzer.clear_fault_state(0xFFFFFFFFu);
                        } else if (worker::is_pmod_canonical_net(net_id)) {
                            if (!pmod_mux.clear_fault(net_id, &analyzer)) {
                                ack.status = ipc::Status::invalid;
                                break;
                            }
                        } else {
                            if (!session.clear_fault(net_id)) {
                                ack.status = ipc::Status::invalid;
                                break;
                            }
                            analyzer.clear_fault_state(net_id);
                        }
                        const uint16_t new_led_fault_mask = current_pl_led_fault_mask(analyzer);
                        const uint16_t affected_fault_bits = static_cast<uint16_t>(
                            (prev_led_fault_mask ^ new_led_fault_mask) & 0xFFu);
                        if (now_ps() != UINT64_MAX) {
                            boundary = session.run_until(now_ps() + 1);
                            if (led_pwm_observer) {
                                led_pwm_observer->update_after_fault(
                                    boundary.stamp.time_ps,
                                    read_pl_led_mask(session.net(NetId::leds)),
                                    affected_fault_bits);
                            }
                        }
                        break;
                    }
                    default: ack.status=ipc::Status::invalid; break;
                }
            } catch(const std::exception& e) {
                session.fail(e.what()); running=false; ack.status=ipc::Status::fault;
            }
            publish(); ack.value=snapshot.serial; ack.time_ps=now_ps(); ack.boundary=boundary.boundary;
            ack.extra=analyzer.status().status_seq;
            if(ack.status!=ipc::Status::invalid || ack.diagnostic[0]=='\0' || !session.diagnostic().empty()) {
                std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"%s",session.diagnostic().c_str());
            }
            if(!ipc::push(region.acks,ack)) throw ipc::Error("reserved acknowledgement capacity changed");
            ipc::notify(shared.response.value);
            if(shutdown) return 0;
        }
        pollfd fds[]{{parent.value,POLLIN,0},{shared.notify.value,POLLIN,0}};
        const bool can_run=running && !ipc::full(region.acks);
        int timeout=can_run?0:-1;
        if(timeout<0 && vga_capture!=nullptr) timeout=worker::vga_idle_timeout_ms(*vga_capture,ipc::monotonic_ns());
        int result; do { result=poll(fds,2,timeout); } while(result<0 && errno==EINTR);
        if(result<0) throw ipc::Error("worker poll failed");
        if(fds[0].revents) return 2; // Confirmed control-channel loss, not a heartbeat timeout.
        if(fds[1].revents) { ipc::drain(shared.notify.value); continue; }
        if(vga_capture!=nullptr) vga_capture->poll(ipc::monotonic_ns()); // flush a throttled frame even while paused or backpressured
        if(can_run) {
            if(analyzer.pause_on_trigger_armed()) {
                try { boundary=session.step_edge(); }
                catch(const std::exception& e) { session.fail(e.what()); running=false; }
                if(analyzer.consume_pause_trigger()) {
                    running=false;
                }
                publish();
            } else {
                try { boundary=session.run_until(now_ps()+320000); }
                catch(const std::exception& e) { session.fail(e.what()); running=false; }
                publish();
            }
        }
    }
}
} // namespace vzlab
