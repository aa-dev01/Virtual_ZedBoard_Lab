#include "control/client.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/transport.hpp"

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <poll.h>
#include <string>
#include <string_view>

namespace {
using namespace vzlab::ipc;

uint64_t parse_u64(std::string_view t) {
    uint64_t v = 0;
    const int base = (t.starts_with("0x") || t.starts_with("0X")) ? 16 : 10;
    const char* b = base == 16 ? t.data() + 2 : t.data();
    const auto r = std::from_chars(b, t.data() + t.size(), v, base);
    if (r.ec != std::errc{} || r.ptr != t.data() + t.size()) throw Error("invalid integer: " + std::string(t));
    return v;
}
FaultKind parse_fault(std::string_view s) {
    if (s == "stuck0") return FaultKind::stuck_0;
    if (s == "stuck1") return FaultKind::stuck_1;
    if (s == "x") return FaultKind::force_x;
    if (s == "z") return FaultKind::open_z;
    if (s == "invert") return FaultKind::invert;
    throw Error("unknown fault kind: " + std::string(s));
}
uint8_t parse_port(std::string_view s) {
    if (s == "detached" || s == "none") return kPmodPortDetached;
    if (s == "JA" || s == "ja" || s == "0") return 0u;
    if (s == "JB" || s == "jb" || s == "1") return 1u;
    if (s == "JC" || s == "jc" || s == "2") return 2u;
    if (s == "JD" || s == "jd" || s == "3") return 3u;
    throw Error("invalid pmod_ssd port: " + std::string(s));
}
void print_json(const Snapshot& snap, bool vis_ok, const BoardVisualState& vst) {
    std::cout << "{\"generation\":" << snap.generation << ",\"state\":" << unsigned(snap.state)
              << ",\"time_ps\":" << snap.time_ps << ",\"cycles\":" << (snap.time_ps / 10000ULL)
              << ",\"boundary\":" << snap.boundary << ",\"switches\":" << snap.signals[16].bits
              << ",\"buttons\":" << snap.signals[17].bits << ",\"leds\":" << snap.signals[18].bits
              << ",\"visual_attached\":" << (vis_ok ? "true" : "false") << ",\"visual_epoch\":" << vst.epoch
              << ",\"visual_time_ps\":" << vst.sim_time_ps << ",\"led_duty_q16\":[";
    for (std::size_t i = 0; i < kBoardLedCount; ++i) std::cout << (i ? "," : "") << unsigned(vst.led_duty_q16[i]);
    std::cout << "],\"pmod_pins\":[";
    for (std::size_t i = 0; i < kPmodPinCount; ++i) {
        const auto& p = vst.pmod_pins[i];
        std::cout << (i ? "," : "") << "{\"dir\":" << unsigned(p.direction) << ",\"level\":" << unsigned(p.level)
                  << ",\"fault\":" << unsigned(p.fault) << ",\"activity\":" << unsigned(p.activity_q8) << '}';
    }
    std::cout << "],\"pmod_ssd\":{\"port\":" << unsigned(vst.pmod_ssd.port)
              << ",\"dual_port\":" << unsigned(vst.pmod_ssd.dual_port)
              << ",\"flags\":" << unsigned(vst.pmod_ssd.flags)
              << ",\"visual_valid\":" << ((vst.flags & kVisualFlagPmodSsdValid) ? "true" : "false")
              << ",\"digit_seg_mask\":[" << unsigned(vst.pmod_ssd.digit_seg_mask[0]) << ','
              << unsigned(vst.pmod_ssd.digit_seg_mask[1]) << "],\"seg_glow_q8\":[";
    for (std::size_t i = 0; i < vst.pmod_ssd.seg_glow_q8.size(); ++i)
        std::cout << (i ? "," : "") << unsigned(vst.pmod_ssd.seg_glow_q8[i]);
    std::cout << "]}}\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) { std::cerr << "usage: vzlab-user-rtl-probe <socket> <action> [args...]\n"; return 2; }
        const std::string_view act = argv[2];
        vzlab::control::Client client{std::filesystem::path(argv[1])};
        VisualMapping vis{}; std::string verr;
        const uint32_t vgen = visual_generation_tag(client.generation());
        const bool vis_ok = vgen != 0u && request_board_visual_shared(client.socket(), vgen, vis, 1000, verr);

        Message ack{};
        if (act == "status") ack = client.command(Op::status);
        else if (act == "resume") ack = client.command(Op::resume);
        else if (act == "pause") ack = client.command(Op::pause);
        else if (act == "analyzer_arm") ack = client.command(pack_analyzer_control(AnalyzerSubop::arm));
        else if (act == "analyzer_disarm") ack = client.command(pack_analyzer_control(AnalyzerSubop::disarm));
        else if (act == "inputs") { if (argc != 5) throw Error("inputs <sw> <btn>"); ack = client.command(Op::inputs, parse_u64(argv[3]), parse_u64(argv[4])); }
        else if (act == "advance") { if (argc != 4) throw Error("advance <cycles>"); ack = client.command(Op::advance, parse_u64(argv[3])); }
        else if (act == "step") {
            if (argc != 4) throw Error("step <n>");
            const uint64_t n = parse_u64(argv[3]);
            if (n == 0) ack = client.command(Op::status);
            for (uint64_t i = 0; i < n; ++i) { ack = client.command(Op::step); if (ack.status != Status::ok) break; }
        } else if (act == "pacing") {
            if (argc < 4) throw Error("pacing <max|realtime|hz <v>|raw <ver> <mode> <hz>>");
            const std::string_view m = argv[3]; SimPacingCommand cmd{};
            if (m == "max" && argc == 4) { cmd.mode = uint8_t(SimPacingMode::MaxSpeed); }
            else if ((m == "realtime" || m == "1x") && argc == 4) { cmd.mode = uint8_t(SimPacingMode::RealTime1x); cmd.target_hz = 100'000'000ULL; }
            else if (m == "hz" && argc == 5) { cmd.mode = uint8_t(SimPacingMode::TargetHz); cmd.target_hz = parse_u64(argv[4]); }
            else if (m == "raw" && argc == 7) { cmd.version = uint16_t(parse_u64(argv[4])); cmd.mode = uint8_t(parse_u64(argv[5])); cmd.target_hz = parse_u64(argv[6]); }
            else throw Error("invalid pacing args");
            ack = client.command(pack_sim_pacing_set(cmd));
        } else if (act == "fault_inject") {
            if (argc != 6) throw Error("fault_inject <net> <kind> <mask>");
            const uint64_t nr = parse_u64(argv[3]);
            if (nr > std::numeric_limits<uint32_t>::max()) throw Error("net out of range");
            ack = client.command(pack_fault_inject({uint32_t(nr), parse_fault(argv[4]), parse_u64(argv[5])}));
        } else if (act == "fault_clear") {
            if (argc != 4) throw Error("fault_clear <net|all>");
            uint32_t net = 0xFFFFFFFFu;
            if (std::string_view(argv[3]) != "all") {
                const uint64_t nr = parse_u64(argv[3]);
                if (nr > std::numeric_limits<uint32_t>::max()) throw Error("net out of range");
                net = uint32_t(nr);
            }
            ack = client.command(pack_fault_clear(net));
        } else if (act == "pmod_ssd") {
            if (argc < 4 || argc > 5) throw Error("pmod_ssd <port> [dual]");
            PmodSsdCommand cmd{}; cmd.port = parse_port(argv[3]); cmd.dual_port = argc == 5 ? parse_port(argv[4]) : kPmodPortDetached;
            ack = client.command(pack_pmod_ssd_set(cmd));
        } else throw Error("unknown action: " + std::string(act));

        if (ack.status != Status::ok) { std::cerr << "command failed status=" << ack.status << " diag=" << ack.diagnostic << '\n'; return 1; }
        Snapshot snap{}; bool ok = false;
        for (unsigned i = 0; i < 200 && !ok; ++i) {
            ok = client.snapshot(snap) && (!ack.command_id || (snap.serial >= ack.value && snap.boundary >= ack.boundary));
            if (!ok) wait(client.event(), 10);
        }
        if (!ok) throw Error("snapshot synchronization timeout");
        BoardVisualState vst{};
        if (vis_ok && vis.region) {
            bool vok = false;
            for (unsigned i = 0; i < 200 && !vok; ++i) {
                vok = read_board_visual(*vis.region, vst) && vst.generation == vgen && vst.sim_time_ps >= snap.time_ps;
                if (!vok) poll(nullptr, 0, 5);
            }
            if (!vok) throw Error("visual synchronization timeout");
        }
        print_json(snap, vis_ok, vst);
        return 0;
    } catch (const std::exception& e) { std::cerr << "vzlab-user-rtl-probe: " << e.what() << '\n'; return 1; }
}
