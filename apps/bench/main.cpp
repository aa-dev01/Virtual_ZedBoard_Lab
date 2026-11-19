#include "bench/controls.hpp"
#include "bench/launch_report.hpp"
#include "bench/pmod_widgets.hpp"
#include "bench/waveform.hpp"
#include "bench/workspace.hpp"
#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <unistd.h>

namespace {
using namespace vzlab;
using namespace vzlab::ipc;
using vzlab::ipc::Error;
class Bench {
public:
    Bench(std::filesystem::path socket,std::filesystem::path smoke,bool arm_smoke=false,bool linux_smoke=false,bool dma_smoke=false):socket_(std::move(socket)),smoke_(std::move(smoke)),arm_smoke_(arm_smoke),linux_smoke_(linux_smoke),dma_smoke_(dma_smoke) {
        if(!smoke_.empty()) { std::filesystem::create_directories(smoke_); observations_.open(smoke_/"observations.log"); }
        oled_.load_demo_pattern();
    }
    void tick() {
        const auto now=monotonic_ns();
        max_gap_=std::max(max_gap_,now-last_frame_); last_frame_=now; ++frames_;
        if(!client_ && !connecting_.valid() && now>=retry_) {
            const auto path=socket_; connecting_=std::async(std::launch::async,[path]{return std::make_unique<control::Client>(path);});
        }
        if(connecting_.valid() && connecting_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try { client_=connecting_.get(); controls_.reset(); has_snapshot_=false; keyboard_=mouse_=0; message_="Connected; waiting for a settled worker snapshot"; }
            catch(const std::exception& e) { message_=e.what(); retry_=now+500000000; }
        }
        if(client_) try {
            Snapshot next;
            if(client_->snapshot(next)) {
                if(has_snapshot_ && next.wall_ns>snapshot_.wall_ns && next.cycles>=snapshot_.cycles)
                    throughput_=double(next.cycles-snapshot_.cycles)*1e9/double(next.wall_ns-snapshot_.wall_ns);
                snapshot_=next; has_snapshot_=true;
                if(controls_.queue.empty()) { controls_.switches=next.signals[16].bits; controls_.buttons=next.signals[17].bits; }
                if(!workspace_preload_path.empty() && !workspace_preloaded_) {
                    workspace_preloaded_ = true;
                    bench::WorkspaceConfig cfg{};
                    std::string err;
                    if(bench::load_workspace_file(workspace_preload_path, cfg, err)) {
                        controls_.inputs(cfg.switches, cfg.buttons);
                        controls_.command(pack_fault_clear(0xFFFFFFFFu));
                        for(const auto& f : cfg.faults) {
                            controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}));
                        }
                        if(cfg.trigger.kind != TriggerKind::none) {
                            Message msg{};
                            pack_analyzer_configure(msg, cfg.trigger);
                            controls_.command(msg);
                        }
                        if(cfg.analyzer_freerun) {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, cfg.channel_mask));
                        } else if(cfg.analyzer_armed) {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::arm, cfg.channel_mask));
                        } else {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::disarm, cfg.channel_mask));
                        }
                        view_start_ps_ = cfg.view_start_ps;
                        view_end_ps_ = cfg.view_end_ps;
                        pyramid_lod_ = static_cast<int>(cfg.pyramid_lod);
                        protocol_decoder_ = static_cast<int>(cfg.active_decoder);
                        workspace_cfg_ = cfg;
                        workspace_status_ = "Preloaded workspace from " + workspace_preload_path;
                    } else {
                        workspace_status_ = "Failed to preload workspace: " + err;
                    }
                }
            }
            for(const auto& reply:client_->receive()) {
                if(reply.kind==Kind::session_lost) throw Error("worker session lost; pending commands will not be replayed");
                if(controls_.queue.empty() || reply.request_id!=controls_.queue.front().message.request_id) continue;
                auto& action=controls_.queue.front();
                if(reply.kind==Kind::completed) {
                    if(reply.status==again) { action.sent=false; action.message.request_id=0; retry_send_=now+10000000; message_="Worker queue full: pending command retained"; }
                    else if(reply.status) { ++controls_.rejected; message_="Command rejected: "+std::to_string(reply.status)+" "+reply.diagnostic; controls_.queue.pop_front(); }
                    else { action.complete=true; action.boundary=reply.boundary; action.snapshot_serial=reply.value; message_="Confirmed command "+std::to_string(reply.command_id)+" at "+std::to_string(reply.time_ps)+" ps"; }
                }
            }
            if(!controls_.queue.empty()) {
                auto& action=controls_.queue.front();
                if(action.complete && has_snapshot_ && snapshot_.boundary>=action.boundary && snapshot_.serial>=action.snapshot_serial) controls_.queue.pop_front();
                else if(!action.sent && now>=retry_send_) {
                    if(!action.message.request_id) action.message.request_id=next_id_++;
                    action.sent=client_->send(action.message);
                    if(!action.sent) retry_send_=now+10000000;
                }
            }
            if(client_ && has_snapshot_) {
                analyzer_status_ = latest_analyzer_status(client_->region());
                read_analyzer_events(client_->region(), analyzer_events_, 2048);
            }
        } catch(const std::exception& e) {
            controls_.lost+=controls_.queue.size(); controls_.reset(); keyboard_=mouse_=0;
            message_=std::string(e.what())+"; old pending actions discarded with session-loss outcome";
            client_.reset(); retry_=now+100000000;
        }
    }
    void event(const SDL_Event& event) {
        if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST) { keyboard_=mouse_=0; controls_.release(); }
        if(event.type!=SDL_EVENT_KEY_DOWN && event.type!=SDL_EVENT_KEY_UP) return;
        if(event.key.repeat || ImGui::GetIO().WantTextInput) return;
        const auto key=event.key.key; const bool down=event.type==SDL_EVENT_KEY_DOWN;
        if(key>=SDLK_1 && key<=SDLK_8 && down && live()) controls_.toggle(key-SDLK_1);
        const SDL_Keycode keys[]{SDLK_Q,SDLK_W,SDLK_E,SDLK_R,SDLK_T};
        for(unsigned n=0;n<5;++n) if(key==keys[n] && (live() || !down)) button(n,down,true);
        if(!down) return;
        if(live()) {
            if(key==SDLK_F5) controls_.command(Op::resume);
            if(key==SDLK_F6 && !snapshot_.mode) controls_.command(Op::advance,6);
            if(key==SDLK_F7 && !snapshot_.mode) controls_.command(Op::step);
            if(key==SDLK_F8) controls_.command(Op::pause);
        }
        if(client_ && key==SDLK_F9) controls_.command(Op::restart);
        if(client_ && key==SDLK_F10) controls_.command(Op::shutdown);
    }
    unsigned expected_dma_mode=2;
    std::string launch_label; bool visibility_confirmed{};
    std::string workspace_preload_path;
    void draw() {
        const bool arm=snapshot_.mode!=0;
        const std::string diagnostic=snapshot_.diagnostic;
        const bool linux_guest=arm&&(diagnostic.find("LINUX-UIO")!=std::string::npos||diagnostic.find("Linux/PL")!=std::string::npos);
        auto& io=ImGui::GetIO(); ImGui::SetNextWindowPos({0,0}); ImGui::SetNextWindowSize(io.DisplaySize);
        oled_.step_phosphor(io.DeltaTime > 0.0f ? io.DeltaTime : (1.0f / 60.0f));
        ImGui::Begin("Engineering bench",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        if(!launch_label.empty()) {
            ImGui::Text("Lab profile / session: %s",launch_label.c_str());
            if(visibility_confirmed)ImGui::TextUnformatted("Window visibility: operator confirmed");
            else {ImGui::TextUnformatted("Window visibility unconfirmed (rendering alone is not visibility)");
                if(ImGui::Button("Window visible / F2"))visibility_confirmed=true;}
        }
        ImGui::TextUnformatted("VIRTUAL ZEDBOARD LAB"); ImGui::SameLine();
        ImGui::TextDisabled("%s",snapshot_.mode==3?"  /  ARM + PL  /  dual-core Linux DMA":snapshot_.mode==2?"  /  ARM + PL  /  single-core Linux DMA":linux_guest?"  /  ARM + PL  /  single-core Linux UIO":arm?"  /  ARM + PL":"  /  Native engineering bench  /  PL-only");
        ImGui::Separator();
        const char* state=!client_?"DISCONNECTED":!has_snapshot_?"CONNECTING":snapshot_.state==State::faulted?"FAULTED":snapshot_.state==State::exited?"WORKER EXITED":!snapshot_.boundary?"CONNECTING":snapshot_.state==State::running?"RUNNING":"PAUSED";
        ImGui::TextColored(live()?ImVec4(.3f,.85f,.65f,1):ImVec4(1,.65f,.3f,1),"%s",state);
        ImGui::SameLine(); ImGui::Text("  %llu ps   |   boundary %llu   |   session %016llx",
            static_cast<unsigned long long>(snapshot_.time_ps),static_cast<unsigned long long>(snapshot_.boundary),
            static_cast<unsigned long long>(client_?client_->generation():snapshot_.generation));
        ImGui::BeginDisabled(!live());
        control_button("Resume / F5",Op::resume); ImGui::SameLine(); control_button("Pause / F8",Op::pause);
        ImGui::SameLine(); ImGui::BeginDisabled(arm); control_button("Edge step / F7",Op::step); ImGui::SameLine(); control_button("Advance 6 cycles / F6",Op::advance,6); ImGui::EndDisabled();
        ImGui::EndDisabled(); ImGui::SameLine(); ImGui::BeginDisabled(!client_);
        control_button("Cold restart / F9",Op::restart); ImGui::SameLine(); control_button("Shutdown / F10",Op::shutdown); ImGui::EndDisabled();
        ImGui::Spacing();
        const float board_width=std::max(630.f,ImGui::GetContentRegionAvail().x-315.f);
        ImGui::BeginChild("Board",{board_width,0},ImGuiChildFlags_Borders);
        ImGui::SeparatorText("PL LEDs  /  confirmed worker outputs");
        for(int n=7;n>=0;--n) {
            if(n!=7) ImGui::SameLine();
            const auto pos=ImGui::GetCursorScreenPos(); const auto& signal=snapshot_.signals[18];
            const auto color=bit_color(signal,n);
            ImGui::InvisibleButton(("led"+std::to_string(n)).c_str(),{69,62});
            auto* draw=ImGui::GetWindowDrawList(); draw->AddCircleFilled({pos.x+28,pos.y+20},13,color);
            draw->AddCircle({pos.x+28,pos.y+20},15,IM_COL32(110,130,140,255),32,1);
            draw->AddText({pos.x+12,pos.y+43},IM_COL32(190,205,210,255),("LD"+std::to_string(n)).c_str());
        }
        ImGui::TextDisabled("%s",snapshot_.mode==3?"  /  ARM + PL  /  dual-core Linux DMA":snapshot_.mode==2?"  /  ARM + PL  /  single-core Linux DMA":linux_guest?"LEDs = GPIO written by Linux PID1 through UIO and the real RTL.":arm?"LEDs = real AXI peripheral GPIO[7:0], written by ARM firmware.":"LEDs = switches XOR debounced count; BTN1 selects the free counter.");
        ImGui::Spacing(); ImGui::SeparatorText("Eight slide switches  /  keys 1-8");
        ImGui::BeginDisabled(!live());
        for(int n=7;n>=0;--n) {
            if(n!=7) ImGui::SameLine();
            bool value=(controls_.switches>>n)&1;
            if(ImGui::Checkbox(("SW"+std::to_string(n)).c_str(),&value)) controls_.toggle(n);
            hit("SW"+std::to_string(n));
        }
        ImGui::EndDisabled();
        ImGui::Text("Confirmed: %s    Requested: 0x%02X",bench::value(snapshot_.signals[16]).c_str(),controls_.switches);
        ImGui::Spacing(); ImGui::SeparatorText("Five PL pushbuttons  /  hold Q W E R T");
        const char* labels[]{"BTN0 / Q\nCount","BTN1 / W\nLED source","BTN2 / E\nDisplay source","BTN3 / R\nSDA low","BTN4 / T\nBlank"};
        for(unsigned n=0;n<5;++n) {
            if(n) ImGui::SameLine();
            const bool held=(controls_.buttons>>n)&1;
            ImGui::BeginDisabled(!live());
            if(held) ImGui::PushStyleColor(ImGuiCol_Button,{.12f,.48f,.38f,1});
            const auto arm_label="BTN"+std::to_string(n)+" / read INPUTS";
            ImGui::Button(arm?arm_label.c_str():labels[n],{108,62}); hit("BTN"+std::to_string(n));
            if(ImGui::IsItemActivated()) button(n,true,false);
            if(ImGui::IsItemDeactivated()) button(n,false,false);
            if(held) ImGui::PopStyleColor();
            ImGui::EndDisabled();
        }
        ImGui::Text("Confirmed: %s    Requested: 0x%02X",bench::value(snapshot_.signals[17]).c_str(),controls_.buttons);
        ImGui::TextDisabled("%s",arm?"Switches and buttons are exposed by the real RTL INPUTS register (0x28).":"BTN0 requires five rising edges; short pulses are filtered.");
        if(!arm) {
        ImGui::Spacing(); ImGui::SeparatorText("External virtual peripheral  /  two-digit seven-segment panel");
        const auto origin=ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("External display",{310,155});
        auto* draw=ImGui::GetWindowDrawList(); draw->AddRectFilled(origin,{origin.x+304,origin.y+148},IM_COL32(9,16,20,255),8);
        digit({origin.x+29,origin.y+12},snapshot_.signals[20]); digit({origin.x+174,origin.y+12},snapshot_.signals[19]);
        ImGui::SameLine(); ImGui::BeginGroup();
        ImGui::Text("Debounced presses: %llu",static_cast<unsigned long long>(snapshot_.signals[13].bits));
        ImGui::Text("Address counter:   %llu",static_cast<unsigned long long>(snapshot_.signals[7].bits));
        ImGui::Text("ROM: %s",bench::value(snapshot_.signals[2]).c_str());
        ImGui::Text("SDA resolved: %s",bench::value(snapshot_.signals[6]).c_str());
        ImGui::Text("RTL drive: %s (oe=%u)",snapshot_.sda_oe?snapshot_.sda_o?"1":"0":"Z",snapshot_.sda_oe);
        ImGui::TextDisabled("BTN2 displays switches; BTN4 blanks."); ImGui::EndGroup();
        ImGui::TextDisabled("This panel is an external virtual device, not an onboard ZedBoard display.");
        } else {
            ImGui::SeparatorText(snapshot_.mode==3?"Two Cortex-A9 cores / project AXI4-Lite peripheral":"Single Cortex-A9 / project AXI4-Lite peripheral");
            ImGui::Text("Configured active CPUs: %u",configured_cpus(snapshot_));
            ImGui::Text("GPIO base: 0x43c00000    Counter: %llu    IRQF2P0: %llu",
                static_cast<unsigned long long>(snapshot_.signals[13].bits),static_cast<unsigned long long>(snapshot_.signals[12].bits));
            ImGui::Text("FCLK0 ticks: %llu    QEMU PID: %llu    Worker PID: %llu",
                static_cast<unsigned long long>(snapshot_.signals[7].bits),static_cast<unsigned long long>(snapshot_.qemu_pid),static_cast<unsigned long long>(snapshot_.worker_pid));
            ImGui::TextWrapped("%s",snapshot_.diagnostic);
            if(snapshot_.signals[8].width==32){
                const auto i2c=snapshot_.signals[8].bits;
                ImGui::Text("I2C register device 0x43c30000: %s / completed bytes %llu",i2c&1?"BUSY":i2c&4?"ERROR":i2c&8?"CANCELLED":i2c&2?"DONE":"IDLE",static_cast<unsigned long long>(snapshot_.signals[9].bits));
                ImGui::Text("Resolved SCL %s / SDA %s",bench::value(snapshot_.signals[10]).c_str(),bench::value(snapshot_.signals[11]).c_str());
                ImGui::TextWrapped("External project C11 register peripheral, seven-bit address0x52, open-drain pull-ups and bounded clock stretching. Cold restart initializes device state.");
            }
            if(snapshot_.signals[14].width==32){
                const auto spi=snapshot_.signals[14].bits;
                ImGui::Text("SPI EEPROM 0x43c20000: %s / CS %s / completed bytes %llu",
                    spi&1?"BUSY":spi&4?"ERROR":spi&8?"CANCELLED":spi&2?"DONE":"IDLE",
                    spi&16?"selected":"released",static_cast<unsigned long long>(snapshot_.signals[15].bits));
                ImGui::TextWrapped("Project-defined external C11 EEPROM. Cold restart initializes all256 bytes and discards any incomplete frame.");
            }
            if(snapshot_.mode>=2){
                const auto status=snapshot_.signals[19].bits;
                ImGui::Text("Managed DDR DMA 0x43c10000: %s / completed bytes %llu / IRQ %llu",
                    status&1?"BUSY":status&4?"ERROR":status&2?"DONE":status&8?"CANCELLED":"IDLE",
                    static_cast<unsigned long long>(snapshot_.signals[20].bits),static_cast<unsigned long long>((status>>5)&1));
                ImGui::TextWrapped("Buffers belong to the Linux DMA driver. Cold restart discards every pending DMA job and guest RAM.");
            }
            ImGui::TextWrapped("External seven-segment panel and C11 ROM/SDA fixtures are unconnected in this ARM profile.");
            ImGui::TextWrapped("Running permits co-simulation; direct GDB may independently halt the CPU. Pause confirms QEMU process stop plus a settled PL boundary.");
        }
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Pmod Peripherals (OLED & ACL — Interactive Preview)")) {
            ImGui::TextDisabled("Interactive local preview model; live worker SHM telemetry for Pmod plugins is deferred.");
            draw_pmod_panel();
        }
        ImGui::EndChild(); ImGui::SameLine();
        ImGui::BeginChild("Session",{0,0},ImGuiChildFlags_Borders);
        ImGui::SeparatorText("Command outcomes");
        ImGui::Text("Pending: %zu / %zu",controls_.queue.size(),bench::Controls::capacity);
        ImGui::Text("Rejected: %llu",static_cast<unsigned long long>(controls_.rejected));
        ImGui::Text("Session-loss outcomes: %llu",static_cast<unsigned long long>(controls_.lost));
        ImGui::TextWrapped("%s",message_.c_str());
        if(*snapshot_.diagnostic) ImGui::TextColored({1,.65f,.3f,1},"%s",snapshot_.diagnostic);
        ImGui::SeparatorText("Execution");
        ImGui::Text("Rendering: %.1f frames/s",io.Framerate);
        ImGui::Text("Simulation: %.0f cycles/s",throughput_);
        ImGui::TextWrapped("%s",arm?"Fixed PS FCLK0: 100 MHz (distinct from external GCLK). Approximate Remote-Port timing.":"100 MHz model clock; host simulation throughput is independent of frame rate.");
        if(!arm) ImGui::Text("C11 publications: %llu",static_cast<unsigned long long>(snapshot_.telemetry));
        ImGui::Text("Snapshot skips: %llu",static_cast<unsigned long long>(snapshot_.dropped));
        ImGui::TextWrapped("%s",arm?"Waveform capture off; optional CLI bus/UART evidence is bounded.":"Capture: off (bounded IPC only)");
        ImGui::SeparatorText("Logic analyzer");
        {
            const char* st_badge = "DISARMED";
            ImVec4 st_col{0.6f, 0.6f, 0.6f, 1.0f};
            switch (analyzer_status_.state) {
            case AnalyzerState::disarmed: st_badge = "DISARMED"; st_col = {0.6f, 0.6f, 0.6f, 1.0f}; break;
            case AnalyzerState::freerun: st_badge = "FREE-RUN"; st_col = {0.3f, 0.7f, 1.0f, 1.0f}; break;
            case AnalyzerState::armed: st_badge = "ARMED"; st_col = {1.0f, 0.85f, 0.2f, 1.0f}; break;
            case AnalyzerState::triggered: st_badge = "TRIGGERED"; st_col = {1.0f, 0.5f, 0.1f, 1.0f}; break;
            case AnalyzerState::captured: st_badge = "CAPTURED"; st_col = {0.3f, 0.9f, 0.4f, 1.0f}; break;
            }
            ImGui::TextColored(st_col, "[%s]", st_badge);
            if (analyzer_status_.trigger_hit) {
                ImGui::SameLine();
                const auto tname = vzlab::trace::analyzer_net_name(analyzer_status_.trigger_net_id);
                ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "HIT %.*s(%u) @ %llups",
                    static_cast<int>(tname.size()), tname.data(),
                    analyzer_status_.trigger_net_id,
                    static_cast<unsigned long long>(analyzer_status_.trigger_time_ps));
            }
            ImGui::Text("Events: %llu wr / %llu drop",
                static_cast<unsigned long long>(analyzer_status_.written_events),
                static_cast<unsigned long long>(analyzer_status_.dropped_after_freeze));
            ImGui::BeginDisabled(!live());
            static constexpr const char* kCanonicalNetItems[] = {
                "0: clk", "1: reset_n", "2: rom_data", "3: external_ff", "4: stimulus",
                "5: pull_low", "6: sda", "7: addr", "8: comb", "9: captured",
                "10: scl", "11: sda", "12: irq", "13: sync_count", "14: skew_clk",
                "15: loop", "16: switches", "17: buttons", "18: leds", "19: seg_lo",
                "20: seg_hi", "21: spi_sclk", "22: spi_cs_n", "23: spi_mosi",
                "24: spi_miso", "25: spi_reset_n", "26: i2c_reset_n",
                "27: ja1", "28: ja2", "29: ja3", "30: ja4", "31: ja7", "32: ja8", "33: ja9", "34: ja10",
                "35: jb1", "36: jb2", "37: jb3", "38: jb4", "39: jb7", "40: jb8", "41: jb9", "42: jb10",
                "43: jc1", "44: jc2", "45: jc3", "46: jc4", "47: jc7", "48: jc8", "49: jc9", "50: jc10",
                "51: jd1", "52: jd2", "53: jd3", "54: jd4", "55: jd7", "56: jd8", "57: jd9", "58: jd10"
            };
            static_assert(IM_ARRAYSIZE(kCanonicalNetItems) == 59, "all 59 canonical nets selectable");
            ImGui::SetNextItemWidth(120.f);
            ImGui::Combo("Net", &selected_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems));
            ImGui::SameLine();
            static const char* kind_items[] = {
                "none", "rising_edge", "falling_edge", "any_edge", "value_eq", "has_x", "has_z"
            };
            ImGui::SetNextItemWidth(110.f);
            ImGui::Combo("Kind", &selected_kind_, kind_items, IM_ARRAYSIZE(kind_items));
            ImGui::Checkbox("Pause on trig", &pause_on_trigger_);
            if (ImGui::Button("Arm")) {
                TriggerConfig cfg{};
                cfg.kind = static_cast<TriggerKind>(selected_kind_);
                cfg.net_id = static_cast<uint32_t>(selected_net_);
                cfg.mask = 1;
                cfg.expected = 1;
                cfg.channel_mask = 0xFFFFFFFFFFFFFFFFULL;
                cfg.post_trigger_limit = 4096;
                cfg.pause_on_trigger = pause_on_trigger_ ? 1 : 0;
                Message msg{};
                pack_analyzer_configure(msg, cfg);
                controls_.command(msg);
            }
            ImGui::SameLine();
            if (ImGui::Button("Free-Run")) {
                controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, 0xFFFFFFFFFFFFFFFFULL));
            }
            ImGui::SameLine();
            if (ImGui::Button("Disarm")) {
                controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear")) {
                controls_.command(pack_analyzer_control(AnalyzerSubop::clear));
            }
            ImGui::EndDisabled();

            ImGui::SeparatorText("Pin / Protocol Fault Injection");
            {
                ImGui::BeginDisabled(!live());
                ImGui::SetNextItemWidth(120.f);
                ImGui::Combo("Fault Net", &fault_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems));
                ImGui::SameLine();
                static const char* fault_kind_items[] = {
                    "none", "stuck_0", "stuck_1", "force_x", "open_z", "invert"
                };
                ImGui::SetNextItemWidth(100.f);
                ImGui::Combo("Fault Kind", &fault_kind_, fault_kind_items, IM_ARRAYSIZE(fault_kind_items));
                ImGui::SameLine();
                if (ImGui::Button("Inject Fault")) {
                    controls_.command(pack_fault_inject({static_cast<uint32_t>(fault_net_), static_cast<FaultKind>(fault_kind_), 0xFFFFFFFFFFFFFFFFULL}));
                }
                ImGui::SameLine();
                if (ImGui::Button("Clear Net")) {
                    controls_.command(pack_fault_clear(static_cast<uint32_t>(fault_net_)));
                }
                ImGui::SameLine();
                if (ImGui::Button("Clear All Faults")) {
                    controls_.command(pack_fault_clear(0xFFFFFFFFu));
                }
                ImGui::EndDisabled();

                if (analyzer_status_.active_fault_mask != 0) {
                    ImGui::TextColored({1.0f, 0.4f, 0.2f, 1.0f}, "Active Faults (gen %u):", analyzer_status_.fault_generation);
                    for (uint32_t i = 0; i < ipc::analyzer_max_nets; ++i) {
                        if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                            const auto k = static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]);
                            const auto nname = vzlab::trace::analyzer_net_name(i);
                            ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nname.size()), nname.data(), fault_kind_name(k).data());
                        }
                    }
                } else {
                    ImGui::TextDisabled("No pin/protocol faults active");
                }
            }

            ImGui::SeparatorText("Workspace Presets");
            {
                ImGui::SetNextItemWidth(200.f);
                ImGui::InputText("Workspace JSON", workspace_path_buf_, sizeof(workspace_path_buf_));
                ImGui::SameLine();
                ImGui::BeginDisabled(!live());
                if (ImGui::Button("Save Workspace")) {
                    bench::WorkspaceConfig cfg{};
                    cfg.schema_version = 1;
                    cfg.profile = (snapshot_.mode == 0) ? "pl" : ((snapshot_.mode == 1) ? "arm" : "linux");
                    cfg.switches = static_cast<uint8_t>(snapshot_.signals[16].bits);
                    cfg.buttons = static_cast<uint8_t>(snapshot_.signals[17].bits);
                    cfg.trigger = analyzer_status_.active_config;
                    cfg.analyzer_armed = (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered);
                    cfg.analyzer_freerun = (analyzer_status_.state == AnalyzerState::freerun);
                    cfg.channel_mask = analyzer_status_.active_config.channel_mask;
                    cfg.view_start_ps = view_start_ps_;
                    cfg.view_end_ps = view_end_ps_;
                    cfg.pyramid_lod = static_cast<uint32_t>(pyramid_lod_);
                    cfg.active_decoder = static_cast<uint32_t>(protocol_decoder_);
                    cfg.uart_baud = workspace_cfg_.uart_baud;
                    cfg.uart_rx_net = workspace_cfg_.uart_rx_net;
                    cfg.peripherals = workspace_cfg_.peripherals;
                    for (uint32_t i = 0; i < ipc::analyzer_max_nets; ++i) {
                        if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                            uint64_t mask = analyzer_status_.net_fault_mask[i] ? analyzer_status_.net_fault_mask[i] : 0xFFFFFFFFFFFFFFFFULL;
                            cfg.faults.push_back({i, static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]), mask});
                        }
                    }
                    std::string err;
                    if (bench::save_workspace_file(workspace_path_buf_, cfg, err)) {
                        workspace_status_ = "Saved to " + std::string(workspace_path_buf_);
                    } else {
                        workspace_status_ = "Save failed: " + err;
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("Load Workspace")) {
                    bench::WorkspaceConfig cfg{};
                    std::string err;
                    if (bench::load_workspace_file(workspace_path_buf_, cfg, err)) {
                        controls_.inputs(cfg.switches, cfg.buttons);
                        controls_.command(pack_fault_clear(0xFFFFFFFFu));
                        for (const auto& f : cfg.faults) {
                            controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}));
                        }
                        if (cfg.trigger.kind != TriggerKind::none) {
                            Message msg{};
                            pack_analyzer_configure(msg, cfg.trigger);
                            controls_.command(msg);
                        }
                        if (cfg.analyzer_freerun) {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, cfg.channel_mask));
                        } else if (cfg.analyzer_armed) {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::arm, cfg.channel_mask));
                        } else {
                            controls_.command(pack_analyzer_control(AnalyzerSubop::disarm, cfg.channel_mask));
                        }
                        view_start_ps_ = cfg.view_start_ps;
                        view_end_ps_ = cfg.view_end_ps;
                        pyramid_lod_ = static_cast<int>(cfg.pyramid_lod);
                        protocol_decoder_ = static_cast<int>(cfg.active_decoder);
                        workspace_cfg_ = cfg;
                        workspace_status_ = "Loaded from " + std::string(workspace_path_buf_);
                    } else {
                        workspace_status_ = "Load failed: " + err;
                    }
                }
                ImGui::EndDisabled();
                if (!workspace_status_.empty()) {
                    ImGui::TextDisabled("%s", workspace_status_.c_str());
                }
            }

            ImGui::SeparatorText("Digital Waveforms & Protocol Decoder");
            {
                uint64_t current_span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
                const uint64_t mid_pt = view_start_ps_ + current_span / 2;

                if (ImGui::Button("Auto-Fit")) {
                    if (!analyzer_events_.empty()) {
                        uint64_t min_t = analyzer_events_.front().time_ps;
                        uint64_t max_t = analyzer_events_.back().time_ps;
                        for (const auto& ev : analyzer_events_) {
                            if (ev.time_ps < min_t) min_t = ev.time_ps;
                            if (ev.time_ps > max_t) max_t = ev.time_ps;
                        }
                        if (max_t <= min_t) max_t = min_t + 100'000ULL;
                        view_start_ps_ = min_t;
                        view_end_ps_ = max_t;
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("Zoom In")) {
                    current_span = std::max<uint64_t>(1000ULL, current_span / 2);
                    view_start_ps_ = (mid_pt > current_span / 2) ? (mid_pt - current_span / 2) : 0;
                    view_end_ps_ = view_start_ps_ + current_span;
                }
                ImGui::SameLine();
                if (ImGui::Button("Zoom Out")) {
                    current_span = current_span * 2;
                    view_start_ps_ = (mid_pt > current_span / 2) ? (mid_pt - current_span / 2) : 0;
                    view_end_ps_ = view_start_ps_ + current_span;
                }
                ImGui::SameLine();
                static const char* lod_names[] = {"Auto", "L0", "L1", "L2"};
                ImGui::SetNextItemWidth(80.f);
                ImGui::Combo("LOD", &pyramid_lod_, lod_names, IM_ARRAYSIZE(lod_names));
                ImGui::SameLine();
                static const char* proto_names[] = {"SPI", "I2C", "UART"};
                ImGui::SetNextItemWidth(80.f);
                ImGui::Combo("Decoder", &protocol_decoder_, proto_names, IM_ARRAYSIZE(proto_names));

                ImGui::Text("Span: [%llu .. %llu] ps (%llu ps)",
                    static_cast<unsigned long long>(view_start_ps_),
                    static_cast<unsigned long long>(view_end_ps_),
                    static_cast<unsigned long long>(view_end_ps_ > view_start_ps_ ? view_end_ps_ - view_start_ps_ : 0));

                struct ChannelInfo {
                    uint32_t net_id;
                    const char* name;
                };
                static const ChannelInfo plot_channels[] = {
                    {0, "clk"},
                    {22, "spi_cs_n"},
                    {21, "spi_sclk"},
                    {23, "spi_mosi"},
                    {24, "spi_miso"},
                    {10, "i2c_scl"},
                    {11, "i2c_sda"}
                };
                constexpr size_t num_channels = sizeof(plot_channels) / sizeof(plot_channels[0]);
                constexpr float row_h = 22.0f;
                constexpr float ribbon_h = 24.0f;
                constexpr float label_w = 75.0f;
                const float canvas_w = std::max(200.0f, ImGui::GetContentRegionAvail().x);
                const float canvas_h = num_channels * row_h + ribbon_h + 8.0f;
                const float wave_w = canvas_w - label_w;

                const ImVec2 canvas_p0 = ImGui::GetCursorScreenPos();
                ImDrawList* draw = ImGui::GetWindowDrawList();

                draw->AddRectFilled(canvas_p0, ImVec2(canvas_p0.x + canvas_w, canvas_p0.y + canvas_h),
                                    IM_COL32(20, 24, 30, 255), 4.0f);
                draw->AddRect(canvas_p0, ImVec2(canvas_p0.x + canvas_w, canvas_p0.y + canvas_h),
                              IM_COL32(50, 60, 75, 255), 4.0f);

                const uint32_t cols = static_cast<uint32_t>(std::max(10.0f, wave_w));
                const std::optional<uint64_t> trig_ps = analyzer_status_.trigger_hit ?
                    std::make_optional(analyzer_status_.trigger_time_ps) : std::nullopt;

                for (size_t ch = 0; ch < num_channels; ++ch) {
                    const float y_top = canvas_p0.y + ch * row_h + 3.0f;
                    const float y_bot = y_top + row_h - 4.0f;
                    const float y_mid = (y_top + y_bot) * 0.5f;
                    const float y_hi = y_top + 2.0f;
                    const float y_lo = y_bot - 2.0f;

                    draw->AddText(ImVec2(canvas_p0.x + 4.0f, y_mid - 6.0f),
                                  IM_COL32(180, 195, 210, 255), plot_channels[ch].name);

                    draw->AddLine(ImVec2(canvas_p0.x + label_w, y_bot + 2.0f),
                                  ImVec2(canvas_p0.x + canvas_w, y_bot + 2.0f),
                                  IM_COL32(35, 42, 52, 255));

                    auto base_w = vzlab::bench::build_channel_waveform(
                        analyzer_events_, plot_channels[ch].net_id, 0,
                        view_start_ps_, view_end_ps_, cols, trig_ps);
                    auto pyramid = vzlab::bench::build_waveform_pyramid(base_w, 3);
                    size_t selected_level = 0;
                    if (pyramid_lod_ == 0) {
                        const uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 0;
                        selected_level = (span > 1'000'000ULL) ? 2 : ((span > 100'000ULL) ? 1 : 0);
                        if (selected_level >= pyramid.size()) {
                            selected_level = pyramid.empty() ? 0 : pyramid.size() - 1;
                        }
                    } else if (pyramid_lod_ > 0 && static_cast<size_t>(pyramid_lod_ - 1) < pyramid.size()) {
                        selected_level = static_cast<size_t>(pyramid_lod_ - 1);
                    }
                    const auto& wave = pyramid[selected_level];

                    const size_t n_cols = wave.columns.size();
                    const float col_w = (n_cols > 0) ? (wave_w / static_cast<float>(n_cols)) : wave_w;
                    const float x_start = canvas_p0.x + label_w;

                    for (size_t k = 0; k < n_cols; ++k) {
                        const auto& col = wave.columns[k];
                        const float x0 = x_start + k * col_w;
                        const float x1 = x_start + (k + 1) * col_w;

                        if (col.contains_trigger) {
                            draw->AddLine(ImVec2(x0, canvas_p0.y),
                                          ImVec2(x0, canvas_p0.y + canvas_h),
                                          IM_COL32(255, 50, 50, 220), 1.5f);
                        }

                        if (col.transition_count > 1) {
                            draw->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo),
                                                IM_COL32(40, 90, 150, 140));
                            draw->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_hi),
                                          IM_COL32(80, 170, 240, 255));
                            draw->AddLine(ImVec2(x0, y_lo), ImVec2(x1, y_lo),
                                          IM_COL32(80, 170, 240, 255));
                        } else if (col.state_mask & 0x04) {
                            draw->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo),
                                                IM_COL32(200, 30, 30, 180));
                            draw->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_lo),
                                          IM_COL32(255, 100, 100, 255));
                        } else if ((col.state_mask & 0x08) || col.first_state == vzlab::trace::BitState::z) {
                            draw->AddLine(ImVec2(x0, y_mid), ImVec2(x1, y_mid),
                                          IM_COL32(255, 150, 30, 255), 1.5f);
                        } else if (col.transition_count == 0) {
                            const float y_val = (col.first_state == vzlab::trace::BitState::one) ? y_hi : y_lo;
                            draw->AddLine(ImVec2(x0, y_val), ImVec2(x1, y_val),
                                          IM_COL32(50, 210, 90, 255), 1.5f);
                        } else {
                            const float y0 = (col.first_state == vzlab::trace::BitState::one) ? y_hi : y_lo;
                            const float y1 = (col.last_state == vzlab::trace::BitState::one) ? y_hi : y_lo;
                            const float xm = (x0 + x1) * 0.5f;
                            draw->AddLine(ImVec2(x0, y0), ImVec2(xm, y0), IM_COL32(50, 210, 90, 255), 1.5f);
                            draw->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), IM_COL32(50, 210, 90, 255), 1.5f);
                            draw->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), IM_COL32(50, 210, 90, 255), 1.5f);
                        }
                    }
                }

                const float rib_y_top = canvas_p0.y + num_channels * row_h + 4.0f;
                const float rib_y_bot = rib_y_top + ribbon_h - 4.0f;
                draw->AddText(ImVec2(canvas_p0.x + 4.0f, rib_y_top + 2.0f),
                              IM_COL32(200, 210, 220, 255), proto_names[protocol_decoder_]);

                std::vector<vzlab::trace::DecodeAnnotation> annotations;
                if (protocol_decoder_ == 0) {
                    annotations = vzlab::trace::decode_spi(analyzer_events_);
                } else if (protocol_decoder_ == 1) {
                    annotations = vzlab::trace::decode_i2c(analyzer_events_);
                } else {
                    const uint64_t bit_period_ps = 1'000'000'000'000ULL / std::max<uint64_t>(1, workspace_cfg_.uart_baud);
                    annotations = vzlab::trace::decode_uart(analyzer_events_, vzlab::trace::UartDecodeConfig{workspace_cfg_.uart_rx_net, bit_period_ps, 0});
                }

                const uint64_t total_span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 1;
                const float x_start = canvas_p0.x + label_w;

                for (const auto& ann : annotations) {
                    if (ann.end_time_ps < view_start_ps_ || ann.start_time_ps > view_end_ps_) {
                        continue;
                    }
                    const uint64_t rel_s = (ann.start_time_ps > view_start_ps_) ? (ann.start_time_ps - view_start_ps_) : 0;
                    const uint64_t rel_e = (ann.end_time_ps > view_start_ps_) ? std::min(ann.end_time_ps - view_start_ps_, total_span) : 0;
                    float xs = x_start + (static_cast<float>(rel_s) / static_cast<float>(total_span)) * wave_w;
                    float xe = x_start + (static_cast<float>(rel_e) / static_cast<float>(total_span)) * wave_w;
                    xs = std::clamp(xs, x_start, canvas_p0.x + canvas_w);
                    xe = std::clamp(std::max(xs + 6.0f, xe), x_start, canvas_p0.x + canvas_w);

                    ImU32 fill = IM_COL32(35, 90, 130, 210);
                    ImU32 border = IM_COL32(70, 150, 210, 255);
                    if (ann.has_unknown_x || ann.kind == vzlab::trace::DecodeEventKind::spi_error ||
                        ann.kind == vzlab::trace::DecodeEventKind::i2c_error ||
                        ann.kind == vzlab::trace::DecodeEventKind::uart_framing_error ||
                        ann.kind == vzlab::trace::DecodeEventKind::uart_unknown_error) {
                        fill = IM_COL32(170, 35, 35, 210);
                        border = IM_COL32(245, 75, 75, 255);
                    } else if (ann.has_high_z) {
                        fill = IM_COL32(170, 110, 25, 210);
                        border = IM_COL32(245, 170, 50, 255);
                    }

                    draw->AddRectFilled(ImVec2(xs, rib_y_top), ImVec2(xe, rib_y_bot), fill, 3.0f);
                    draw->AddRect(ImVec2(xs, rib_y_top), ImVec2(xe, rib_y_bot), border, 3.0f);
                    if (xe - xs > 18.0f) {
                        const ImVec4 clip(xs + 2.0f, rib_y_top, xe - 2.0f, rib_y_bot);
                        draw->AddText(nullptr, 0.0f, ImVec2(xs + 3.0f, rib_y_top + 1.0f),
                                      IM_COL32(255, 255, 255, 255), ann.label.c_str(), nullptr, 0.0f, &clip);
                    }
                }

                ImGui::Dummy(ImVec2(canvas_w, canvas_h));

                ImGui::Text("Decoded Protocol Frames (%zu total):", annotations.size());
                if (ImGui::BeginTable("DecodedFrames", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 130))) {
                    ImGui::TableSetupColumn("Time(ps)", ImGuiTableColumnFlags_WidthFixed, 80.f);
                    ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 45.f);
                    ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 105.f);
                    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 50.f);
                    ImGui::TableHeadersRow();
                    const size_t total = annotations.size();
                    const size_t show_n = std::min<size_t>(total, 64);
                    for (size_t i = 0; i < show_n; ++i) {
                        const auto& ann = annotations[total - 1 - i];
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", static_cast<unsigned long long>(ann.start_time_ps));
                        ImGui::TableNextColumn();
                        ImGui::Text("%s", vzlab::trace::protocol_kind_name(ann.protocol));
                        ImGui::TableNextColumn();
                        ImGui::Text("%s", vzlab::trace::decode_event_kind_name(ann.kind));
                        ImGui::TableNextColumn();
                        ImGui::Text("%s", ann.label.c_str());
                        ImGui::TableNextColumn();
                        if (ann.has_unknown_x) {
                            ImGui::TextColored({1.0f, 0.3f, 0.3f, 1.0f}, "X");
                            if (ann.has_high_z) ImGui::SameLine();
                        }
                        if (ann.has_high_z) {
                            ImGui::TextColored({1.0f, 0.7f, 0.2f, 1.0f}, "Z");
                        }
                    }
                    ImGui::EndTable();
                }
            }
        }
        ImGui::SeparatorText("Signal meanings");
        ImGui::TextWrapped("Green: 1   Dark: 0\nAmber: X   Blue: Z\nIndicators show worker snapshots. Requested controls remain pending until acknowledged.");
        ImGui::Spacing(); ImGui::TextWrapped("%s",linux_guest?"Cold restart recreates Linux, RAM and PL together. All guest state is lost; old pending actions are never replayed.":arm?"Cold restart reboots QEMU and PL together. Firmware, RAM and PL state are lost; old pending actions are never replayed.":"Paused input commits at the next ps. Cold restart creates a fresh worker; no pending actions are replayed.");
        ImGui::EndChild(); ImGui::End();
    }
    bool smoke(SDL_Window* window) {
        if(smoke_.empty()) return false;
        if(linux_smoke_)return linux_smoke(window);
        if(dma_smoke_)return dma_smoke(window);
        if(arm_smoke_)return arm_smoke(window);
        const auto now=monotonic_ns();
        if(now-smoke_start_>30000000000ULL) throw Error("GUI smoke timeout stage="+std::to_string(stage_)+" "+message_);
        if(frame_wait_) { --frame_wait_; return false; }
        const bool ready=has_snapshot_ && controls_.queue.empty();
        switch(stage_) {
            case 0: if(ready && live()) { log("cold paused window"); screenshot_="cold"; mouse(window,"SW0",true); ++stage_; frame_wait_=2; } break;
            case 1: mouse(window,"SW0",false); ++stage_; break;
            case 2: if(ready && snapshot_.signals[16].bits==1) { log("mouse switch -> worker -> LED"); key(window,SDLK_1); key(window,SDLK_1); key(window,SDLK_3); key(window,SDLK_6); key(window,SDLK_8); ++stage_; } break;
            case 3: if(ready && snapshot_.signals[16].bits==0xa5) { require(snapshot_.signals[18].bits==0xa5,"switch LEDs"); screenshot_="switches"; mouse(window,"BTN0",true); ++stage_; frame_wait_=2; } break;
            case 4: if(ready && snapshot_.signals[17].bits==1) { key(window,SDLK_F6); ++stage_; } break;
            case 5: if(ready && snapshot_.signals[13].bits==1) { require(snapshot_.signals[18].bits==0xa4,"debounced counter LED"); log("mouse hold + six cycles -> debounced count 1"); screenshot_="count"; mouse(window,"BTN0",false); ++stage_; } break;
            case 6: if(ready && snapshot_.signals[17].bits==0) { key(window,SDLK_E,true); ++stage_; } break;
            case 7: if(ready && snapshot_.signals[17].bits==4) { require(snapshot_.signals[20].bits==0x77 && snapshot_.signals[19].bits==0x6d,"external A5 display"); log("external seven-segment A5 confirmed"); screenshot_="external-panel"; key(window,SDLK_E,false); key(window,SDLK_F5); ++stage_; } break;
            case 8: if(snapshot_.state==State::running) { pause_start_=now; key(window,SDLK_F8); ++stage_; } break;
            case 9: if(ready && snapshot_.state==State::paused) { log("GUI pause responsiveness ns="+std::to_string(now-pause_start_)); previous_time_=snapshot_.time_ps; key(window,SDLK_F7); ++stage_; } break;
            case 10: if(ready && snapshot_.time_ps>previous_time_) { log("edge step confirmed"); key(window,SDLK_F5); ++stage_; } break;
            case 11: if(snapshot_.state==State::running) { old_generation_=snapshot_.generation; require(!kill(snapshot_.worker_pid,SIGKILL),"kill supervised worker"); ++stage_; } break;
            case 12: if(client_ && has_snapshot_ && snapshot_.state==State::exited) { log("confirmed worker death; GUI remains responsive"); screenshot_="worker-exited"; key(window,SDLK_F9); ++stage_; } break;
            case 13: if(ready && live() && snapshot_.generation!=old_generation_) { require(snapshot_.signals[16].bits==0 && snapshot_.signals[17].bits==0,"cold controls, no replay"); old_generation_=snapshot_.generation; log("cold restart new generation"); screenshot_="restarted"; controls_.command(Op::sda_drive,2); ++stage_; } break;
            case 14: if(ready && snapshot_.state==State::faulted) { require(std::string(snapshot_.diagnostic).find("received X")!=std::string::npos,"binary RTL fault diagnostic"); log("faulted session shown; normal controls disabled"); screenshot_="faulted"; key(window,SDLK_F9); ++stage_; } break;
            case 15: if(ready && live() && snapshot_.generation!=old_generation_) { log("cold restart after session fault"); key(window,SDLK_F10); ++stage_; } break;
            case 16: if(client_ && has_snapshot_ && snapshot_.state==State::exited) { log("worker shutdown confirmed"); log("frames="+std::to_string(frames_)+" max_frame_gap_ns="+std::to_string(max_gap_)); screenshot_="shutdown"; ++stage_; frame_wait_=2; } break;
            case 17: return true;
        }
        return false;
    }
    void capture(int width,int height) {
        if(screenshot_.empty()) return;
        std::vector<unsigned char> pixels(size_t(width)*height*3); glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        std::ofstream output(smoke_/(screenshot_+".ppm"),std::ios::binary); output<<"P6\n"<<width<<' '<<height<<"\n255\n";
        for(int row=height-1;row>=0;--row) output.write(reinterpret_cast<char*>(pixels.data()+size_t(row)*width*3),width*3);
        screenshot_.clear();
    }
    void log(const std::string& text) { if(observations_) observations_<<text<<std::endl; std::cout<<text<<std::endl; }
private:
    bool linux_smoke(SDL_Window* window) {
        if(monotonic_ns()-smoke_start_>180000000000ULL)throw Error("Linux GUI smoke deadline stage="+std::to_string(stage_));
        if(frame_wait_){--frame_wait_;return false;}
        const bool ready=controls_.queue.empty();
        const bool pass=std::string(snapshot_.diagnostic).find("VZLAB PASS LINUX-UIO")!=std::string::npos;
        switch(stage_) {
            case 0:if(ready&&live()&&snapshot_.mode>=1){log("Linux cold paired session");screenshot_="linux-cold";key(window,SDLK_F5);++stage_;}break;
            case 1:if(ready&&pass){require(snapshot_.signals[18].bits==0xa5,"Linux UIO GPIO LEDs");log("real Linux PID1 UIO PASS, guest qualification and GPIO A5");screenshot_="linux-pass";mouse(window,"SW0",true);++stage_;frame_wait_=2;}break;
            case 2:mouse(window,"SW0",false);++stage_;break;
            case 3:if(ready&&snapshot_.signals[16].bits==1&&snapshot_.signals[18].bits==1){log("switch sampled by Linux through RTL, guest GPIO response confirmed");screenshot_="linux-input";mouse(window,"BTN0",true);++stage_;}break;
            case 4:if(ready&&snapshot_.signals[17].bits==1&&snapshot_.signals[18].bits==0){log("PL button sampled by Linux and XOR GPIO confirmed");mouse(window,"BTN0",false);++stage_;}break;
            case 5:if(ready&&snapshot_.signals[17].bits==0&&snapshot_.signals[18].bits==1){log("button release preserved through guest");std::ofstream(smoke_/"gdb-request").put('1');++stage_;}break;
            case 6:if(std::filesystem::exists(smoke_/"gdb-halted")){log("external real Linux GDB halt confirmed");pause_start_=monotonic_ns();key(window,SDLK_F8);++stage_;}break;
            case 7:if(ready&&snapshot_.state==State::paused){log("Linux GDB pause confirmation_ns="+std::to_string(monotonic_ns()-pause_start_));screenshot_="linux-gdb-paused";old_generation_=snapshot_.generation;key(window,SDLK_F9);++stage_;}break;
            case 8:if(ready&&live()&&snapshot_.generation!=old_generation_){require(!snapshot_.signals[16].bits&&!snapshot_.signals[17].bits&&!snapshot_.signals[18].bits,"Linux restart loses RAM and old inputs");screenshot_="linux-restarted";key(window,SDLK_F5);++stage_;}break;
            case 9:if(ready&&pass){require(snapshot_.signals[18].bits==0xa5,"fresh Linux guest PASS after held-debugger restart");log("cold Linux reboot PASS, no pending input replay");screenshot_="linux-reboot-pass";old_generation_=snapshot_.generation;kill(snapshot_.qemu_pid,SIGKILL);++stage_;}break;
            case 10:if(ready&&snapshot_.state==State::exited){log("Linux QEMU peer loss visible; whole platform lost");screenshot_="linux-peer-lost";key(window,SDLK_F9);++stage_;}break;
            case 11:if(ready&&live()&&snapshot_.generation!=old_generation_){require(!snapshot_.signals[16].bits&&!snapshot_.signals[18].bits,"new Linux generation is cold");key(window,SDLK_F10);++stage_;}break;
            case 12:if(ready&&snapshot_.state==State::exited){log("Linux GUI PASS frames="+std::to_string(frames_)+" max_frame_gap_ns="+std::to_string(max_gap_));screenshot_="linux-shutdown";++stage_;frame_wait_=2;}break;
            default:return true;
        }
        return false;
    }
    bool dma_smoke(SDL_Window* window) {
        // Three cold Linux boots under UBSan require a larger containment budget.
        if(monotonic_ns()-smoke_start_>540000000000ULL)throw Error("DMA GUI smoke deadline stage="+std::to_string(stage_));
        if(frame_wait_){--frame_wait_;return false;}
        const bool ready=has_snapshot_ && controls_.queue.empty();
        const bool pass=std::string(snapshot_.diagnostic).find("VZLAB PASS LINUX-UIO")!=std::string::npos;
        switch(stage_){
            case 0:if(ready&&live()&&snapshot_.mode==expected_dma_mode){log("DMA cold paired session");screenshot_="dma-cold";std::ofstream(smoke_/"gdb-request").put('1');key(window,SDLK_F5);++stage_;}break;
            case 1:if(std::filesystem::exists(smoke_/"gdb-halted") && (snapshot_.signals[19].bits&1)){log("external strict GDB confirms pending DMA breakpoint");pause_start_=monotonic_ns();key(window,SDLK_F8);++stage_;}break;
            case 2:if(ready&&snapshot_.state==State::paused){require(snapshot_.signals[19].bits&1,"DMA pending at confirmed pause");log("DMA GDB pause confirmation_ns="+std::to_string(monotonic_ns()-pause_start_));screenshot_="dma-gdb-paused";old_generation_=snapshot_.generation;key(window,SDLK_F9);++stage_;}break;
            case 3:if(ready&&live()&&snapshot_.generation!=old_generation_){require(!snapshot_.signals[19].bits&&!snapshot_.signals[20].bits,"DMA new generation quiescent");log("pending DMA cancelled by whole-platform cold restart");screenshot_="dma-restarted";key(window,SDLK_F5);++stage_;}break;
            case 4:if(ready&&pass){require(!snapshot_.signals[19].bits&&snapshot_.signals[20].bits==(expected_dma_mode==3?16:1024),"DMA terminal acknowledged and full length");log("real Linux DMA PASS, full buffers and repeated IRQs");screenshot_="dma-pass";mouse(window,"SW0",true);++stage_;frame_wait_=2;}break;
            case 5:if(frame_wait_==0){mouse(window,"SW0",false);++stage_;}break;
            case 6:if(ready&&snapshot_.signals[16].bits==1&&snapshot_.signals[18].bits==1){log("real Linux control-to-HDL-to-GPIO remains functional");old_generation_=snapshot_.generation;kill(snapshot_.qemu_pid,SIGKILL);++stage_;}break;
            case 7:if(ready&&snapshot_.state==State::exited){log("DMA QEMU peer loss visible");screenshot_="dma-peer-lost";key(window,SDLK_F9);++stage_;}break;
            case 8:if(ready&&live()&&snapshot_.generation!=old_generation_){require(!snapshot_.signals[19].bits&&!snapshot_.signals[20].bits&&!snapshot_.signals[16].bits,"no DMA/input replay into replacement");key(window,SDLK_F5);++stage_;}break;
            case 9:if(ready&&pass){log("fresh DMA generation PASS after peer loss");screenshot_="dma-reboot-pass";key(window,SDLK_F10);++stage_;}break;
            case 10:if(ready&&snapshot_.state==State::exited){log("DMA GUI PASS frames="+std::to_string(frames_)+" max_frame_gap_ns="+std::to_string(max_gap_));screenshot_="dma-shutdown";++stage_;frame_wait_=2;}break;
            case 11:if(!frame_wait_)return true;break;
        }
        return false;
    }
    bool arm_smoke(SDL_Window* window) {
        if(monotonic_ns()-smoke_start_>45000000000ULL)throw Error("ARM GUI smoke timeout stage="+std::to_string(stage_));
        if(frame_wait_){--frame_wait_;return false;}
        const bool ready=has_snapshot_ && controls_.queue.empty();
        const bool pass=std::string(snapshot_.diagnostic).find("VZLAB PASS ARM-RP-AXIL-RTL")!=std::string::npos;
        switch(stage_){
            case 0: if(ready && live() && snapshot_.mode==1){log("ARM cold paired session");screenshot_="arm-cold";key(window,SDLK_F5);++stage_;}break;
            case 1: if(ready && pass){require(snapshot_.signals[18].bits==0xa5,"firmware GPIO LEDs");log("real firmware UART PASS and GPIO LED A5");screenshot_="arm-firmware";mouse(window,"SW0",true);++stage_;frame_wait_=2;}break;
            case 2: mouse(window,"SW0",false);++stage_;break;
            case 3: if(ready && snapshot_.signals[16].bits==1){require(snapshot_.signals[18].bits==0xa5,"GUI does not emulate ARM GPIO");log("real external input confirmed, firmware GPIO unchanged");old_generation_=snapshot_.generation;kill(snapshot_.qemu_pid,SIGKILL);++stage_;}break;
            case 4: if(ready && snapshot_.state==State::exited){log("QEMU loss invalidates whole platform");screenshot_="arm-peer-lost";key(window,SDLK_F9);++stage_;}break;
            case 5: if(ready && live() && snapshot_.generation!=old_generation_){require(snapshot_.signals[16].bits==0 && snapshot_.signals[18].bits==0,"cold ARM state, no replay");screenshot_="arm-restarted";key(window,SDLK_F5);++stage_;}break;
            case 6: if(ready && pass){std::ofstream(smoke_/"gdb-request")<<"attach real QEMU";++stage_;}break;
            case 7: if(std::filesystem::exists(smoke_/"gdb-halted")){log("external real GDB halt confirmed; render loop remains active");pause_start_=monotonic_ns();key(window,SDLK_F8);++stage_;}break;
            case 8: if(ready && snapshot_.state==State::paused){log("ARM GDB pause confirmation_ns="+std::to_string(monotonic_ns()-pause_start_));screenshot_="arm-gdb-paused";old_generation_=snapshot_.generation;key(window,SDLK_F9);++stage_;}break;
            case 9: if(ready && live() && snapshot_.generation!=old_generation_){log("cold restart while debugger held; new session");key(window,SDLK_F10);++stage_;}break;
            case 10: if(ready && snapshot_.state==State::exited){log("ARM GUI PASS frames="+std::to_string(frames_)+" max_frame_gap_ns="+std::to_string(max_gap_));screenshot_="arm-shutdown";++stage_;frame_wait_=2;}break;
            case 11:return true;
        }
        return false;
    }
    bool live() const { return client_ && ipc::load(client_->region().alive) && has_snapshot_ && snapshot_.boundary && snapshot_.state!=State::faulted && snapshot_.state!=State::exited; }
    void require(bool ok,const std::string& text) { if(!ok) throw Error("GUI ASSERT "+text); }
    void button(unsigned bit,bool down,bool keyboard) {
        auto& source=keyboard?keyboard_:mouse_; const auto previous=source;
        source=down?source|(1u<<bit):source&~(1u<<bit);
        if(!controls_.button(bit,((keyboard_|mouse_)>>bit)&1)) source=previous;
    }
    void control_button(const char* label,Op op,uint64_t value=0) { if(ImGui::Button(label)) controls_.command(op,value); }
    void hit(const std::string& name) { const auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax(); hits_[name]={(a.x+b.x)/2,(a.y+b.y)/2}; }
    static ImU32 bit_color(const Value& value,unsigned bit) {
        if(!value.width || (value.x>>bit)&1) return IM_COL32(238,177,68,255);
        if((value.z>>bit)&1) return IM_COL32(83,164,240,255);
        return (value.bits>>bit)&1?IM_COL32(61,224,154,255):IM_COL32(31,55,57,255);
    }
    static void digit(ImVec2 p,const Value& value) {
        const ImVec2 positions[][2]{{{17,0},{80,10}},{{82,12},{92,59}},{{82,69},{92,116}},{{17,118},{80,128}},{{5,69},{15,116}},{{5,12},{15,59}},{{17,59},{80,69}}};
        for(unsigned n=0;n<7;++n) ImGui::GetWindowDrawList()->AddRectFilled({p.x+positions[n][0].x,p.y+positions[n][0].y},{p.x+positions[n][1].x,p.y+positions[n][1].y},bit_color(value,n),3);
    }
    void mouse(SDL_Window* window,const std::string& widget,bool down) {
        const auto p=hits_.at(widget); SDL_Event motion{}; motion.type=SDL_EVENT_MOUSE_MOTION; motion.motion.windowID=SDL_GetWindowID(window); motion.motion.x=p.x; motion.motion.y=p.y; SDL_PushEvent(&motion);
        SDL_Event event{}; event.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.windowID=SDL_GetWindowID(window); event.button.button=SDL_BUTTON_LEFT; event.button.down=down; event.button.x=p.x; event.button.y=p.y; SDL_PushEvent(&event);
    }
    static void key(SDL_Window* window,SDL_Keycode code,bool down=true) {
        SDL_Event event{}; event.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP; event.key.windowID=SDL_GetWindowID(window);
        event.key.key=code; event.key.scancode=SDL_GetScancodeFromKey(code,nullptr); event.key.down=down; SDL_PushEvent(&event);
        if(down && code!=SDLK_Q && code!=SDLK_W && code!=SDLK_E && code!=SDLK_R && code!=SDLK_T) key(window,code,false);
    }
    std::filesystem::path socket_,smoke_; std::unique_ptr<control::Client> client_;
    std::future<std::unique_ptr<control::Client>> connecting_; bench::Controls controls_; Snapshot snapshot_;
    uint64_t retry_{},retry_send_{},next_id_{1},frames_{},max_gap_{},last_frame_{monotonic_ns()},smoke_start_{monotonic_ns()},pause_start_{},previous_time_{},old_generation_{};
    uint32_t keyboard_{},mouse_{}; bool has_snapshot_{},arm_smoke_{},linux_smoke_{},dma_smoke_{}; double throughput_{}; unsigned stage_{},frame_wait_{};
    std::string message_{"Connecting to supervisor"},screenshot_; std::map<std::string,ImVec2> hits_; std::ofstream observations_;
    AnalyzerStatus analyzer_status_{};
    std::vector<EventSlot> analyzer_events_{};
    int selected_net_{13};
    int selected_kind_{1};
    bool pause_on_trigger_{false};
    uint64_t view_start_ps_{0};
    uint64_t view_end_ps_{100'000'000ULL};
    int pyramid_lod_{0};
    int protocol_decoder_{0};
    bool workspace_preloaded_{false};
    char workspace_path_buf_[256]{"workspace.json"};
    std::string workspace_status_;
    bench::WorkspaceConfig workspace_cfg_{};
    void draw_pmod_panel() {
        ImGui::SeparatorText("Pmod OLED (128x32 SSD1306)");
        ImGui::Text("VDD#: %s  |  VBAT#: %s  |  Display: %s  |  Contrast: 0x%02X (%u)",
            oled_.vdd_on ? "ON" : "OFF",
            oled_.vbat_on ? "ON" : "OFF",
            oled_.display_on ? "ON" : "OFF",
            static_cast<unsigned>(oled_.contrast),
            static_cast<unsigned>(oled_.contrast));
        if (oled_.power_seq_faults != 0u) {
            ImGui::SameLine();
            ImGui::TextColored({1.0f, 0.25f, 0.25f, 1.0f}, "PWR SEQ FAULT (0x%X, count=%u)",
                oled_.power_seq_faults, oled_.fault_count);
        }

        if (ImGui::Button("Power##oled")) {
            const bool powered = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
            oled_.vdd_on = !powered;
            oled_.vbat_on = !powered;
            oled_.display_on = !powered;
        }
        ImGui::SameLine();
        if (ImGui::Button("Invert##oled")) {
            oled_.inverted = !oled_.inverted;
        }
        ImGui::SameLine();
        if (ImGui::Button("Demo Pattern##oled")) {
            oled_.load_demo_pattern();
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear##oled")) {
            oled_.clear();
        }
        int contrast_val = static_cast<int>(oled_.contrast);
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::SliderInt("Contrast##oled", &contrast_val, 0, 255)) {
            oled_.contrast = static_cast<uint8_t>(std::clamp(contrast_val, 0, 255));
        }

        {
            const float avail_w = std::max(128.0f, ImGui::GetContentRegionAvail().x - 10.0f);
            const float scale = std::min(4.0f, std::max(1.0f, avail_w / static_cast<float>(bench::OledCanvasModel::kWidth)));
            const float canvas_w = static_cast<float>(bench::OledCanvasModel::kWidth) * scale;
            const float canvas_h = static_cast<float>(bench::OledCanvasModel::kHeight) * scale;
            const float pad = 4.0f;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("PmodOledCanvas", ImVec2(canvas_w + pad * 2.0f, canvas_h + pad * 2.0f));
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(origin, ImVec2(origin.x + canvas_w + pad * 2.0f, origin.y + canvas_h + pad * 2.0f),
                IM_COL32(6, 12, 16, 255), 5.0f);
            draw->AddRect(origin, ImVec2(origin.x + canvas_w + pad * 2.0f, origin.y + canvas_h + pad * 2.0f),
                IM_COL32(55, 85, 100, 255), 5.0f, 0, 1.5f);

            const float gap = (scale >= 2.5f) ? 0.5f : 0.0f;
            for (unsigned y = 0u; y < bench::OledCanvasModel::kHeight; ++y) {
                for (unsigned x = 0u; x < bench::OledCanvasModel::kWidth; ++x) {
                    const float p = oled_.phosphor[y * bench::OledCanvasModel::kWidth + x];
                    if (p <= 0.005f) {
                        continue;
                    }
                    const int r = static_cast<int>(std::clamp(12.0f + p * 82.0f, 0.0f, 255.0f));
                    const int g = static_cast<int>(std::clamp(24.0f + p * 220.0f, 0.0f, 255.0f));
                    const int b = static_cast<int>(std::clamp(36.0f + p * 219.0f, 0.0f, 255.0f));
                    const int a = static_cast<int>(std::clamp(40.0f + p * 215.0f, 0.0f, 255.0f));
                    const float px0 = origin.x + pad + static_cast<float>(x) * scale;
                    const float py0 = origin.y + pad + static_cast<float>(y) * scale;
                    draw->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + scale - gap, py0 + scale - gap),
                        IM_COL32(r, g, b, a));
                }
            }
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Pmod ACL (ADXL345 3-Axis)");
        {
            const float sphere_box = 160.0f;
            const float radius = 68.0f;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("PmodAclSphere", ImVec2(sphere_box, sphere_box));
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                acl_.manual_xyz = false;
                acl_.roll_deg = std::clamp(acl_.roll_deg + delta.x * 0.6f, -180.0f, 180.0f);
                acl_.pitch_deg = std::clamp(acl_.pitch_deg - delta.y * 0.6f, -90.0f, 90.0f);
            }
            const ImVec2 center(origin.x + sphere_box * 0.5f, origin.y + sphere_box * 0.5f);
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddCircleFilled(center, radius + 4.0f, IM_COL32(10, 18, 24, 255), 48);
            draw->AddCircle(center, radius, IM_COL32(85, 115, 130, 255), 48, 1.5f);
            // Latitude/longitude crosshairs and inner guide ring.
            draw->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x + radius, center.y),
                IM_COL32(45, 70, 82, 180), 1.0f);
            draw->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y + radius),
                IM_COL32(45, 70, 82, 180), 1.0f);
            draw->AddCircle(center, radius * 0.5f, IM_COL32(40, 62, 74, 150), 36, 1.0f);

            const auto draw_axis = [&](bench::Vec3 axis, ImU32 color, const char* label) {
                const auto rot = acl_.rotate_point(axis);
                const auto proj = acl_.project_sphere(rot, radius * 0.88f);
                const ImVec2 tip(center.x + proj.x, center.y + proj.y);
                draw->AddLine(center, tip, color, 2.0f);
                draw->AddCircleFilled(tip, 3.0f, color);
                draw->AddText(ImVec2(tip.x + 4.0f, tip.y - 6.0f), color, label);
            };
            draw_axis({1.0f, 0.0f, 0.0f}, IM_COL32(235, 85, 85, 255), "X");
            draw_axis({0.0f, 1.0f, 0.0f}, IM_COL32(85, 225, 115, 255), "Y");
            draw_axis({0.0f, 0.0f, 1.0f}, IM_COL32(85, 165, 245, 255), "Z");

            // Gold gravity vector arrow.
            const auto gv = acl_.gravity_vector();
            const float gmag = std::sqrt(gv.x * gv.x + gv.y * gv.y + gv.z * gv.z);
            if (gmag > 1e-4f) {
                const float norm = (gmag > 1.0f) ? (1.0f / gmag) : 1.0f;
                const auto gproj = acl_.project_sphere({gv.x * norm, gv.y * norm, gv.z * norm}, radius * 0.82f);
                const ImVec2 gtip(center.x + gproj.x, center.y + gproj.y);
                draw->AddLine(center, gtip, IM_COL32(245, 200, 60, 255), 3.0f);
                draw->AddCircleFilled(gtip, 4.5f, IM_COL32(255, 218, 90, 255));
                draw->AddText(ImVec2(gtip.x + 5.0f, gtip.y - 7.0f), IM_COL32(255, 218, 90, 255), "g");
            }
            draw->AddCircleFilled(center, 3.0f, IM_COL32(220, 230, 235, 255));

            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::SliderFloat("Pitch (deg)##acl", &acl_.pitch_deg, -90.0f, 90.0f, "%.1f")) {
                acl_.manual_xyz = false;
            }
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::SliderFloat("Roll (deg)##acl", &acl_.roll_deg, -180.0f, 180.0f, "%.1f")) {
                acl_.manual_xyz = false;
            }
            ImGui::Checkbox("Manual X/Y/Z##acl", &acl_.manual_xyz);
            if (acl_.manual_xyz) {
                ImGui::SetNextItemWidth(180.0f);
                ImGui::SliderFloat("X (g)##acl", &acl_.manual_ax_g, -16.0f, 16.0f, "%.2f");
                ImGui::SetNextItemWidth(180.0f);
                ImGui::SliderFloat("Y (g)##acl", &acl_.manual_ay_g, -16.0f, 16.0f, "%.2f");
                ImGui::SetNextItemWidth(180.0f);
                ImGui::SliderFloat("Z (g)##acl", &acl_.manual_az_g, -16.0f, 16.0f, "%.2f");
            }
            ImGui::Checkbox("Free-Fall##acl", &acl_.free_fall);
            ImGui::SameLine();
            ImGui::Checkbox("Vibration##acl", &acl_.vibration_enabled);
            if (ImGui::Button("Inject Tap Shock##acl")) {
                acl_.trigger_shock(4u);
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset Level##acl")) {
                acl_.reset_level();
            }
            const auto lsb = acl_.quantized_full_res_lsb();
            ImGui::Text("Accel (g): X=%+.3f  Y=%+.3f  Z=%+.3f", gv.x, gv.y, gv.z);
            ImGui::Text("FULL_RES LSB (256/g): X=%d  Y=%d  Z=%d",
                static_cast<int>(lsb[0]), static_cast<int>(lsb[1]), static_cast<int>(lsb[2]));
            if (acl_.pending_shock_samples > 0u) {
                ImGui::TextColored({1.0f, 0.75f, 0.25f, 1.0f}, "Tap shock queued: %u samples (%.1fg)",
                    acl_.pending_shock_samples, acl_.shock_peak_g);
            }
            ImGui::EndGroup();
        }
    }
    int fault_net_{0};
    int fault_kind_{1};
    bench::OledCanvasModel oled_{};
    bench::AclTiltModel acl_{};
};
}
int main(int argc,char** argv) {
    using vzlab::ipc::Error;
    try {
        std::filesystem::path socket="/tmp/vzlab-"+std::to_string(getuid())+".sock",smoke,workspace_preload; bool arm_smoke=false,linux_smoke=false,dma_smoke=false,smp_smoke=false;
        std::filesystem::path launch_report;std::string profile_label;bool display_probe=false;
        for(int n=1;n<argc;++n) {
            const std::string arg=argv[n];
            if(arg=="--workspace" && n+1<argc) {
                workspace_preload=argv[++n]; continue;
            }
            if((arg=="--launch-report" || arg=="--display-probe" || arg=="--profile-label") && n+1<argc){
                if(arg=="--profile-label")profile_label=argv[++n];else{launch_report=argv[++n];display_probe=arg=="--display-probe";}continue;
            } if((arg=="--socket" || arg=="--smoke" || arg=="--arm-smoke" || arg=="--linux-smoke" || arg=="--dma-smoke" || arg=="--smp-smoke") && n+1<argc) { (arg=="--socket"?socket:smoke)=argv[++n]; if(arg=="--arm-smoke")arm_smoke=true;if(arg=="--linux-smoke")linux_smoke=true;if(arg=="--dma-smoke" || arg=="--smp-smoke")dma_smoke=true;if(arg=="--smp-smoke")smp_smoke=true; }
            else throw Error("usage: vzlab-bench [--socket PATH] [--smoke OUTPUT] [--workspace PATH]");
        }
        if(profile_label.size()>128)throw Error("profile label too long");
        if(!SDL_Init(SDL_INIT_VIDEO)) throw Error(SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE); SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
        SDL_Window* window=SDL_CreateWindow("Virtual ZedBoard Lab — Native engineering bench",1160,800,SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE);
        if(!window) throw Error(SDL_GetError());
        SDL_SetWindowMinimumSize(window,1080,700);
        if(!profile_label.empty())SDL_SetWindowTitle(window,("Virtual ZedBoard Lab / "+profile_label).c_str());
        if(!launch_report.empty()){SDL_SetWindowPosition(window,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED);if(!SDL_ShowWindow(window))throw Error(SDL_GetError());}
        SDL_GLContext context=SDL_GL_CreateContext(window); if(!context) throw Error(SDL_GetError());
        if(!SDL_GL_MakeCurrent(window,context))throw Error(SDL_GetError());
        SDL_GL_SetSwapInterval(1);
        IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGui::GetIO().IniFilename=nullptr;
        ImFontConfig font; font.SizePixels=17; ImGui::GetIO().Fonts->AddFontDefault(&font);
        ImGui::StyleColorsDark(); auto& style=ImGui::GetStyle(); style.WindowPadding={18,14}; style.ItemSpacing={10,12}; style.FrameRounding=4;
        style.Colors[ImGuiCol_WindowBg]={.055f,.08f,.10f,1}; style.Colors[ImGuiCol_ChildBg]={.075f,.11f,.13f,1};
        if(!ImGui_ImplSDL3_InitForOpenGL(window,context) || !ImGui_ImplOpenGL3_Init("#version 330 core"))throw Error("ImGui initialization failed");
        Bench bench(socket,smoke,arm_smoke,linux_smoke,dma_smoke); bench.expected_dma_mode=smp_smoke?3:2; bench.log(std::string("SDL driver=")+SDL_GetCurrentVideoDriver());
        bench.log(std::string("OpenGL renderer=")+reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
        bench.log(std::string("OpenGL version=")+reinterpret_cast<const char*>(glGetString(GL_VERSION)));
        bench.launch_label=profile_label;
        bench.workspace_preload_path = workspace_preload.string();
        bool done=false,reported_confirmed=false;uint64_t rendered=0,last_report_ns=0;std::string close_reason;
        while(!done) {
            const auto frame_start=SDL_GetTicksNS(); SDL_Event event;
            while(SDL_PollEvent(&event)) { ImGui_ImplSDL3_ProcessEvent(&event); bench.event(event); if(event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key==SDLK_F2 && !launch_report.empty() && !display_probe)bench.visibility_confirmed=true; if(event.type==SDL_EVENT_QUIT){done=true;close_reason="SDL quit event";}
                if(event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID==SDL_GetWindowID(window)){done=true;close_reason="owned window close requested";} }
            if(!display_probe)bench.tick();
            ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
            if(display_probe){ImGui::Begin("Display probe");ImGui::TextUnformatted("Rendering probe only; no simulation connection. A frame is not desktop visibility proof.");ImGui::End();}
            else{bench.draw();if(bench.smoke(window)){done=true;close_reason="automated smoke complete";}}
            ImGui::Render(); int width=0,height=0; SDL_GetWindowSizeInPixels(window,&width,&height);
            glViewport(0,0,width,height); glClearColor(.04f,.06f,.08f,1); glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData()); bench.capture(width,height); if(!SDL_GL_SwapWindow(window))throw Error(SDL_GetError());
            if(width>0 && height>0){++rendered;
                if(rendered==1 || (display_probe && rendered==3) || (bench.visibility_confirmed && !reported_confirmed) || (!display_probe && frame_start-last_report_ns>=1000000000)){
                    vzlab::bench::window_report(launch_report,window,rendered,bench.visibility_confirmed,false,display_probe);reported_confirmed=bench.visibility_confirmed;last_report_ns=frame_start;
                }
            }
            if(display_probe && rendered>=3)done=true;
            const auto elapsed=SDL_GetTicksNS()-frame_start; if(elapsed<16000000) SDL_DelayNS(16000000-elapsed);
        }
        if(!display_probe)vzlab::bench::window_report(launch_report,window,rendered,bench.visibility_confirmed,true,false,close_reason);
        ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext();
        SDL_GL_DestroyContext(context); SDL_DestroyWindow(window); SDL_Quit(); return 0;
    } catch(const std::exception& e) { std::cerr<<"vzlab-bench: "<<e.what()<<'\n'; SDL_Quit(); return 1; }
}
