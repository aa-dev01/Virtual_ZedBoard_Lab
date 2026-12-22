#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"
#include "bench/workspace.hpp"
#include "launch_info.hpp"
#include <charconv>
#include <fstream>
#include <iostream>
#include <map>
#include <unistd.h>

namespace {
uint64_t number(const std::string& text) {
    if (text.starts_with("0x") || text.starts_with("0X")) {
        uint64_t n{}; const auto r=std::from_chars(text.data()+2,text.data()+text.size(),n,16);
        if(r.ec!=std::errc{} || r.ptr!=text.data()+text.size()) throw vzlab::ipc::Error("invalid hex unsigned integer");
        return n;
    }
    uint64_t n{}; const auto r=std::from_chars(text.data(),text.data()+text.size(),n);
    if(r.ec!=std::errc{} || r.ptr!=text.data()+text.size()) throw vzlab::ipc::Error("invalid unsigned integer");
    return n;
}

uint32_t parse_net_argument(const std::string& text) {
    if (auto opt = vzlab::trace::parse_analyzer_net(text)) return *opt;
    return static_cast<uint32_t>(number(text));
}

vzlab::ipc::TriggerKind parse_trigger_kind(const std::string& text) {
    if (text == "rising_edge" || text == "rising") return vzlab::ipc::TriggerKind::rising_edge;
    if (text == "falling_edge" || text == "falling") return vzlab::ipc::TriggerKind::falling_edge;
    if (text == "any_edge" || text == "any") return vzlab::ipc::TriggerKind::any_edge;
    if (text == "value_eq" || text == "value") return vzlab::ipc::TriggerKind::value_eq;
    if (text == "has_unknown_x" || text == "unknown_x" || text == "x") return vzlab::ipc::TriggerKind::has_unknown_x;
    if (text == "has_high_z" || text == "high_z" || text == "z") return vzlab::ipc::TriggerKind::has_high_z;
    return static_cast<vzlab::ipc::TriggerKind>(number(text));
}
}
int main(int argc,char** argv) {
    try {
        if(argc==2 && std::string_view(argv[1])=="--launch-info")return launch_info::describe();
        std::filesystem::path socket="/tmp/vzlab-"+std::to_string(getuid())+".sock",worker=vzlab::installed_path(VZLAB_WORKER),model=vzlab::installed_path(VZLAB_WORKER_MODEL);
        vzlab::control::ArmConfig arm;
#ifdef VZLAB_ARM_ENABLED
        arm.qemu=VZLAB_QEMU;arm.firmware=VZLAB_ARM_FIRMWARE;arm.hardware=VZLAB_ARM_HARDWARE;
#endif
        [[maybe_unused]] bool model_given=false,firmware_given=false,hardware_given=false,gem_mode_given=false;
        std::vector<std::string> arguments;
        for(int n=1;n<argc;++n) {
            std::string arg=argv[n];
            if(arg=="--gem"){arm.enabled=true;arm.linux_profile=true;arm.gem_profile=true;continue;}
            if(arg=="--gem-mode"){
                if(++n==argc)throw vzlab::ipc::Error("missing GEM mode");
                const std::string mode=argv[n];
                if(mode!="auto" && mode!="tap" && mode!="socketpair" && mode!="switch")
                    throw vzlab::ipc::Error("invalid GEM mode (expected auto|tap|socketpair|switch)");
                arm.gem_mode=mode;gem_mode_given=true;continue;
            }
            if(arg=="--gem-echo"){arm.gem_echo=true;continue;}
            if(arg=="--i2c"){arm.enabled=true;arm.linux_profile=true;arm.i2c_profile=true;continue;}
            if(arg=="--i2c-model" || arg=="--i2c-device"){
                if(++n==argc)throw vzlab::ipc::Error("missing I2C option value");
                (arg=="--i2c-model"?arm.i2c_model:arm.i2c_device)=argv[n];continue;
            }
            if(arg=="--spi"){arm.enabled=true;arm.linux_profile=true;arm.spi_profile=true;continue;}
            if(arg=="--spi-model" || arg=="--spi-device"){
                if(++n==argc)throw vzlab::ipc::Error("missing SPI option value");
                (arg=="--spi-model"?arm.spi_model:arm.spi_device)=argv[n];continue;
            }
            if(arg=="--uart-pty"){arm.uart_pty=true;continue;}
            if(arg=="--arm") {arm.enabled=true;continue;}
            if(arg=="--smp") {arm.enabled=true;arm.linux_profile=true;arm.dma_profile=true;arm.smp_profile=true;continue;}
            if(arg=="--dma") {arm.enabled=true;arm.linux_profile=true;arm.dma_profile=true;continue;}
            if(arg=="--dma-model") {if(++n==argc)throw vzlab::ipc::Error("missing DMA model");arm.dma_model=argv[n];continue;}
            if(arg=="--linux") {arm.enabled=true;arm.linux_profile=true;continue;}
            if(arg=="--linux-image" || arg=="--guest-dtb" || arg=="--initramfs") {
                if(++n==argc)throw vzlab::ipc::Error("missing Linux option value");
                (arg=="--linux-image"?arm.kernel:arg=="--guest-dtb"?arm.guest_dtb:arm.initramfs)=argv[n];continue;
            }
            if(arg=="--qemu" || arg=="--firmware" || arg=="--hardware" || arg=="--arm-evidence") {
                if(++n==argc)throw vzlab::ipc::Error("missing ARM option value");
                if(arg=="--firmware")firmware_given=true;
                if(arg=="--hardware")hardware_given=true;
                (arg=="--qemu"?arm.qemu:arg=="--firmware"?arm.firmware:arg=="--hardware"?arm.hardware:arm.evidence)=argv[n];continue;
            }
            if(arg=="--socket" || arg=="--worker" || arg=="--model") {
                if(++n==argc) throw vzlab::ipc::Error("missing option value");
                if(arg=="--model")model_given=true;
                (arg=="--socket"?socket:arg=="--worker"?worker:model)=argv[n];
            } else arguments.push_back(arg);
        }
        if(arguments.empty() || arguments[0]=="--help") {
            std::cout<<"vzlabctl [--socket PATH] serve [--worker FILE] [--model FILE]\n"
                "vzlabctl [--socket PATH] --arm [--arm-evidence DIR] serve [--uart-pty]\n"
                "vzlabctl [--socket PATH] --linux|--dma|--smp|--spi|--i2c|--gem [--gem-mode auto|tap|socketpair|switch] [--gem-echo] [--arm-evidence DIR] serve\n"
                "vzlabctl [--socket PATH] status|pause|resume|step|advance CYCLES|inputs SWITCHES BUTTONS|sda-drive 0|1|X|Z|analyzer status|arm|freerun|disarm|clear|dump|decode|fault status|inject|clear|workspace save|load|restart|shutdown|stop\n"
                "vzlabctl analyzer decode <spi|i2c|uart> [--limit N] [--baud B] [--rx-net NET] [--csv]\n"
                "vzlabctl fault status\n"
                "vzlabctl fault inject <net> <stuck0|stuck1|x|z|invert> [--mask <val>]\n"
                "vzlabctl fault clear [<net>|all]\n"
                "vzlabctl workspace save <path.json>\n"
                "vzlabctl workspace load <path.json>\n"; return 0;
        }
        if((!arm.i2c_model.empty() || !arm.i2c_device.empty()) && !arm.i2c_profile)throw vzlab::ipc::Error("I2C overrides require --i2c");
        if((arm.i2c_profile && arm.spi_profile) || (arm.gem_profile && (arm.i2c_profile || arm.spi_profile || arm.dma_profile || arm.smp_profile)))
            throw vzlab::ipc::Error("select one finite guest peripheral demo per session");
        if((!arm.spi_model.empty() || !arm.spi_device.empty()) && !arm.spi_profile)throw vzlab::ipc::Error("SPI overrides require --spi");
        if(!arm.dma_model.empty() && !arm.dma_profile)throw vzlab::ipc::Error("--dma-model requires --dma");
        if((gem_mode_given || arm.gem_echo) && !arm.gem_profile)throw vzlab::ipc::Error("--gem-mode and --gem-echo require --gem");
        if(arm.uart_pty && !arm.enabled)throw vzlab::ipc::Error("--uart-pty requires an ARM-family session");
        if(arguments[0]=="serve") {
            if(arm.enabled) {
#ifdef VZLAB_ARM_ENABLED
                if(!model_given)model=VZLAB_ARM_MODEL;
#else
                throw vzlab::ipc::Error("ARM/PL is optional; explicitly bootstrap and enable VZLAB_ARM");
#endif
            }
            if(arm.linux_profile) {
#ifdef VZLAB_LINUX_ENABLED
                if(!firmware_given)arm.firmware=VZLAB_LINUX_BOOT;
                if(!hardware_given)arm.hardware=VZLAB_LINUX_HARDWARE;
                if(arm.kernel.empty())arm.kernel=VZLAB_LINUX_IMAGE;
                if(arm.guest_dtb.empty())arm.guest_dtb=VZLAB_LINUX_GUEST_DTB;
                if(arm.initramfs.empty())arm.initramfs=VZLAB_LINUX_INITRAMFS;
#else
                throw vzlab::ipc::Error("Linux is optional; explicitly bootstrap and enable VZLAB_LINUX");
#endif
            }
            if(arm.dma_profile){
#ifdef VZLAB_DMA_ENABLED
                if(arm.dma_model.empty())arm.dma_model=VZLAB_DMA_MODEL;
                if(!hardware_given)arm.hardware=VZLAB_DMA_HARDWARE;
                if(arm.kernel==VZLAB_LINUX_IMAGE)arm.kernel=VZLAB_DMA_IMAGE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB)arm.guest_dtb=VZLAB_DMA_GUEST_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS)arm.initramfs=VZLAB_DMA_INITRAMFS;
#else
                throw vzlab::ipc::Error("DMA is optional; explicitly bootstrap and enable VZLAB_DMA");
#endif
            }
            if(arm.smp_profile){
#ifdef VZLAB_SMP_ENABLED
                if(!hardware_given)arm.hardware=VZLAB_SMP_HARDWARE;
                if(!firmware_given)arm.firmware=VZLAB_SMP_BOOT;
                if(arm.kernel==VZLAB_DMA_IMAGE)arm.kernel=VZLAB_SMP_IMAGE;
                if(arm.guest_dtb==VZLAB_DMA_GUEST_DTB)arm.guest_dtb=VZLAB_SMP_GUEST_DTB;
                if(arm.initramfs==VZLAB_DMA_INITRAMFS)arm.initramfs=VZLAB_SMP_INITRAMFS;
#else
                throw vzlab::ipc::Error("SMP is optional; explicitly bootstrap and enable VZLAB_SMP");
#endif
            }
            if(arm.spi_profile){
#ifdef VZLAB_SPI_ENABLED
                if(arm.spi_model.empty())arm.spi_model=VZLAB_SPI_MODEL;
                if(arm.spi_device.empty())arm.spi_device=VZLAB_SPI_DEVICE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb==VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb==VZLAB_SMP_GUEST_DTB
#endif
                )
                    arm.guest_dtb=arm.smp_profile?VZLAB_SPI_SMP_DTB:VZLAB_SPI_SINGLE_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs==VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs==VZLAB_SMP_INITRAMFS
#endif
                )arm.initramfs=VZLAB_SPI_INITRAMFS;
#else
                throw vzlab::ipc::Error("SPI is optional; configure VZLAB_SPI=ON");
#endif
            }
            if(arm.i2c_profile){
#ifdef VZLAB_I2C_ENABLED
                if(arm.i2c_model.empty())arm.i2c_model=VZLAB_I2C_MODEL;
                if(arm.i2c_device.empty())arm.i2c_device=VZLAB_I2C_DEVICE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb==VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb==VZLAB_SMP_GUEST_DTB
#endif
                )arm.guest_dtb=arm.smp_profile?VZLAB_I2C_SMP_DTB:VZLAB_I2C_SINGLE_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs==VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs==VZLAB_SMP_INITRAMFS
#endif
                )arm.initramfs=VZLAB_I2C_INITRAMFS;
#else
                throw vzlab::ipc::Error("I2C is optional; configure VZLAB_I2C=ON");
#endif
            }
            if(arm.gem_profile){
#ifdef VZLAB_GEM_LINUX_ENABLED
                if(!hardware_given)arm.hardware=VZLAB_GEM_HARDWARE;
                if(arm.kernel.empty() || arm.kernel==VZLAB_LINUX_IMAGE)arm.kernel=VZLAB_GEM_IMAGE;
                if(arm.guest_dtb.empty() || arm.guest_dtb==VZLAB_LINUX_GUEST_DTB)arm.guest_dtb=VZLAB_GEM_GUEST_DTB;
                if(arm.initramfs.empty() || arm.initramfs==VZLAB_LINUX_INITRAMFS)arm.initramfs=VZLAB_GEM_INITRAMFS;
#else
                throw vzlab::ipc::Error("GEM Linux profile is optional; configure VZLAB_GEM_LINUX=ON");
#endif
            }
            return vzlab::control::supervise(socket,worker,model,arm);
        }
        if(arguments[0]=="analyzer") {
            if(arguments.size()<2) throw vzlab::ipc::Error("missing analyzer subcommand (status|arm|freerun|disarm|clear|dump|decode)");
            vzlab::control::Client client(socket);
            const std::string& sub = arguments[1];
            if(sub=="status") {
                auto st = vzlab::ipc::latest_analyzer_status(client.region());
                const char* st_name = "unknown";
                switch(st.state) {
                case vzlab::ipc::AnalyzerState::disarmed: st_name = "disarmed"; break;
                case vzlab::ipc::AnalyzerState::freerun: st_name = "freerun"; break;
                case vzlab::ipc::AnalyzerState::armed: st_name = "armed"; break;
                case vzlab::ipc::AnalyzerState::triggered: st_name = "triggered"; break;
                case vzlab::ipc::AnalyzerState::captured: st_name = "captured"; break;
                }
                std::cout<<"analyzer state="<<st_name
                    <<" total_events="<<st.total_events
                    <<" written_events="<<st.written_events
                    <<" overwritten_events="<<st.overwritten_events
                    <<" dropped="<<st.dropped_after_freeze
                    <<" trigger_hit="<<st.trigger_hit
                    <<" trigger_seq="<<st.trigger_sequence
                    <<" trigger_time_ps="<<st.trigger_time_ps
                    <<" trigger_delta="<<st.trigger_delta
                    <<" trigger_net="<<vzlab::trace::analyzer_net_name(st.trigger_net_id)<<"("<<st.trigger_net_id<<")"
                    <<" pause_triggered="<<st.pause_triggered<<'\n';
                return 0;
            }
            if(sub=="arm") {
                uint32_t net=13;
                auto kind=vzlab::ipc::TriggerKind::rising_edge;
                uint64_t mask=1, expected=1;
                bool has_qual=false;
                uint32_t qual_net=0;
                uint64_t qual_mask=1, qual_expected=1;
                uint32_t post=32;
                uint64_t channels=0xFFFFFFFFFFFFFFFFULL;
                bool pause=false;
                for(size_t i=2;i<arguments.size();++i) {
                    const std::string& opt=arguments[i];
                    if(opt=="--net" && i+1<arguments.size()) { net=parse_net_argument(arguments[++i]); }
                    else if(opt=="--kind" && i+1<arguments.size()) { kind=parse_trigger_kind(arguments[++i]); }
                    else if(opt=="--mask" && i+1<arguments.size()) { mask=number(arguments[++i]); }
                    else if((opt=="--value" || opt=="--expected") && i+1<arguments.size()) { expected=number(arguments[++i]); }
                    else if(opt=="--qual-net" && i+1<arguments.size()) { has_qual=true; qual_net=parse_net_argument(arguments[++i]); }
                    else if(opt=="--qual-mask" && i+1<arguments.size()) { qual_mask=number(arguments[++i]); }
                    else if((opt=="--qual-value" || opt=="--qual-expected") && i+1<arguments.size()) { qual_expected=number(arguments[++i]); }
                    else if(opt=="--post" && i+1<arguments.size()) { post=static_cast<uint32_t>(number(arguments[++i])); }
                    else if(opt=="--channels" && i+1<arguments.size()) { channels=number(arguments[++i]); }
                    else if(opt=="--pause") { pause=true; }
                    else throw vzlab::ipc::Error("unknown or incomplete arm option: "+opt);
                }
                vzlab::ipc::TriggerConfig cfg{};
                cfg.kind=kind; cfg.net_id=net; cfg.mask=mask; cfg.expected=expected;
                cfg.qual_enabled=has_qual?1:0; cfg.qual_net_id=qual_net; cfg.qual_mask=qual_mask; cfg.qual_expected=qual_expected;
                cfg.post_trigger_limit=post; cfg.channel_mask=channels; cfg.pause_on_trigger=pause?1:0;
                vzlab::ipc::Message msg{};
                vzlab::ipc::pack_analyzer_configure(msg, cfg);
                auto reply=client.command(msg);
                std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
                    <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
                    <<" extra="<<reply.extra<<'\n';
                if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
                return reply.status?1:0;
            }
            if(sub=="freerun") {
                uint64_t channels=0xFFFFFFFFFFFFFFFFULL;
                for(size_t i=2;i<arguments.size();++i) {
                    if(arguments[i]=="--channels" && i+1<arguments.size()) { channels=number(arguments[++i]); }
                    else throw vzlab::ipc::Error("unknown freerun option: "+arguments[i]);
                }
                auto msg=vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::freerun, channels);
                auto reply=client.command(msg);
                std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
                    <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
                    <<" extra="<<reply.extra<<'\n';
                if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
                return reply.status?1:0;
            }
            if(sub=="disarm") {
                auto msg=vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::disarm);
                auto reply=client.command(msg);
                std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
                    <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
                    <<" extra="<<reply.extra<<'\n';
                if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
                return reply.status?1:0;
            }
            if(sub=="clear") {
                auto msg=vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::clear);
                auto reply=client.command(msg);
                std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
                    <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
                    <<" extra="<<reply.extra<<'\n';
                if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
                return reply.status?1:0;
            }
            if(sub=="dump") {
                size_t limit=vzlab::ipc::analyzer_capacity;
                std::string csv_path;
                for(size_t i=2;i<arguments.size();++i) {
                    if(arguments[i]=="--limit" && i+1<arguments.size()) { limit=number(arguments[++i]); }
                    else if(arguments[i]=="--csv" && i+1<arguments.size()) { csv_path=arguments[++i]; }
                    else throw vzlab::ipc::Error("unknown dump option: "+arguments[i]);
                }
                std::vector<vzlab::ipc::EventSlot> events;
                const size_t count=vzlab::ipc::read_analyzer_events(client.region(), events, limit);
                if(!csv_path.empty()) {
                    std::ofstream out(csv_path);
                    if(!out.is_open()) throw vzlab::ipc::Error("failed to open csv file for writing");
                    out<<"index,sequence,time_ps,delta,net_id,net_name,flags,bits,x,z\n";
                    for(size_t i=0;i<count;++i) {
                        const auto& e=events[i];
                        out<<i<<','<<e.sequence<<','<<e.time_ps<<','<<e.local_delta<<','
                           <<e.net_id<<','<<vzlab::trace::analyzer_net_name(e.net_id)<<','
                           <<e.flags<<','<<e.value.bits<<','<<e.value.x<<','<<e.value.z<<'\n';
                    }
                    std::cout<<"dumped "<<count<<" events to "<<csv_path<<'\n';
                } else {
                    std::cout<<"read "<<count<<" analyzer events:\n";
                    for(size_t i=0;i<count;++i) {
                        const auto& e=events[i];
                        std::cout<<"["<<i<<"] seq="<<e.sequence<<" time="<<e.time_ps<<"ps delta="<<e.local_delta
                                  <<" net="<<vzlab::trace::analyzer_net_name(e.net_id)<<"("<<e.net_id<<")"
                                  <<" bits=0x"<<std::hex<<e.value.bits;
                        if(e.value.x) std::cout<<" x=0x"<<e.value.x;
                        if(e.value.z) std::cout<<" z=0x"<<e.value.z;
                        std::cout<<std::dec;
                        if(e.flags & vzlab::ipc::event_flag_trigger_hit) std::cout<<" [TRIG]";
                        std::cout<<'\n';
                    }
                }
                return 0;
            }
            if(sub=="decode") {
                if(arguments.size()<3) throw vzlab::ipc::Error("missing protocol (spi|i2c|uart) for analyzer decode");
                const std::string& proto = arguments[2];
                size_t limit = 8192;
                uint64_t baud = 115200;
                uint32_t rx_net = 4;
                bool csv_out = false;
                for(size_t i = 3; i < arguments.size(); ++i) {
                    if(arguments[i] == "--limit" && i + 1 < arguments.size()) { limit = number(arguments[++i]); }
                    else if(arguments[i] == "--baud" && i + 1 < arguments.size()) { baud = number(arguments[++i]); }
                    else if(arguments[i] == "--rx-net" && i + 1 < arguments.size()) { rx_net = parse_net_argument(arguments[++i]); }
                    else if(arguments[i] == "--csv") { csv_out = true; }
                    else throw vzlab::ipc::Error("unknown decode option: " + arguments[i]);
                }
                std::vector<vzlab::ipc::EventSlot> events;
                vzlab::ipc::read_analyzer_events(client.region(), events, limit);
                std::vector<vzlab::trace::DecodeAnnotation> annotations;
                if(proto == "spi") {
                    vzlab::trace::SpiDecodeConfig cfg;
                    annotations = vzlab::trace::decode_spi(events, cfg);
                } else if(proto == "i2c") {
                    vzlab::trace::I2cDecodeConfig cfg;
                    annotations = vzlab::trace::decode_i2c(events, cfg);
                } else if(proto == "uart") {
                    vzlab::trace::UartDecodeConfig cfg;
                    cfg.rx_net = rx_net;
                    if(baud > 0) {
                        cfg.bit_period_ps = 1'000'000'000'000ULL / baud;
                    }
                    annotations = vzlab::trace::decode_uart(events, cfg);
                } else {
                    throw vzlab::ipc::Error("unknown decode protocol: " + proto + " (expected spi|i2c|uart)");
                }
                if(csv_out) {
                    std::cout << "protocol,kind,start_ps,end_ps,start_seq,end_seq,primary_hex,secondary_hex,x,z,label\n";
                    for(const auto& ann : annotations) {
                        char phex[8], shex[8];
                        std::snprintf(phex, sizeof(phex), "0x%02X", ann.primary_byte);
                        std::snprintf(shex, sizeof(shex), "0x%02X", ann.secondary_byte);
                        std::string escaped_label;
                        escaped_label.reserve(ann.label.size());
                        for (char c : ann.label) {
                            if (c == '"') escaped_label += "\"\"";
                            else escaped_label += c;
                        }
                        std::cout << vzlab::trace::protocol_kind_name(ann.protocol) << ','
                                  << vzlab::trace::decode_event_kind_name(ann.kind) << ','
                                  << ann.start_time_ps << ','
                                  << ann.end_time_ps << ','
                                  << ann.start_sequence << ','
                                  << ann.end_sequence << ','
                                  << phex << ','
                                  << shex << ','
                                  << (ann.has_unknown_x ? 1 : 0) << ','
                                  << (ann.has_high_z ? 1 : 0) << ','
                                  << '"' << escaped_label << "\"\n";
                    }
                } else {
                    std::cout << "decoded " << annotations.size() << " " << proto << " annotations:\n";
                    for(size_t i = 0; i < annotations.size(); ++i) {
                        const auto& ann = annotations[i];
                        std::cout << "[" << i << "] [" << vzlab::trace::protocol_kind_name(ann.protocol) << "] "
                                  << vzlab::trace::decode_event_kind_name(ann.kind)
                                  << " @" << ann.start_time_ps << "ps.." << ann.end_time_ps << "ps"
                                  << " (seq " << ann.start_sequence << ".." << ann.end_sequence << ") "
                                  << ann.label;
                        if(ann.has_unknown_x) std::cout << " [X]";
                        if(ann.has_high_z) std::cout << " [Z]";
                        std::cout << '\n';
                    }
                }
                return 0;
            }
            throw vzlab::ipc::Error("unknown analyzer subcommand: "+sub);
        }
        if(arguments[0] == "fault") {
            if(arguments.size() < 2) throw vzlab::ipc::Error("usage: vzlabctl fault status|inject|clear");
            const std::string& sub = arguments[1];
            vzlab::control::Client client(socket);
            if(sub == "status") {
                vzlab::ipc::AnalyzerStatus st{};
                if(!vzlab::ipc::latest_analyzer_status(client.region(), st)) {
                    std::cout << "active_fault_mask=0x0 fault_generation=0\nno active faults\n";
                    return 0;
                }
                char hexbuf[32];
                std::snprintf(hexbuf, sizeof(hexbuf), "0x%016llX", static_cast<unsigned long long>(st.active_fault_mask));
                std::cout << "active_fault_mask=" << hexbuf << " fault_generation=" << st.fault_generation << '\n';
                if(st.active_fault_mask == 0) {
                    std::cout << "no active faults\n";
                } else {
                    for(uint32_t i = 0; i < vzlab::ipc::analyzer_max_nets; ++i) {
                        if(st.active_fault_mask & (1ULL << i)) {
                            const auto k = static_cast<vzlab::ipc::FaultKind>(st.net_fault_kind[i]);
                            std::cout << "net " << i << " (" << vzlab::trace::analyzer_net_name(i) << "): "
                                      << vzlab::ipc::fault_kind_name(k) << '\n';
                        }
                    }
                }
                return 0;
            }
            if(sub == "inject") {
                if(arguments.size() < 4) throw vzlab::ipc::Error("usage: vzlabctl fault inject <net> <kind> [--mask <val>]");
                uint32_t net = parse_net_argument(arguments[2]);
                auto kind_opt = vzlab::bench::parse_fault_kind_str(arguments[3]);
                if(!kind_opt) throw vzlab::ipc::Error("unknown fault kind: " + arguments[3]);
                uint64_t mask = 0xFFFFFFFFFFFFFFFFULL;
                for(size_t i = 4; i < arguments.size(); ++i) {
                    if(arguments[i] == "--mask" && i + 1 < arguments.size()) {
                        mask = number(arguments[++i]);
                    } else throw vzlab::ipc::Error("unknown fault inject option: " + arguments[i]);
                }
                vzlab::ipc::FaultConfig cfg{net, *kind_opt, mask};
                auto reply = client.command(vzlab::ipc::pack_fault_inject(cfg));
                std::cout << "generation=" << reply.generation << " request=" << reply.request_id
                          << " status=" << reply.status << " net=" << net
                          << " kind=" << vzlab::ipc::fault_kind_name(*kind_opt) << '\n';
                if(*reply.diagnostic) std::cerr << reply.diagnostic << '\n';
                return reply.status ? 1 : 0;
            }
            if(sub == "clear") {
                uint32_t net = 0xFFFFFFFFu;
                if(arguments.size() >= 3 && arguments[2] != "all") {
                    net = parse_net_argument(arguments[2]);
                }
                auto reply = client.command(vzlab::ipc::pack_fault_clear(net));
                std::cout << "generation=" << reply.generation << " request=" << reply.request_id
                          << " status=" << reply.status << " cleared_net=" << (net == 0xFFFFFFFFu ? "all" : std::to_string(net)) << '\n';
                if(*reply.diagnostic) std::cerr << reply.diagnostic << '\n';
                return reply.status ? 1 : 0;
            }
            throw vzlab::ipc::Error("unknown fault subcommand: " + sub);
        }
        if(arguments[0] == "workspace") {
            if(arguments.size() < 3) throw vzlab::ipc::Error("usage: vzlabctl workspace save|load <path.json>");
            const std::string& sub = arguments[1];
            const std::string& path = arguments[2];
            vzlab::control::Client client(socket);
            if(sub == "save") {
                vzlab::ipc::Snapshot sn{};
                // Nothing is readable for a moment while the only ready slot is being replaced.
                bool ready=client.snapshot(sn);
                for(unsigned n=0;n<100 && !ready;++n) { vzlab::ipc::wait(client.event(),10); ready=client.snapshot(sn); }
                if(!ready) throw vzlab::ipc::Error("failed to read snapshot from simulation");
                vzlab::ipc::AnalyzerStatus st{};
                vzlab::ipc::latest_analyzer_status(client.region(), st);
                vzlab::bench::WorkspaceConfig cfg{};
                cfg.schema_version = 1;
                cfg.profile = (sn.mode == 0) ? "pl" : ((sn.mode == 1) ? "arm" : "linux");
                cfg.switches = static_cast<uint8_t>(sn.signals[16].bits);
                cfg.buttons = static_cast<uint8_t>(sn.signals[17].bits);
                cfg.trigger = st.active_config;
                cfg.analyzer_armed = (st.state == vzlab::ipc::AnalyzerState::armed || st.state == vzlab::ipc::AnalyzerState::triggered);
                cfg.analyzer_freerun = (st.state == vzlab::ipc::AnalyzerState::freerun);
                cfg.channel_mask = st.active_config.channel_mask;
                for(uint32_t i = 0; i < vzlab::ipc::analyzer_max_nets; ++i) {
                    if(st.active_fault_mask & (1ULL << i)) {
                        vzlab::bench::FaultPresetEntry fe;
                        fe.net_id = i;
                        fe.kind = static_cast<vzlab::ipc::FaultKind>(st.net_fault_kind[i]);
                        fe.bit_mask = st.net_fault_mask[i] ? st.net_fault_mask[i] : 0xFFFFFFFFFFFFFFFFULL;
                        cfg.faults.push_back(fe);
                    }
                }
                std::string err;
                if(!vzlab::bench::save_workspace_file(path, cfg, err)) {
                    throw vzlab::ipc::Error("workspace save failed: " + err);
                }
                std::cout << "workspace saved: " << path << '\n';
                return 0;
            }
            if(sub == "load") {
                vzlab::bench::WorkspaceConfig cfg{};
                std::string err;
                if(!vzlab::bench::load_workspace_file(path, cfg, err)) {
                    throw vzlab::ipc::Error("workspace load failed: " + err);
                }
                auto check_reply = [](const vzlab::ipc::Message& reply, const char* context) {
                    if(reply.status != vzlab::ipc::Status::ok) {
                        std::string diag = *reply.diagnostic ? reply.diagnostic : "command failed";
                        throw vzlab::ipc::Error(std::string("workspace load ") + context + " failed: " + diag);
                    }
                };
                check_reply(client.command(vzlab::ipc::Op::inputs, cfg.switches, cfg.buttons), "inputs");
                check_reply(client.command(vzlab::ipc::pack_fault_clear(0xFFFFFFFFu)), "fault_clear");
                for(const auto& f : cfg.faults) {
                    check_reply(client.command(vzlab::ipc::pack_fault_inject({f.net_id, f.kind, f.bit_mask})), "fault_inject");
                }
                if(cfg.trigger.kind != vzlab::ipc::TriggerKind::none) {
                    vzlab::ipc::Message msg{};
                    vzlab::ipc::pack_analyzer_configure(msg, cfg.trigger);
                    check_reply(client.command(msg), "analyzer_configure");
                }
                if(cfg.analyzer_freerun) {
                    check_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::freerun, cfg.channel_mask)), "analyzer_freerun");
                } else if(cfg.analyzer_armed) {
                    check_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::arm, cfg.channel_mask)), "analyzer_arm");
                } else {
                    check_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::disarm, cfg.channel_mask)), "analyzer_disarm");
                }
                std::cout << "workspace loaded: " << path << " (" << cfg.faults.size() << " faults, profile=" << cfg.profile << ")\n";
                return 0;
            }
            throw vzlab::ipc::Error("unknown workspace subcommand: " + sub);
        }
        const std::map<std::string,vzlab::ipc::Op> operations{{"status",vzlab::ipc::Op::status},{"inputs",vzlab::ipc::Op::inputs},
            {"pause",vzlab::ipc::Op::pause},{"resume",vzlab::ipc::Op::resume},{"step",vzlab::ipc::Op::step},
            {"advance",vzlab::ipc::Op::advance},{"restart",vzlab::ipc::Op::restart},{"shutdown",vzlab::ipc::Op::shutdown},{"stop",vzlab::ipc::Op::server_stop},{"sda-drive",vzlab::ipc::Op::sda_drive}};
        const auto op=operations.at(arguments[0]);
        const size_t expected=op==vzlab::ipc::Op::inputs?3:op==vzlab::ipc::Op::advance || op==vzlab::ipc::Op::sda_drive?2:1;
        if(arguments.size()!=expected) throw vzlab::ipc::Error("wrong command argument count");
        const auto value=expected>1?(arguments[1]=="X"?2:arguments[1]=="Z"?3:number(arguments[1])):0;
        vzlab::control::Client client(socket); auto reply=client.command(op,value,expected>2?number(arguments[2]):0);
        std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
            <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
            <<(op==vzlab::ipc::Op::restart?" new_generation=":" extra=")<<reply.extra<<'\n';
        vzlab::ipc::Snapshot snapshot; bool snapshot_ready=false;
        if(op!=vzlab::ipc::Op::restart && op!=vzlab::ipc::Op::server_stop) {
            for(unsigned n=0;n<100 && !snapshot_ready;++n) {
                snapshot_ready=client.snapshot(snapshot) && (!reply.command_id || (snapshot.serial>=reply.value && snapshot.boundary>=reply.boundary));
                if(!snapshot_ready) vzlab::ipc::wait(client.event(),10);
            }
        }
        if(snapshot_ready) {
            std::cout<<"snapshot state="<<snapshot.state<<" time_ps="<<snapshot.time_ps<<" pid="<<snapshot.worker_pid<<" mode="<<snapshot.mode<<" cpus="<<vzlab::ipc::configured_cpus(snapshot)<<" qemu_pid="<<snapshot.qemu_pid<<" telemetry="<<snapshot.telemetry<<" dropped="<<snapshot.dropped<<'\n';
            const auto& u=snapshot.uart;
            std::cout<<"uart availability="<<u.state<<" epoch="<<u.generation<<" endpoint="<<u.endpoint
                <<" input_accepted="<<u.input_accepted<<" input_forwarded="<<u.input_forwarded<<" input_pending="<<u.input_pending<<" input_discarded="<<u.input_discarded
                <<" output_observed="<<u.output_observed<<" output_forwarded="<<u.output_forwarded<<" output_pending="<<u.output_pending<<" output_dropped="<<u.output_dropped<<'\n';
            for(size_t n=0;n<snapshot.signals.size();++n) std::cout<<"signal="<<n<<" bits="<<snapshot.signals[n].bits<<" x="<<snapshot.signals[n].x<<" z="<<snapshot.signals[n].z<<'\n';
            if(*snapshot.diagnostic)std::cout<<"diagnostic: "<<snapshot.diagnostic<<'\n';
        }
        if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
        return reply.status?vzlab::ipc::again==reply.status?2:1:0;
    } catch(const std::exception& e) { std::cerr<<"vzlabctl: "<<e.what()<<'\n'; return 1; }
}
