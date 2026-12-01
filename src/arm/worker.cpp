#include "arm/worker.hpp"
#include "arm/platform.hpp"
#include "worker/pmod_card_runtime.hpp"
#include "worker/pmod_visual_bridge.hpp"
#include "worker/vga_capture.hpp"
#include "trace/analyzer.hpp"
#include "sim/net.hpp"
#include "ipc/transport.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <poll.h>
#include <unistd.h>
#include <cstdio>

namespace vzlab::arm {
namespace {
constexpr uint16_t kArmStaticLedMask =
    static_cast<uint16_t>((1u << ipc::kBoardLedPower) | (1u << ipc::kBoardLedDone));

uint16_t current_arm_led_fault_mask(const trace::Analyzer& analyzer) noexcept {
    return (analyzer.net_fault_kind(18u) != ipc::FaultKind::none)
        ? static_cast<uint16_t>(analyzer.net_fault_mask(18u) & 0xFFu)
        : static_cast<uint16_t>(0u);
}

Logic apply_arm_gpio_fault(const Platform& platform, const trace::Analyzer& analyzer) noexcept {
    Logic gpio_logic = Logic::known(platform.values.gpio & 255u, 8);
    if (analyzer.net_fault_kind(18) != ipc::FaultKind::none) {
        const uint64_t mask = analyzer.net_fault_mask(18) & 0xFFu;
        switch (analyzer.net_fault_kind(18)) {
        case ipc::FaultKind::stuck_0:
            gpio_logic.bits &= ~mask; gpio_logic.x &= ~mask; gpio_logic.z &= ~mask; break;
        case ipc::FaultKind::stuck_1:
            gpio_logic.bits |= mask; gpio_logic.x &= ~mask; gpio_logic.z &= ~mask; break;
        case ipc::FaultKind::force_x:
            gpio_logic.bits &= ~mask; gpio_logic.z &= ~mask; gpio_logic.x |= mask; break;
        case ipc::FaultKind::open_z:
            gpio_logic.bits &= ~mask; gpio_logic.x &= ~mask; gpio_logic.z |= mask; break;
        case ipc::FaultKind::invert: {
            const uint64_t known = ~(gpio_logic.x | gpio_logic.z) & mask;
            gpio_logic.bits ^= known;
            break;
        }
        default: break;
        }
    }
    return gpio_logic;
}

struct ArmLedPwmObserver final : sc_core::sc_module {
    SC_HAS_PROCESS(ArmLedPwmObserver);
    ArmLedPwmObserver(sc_core::sc_module_name name, const Platform& platform, const trace::Analyzer& analyzer)
        : sc_module(name), platform_(platform), analyzer_(analyzer) {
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
        acc_.reset();
        held_since_ps_ = time_ps;
        held_mask_ = read_gpio_led_mask();
        last_published_mask_ = held_mask_;
        has_last_duty_.fill(false);
    }

    void update_after_fault(uint64_t time_ps, uint16_t faulted_led_mask, uint16_t affected_fault_bits = 0u) noexcept {
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        const uint16_t next_mask = static_cast<uint16_t>((faulted_led_mask & 0xFFu) | kArmStaticLedMask);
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

    std::array<uint16_t, ipc::kBoardLedCount> consume_window(uint64_t time_ps, uint16_t full_active_mask) noexcept {
        if (time_ps > held_since_ps_) {
            acc_.accumulate(time_ps - held_since_ps_, held_mask_);
            held_since_ps_ = time_ps;
        }
        const uint16_t next_gpio_mask = static_cast<uint16_t>((full_active_mask & 0xFFu) | kArmStaticLedMask);
        std::array<uint16_t, ipc::kBoardLedCount> duty{};
        if (acc_.total_ps() == 0u) {
            for (uint32_t ch = 0u; ch < 8u; ++ch) {
                const bool bit_now = (((next_gpio_mask >> ch) & 1u) != 0u);
                const bool bit_prev = (((last_published_mask_ >> ch) & 1u) != 0u);
                if (has_last_duty_[ch] && bit_now == bit_prev) {
                    duty[ch] = last_duty_q16_[ch];
                } else {
                    duty[ch] = bit_now ? 65535u : 0u;
                }
            }
            acc_.reset();
        } else {
            duty = acc_.consume_window_q16(next_gpio_mask);
        }
        // Static power/done and publish-sampled ETH link/activity indicators use the
        // current publish mask directly while preserving accumulated PWM duty on LD0..LD7.
        for (uint32_t ch = ipc::kBoardLedPower; ch < ipc::kBoardLedCount; ++ch) {
            duty[ch] = (((full_active_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
        }
        held_mask_ = next_gpio_mask;
        last_published_mask_ = next_gpio_mask;
        last_duty_q16_ = duty;
        has_last_duty_.fill(true);
        return duty;
    }

private:
    uint16_t read_gpio_led_mask() const noexcept {
        const Logic g = apply_arm_gpio_fault(platform_, analyzer_);
        return static_cast<uint16_t>((g.bits & 0xFFu) | kArmStaticLedMask);
    }

    void on_eval_edge() {
        sample_event_.notify(sc_core::SC_ZERO_TIME);
    }

    void on_sample() {
        const uint64_t t_ps = sc_time_stamp().value();
        const uint16_t cur_mask = read_gpio_led_mask();
        if (cur_mask == held_mask_) {
            return;
        }
        if (t_ps > held_since_ps_) {
            acc_.accumulate(t_ps - held_since_ps_, held_mask_);
            held_since_ps_ = t_ps;
        }
        held_mask_ = cur_mask;
    }

    const Platform& platform_;
    const trace::Analyzer& analyzer_;
    sc_core::sc_event sample_event_{};
    ipc::PwmDutyAccumulator acc_{};
    uint64_t held_since_ps_{0};
    uint16_t held_mask_{kArmStaticLedMask};
    uint16_t last_published_mask_{kArmStaticLedMask};
    std::array<uint16_t, ipc::kBoardLedCount> last_duty_q16_{};
    std::array<bool, ipc::kBoardLedCount> has_last_duty_{};
};

struct Inputs:sc_module {
    Platform& platform;Net& sw;Net& buttons;
    SC_HAS_PROCESS(Inputs);
    Inputs(sc_module_name name,Platform& p,Net& s,Net& b):sc_module(name),platform(p),sw(s),buttons(b){
        SC_METHOD(update);sensitive<<sw.changed_event()<<buttons.changed_event();dont_initialize();
    }
    void update(){platform.switches=sw.binary();platform.buttons=buttons.binary();}
};

struct ArmGpioPmodNotifier final : sc_core::sc_module {
    SC_HAS_PROCESS(ArmGpioPmodNotifier);
    ArmGpioPmodNotifier(sc_core::sc_module_name name, const Platform& platform, worker::PmodVisualBridge& bridge)
        : sc_module(name), bridge_(bridge) {
        SC_METHOD(on_eval_edge);
        sensitive << platform.fclk0
                  << platform.fabric_reset[0]
                  << platform.pins.awvalid
                  << platform.pins.wvalid
                  << platform.pins.bvalid
                  << platform.pins.wready;
        dont_initialize();
    }
private:
    void on_eval_edge() { bridge_.notify_async_source(); }
    worker::PmodVisualBridge& bridge_;
};
void settle(Platform* platform=nullptr){
    for(;;){while(sc_pending_activity_at_current_time())sc_start(SC_ZERO_TIME);
#ifdef VZLAB_SPI_ENABLED
        if(platform && platform->spi && platform->spi->devices.drain_due())continue;
#else
        (void)platform;
#endif
#ifdef VZLAB_I2C_ENABLED
        if(platform && platform->i2c && platform->i2c->devices.drain_due())continue;
#endif
        break;
    }
}
}
int worker_main(int control,int remote,const std::filesystem::path& model,int visual_fd,int vga_fd){
    ipc::Fd parent(control),rp_socket(remote),raw_visual(visual_fd),raw_vga(vga_fd);ipc::Message hello;auto shared=ipc::receive_shared(control,1,hello);auto& region=shared.region();
    const uint32_t visual_gen=ipc::visual_generation_tag(hello.generation);
    ipc::VisualMapping visual_mapping;
    if(raw_visual){
        std::string visual_err;
        if(!ipc::map_board_visual_fd(raw_visual.value,visual_gen,ipc::kBoardVisualRoleWorker,visual_mapping,visual_err)){
            std::cerr<<"vzlab-plsim: ARM board visual map failed (continuing without visual telemetry): "<<visual_err<<'\n';
        }
        raw_visual=ipc::Fd{};
    }
    ipc::VgaMapping vga_mapping;
    if(raw_vga){
        std::string vga_err;
        if(!ipc::map_vga_visual_fd(raw_vga.value,visual_gen,false,vga_mapping,vga_err)){
            std::cerr<<"vzlab-plsim: ARM VGA map failed (continuing without VGA): "<<vga_err<<'\n';
        }
        raw_vga=ipc::Fd{};
    }
    tlm_utils::tlm_quantumkeeper::set_global_quantum(sc_time(1000,SC_NS));
    // Bus capture is opt-in and bounded by the fixture/evidence runner. The
    // production bench keeps it off; UART retention belongs to its supervisor.
    const char* evidence=std::getenv("VZLAB_ARM_BUS_LOG");
    const char* dma_model=std::getenv("VZLAB_DMA_MODEL");
    const char* spi_model=std::getenv("VZLAB_SPI_MODEL");const char* spi_device=std::getenv("VZLAB_SPI_DEVICE");
    const char* i2c_model=std::getenv("VZLAB_I2C_MODEL");const char* i2c_device=std::getenv("VZLAB_I2C_DEVICE");
    const char* gem_enable_env=std::getenv("VZLAB_GEM_ENABLE");
    const char* gem_mode_env=std::getenv("VZLAB_GEM_MODE");
    const char* gem_echo_env=std::getenv("VZLAB_GEM_ECHO");
    const bool gem_enabled=gem_enable_env && std::string(gem_enable_env)=="1";
    const std::string gem_mode=(gem_mode_env && *gem_mode_env)?gem_mode_env:"auto";
    const bool gem_echo=gem_echo_env && std::string(gem_echo_env)=="1";
    Capture capture(false);
    trace::Analyzer analyzer;
    analyzer.bind_region(&region, &ipc::append_analyzer_event, &ipc::publish_analyzer_status);
    capture.attach_analyzer(&analyzer);
    Platform platform("arm_pl",remote,model,evidence?evidence:"",1,1,dma_model?dma_model:"",spi_model?spi_model:"",spi_device?spi_device:"",i2c_model?i2c_model:"",i2c_device?i2c_device:"",&capture,gem_enabled,gem_mode,gem_echo);
    std::unique_ptr<worker::VgaCapture> vga;
    if(auto* vga_region=vga_mapping.rw()){
        if(platform.has_vga()){
            vga=std::make_unique<worker::VgaCapture>(*vga_region,worker::VgaCaptureConfig::from_env());
            ipc::set_vga_source_state(*vga_region,ipc::VgaSource::Live);
        }else{
            ipc::set_vga_source_state(*vga_region,ipc::VgaSource::NoVgaPorts);
        }
    }
    struct VgaCaptureGuard {
        Platform& platform;
        ~VgaCaptureGuard(){platform.set_vga_capture(nullptr);}
    } vga_capture_guard{platform};
    platform.set_vga_capture(vga.get());
    ActivityGuard guard(4096);
    Net switches("arm_switches",16,8,Pull::none,guard,capture),buttons("arm_buttons",17,5,Pull::none,guard,capture);
    const auto sw=switches.bind(1,DriveMode::push_pull,Logic::known(0,8));
    const auto btn=buttons.bind(1,DriveMode::push_pull,Logic::known(0,5));Inputs adapter("external_input_admission",platform,switches,buttons);
    worker::PmodSourceWiring pmod_wiring{};
    pmod_wiring.leds_override = [&platform, &analyzer]() -> Logic {
        return apply_arm_gpio_fault(platform, analyzer);
    };
    pmod_wiring.buttons_net = &buttons;
#ifdef VZLAB_SPI_ENABLED
    if(platform.spi){
        pmod_wiring.spi_cs_n = &platform.spi->cs;
        pmod_wiring.spi_mosi = &platform.spi->mosi;
        pmod_wiring.spi_miso = &platform.spi->miso;
        pmod_wiring.spi_sclk = &platform.spi->sclk;
    }
#endif
#ifdef VZLAB_I2C_ENABLED
    if(platform.i2c){
        pmod_wiring.i2c_scl = &platform.i2c->scl;
        pmod_wiring.i2c_sda = &platform.i2c->sda;
    }
#endif
    sim::PmodMux pmod_mux(guard, capture, worker::pmod_pulls_for_wiring(pmod_wiring));
    worker::PmodVisualBridge pmod_bridge("arm_pmod_bridge", pmod_mux, pmod_wiring);
    ArmGpioPmodNotifier pmod_gpio_notifier("arm_gpio_pmod_notifier", platform, pmod_bridge);
    std::unique_ptr<ArmLedPwmObserver> led_pwm_observer;
    if(visual_mapping.region!=nullptr){
        led_pwm_observer=std::make_unique<ArmLedPwmObserver>("arm_led_pwm_observer",platform,analyzer);
    }
    platform.register_input_nets(&switches, &buttons);
    platform.endpoint_reset=true;sc_start(1,SC_PS);
#ifdef VZLAB_SPI_ENABLED
    if(platform.spi){settle(&platform);platform.spi->cold_start();settle(&platform);}
#endif
#ifdef VZLAB_I2C_ENABLED
    if(platform.i2c){settle(&platform);platform.i2c->cold_start();settle(&platform);}
#endif
    platform.endpoint_reset=false;sc_start(320,SC_NS);pmod_bridge.sync_now();settle(&platform);
    pmod_bridge.reset_activity();
    pmod_mux.seed_analyzer(analyzer);
    if(led_pwm_observer){led_pwm_observer->sync_to(sc_time_stamp().value());}
    bool running=false;ipc::Snapshot snapshot;snapshot.generation=hello.generation;snapshot.worker_pid=getpid();snapshot.mode=dma_model && *dma_model?2:1;
    const char* cpus=std::getenv("VZLAB_ARM_CPUS");
    if(cpus && std::string(cpus)!="1" && std::string(cpus)!="2")throw ipc::Error("invalid configured ARM CPU count");
    if(cpus && std::string(cpus)=="2"){if(snapshot.mode!=2)throw ipc::Error("SMP requires managed DMA profile");snapshot.mode=3;}
    uint64_t serial=0,boundary=0;const auto start=ipc::monotonic_ns();
    ipc::OledVisualFrame disp1_oled{};
    ipc::PmodPinActivityTracker pmod_activity_tracker{};
    worker::PmodCardRuntime pmod_cards{};
    pmod_bridge.set_pin_change_observer([&](uint64_t t_ps, uint32_t changed_mask) {
        pmod_cards.on_pmod_pins_changed(pmod_mux, t_ps, changed_mask);
    });
    struct PmodObserverGuard {
        worker::PmodVisualBridge& bridge;
        ~PmodObserverGuard() { bridge.set_pin_change_observer({}); }
    } pmod_observer_guard{pmod_bridge};
    uint64_t last_visual_time_ps=sc_time_stamp().value();
    uint64_t phy_tx_frames=0u,phy_rx_frames=0u;
    uint8_t phy_activity_q8=0u;
#ifdef VZLAB_GEM_ENABLED
    uint64_t last_tap_tx_frames=0u,last_tap_rx_frames=0u;
    ipc::GemNonTapTxCounter gem0_tx_counter{};
    uint32_t last_gem0_rxsr=0u;
    uint64_t pending_gem_rx_frames=0u;
    bool pending_gem_activity=false;
#endif
    auto publish=[&](bool force_visual=false){
        if(vga)vga->poll(ipc::monotonic_ns());
        guard.check_owner();pmod_bridge.sync_now();settle(&platform);capture.commit();snapshot.serial=++serial;snapshot.boundary=++boundary;snapshot.time_ps=sc_time_stamp().value();
        snapshot.delta=sc_delta_count_at_current_time();snapshot.state=running?ipc::running:ipc::paused;
        snapshot.cycles=snapshot.time_ps/10000;snapshot.wall_ns=ipc::monotonic_ns()-start;
        auto signal=[&](unsigned n,uint64_t value,unsigned width){snapshot.signals[n]={value,0,0,width,0};};
        signal(0,platform.fclk0.read(),1);signal(1,platform.fabric_reset[0].read(),1);
        signal(7,platform.values.ticks,32);signal(13,platform.values.count,32);
        Logic irq_logic = Logic::known(platform.values.irq ? 1 : 0, 1);
        if (analyzer.net_fault_kind(12) != ipc::FaultKind::none) {
            const uint64_t mask = analyzer.net_fault_mask(12) & 1u;
            switch (analyzer.net_fault_kind(12)) {
            case ipc::FaultKind::stuck_0:
                irq_logic.bits &= ~mask; irq_logic.x &= ~mask; irq_logic.z &= ~mask; break;
            case ipc::FaultKind::stuck_1:
                irq_logic.bits |= mask; irq_logic.x &= ~mask; irq_logic.z &= ~mask; break;
            case ipc::FaultKind::force_x:
                irq_logic.bits &= ~mask; irq_logic.z &= ~mask; irq_logic.x |= mask; break;
            case ipc::FaultKind::open_z:
                irq_logic.bits &= ~mask; irq_logic.x &= ~mask; irq_logic.z |= mask; break;
            case ipc::FaultKind::invert: {
                uint64_t known = ~(irq_logic.x | irq_logic.z) & mask;
                irq_logic.bits ^= known;
                break;
            }
            default: break;
            }
        }
        snapshot.signals[12] = {irq_logic.bits, irq_logic.x, irq_logic.z, 1, 0};
        const auto sw_val = switches.read();
        snapshot.signals[16] = {sw_val.bits, sw_val.x, sw_val.z, 8, 0};
        const auto btn_val = buttons.read();
        snapshot.signals[17] = {btn_val.bits, btn_val.x, btn_val.z, 5, 0};
        const Logic gpio_logic = apply_arm_gpio_fault(platform, analyzer);
        snapshot.signals[18] = {gpio_logic.bits, gpio_logic.x, gpio_logic.z, 8, 0};
        #ifdef VZLAB_DMA_ENABLED
        if(platform.dma){signal(19,platform.dma->values.status|(platform.dma->active()?16:0)|(platform.dma->irq.read()?32:0),32);
            signal(20,platform.dma->values.bytes,32);}
#endif
#ifdef VZLAB_SPI_ENABLED
        if(platform.spi){signal(14,platform.spi->values.status,32);signal(15,platform.spi->values.count,32);}
#endif
#ifdef VZLAB_I2C_ENABLED
        if(platform.i2c){signal(8,platform.i2c->values.status,32);signal(9,platform.i2c->values.count,32);
            const auto c=platform.i2c->scl.read(),d=platform.i2c->sda.read();
            snapshot.signals[10]={c.bits,c.x,c.z,1,0};snapshot.signals[11]={d.bits,d.x,d.z,1,0};}
#endif
        // Unconnected PL-only signals retain width=0: not fabricated zeros.
        std::snprintf(snapshot.diagnostic,sizeof(snapshot.diagnostic),"ARM/PL: fixed FCLK0 100 MHz; reset_seen=%d release_seen=%d; cold restart loses firmware/RAM",platform.reset_observed,platform.release_observed);
        if(visual_mapping.region!=nullptr){
            const uint64_t dt_ps=(snapshot.time_ps>last_visual_time_ps)?(snapshot.time_ps-last_visual_time_ps):0u;
            if(dt_ps>0u){
                last_visual_time_ps=snapshot.time_ps;
            }
            bool phy_link=false;
            bool phy_act_now=false;
#ifdef VZLAB_GEM_ENABLED
            if(platform.gem0){
                phy_link=platform.gem0->phy().link_up();
                bool saw_tx=false;
                bool saw_rx=false;
                if(const auto* tb=platform.gem0->tap_bridge()){
                    const uint64_t cur_tx=tb->tx_frames();
                    const uint64_t cur_rx=tb->rx_frames();
                    if(cur_tx>last_tap_tx_frames){
                        phy_tx_frames+=(cur_tx-last_tap_tx_frames);
                        last_tap_tx_frames=cur_tx;
                        saw_tx=true;
                    }
                    if(cur_rx>last_tap_rx_frames){
                        phy_rx_frames+=(cur_rx-last_tap_rx_frames);
                        last_tap_rx_frames=cur_rx;
                        saw_rx=true;
                    }
                } else {
                    const uint32_t txsr=platform.gem0->read_reg(gem::reg::TXSR);
                    const uint32_t rxsr=platform.gem0->read_reg(gem::reg::RXSR);
                    const bool comp_now=(txsr & gem::txsr::COMP)!=0u;
                    const bool tgo_now=(txsr & gem::txsr::TGO)!=0u;
                    const bool prev_comp=gem0_tx_counter.prev_comp;
                    if(gem0_tx_counter.sample(tgo_now,comp_now)){
                        ++phy_tx_frames;
                        saw_tx=true;
                    } else if(tgo_now || (comp_now && !prev_comp)){
                        saw_tx=true;
                    }
                    if((rxsr & gem::rxsr::REC)!=0u && (last_gem0_rxsr & gem::rxsr::REC)==0u){
                        ++phy_rx_frames;
                        saw_rx=true;
                    }
                    last_gem0_rxsr=rxsr;
                    if(pending_gem_rx_frames>0u){
                        phy_rx_frames+=pending_gem_rx_frames;
                        saw_rx=true;
                    }
                }
                if(pending_gem_rx_frames>0u){
                    saw_rx=true;
                }
                if(saw_tx || saw_rx || pending_gem_activity || platform.gem0->has_pending_work()){
                    phy_act_now=true;
                }
            }
            pending_gem_rx_frames=0u;
            pending_gem_activity=false;
#endif
            if(phy_act_now){
                phy_activity_q8=255u;
            } else if(dt_ps>0u && phy_activity_q8>0u){
                phy_activity_q8=static_cast<uint8_t>((static_cast<unsigned>(phy_activity_q8)*3u)/4u);
            }

            uint16_t active_mask=static_cast<uint16_t>(snapshot.signals[18].bits & 0xFFu);
            active_mask|=kArmStaticLedMask;
            if(phy_link){
                active_mask|=static_cast<uint16_t>(1u<<ipc::kBoardLedEthLink);
            }
            if(phy_act_now || phy_activity_q8>=64u){
                active_mask|=static_cast<uint16_t>(1u<<ipc::kBoardLedEthAct);
            }
            const auto duty_q16=led_pwm_observer
                ? led_pwm_observer->consume_window(snapshot.time_ps,active_mask)
                : std::array<uint16_t,ipc::kBoardLedCount>{};

            const uint8_t link_u8=phy_link?1u:0u;
            const uint8_t speed_u8=phy_link?2u:0u;
            const uint8_t duplex_u8=phy_link?1u:0u;

            ipc::Disp1StatusInput oled_in{};
            oled_in.mode=snapshot.mode;
            oled_in.state=snapshot.state;
            oled_in.cycles=snapshot.cycles;
            oled_in.switches=static_cast<uint8_t>(snapshot.signals[16].bits & 0xFFu);
            oled_in.leds=static_cast<uint8_t>(snapshot.signals[18].bits & 0xFFu);
            oled_in.buttons=static_cast<uint8_t>(snapshot.signals[17].bits & 0x1Fu);
            oled_in.phy_link_up=link_u8;
            oled_in.phy_speed_code=speed_u8;
            for(uint32_t i=0u;i<8u;++i){
                oled_in.led_duty_q16[i]=duty_q16[i];
            }
            ipc::render_worker_disp1_oled(disp1_oled,oled_in);

            ipc::BoardVisualState vst{};
            vst.sim_time_ps=snapshot.time_ps;
            vst.sim_cycles=snapshot.cycles;
            vst.generation=visual_gen;
            vst.mode=snapshot.mode;
            vst.flags=ipc::kVisualFlagValid|ipc::kVisualFlagPwmActive|ipc::kVisualFlagPhyValid|ipc::kVisualFlagOled0Valid|ipc::kVisualFlagPmodValid;
            vst.led_x_mask=static_cast<uint16_t>(snapshot.signals[18].x & 0xFFu);
            vst.led_z_mask=static_cast<uint16_t>(snapshot.signals[18].z & 0xFFu);
            vst.led_fault_mask=(analyzer.net_fault_kind(18u)!=ipc::FaultKind::none)
                ? static_cast<uint16_t>(analyzer.net_fault_mask(18u) & 0xFFu)
                : static_cast<uint16_t>(0u);
            vst.led_duty_q16=duty_q16;
            vst.phy_link_up=link_u8;
            vst.phy_speed_code=speed_u8;
            vst.phy_full_duplex=duplex_u8;
            vst.phy_activity_q8=phy_activity_q8;
            vst.phy_tx_frames=phy_tx_frames;
            vst.phy_rx_frames=phy_rx_frames;
            vst.oled[0]=disp1_oled;
            vst.pmod_pins=pmod_bridge.sample_visual();
            pmod_activity_tracker.update(vst.pmod_pins,dt_ps>0u,pmod_bridge.consume_toggled_mask());
            pmod_cards.step(pmod_mux,snapshot.time_ps);
            pmod_cards.populate_visual(vst);
            ipc::publish_board_visual(*visual_mapping.region,vst,force_visual);
        }
        ipc::publish(region,snapshot);ipc::notify(shared.response.value);
    };publish(true);
    for(;;){
        ipc::Message command;
        while(!ipc::full(region.acks) && ipc::pop(region.commands,command)){
            ipc::Message ack=command;ack.kind=ipc::Kind::completed;ack.status=ipc::ok;bool shutdown=false;
            std::memset(ack.diagnostic, 0, sizeof(ack.diagnostic));
            if(command.generation!=hello.generation)ack.status=ipc::stale;
            else if(command.kind!=ipc::Kind::request || command.layout_version!=ipc::version || command.magic_value!=ipc::magic)ack.status=ipc::invalid;
            else if(command.op==ipc::kOpPmodAclSet) {
                ipc::PmodAclCommand cmd{};
                if(!ipc::unpack_pmod_acl_set(command, cmd)) {
                    ack.status=ipc::invalid;
                    std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"invalid PmodAclCommand payload");
                } else {
                    std::string pmod_err;
                    if(!pmod_cards.apply_command(cmd, pmod_err)) {
                        ack.status=ipc::invalid;
                        std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"%s",pmod_err.c_str());
                    } else {
                        pmod_cards.step(pmod_mux, sc_time_stamp().value());
                    }
                }
            }
            else if(command.op==ipc::kOpPmodSsdSet) {
                ipc::PmodSsdCommand cmd{};
                if(!ipc::unpack_pmod_ssd_set(command, cmd)) {
                    ack.status=ipc::invalid;
                    std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"invalid PmodSsdCommand payload");
                } else {
                    std::string pmod_err;
                    if(!pmod_cards.apply_ssd_command(cmd, pmod_err)) {
                        ack.status=ipc::invalid;
                        std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"%s",pmod_err.c_str());
                    } else {
                        pmod_cards.step(pmod_mux, sc_time_stamp().value());
                    }
                }
            }
            else switch(command.op){
                case ipc::Op::status:break;
                case ipc::Op::pause:running=false;break; // supervisor has confirmed QEMU stop first
                case ipc::Op::resume:running=true;break;
                case ipc::Op::shutdown:running=false;shutdown=true;break;
                case ipc::Op::inputs:
                    if(command.value>255 || command.extra>31){ack.status=ipc::invalid;break;}
                    // Settle already scheduled clock activity at the assigned
                    // future time BEFORE admitting this external input batch.
                    {const auto target=sc_time_stamp()+sc_time(1,SC_PS);
                    do{sc_start(target-sc_time_stamp());settle(&platform);}while(sc_time_stamp()<target);
                    switches.drive(sw,1,Logic::known(command.value,8));buttons.drive(btn,1,Logic::known(command.extra,5));settle(&platform);}
                    break;
                case ipc::Op::analyzer_configure: {
                    const auto cfg=ipc::unpack_analyzer_configure(command);
                    if(cfg.pause_on_trigger!=0){
                        ack.status=ipc::Status::invalid;
                        std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"pause_on_trigger is not supported in ARM asynchronous mode");
                        break;
                    }
                    pmod_mux.seed_analyzer(analyzer);
                    analyzer.configure(cfg);
                    break;
                }
                case ipc::Op::analyzer_control: {
                    const auto [subop,ch_mask]=ipc::unpack_analyzer_control(command);
                    pmod_mux.seed_analyzer(analyzer);
                    if(subop==ipc::AnalyzerSubop::clear){
                        analyzer.control(subop,ch_mask);
                        ipc::clear_analyzer_events(region);
                    } else {
                        analyzer.control(subop,ch_mask);
                    }
                    break;
                }
                case ipc::Op::fault_inject: {
                    const auto cfg=ipc::unpack_fault_inject(command);
                    const uint16_t prev_led_fault_mask=current_arm_led_fault_mask(analyzer);
                    if(worker::is_pmod_canonical_net(cfg.net_id)){
                        if(!pmod_mux.inject_fault(cfg.net_id,cfg.kind,cfg.bit_mask,&analyzer)){
                            ack.status=ipc::invalid;
                            break;
                        }
                    } else {
                        if(!platform.inject_fault(cfg.net_id,cfg.kind,cfg.bit_mask)){
                            ack.status=ipc::invalid;
                            break;
                        }
                        analyzer.set_fault_state(cfg.net_id,cfg.kind,cfg.bit_mask);
                    }
                    const uint16_t new_led_fault_mask=current_arm_led_fault_mask(analyzer);
                    const uint16_t affected_fault_bits=static_cast<uint16_t>(
                        ((prev_led_fault_mask ^ new_led_fault_mask) |
                         (cfg.net_id==18u ? new_led_fault_mask : 0u)) & 0xFFu);
                    pmod_bridge.sync_now();
                    settle(&platform);
                    if(led_pwm_observer){
                        const Logic faulted_gpio=apply_arm_gpio_fault(platform,analyzer);
                        led_pwm_observer->update_after_fault(
                            sc_time_stamp().value(),
                            static_cast<uint16_t>(faulted_gpio.bits & 0xFFu),
                            affected_fault_bits);
                    }
                    break;
                }
                case ipc::Op::fault_clear: {
                    const auto net_id=ipc::unpack_fault_clear(command);
                    const uint16_t prev_led_fault_mask=current_arm_led_fault_mask(analyzer);
                    if(net_id==0xFFFFFFFFu){
                        (void)platform.clear_fault(0xFFFFFFFFu);
                        (void)pmod_mux.clear_fault(0xFFFFFFFFu,nullptr);
                        analyzer.clear_fault_state(0xFFFFFFFFu);
                    } else if(worker::is_pmod_canonical_net(net_id)){
                        if(!pmod_mux.clear_fault(net_id,&analyzer)){
                            ack.status=ipc::invalid;
                            break;
                        }
                    } else {
                        if(!platform.clear_fault(net_id)){
                            ack.status=ipc::invalid;
                            break;
                        }
                        analyzer.clear_fault_state(net_id);
                    }
                    const uint16_t new_led_fault_mask=current_arm_led_fault_mask(analyzer);
                    const uint16_t affected_fault_bits=static_cast<uint16_t>(
                        (prev_led_fault_mask ^ new_led_fault_mask) & 0xFFu);
                    pmod_bridge.sync_now();
                    settle(&platform);
                    if(led_pwm_observer){
                        const Logic faulted_gpio=apply_arm_gpio_fault(platform,analyzer);
                        led_pwm_observer->update_after_fault(
                            sc_time_stamp().value(),
                            static_cast<uint16_t>(faulted_gpio.bits & 0xFFu),
                            affected_fault_bits);
                    }
                    break;
                }
                default:ack.status=ipc::invalid;std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"ARM/PL supports pause/resume and cold restart; PL-only step/advance/SDA controls are unavailable");break;
            }
            publish();ack.value=snapshot.serial;ack.time_ps=snapshot.time_ps;ack.boundary=snapshot.boundary;
            ack.extra=analyzer.status().status_seq;
            if(!ipc::push(region.acks,ack))throw ipc::Error("ARM reserved acknowledgement capacity changed");
            ipc::notify(shared.response.value);
            if(shutdown)return 0;
        }
        const bool can_run=running && !ipc::full(region.acks);
        int gem0_fd=-1,gem1_fd=-1,echo_fd=-1;
        bool gem_pending=false;
#ifdef VZLAB_GEM_ENABLED
        if(can_run){
            if(platform.gem0 && platform.gem0->rx_enabled())gem0_fd=platform.gem0->host_fd();
            if(platform.gem1 && platform.gem1->rx_enabled())gem1_fd=platform.gem1->host_fd();
            if(platform.gem_echo)echo_fd=platform.gem_echo->peer_fd();
            gem_pending=(platform.gem0 && platform.gem0->has_pending_work()) ||
                (platform.gem1 && platform.gem1->has_pending_work());
        }
#endif
        pollfd fds[]{{parent.value,POLLIN,0},{shared.notify.value,POLLIN,0},
            {can_run && platform.rp.waiting?remote:-1,platform.rp.poll_events(),0},
            {gem0_fd,POLLIN,0},{gem1_fd,POLLIN,0},{echo_fd,POLLIN,0}};
        int idle_timeout=can_run && (!platform.rp.waiting || gem_pending)?0:-1;
        if(idle_timeout<0 && vga) idle_timeout=worker::vga_idle_timeout_ms(*vga,ipc::monotonic_ns());
        int rc;do{rc=poll(fds,6,idle_timeout);}while(rc<0 && errno==EINTR);
        if(rc<0)throw ipc::Error("ARM owner poll failed");
        if(fds[0].revents)return 2;
        if(fds[1].revents){ipc::drain(shared.notify.value);continue;}
        if(vga)vga->poll(ipc::monotonic_ns()); // flush a throttled frame even while paused or waiting
        if(can_run){
            [[maybe_unused]] bool gem_activity=false;
#ifdef VZLAB_GEM_ENABLED
            if(fds[5].revents && platform.gem_echo && platform.gem_echo->poll()>0){
                gem_activity=true;
                pending_gem_activity=true;
                if(platform.gem0 && platform.gem0->rx_enabled()) pending_gem_rx_frames+=platform.gem0->poll_host_rx();
            }
            if(fds[3].revents && platform.gem0){
                const auto rx_n=platform.gem0->poll_host_rx();
                if(rx_n>0){gem_activity=true;pending_gem_activity=true;pending_gem_rx_frames+=rx_n;}
            }
            if(fds[4].revents && platform.gem1 && platform.gem1->poll_host_rx()>0)gem_activity=true;
#endif
            if(platform.rp.waiting){
                if(!fds[2].revents && !gem_activity && !gem_pending)continue;
                if(fds[2].revents)platform.rp.ready.notify(SC_ZERO_TIME);
            }
            sc_start(320,SC_NS);
#ifdef VZLAB_GEM_ENABLED
            if(platform.gem_echo && platform.gem_echo->poll()>0) pending_gem_activity=true;
            if(platform.gem0 && platform.gem0->rx_enabled()){
                const auto rx_n=platform.gem0->poll_host_rx();
                if(rx_n>0){pending_gem_activity=true;pending_gem_rx_frames+=rx_n;}
            }
            if(platform.gem1 && platform.gem1->rx_enabled())(void)platform.gem1->poll_host_rx();
#endif
            publish();
        }
    }
}
}
