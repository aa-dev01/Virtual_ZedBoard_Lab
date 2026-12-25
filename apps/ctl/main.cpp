#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"
#include "bench/workspace.hpp"
#include "launch_info.hpp"
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string_view>
#include <unistd.h>

namespace {
uint64_t number(std::string_view text) {
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    const char* begin = text.data() + (hex ? 2 : 0);
    const char* end = text.data() + text.size();
    uint64_t n{};
    const auto r = std::from_chars(begin, end, n, hex ? 16 : 10);
    if (begin == end || r.ec != std::errc{} || r.ptr != end)
        throw vzlab::ipc::Error(hex ? "invalid hex unsigned integer" : "invalid unsigned integer");
    return n;
}

uint32_t number_u32(std::string_view text, const char* label) {
    const uint64_t v = number(text);
    if (v > std::numeric_limits<uint32_t>::max())
        throw vzlab::ipc::Error(std::string(label) + " exceeds uint32_t range");
    return static_cast<uint32_t>(v);
}

uint32_t parse_net_argument(const std::string& text) {
    if (auto opt = vzlab::trace::parse_analyzer_net(text)) return *opt;
    return number_u32(text, "net id");
}

vzlab::ipc::TriggerKind parse_trigger_kind(const std::string& text) {
    if (text == "rising_edge" || text == "rising") return vzlab::ipc::TriggerKind::rising_edge;
    if (text == "falling_edge" || text == "falling") return vzlab::ipc::TriggerKind::falling_edge;
    if (text == "any_edge" || text == "any") return vzlab::ipc::TriggerKind::any_edge;
    if (text == "value_eq" || text == "value") return vzlab::ipc::TriggerKind::value_eq;
    if (text == "has_unknown_x" || text == "unknown_x" || text == "x") return vzlab::ipc::TriggerKind::has_unknown_x;
    if (text == "has_high_z" || text == "high_z" || text == "z") return vzlab::ipc::TriggerKind::has_high_z;
    const uint64_t raw = number(text);
    if (raw > static_cast<uint64_t>(vzlab::ipc::TriggerKind::has_high_z))
        throw vzlab::ipc::Error("invalid trigger kind: " + text);
    return static_cast<vzlab::ipc::TriggerKind>(raw);
}

int print_reply(const vzlab::ipc::Message& r, const char* extra_key = "extra") {
    std::cout << "generation=" << r.generation << " request=" << r.request_id << " command=" << r.command_id
              << " status=" << r.status << " time_ps=" << r.time_ps << " boundary=" << r.boundary
              << ' ' << extra_key << '=' << r.extra << '\n';
    if (*r.diagnostic) std::cerr << r.diagnostic << '\n';
    return r.status ? 1 : 0;
}

int handle_analyzer(const std::filesystem::path& socket, const std::vector<std::string>& args) {
    if (args.size() < 2) throw vzlab::ipc::Error("missing analyzer subcommand (status|arm|freerun|disarm|clear|dump|decode)");
    vzlab::control::Client client(socket);
    const std::string& sub = args[1];
    if (sub == "status") {
        vzlab::ipc::AnalyzerStatus st{};
        bool ok = vzlab::ipc::latest_analyzer_status(client.region(), st);
        if (!ok) { vzlab::ipc::wait(client.event(), 10); ok = vzlab::ipc::latest_analyzer_status(client.region(), st); }
        if (!ok) { std::cerr << "vzlabctl: no analyzer status published yet\n"; return 1; }
        static constexpr std::array<const char*, 5> kNames{"disarmed", "freerun", "armed", "triggered", "captured"};
        const auto idx = static_cast<size_t>(st.state);
        std::cout << "analyzer state=" << (idx < kNames.size() ? kNames[idx] : "unknown")
                  << " total_events=" << st.total_events << " written_events=" << st.written_events
                  << " overwritten_events=" << st.overwritten_events << " dropped=" << st.dropped_after_freeze
                  << " trigger_hit=" << st.trigger_hit << " trigger_seq=" << st.trigger_sequence
                  << " trigger_time_ps=" << st.trigger_time_ps << " trigger_delta=" << st.trigger_delta
                  << " trigger_net=" << vzlab::trace::analyzer_net_name(st.trigger_net_id) << "(" << st.trigger_net_id << ")"
                  << " pause_triggered=" << st.pause_triggered << '\n';
        return 0;
    }
    if (sub == "arm") {
        vzlab::ipc::TriggerConfig cfg{};
        cfg.kind = vzlab::ipc::TriggerKind::rising_edge; cfg.net_id = 13; cfg.post_trigger_limit = 32;
        for (size_t i = 2; i < args.size(); ++i) {
            const std::string& opt = args[i];
            if (opt == "--net" && i + 1 < args.size()) cfg.net_id = parse_net_argument(args[++i]);
            else if (opt == "--kind" && i + 1 < args.size()) cfg.kind = parse_trigger_kind(args[++i]);
            else if (opt == "--mask" && i + 1 < args.size()) cfg.mask = number(args[++i]);
            else if ((opt == "--value" || opt == "--expected") && i + 1 < args.size()) cfg.expected = number(args[++i]);
            else if (opt == "--qual-net" && i + 1 < args.size()) { cfg.qual_enabled = 1; cfg.qual_net_id = parse_net_argument(args[++i]); }
            else if (opt == "--qual-mask" && i + 1 < args.size()) cfg.qual_mask = number(args[++i]);
            else if ((opt == "--qual-value" || opt == "--qual-expected") && i + 1 < args.size()) cfg.qual_expected = number(args[++i]);
            else if (opt == "--post" && i + 1 < args.size()) cfg.post_trigger_limit = number_u32(args[++i], "--post");
            else if (opt == "--channels" && i + 1 < args.size()) cfg.channel_mask = number(args[++i]);
            else if (opt == "--pause") cfg.pause_on_trigger = 1;
            else throw vzlab::ipc::Error("unknown or incomplete arm option: " + opt);
        }
        vzlab::ipc::Message msg{};
        vzlab::ipc::pack_analyzer_configure(msg, cfg);
        return print_reply(client.command(msg));
    }
    if (sub == "freerun") {
        uint64_t ch = 0xFFFFFFFFFFFFFFFFULL;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--channels" && i + 1 < args.size()) ch = number(args[++i]);
            else throw vzlab::ipc::Error("unknown freerun option: " + args[i]);
        }
        return print_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::freerun, ch)));
    }
    if (sub == "disarm") return print_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::disarm)));
    if (sub == "clear") return print_reply(client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::clear)));
    if (sub == "dump") {
        size_t limit = vzlab::ipc::analyzer_capacity;
        std::string csv_path;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--limit" && i + 1 < args.size()) limit = number(args[++i]);
            else if (args[i] == "--csv" && i + 1 < args.size()) csv_path = args[++i];
            else throw vzlab::ipc::Error("unknown dump option: " + args[i]);
        }
        std::vector<vzlab::ipc::EventSlot> events;
        const size_t count = vzlab::ipc::read_analyzer_events(client.region(), events, limit);
        if (!csv_path.empty()) {
            std::ofstream out(csv_path);
            if (!out.is_open()) throw vzlab::ipc::Error("failed to open csv file for writing");
            out << "index,sequence,time_ps,delta,net_id,net_name,flags,bits,x,z\n";
            for (size_t i = 0; i < count; ++i) {
                const auto& e = events[i];
                out << i << ',' << e.sequence << ',' << e.time_ps << ',' << e.local_delta << ',' << e.net_id << ','
                    << vzlab::trace::analyzer_net_name(e.net_id) << ',' << e.flags << ','
                    << e.value.bits << ',' << e.value.x << ',' << e.value.z << '\n';
            }
            std::cout << "dumped " << count << " events to " << csv_path << '\n';
        } else {
            std::cout << "read " << count << " analyzer events:\n";
            for (size_t i = 0; i < count; ++i) {
                const auto& e = events[i];
                std::cout << "[" << i << "] seq=" << e.sequence << " time=" << e.time_ps << "ps delta=" << e.local_delta
                          << " net=" << vzlab::trace::analyzer_net_name(e.net_id) << "(" << e.net_id << ")"
                          << " bits=0x" << std::hex << e.value.bits;
                if (e.value.x) std::cout << " x=0x" << e.value.x;
                if (e.value.z) std::cout << " z=0x" << e.value.z;
                std::cout << std::dec << ((e.flags & vzlab::ipc::event_flag_trigger_hit) ? " [TRIG]\n" : "\n");
            }
        }
        return 0;
    }
    if (sub == "decode") {
        if (args.size() < 3) throw vzlab::ipc::Error("missing protocol (spi|i2c|uart) for analyzer decode");
        const std::string& proto = args[2];
        size_t limit = 8192; uint64_t baud = 115200; uint32_t rx_net = 4; bool csv_out = false;
        for (size_t i = 3; i < args.size(); ++i) {
            if (args[i] == "--limit" && i + 1 < args.size()) limit = number(args[++i]);
            else if (args[i] == "--baud" && i + 1 < args.size()) baud = number(args[++i]);
            else if (args[i] == "--rx-net" && i + 1 < args.size()) rx_net = parse_net_argument(args[++i]);
            else if (args[i] == "--csv") csv_out = true;
            else throw vzlab::ipc::Error("unknown decode option: " + args[i]);
        }
        std::vector<vzlab::ipc::EventSlot> events;
        vzlab::ipc::read_analyzer_events(client.region(), events, limit);
        std::vector<vzlab::trace::DecodeAnnotation> anns;
        if (proto == "spi") anns = vzlab::trace::decode_spi(events, {});
        else if (proto == "i2c") anns = vzlab::trace::decode_i2c(events, {});
        else if (proto == "uart") {
            vzlab::trace::UartDecodeConfig cfg; cfg.rx_net = rx_net;
            if (baud > 0) cfg.bit_period_ps = 1'000'000'000'000ULL / baud;
            anns = vzlab::trace::decode_uart(events, cfg);
        } else throw vzlab::ipc::Error("unknown decode protocol: " + proto + " (expected spi|i2c|uart)");
        if (csv_out) {
            std::cout << "protocol,kind,start_ps,end_ps,start_seq,end_seq,primary_hex,secondary_hex,x,z,label\n";
            for (const auto& a : anns) {
                char phex[8], shex[8];
                std::snprintf(phex, sizeof(phex), "0x%02X", a.primary_byte);
                std::snprintf(shex, sizeof(shex), "0x%02X", a.secondary_byte);
                std::string esc; esc.reserve(a.label.size());
                for (char c : a.label) { if (c == '"') esc += "\"\""; else esc += c; }
                std::cout << vzlab::trace::protocol_kind_name(a.protocol) << ',' << vzlab::trace::decode_event_kind_name(a.kind)
                          << ',' << a.start_time_ps << ',' << a.end_time_ps << ',' << a.start_sequence << ',' << a.end_sequence
                          << ',' << phex << ',' << shex << ',' << (a.has_unknown_x ? 1 : 0) << ',' << (a.has_high_z ? 1 : 0)
                          << ",\"" << esc << "\"\n";
            }
        } else {
            std::cout << "decoded " << anns.size() << " " << proto << " annotations:\n";
            for (size_t i = 0; i < anns.size(); ++i) {
                const auto& a = anns[i];
                std::cout << "[" << i << "] [" << vzlab::trace::protocol_kind_name(a.protocol) << "] "
                          << vzlab::trace::decode_event_kind_name(a.kind) << " @" << a.start_time_ps << "ps.." << a.end_time_ps
                          << "ps (seq " << a.start_sequence << ".." << a.end_sequence << ") " << a.label
                          << (a.has_unknown_x ? " [X]" : "") << (a.has_high_z ? " [Z]" : "") << '\n';
            }
        }
        return 0;
    }
    throw vzlab::ipc::Error("unknown analyzer subcommand: " + sub);
}

int handle_fault(const std::filesystem::path& socket, const std::vector<std::string>& args) {
    if (args.size() < 2) throw vzlab::ipc::Error("usage: vzlabctl fault status|inject|clear");
    const std::string& sub = args[1];
    vzlab::control::Client client(socket);
    if (sub == "status") {
        vzlab::ipc::AnalyzerStatus st{};
        if (!vzlab::ipc::latest_analyzer_status(client.region(), st)) {
            std::cout << "active_fault_mask=0x0 fault_generation=0\nno active faults\n";
            return 0;
        }
        char hexbuf[32];
        std::snprintf(hexbuf, sizeof(hexbuf), "0x%016llX", static_cast<unsigned long long>(st.active_fault_mask));
        std::cout << "active_fault_mask=" << hexbuf << " fault_generation=" << st.fault_generation << '\n';
        if (st.active_fault_mask == 0) std::cout << "no active faults\n";
        else for (uint32_t i = 0; i < vzlab::ipc::analyzer_max_nets; ++i)
            if (st.active_fault_mask & (1ULL << i))
                std::cout << "net " << i << " (" << vzlab::trace::analyzer_net_name(i) << "): "
                          << vzlab::ipc::fault_kind_name(static_cast<vzlab::ipc::FaultKind>(st.net_fault_kind[i])) << '\n';
        return 0;
    }
    if (sub == "inject") {
        if (args.size() < 4) throw vzlab::ipc::Error("usage: vzlabctl fault inject <net> <kind> [--mask <val>]");
        const uint32_t net = parse_net_argument(args[2]);
        const auto kind = vzlab::bench::parse_fault_kind_str(args[3]);
        if (!kind) throw vzlab::ipc::Error("unknown fault kind: " + args[3]);
        uint64_t mask = 0xFFFFFFFFFFFFFFFFULL;
        for (size_t i = 4; i < args.size(); ++i) {
            if (args[i] == "--mask" && i + 1 < args.size()) mask = number(args[++i]);
            else throw vzlab::ipc::Error("unknown fault inject option: " + args[i]);
        }
        const auto r = client.command(vzlab::ipc::pack_fault_inject({net, *kind, mask}));
        std::cout << "generation=" << r.generation << " request=" << r.request_id << " status=" << r.status
                  << " net=" << net << " kind=" << vzlab::ipc::fault_kind_name(*kind) << '\n';
        if (*r.diagnostic) std::cerr << r.diagnostic << '\n';
        return r.status ? 1 : 0;
    }
    if (sub == "clear") {
        const uint32_t net = (args.size() >= 3 && args[2] != "all") ? parse_net_argument(args[2]) : 0xFFFFFFFFu;
        const auto r = client.command(vzlab::ipc::pack_fault_clear(net));
        std::cout << "generation=" << r.generation << " request=" << r.request_id << " status=" << r.status
                  << " cleared_net=" << (net == 0xFFFFFFFFu ? "all" : std::to_string(net)) << '\n';
        if (*r.diagnostic) std::cerr << r.diagnostic << '\n';
        return r.status ? 1 : 0;
    }
    throw vzlab::ipc::Error("unknown fault subcommand: " + sub);
}

int handle_workspace(const std::filesystem::path& socket, const std::vector<std::string>& args) {
    if (args.size() < 3) throw vzlab::ipc::Error("usage: vzlabctl workspace save|load <path.json>");
    const std::string& sub = args[1];
    const std::string& path = args[2];
    vzlab::control::Client client(socket);
    if (sub == "save") {
        vzlab::ipc::Snapshot sn{};
        if (!client.snapshot(sn)) throw vzlab::ipc::Error("failed to read snapshot from simulation");
        vzlab::bench::WorkspaceConfig cfg{};
        cfg.schema_version = 1;
        static constexpr std::array<const char*, 4> kModes{"pl", "arm", "dma", "smp"};
        cfg.profile = sn.mode < kModes.size() ? kModes[sn.mode] : "linux";
        cfg.switches = static_cast<uint8_t>(sn.signals[16].bits);
        cfg.buttons = static_cast<uint8_t>(sn.signals[17].bits);
        vzlab::ipc::AnalyzerStatus st{};
        if (vzlab::ipc::latest_analyzer_status(client.region(), st)) {
            cfg.trigger = st.active_config;
            cfg.analyzer_armed = (st.state == vzlab::ipc::AnalyzerState::armed || st.state == vzlab::ipc::AnalyzerState::triggered);
            cfg.analyzer_freerun = (st.state == vzlab::ipc::AnalyzerState::freerun);
            cfg.channel_mask = st.active_config.channel_mask;
            for (uint32_t i = 0; i < vzlab::ipc::analyzer_max_nets; ++i)
                if (st.active_fault_mask & (1ULL << i))
                    cfg.faults.push_back({i, static_cast<vzlab::ipc::FaultKind>(st.net_fault_kind[i]),
                                          st.net_fault_mask[i] ? st.net_fault_mask[i] : 0xFFFFFFFFFFFFFFFFULL});
        } else {
            std::cerr << "vzlabctl: warning: no analyzer status published yet; saving default analyzer state\n";
        }
        std::string err;
        if (!vzlab::bench::save_workspace_file(path, cfg, err)) throw vzlab::ipc::Error("workspace save failed: " + err);
        std::cout << "workspace saved: " << path << '\n';
        return 0;
    }
    if (sub == "load") {
        vzlab::bench::WorkspaceConfig cfg{}; std::string err;
        if (!vzlab::bench::load_workspace_file(path, cfg, err)) throw vzlab::ipc::Error("workspace load failed: " + err);
        auto check = [](const vzlab::ipc::Message& r, const char* ctx) {
            if (r.status != vzlab::ipc::Status::ok)
                throw vzlab::ipc::Error(std::string("workspace load ") + ctx + " failed: " + (*r.diagnostic ? r.diagnostic : "command failed"));
        };
        check(client.command(vzlab::ipc::Op::inputs, cfg.switches, cfg.buttons), "inputs");
        check(client.command(vzlab::ipc::pack_fault_clear(0xFFFFFFFFu)), "fault_clear");
        for (const auto& f : cfg.faults) check(client.command(vzlab::ipc::pack_fault_inject({f.net_id, f.kind, f.bit_mask})), "fault_inject");
        if (cfg.trigger.kind != vzlab::ipc::TriggerKind::none) {
            vzlab::ipc::Message msg{}; vzlab::ipc::pack_analyzer_configure(msg, cfg.trigger);
            check(client.command(msg), "analyzer_configure");
        }
        const auto subop = cfg.analyzer_freerun ? vzlab::ipc::AnalyzerSubop::freerun
                         : cfg.analyzer_armed   ? vzlab::ipc::AnalyzerSubop::arm : vzlab::ipc::AnalyzerSubop::disarm;
        const char* ctx = cfg.analyzer_freerun ? "analyzer_freerun" : cfg.analyzer_armed ? "analyzer_arm" : "analyzer_disarm";
        check(client.command(vzlab::ipc::pack_analyzer_control(subop, cfg.channel_mask)), ctx);
        std::cout << "workspace loaded: " << path << " (" << cfg.faults.size() << " faults, profile=" << cfg.profile << ")\n";
        return 0;
    }
    throw vzlab::ipc::Error("unknown workspace subcommand: " + sub);
}

struct SimpleOpSpec { std::string_view name; vzlab::ipc::Op op; size_t expected_args; };
constexpr std::array<SimpleOpSpec, 10> kSimpleOps{{
    {"status", vzlab::ipc::Op::status, 1}, {"inputs", vzlab::ipc::Op::inputs, 3},
    {"pause", vzlab::ipc::Op::pause, 1}, {"resume", vzlab::ipc::Op::resume, 1},
    {"step", vzlab::ipc::Op::step, 1}, {"advance", vzlab::ipc::Op::advance, 2},
    {"restart", vzlab::ipc::Op::restart, 1}, {"shutdown", vzlab::ipc::Op::shutdown, 1},
    {"stop", vzlab::ipc::Op::server_stop, 1}, {"sda-drive", vzlab::ipc::Op::sda_drive, 2},
}};

int handle_simple_op(const std::filesystem::path& socket, const std::vector<std::string>& args) {
    const SimpleOpSpec* spec = nullptr;
    for (const auto& e : kSimpleOps) if (e.name == args[0]) { spec = &e; break; }
    if (!spec) throw vzlab::ipc::Error("unknown command: " + args[0] + " (use --help)");
    if (args.size() != spec->expected_args) throw vzlab::ipc::Error("wrong command argument count");
    uint64_t value = 0;
    if (spec->expected_args > 1) {
        if (spec->op == vzlab::ipc::Op::sda_drive) {
            if (args[1] == "X") value = 2;
            else if (args[1] == "Z") value = 3;
            else if ((value = number(args[1])) > 3) throw vzlab::ipc::Error("invalid sda-drive value (expected 0|1|X|Z)");
        } else value = number(args[1]);
    }
    const uint64_t extra = spec->expected_args > 2 ? number(args[2]) : 0;
    vzlab::control::Client client(socket);
    const auto reply = client.command(spec->op, value, extra);
    std::cout << "generation=" << reply.generation << " request=" << reply.request_id << " command=" << reply.command_id
              << " status=" << reply.status << " time_ps=" << reply.time_ps << " boundary=" << reply.boundary
              << (spec->op == vzlab::ipc::Op::restart ? " new_generation=" : " extra=") << reply.extra << '\n';
    vzlab::ipc::Snapshot sn; bool ready = false;
    if (spec->op != vzlab::ipc::Op::restart && spec->op != vzlab::ipc::Op::server_stop) {
        for (unsigned n = 0; n < 100 && !ready; ++n) {
            ready = client.snapshot(sn) && (!reply.command_id || (sn.serial >= reply.value && sn.boundary >= reply.boundary));
            if (!ready) vzlab::ipc::wait(client.event(), 10);
        }
    }
    if (ready) {
        std::cout << "snapshot state=" << sn.state << " time_ps=" << sn.time_ps << " pid=" << sn.worker_pid
                  << " mode=" << sn.mode << " cpus=" << vzlab::ipc::configured_cpus(sn) << " qemu_pid=" << sn.qemu_pid
                  << " telemetry=" << sn.telemetry << " dropped=" << sn.dropped << '\n';
        const auto& u = sn.uart;
        std::cout << "uart availability=" << u.state << " epoch=" << u.generation << " endpoint=" << u.endpoint
                  << " input_accepted=" << u.input_accepted << " input_forwarded=" << u.input_forwarded
                  << " input_pending=" << u.input_pending << " input_discarded=" << u.input_discarded
                  << " output_observed=" << u.output_observed << " output_forwarded=" << u.output_forwarded
                  << " output_pending=" << u.output_pending << " output_dropped=" << u.output_dropped << '\n';
        for (size_t n = 0; n < sn.signals.size(); ++n)
            std::cout << "signal=" << n << " bits=" << sn.signals[n].bits << " x=" << sn.signals[n].x << " z=" << sn.signals[n].z << '\n';
        if (*sn.diagnostic) std::cout << "diagnostic: " << sn.diagnostic << '\n';
    }
    if (*reply.diagnostic) std::cerr << reply.diagnostic << '\n';
    return reply.status ? (vzlab::ipc::again == reply.status ? 2 : 1) : 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--launch-info") return launch_info::describe();
        std::filesystem::path socket = "/tmp/vzlab-" + std::to_string(getuid()) + ".sock";
        std::filesystem::path worker = vzlab::installed_path(VZLAB_WORKER);
        std::filesystem::path model = vzlab::installed_path(VZLAB_WORKER_MODEL);
        vzlab::control::ArmConfig arm;
#ifdef VZLAB_ARM_ENABLED
        arm.qemu = VZLAB_QEMU; arm.firmware = VZLAB_ARM_FIRMWARE; arm.hardware = VZLAB_ARM_HARDWARE;
#endif
        [[maybe_unused]] bool model_given = false, firmware_given = false, hardware_given = false, gem_mode_given = false;
        struct PathOpt { std::string_view flag; std::filesystem::path* dst; bool* given; const char* err; };
        const std::array<PathOpt, 15> path_opts{{
            {"--i2c-model", &arm.i2c_model, nullptr, "missing I2C option value"},
            {"--i2c-device", &arm.i2c_device, nullptr, "missing I2C option value"},
            {"--spi-model", &arm.spi_model, nullptr, "missing SPI option value"},
            {"--spi-device", &arm.spi_device, nullptr, "missing SPI option value"},
            {"--dma-model", &arm.dma_model, nullptr, "missing DMA model"},
            {"--linux-image", &arm.kernel, nullptr, "missing Linux option value"},
            {"--guest-dtb", &arm.guest_dtb, nullptr, "missing Linux option value"},
            {"--initramfs", &arm.initramfs, nullptr, "missing Linux option value"},
            {"--qemu", &arm.qemu, nullptr, "missing ARM option value"},
            {"--firmware", &arm.firmware, &firmware_given, "missing ARM option value"},
            {"--hardware", &arm.hardware, &hardware_given, "missing ARM option value"},
            {"--arm-evidence", &arm.evidence, nullptr, "missing ARM option value"},
            {"--socket", &socket, nullptr, "missing option value"},
            {"--worker", &worker, nullptr, "missing option value"},
            {"--model", &model, &model_given, "missing option value"},
        }};
        std::vector<std::string> arguments;
        for (int n = 1; n < argc; ++n) {
            const std::string_view arg = argv[n];
            if (arg == "--gem") { arm.enabled = arm.linux_profile = arm.gem_profile = true; continue; }
            if (arg == "--gem-mode") {
                if (++n == argc) throw vzlab::ipc::Error("missing GEM mode");
                const std::string mode = argv[n];
                if (mode != "auto" && mode != "tap" && mode != "socketpair" && mode != "switch")
                    throw vzlab::ipc::Error("invalid GEM mode (expected auto|tap|socketpair|switch)");
                arm.gem_mode = mode; gem_mode_given = true; continue;
            }
            if (arg == "--gem-echo") { arm.gem_echo = true; continue; }
            if (arg == "--i2c") { arm.enabled = arm.linux_profile = arm.i2c_profile = true; continue; }
            if (arg == "--spi") { arm.enabled = arm.linux_profile = arm.spi_profile = true; continue; }
            if (arg == "--uart-pty") { arm.uart_pty = true; continue; }
            if (arg == "--arm") { arm.enabled = true; continue; }
            if (arg == "--smp") { arm.enabled = arm.linux_profile = arm.dma_profile = arm.smp_profile = true; continue; }
            if (arg == "--dma") { arm.enabled = arm.linux_profile = arm.dma_profile = true; continue; }
            if (arg == "--linux") { arm.enabled = arm.linux_profile = true; continue; }
            bool matched = false;
            for (const auto& o : path_opts) {
                if (arg == o.flag) {
                    if (++n == argc) throw vzlab::ipc::Error(o.err);
                    *o.dst = argv[n];
                    if (o.given) *o.given = true;
                    matched = true;
                    break;
                }
            }
            if (!matched) arguments.emplace_back(arg);
        }
        if (arguments.empty() || arguments[0] == "--help") {
            std::cout << "vzlabctl [--socket PATH] serve [--worker FILE] [--model FILE]\n"
                "vzlabctl [--socket PATH] --arm [--arm-evidence DIR] serve [--uart-pty]\n"
                "vzlabctl [--socket PATH] --linux|--dma|--smp|--spi|--i2c|--gem [--gem-mode auto|tap|socketpair|switch] [--gem-echo] [--arm-evidence DIR] serve\n"
                "vzlabctl [--socket PATH] status|pause|resume|step|advance CYCLES|inputs SWITCHES BUTTONS|sda-drive 0|1|X|Z|analyzer status|arm|freerun|disarm|clear|dump|decode|fault status|inject|clear|workspace save|load|restart|shutdown|stop\n"
                "vzlabctl analyzer decode <spi|i2c|uart> [--limit N] [--baud B] [--rx-net NET] [--csv]\n"
                "vzlabctl fault status\n"
                "vzlabctl fault inject <net> <stuck0|stuck1|x|z|invert> [--mask <val>]\n"
                "vzlabctl fault clear [<net>|all]\n"
                "vzlabctl workspace save <path.json>\n"
                "vzlabctl workspace load <path.json>\n";
            return 0;
        }
        if ((!arm.i2c_model.empty() || !arm.i2c_device.empty()) && !arm.i2c_profile) throw vzlab::ipc::Error("I2C overrides require --i2c");
        if ((arm.i2c_profile && arm.spi_profile) || (arm.gem_profile && (arm.i2c_profile || arm.spi_profile || arm.dma_profile || arm.smp_profile)))
            throw vzlab::ipc::Error("select one finite guest peripheral demo per session");
        if ((!arm.spi_model.empty() || !arm.spi_device.empty()) && !arm.spi_profile) throw vzlab::ipc::Error("SPI overrides require --spi");
        if (!arm.dma_model.empty() && !arm.dma_profile) throw vzlab::ipc::Error("--dma-model requires --dma");
        if ((gem_mode_given || arm.gem_echo) && !arm.gem_profile) throw vzlab::ipc::Error("--gem-mode and --gem-echo require --gem");
        if (arm.uart_pty && !arm.enabled) throw vzlab::ipc::Error("--uart-pty requires an ARM-family session");

        if (arguments[0] == "serve") {
            if (arm.enabled) {
#ifdef VZLAB_ARM_ENABLED
                if (!model_given) model = VZLAB_ARM_MODEL;
#else
                throw vzlab::ipc::Error("ARM/PL is optional; explicitly bootstrap and enable VZLAB_ARM");
#endif
            }
            if (arm.linux_profile) {
#ifdef VZLAB_LINUX_ENABLED
                if (!firmware_given) arm.firmware = VZLAB_LINUX_BOOT;
                if (!hardware_given) arm.hardware = VZLAB_LINUX_HARDWARE;
                if (arm.kernel.empty()) arm.kernel = VZLAB_LINUX_IMAGE;
                if (arm.guest_dtb.empty()) arm.guest_dtb = VZLAB_LINUX_GUEST_DTB;
                if (arm.initramfs.empty()) arm.initramfs = VZLAB_LINUX_INITRAMFS;
#else
                throw vzlab::ipc::Error("Linux is optional; explicitly bootstrap and enable VZLAB_LINUX");
#endif
            }
            if (arm.dma_profile) {
#ifdef VZLAB_DMA_ENABLED
                if (arm.dma_model.empty()) arm.dma_model = VZLAB_DMA_MODEL;
                if (!hardware_given) arm.hardware = VZLAB_DMA_HARDWARE;
                if (arm.kernel == VZLAB_LINUX_IMAGE) arm.kernel = VZLAB_DMA_IMAGE;
                if (arm.guest_dtb == VZLAB_LINUX_GUEST_DTB) arm.guest_dtb = VZLAB_DMA_GUEST_DTB;
                if (arm.initramfs == VZLAB_LINUX_INITRAMFS) arm.initramfs = VZLAB_DMA_INITRAMFS;
#else
                throw vzlab::ipc::Error("DMA is optional; explicitly bootstrap and enable VZLAB_DMA");
#endif
            }
            if (arm.smp_profile) {
#ifdef VZLAB_SMP_ENABLED
                if (!hardware_given) arm.hardware = VZLAB_SMP_HARDWARE;
                if (!firmware_given) arm.firmware = VZLAB_SMP_BOOT;
                if (arm.kernel == VZLAB_DMA_IMAGE) arm.kernel = VZLAB_SMP_IMAGE;
                if (arm.guest_dtb == VZLAB_DMA_GUEST_DTB) arm.guest_dtb = VZLAB_SMP_GUEST_DTB;
                if (arm.initramfs == VZLAB_DMA_INITRAMFS) arm.initramfs = VZLAB_SMP_INITRAMFS;
#else
                throw vzlab::ipc::Error("SMP is optional; explicitly bootstrap and enable VZLAB_SMP");
#endif
            }
            if (arm.spi_profile) {
#ifdef VZLAB_SPI_ENABLED
                if (arm.spi_model.empty()) arm.spi_model = VZLAB_SPI_MODEL;
                if (arm.spi_device.empty()) arm.spi_device = VZLAB_SPI_DEVICE;
                if (arm.guest_dtb == VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb == VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb == VZLAB_SMP_GUEST_DTB
#endif
                ) arm.guest_dtb = arm.smp_profile ? VZLAB_SPI_SMP_DTB : VZLAB_SPI_SINGLE_DTB;
                if (arm.initramfs == VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs == VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs == VZLAB_SMP_INITRAMFS
#endif
                ) arm.initramfs = VZLAB_SPI_INITRAMFS;
#else
                throw vzlab::ipc::Error("SPI is optional; configure VZLAB_SPI=ON");
#endif
            }
            if (arm.i2c_profile) {
#ifdef VZLAB_I2C_ENABLED
                if (arm.i2c_model.empty()) arm.i2c_model = VZLAB_I2C_MODEL;
                if (arm.i2c_device.empty()) arm.i2c_device = VZLAB_I2C_DEVICE;
                if (arm.guest_dtb == VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb == VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb == VZLAB_SMP_GUEST_DTB
#endif
                ) arm.guest_dtb = arm.smp_profile ? VZLAB_I2C_SMP_DTB : VZLAB_I2C_SINGLE_DTB;
                if (arm.initramfs == VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs == VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs == VZLAB_SMP_INITRAMFS
#endif
                ) arm.initramfs = VZLAB_I2C_INITRAMFS;
#else
                throw vzlab::ipc::Error("I2C is optional; configure VZLAB_I2C=ON");
#endif
            }
            if (arm.gem_profile) {
#ifdef VZLAB_GEM_LINUX_ENABLED
                if (!hardware_given) arm.hardware = VZLAB_GEM_HARDWARE;
                if (arm.kernel.empty() || arm.kernel == VZLAB_LINUX_IMAGE) arm.kernel = VZLAB_GEM_IMAGE;
                if (arm.guest_dtb.empty() || arm.guest_dtb == VZLAB_LINUX_GUEST_DTB) arm.guest_dtb = VZLAB_GEM_GUEST_DTB;
                if (arm.initramfs.empty() || arm.initramfs == VZLAB_LINUX_INITRAMFS) arm.initramfs = VZLAB_GEM_INITRAMFS;
#else
                throw vzlab::ipc::Error("GEM Linux profile is optional; configure VZLAB_GEM_LINUX=ON");
#endif
            }
            return vzlab::control::supervise(socket, worker, model, arm);
        }

        using Handler = int (*)(const std::filesystem::path&, const std::vector<std::string>&);
        constexpr std::array<std::pair<std::string_view, Handler>, 3> kSubcommands{{
            {"analyzer", handle_analyzer}, {"fault", handle_fault}, {"workspace", handle_workspace},
        }};
        for (const auto& [name, fn] : kSubcommands) if (arguments[0] == name) return fn(socket, arguments);
        return handle_simple_op(socket, arguments);
    } catch (const std::exception& e) {
        std::cerr << "vzlabctl: " << e.what() << '\n';
        return 1;
    }
}
