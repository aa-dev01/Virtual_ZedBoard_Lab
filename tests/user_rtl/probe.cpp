#include "control/client.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/transport.hpp"

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <poll.h>
#include <string>
#include <vector>

namespace {

uint64_t parse_u64(const std::string& text) {
    uint64_t val = 0;
    const int base = (text.starts_with("0x") || text.starts_with("0X")) ? 16 : 10;
    const char* begin = base == 16 ? text.data() + 2 : text.data();
    const char* end = text.data() + text.size();
    const auto res = std::from_chars(begin, end, val, base);
    if (res.ec != std::errc{} || res.ptr != end) {
        throw vzlab::ipc::Error("invalid integer: " + text);
    }
    return val;
}

vzlab::ipc::FaultKind parse_fault_kind(const std::string& s) {
    if (s == "stuck0") return vzlab::ipc::FaultKind::stuck_0;
    if (s == "stuck1") return vzlab::ipc::FaultKind::stuck_1;
    if (s == "x") return vzlab::ipc::FaultKind::force_x;
    if (s == "z") return vzlab::ipc::FaultKind::open_z;
    if (s == "invert") return vzlab::ipc::FaultKind::invert;
    throw vzlab::ipc::Error("unknown fault kind: " + s);
}

void print_json(const vzlab::ipc::Snapshot& snap,
                bool visual_attached,
                const vzlab::ipc::BoardVisualState& vst) {
    std::cout << "{\"generation\":" << snap.generation
              << ",\"state\":" << static_cast<unsigned>(snap.state)
              << ",\"time_ps\":" << snap.time_ps
              << ",\"cycles\":" << (snap.time_ps / 10000ULL)
              << ",\"boundary\":" << snap.boundary
              << ",\"switches\":" << snap.signals[16].bits
              << ",\"buttons\":" << snap.signals[17].bits
              << ",\"leds\":" << snap.signals[18].bits
              << ",\"visual_attached\":" << (visual_attached ? "true" : "false")
              << ",\"visual_epoch\":" << vst.epoch
              << ",\"visual_time_ps\":" << vst.sim_time_ps
              << ",\"led_duty_q16\":[";
    for (std::size_t i = 0; i < vzlab::ipc::kBoardLedCount; ++i) {
        if (i > 0) std::cout << ',';
        std::cout << static_cast<unsigned>(vst.led_duty_q16[i]);
    }
    std::cout << "],\"pmod_pins\":[";
    for (std::size_t i = 0; i < vzlab::ipc::kPmodPinCount; ++i) {
        if (i > 0) std::cout << ',';
        const auto& p = vst.pmod_pins[i];
        std::cout << "{\"dir\":" << static_cast<unsigned>(p.direction)
                  << ",\"level\":" << static_cast<unsigned>(p.level)
                  << ",\"fault\":" << static_cast<unsigned>(p.fault)
                  << ",\"activity\":" << static_cast<unsigned>(p.activity_q8) << '}';
    }
    std::cout << "],\"pmod_ssd\":{\"port\":" << static_cast<unsigned>(vst.pmod_ssd.port)
              << ",\"dual_port\":" << static_cast<unsigned>(vst.pmod_ssd.dual_port)
              << ",\"flags\":" << static_cast<unsigned>(vst.pmod_ssd.flags)
              << ",\"visual_valid\":" << (((vst.flags & vzlab::ipc::kVisualFlagPmodSsdValid) != 0u) ? "true" : "false")
              << ",\"digit_seg_mask\":[" << static_cast<unsigned>(vst.pmod_ssd.digit_seg_mask[0])
              << ',' << static_cast<unsigned>(vst.pmod_ssd.digit_seg_mask[1]) << ']'
              << ",\"seg_glow_q8\":[";
    for (std::size_t i = 0; i < vst.pmod_ssd.seg_glow_q8.size(); ++i) {
        if (i > 0) std::cout << ',';
        std::cout << static_cast<unsigned>(vst.pmod_ssd.seg_glow_q8[i]);
    }
    std::cout << "]}}\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            std::cerr << "usage: vzlab-user-rtl-probe <socket> status|resume|pause|inputs <sw> <btn>|step <n>|advance <cycles>|pacing <max|realtime|hz <v>|raw <ver> <mode> <hz>>|analyzer_arm|analyzer_disarm|fault_inject <net> <kind> <mask>|fault_clear <net|all>|pmod_ssd <port> [dual]\n";
            return 2;
        }
        const std::filesystem::path socket_path = argv[1];
        const std::string action = argv[2];

        vzlab::control::Client client(socket_path);
        vzlab::ipc::VisualMapping visual{};
        std::string verr;
        const uint32_t vgen = vzlab::ipc::visual_generation_tag(client.generation());
        const bool visual_attached =
            vgen != 0u && vzlab::ipc::request_board_visual_shared(client.socket(), vgen, visual, 1000, verr);

        vzlab::ipc::Message ack{};
        if (action == "status") {
            ack = client.command(vzlab::ipc::Op::status);
        } else if (action == "resume") {
            ack = client.command(vzlab::ipc::Op::resume);
        } else if (action == "pause") {
            ack = client.command(vzlab::ipc::Op::pause);
        } else if (action == "analyzer_arm") {
            ack = client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::arm));
        } else if (action == "analyzer_disarm") {
            ack = client.command(vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::disarm));
        } else if (action == "pacing") {
            if (argc < 4) throw vzlab::ipc::Error("pacing requires <max|realtime|hz <val>|raw <ver> <mode> <hz>>");
            const std::string mode_str = argv[3];
            vzlab::ipc::SimPacingCommand cmd{};
            if (mode_str == "max") {
                if (argc != 4) throw vzlab::ipc::Error("pacing max takes no extra args");
                cmd.mode = static_cast<uint8_t>(vzlab::ipc::SimPacingMode::MaxSpeed);
                cmd.target_hz = 0u;
            } else if (mode_str == "realtime" || mode_str == "1x") {
                if (argc != 4) throw vzlab::ipc::Error("pacing realtime takes no extra args");
                cmd.mode = static_cast<uint8_t>(vzlab::ipc::SimPacingMode::RealTime1x);
                cmd.target_hz = 100'000'000ULL;
            } else if (mode_str == "hz") {
                if (argc != 5) throw vzlab::ipc::Error("pacing hz requires <hz>");
                cmd.mode = static_cast<uint8_t>(vzlab::ipc::SimPacingMode::TargetHz);
                cmd.target_hz = parse_u64(argv[4]);
            } else if (mode_str == "raw") {
                if (argc != 7) throw vzlab::ipc::Error("pacing raw requires <version> <mode> <target_hz>");
                cmd.version = static_cast<uint16_t>(parse_u64(argv[4]));
                cmd.mode = static_cast<uint8_t>(parse_u64(argv[5]));
                cmd.target_hz = parse_u64(argv[6]);
            } else {
                throw vzlab::ipc::Error("unknown pacing mode: " + mode_str);
            }
            ack = client.command(vzlab::ipc::pack_sim_pacing_set(cmd));
        } else if (action == "inputs") {
            if (argc != 5) throw vzlab::ipc::Error("inputs requires <sw> <btn>");
            ack = client.command(vzlab::ipc::Op::inputs, parse_u64(argv[3]), parse_u64(argv[4]));
        } else if (action == "step") {
            if (argc != 4) throw vzlab::ipc::Error("step requires <count>");
            const uint64_t count = parse_u64(argv[3]);
            for (uint64_t i = 0; i < count; ++i) {
                ack = client.command(vzlab::ipc::Op::step);
                if (ack.status != vzlab::ipc::Status::ok) break;
            }
            if (count == 0) ack = client.command(vzlab::ipc::Op::status);
        } else if (action == "advance") {
            if (argc != 4) throw vzlab::ipc::Error("advance requires <cycles>");
            ack = client.command(vzlab::ipc::Op::advance, parse_u64(argv[3]));
        } else if (action == "fault_inject") {
            if (argc != 6) throw vzlab::ipc::Error("fault_inject requires <net> <kind> <mask>");
            const uint64_t net_raw = parse_u64(argv[3]);
            if (net_raw > std::numeric_limits<uint32_t>::max()) {
                throw vzlab::ipc::Error("fault net id out of uint32_t range");
            }
            vzlab::ipc::FaultConfig cfg{
                static_cast<uint32_t>(net_raw),
                parse_fault_kind(argv[4]),
                parse_u64(argv[5]),
            };
            ack = client.command(vzlab::ipc::pack_fault_inject(cfg));
        } else if (action == "fault_clear") {
            if (argc != 4) throw vzlab::ipc::Error("fault_clear requires <net|all>");
            uint32_t net = 0xFFFFFFFFu;
            if (std::string(argv[3]) != "all") {
                const uint64_t net_raw = parse_u64(argv[3]);
                if (net_raw > std::numeric_limits<uint32_t>::max()) {
                    throw vzlab::ipc::Error("fault net id out of uint32_t range");
                }
                net = static_cast<uint32_t>(net_raw);
            }
            ack = client.command(vzlab::ipc::pack_fault_clear(net));
        } else if (action == "pmod_ssd") {
            if (argc < 4 || argc > 5) {
                throw vzlab::ipc::Error("pmod_ssd requires <port|detached> [dual_port]");
            }
            auto parse_port_arg = [](const std::string& s) -> uint8_t {
                if (s == "detached" || s == "none") return vzlab::ipc::kPmodPortDetached;
                if (s == "JA" || s == "ja" || s == "0") return 0u;
                if (s == "JB" || s == "jb" || s == "1") return 1u;
                if (s == "JC" || s == "jc" || s == "2") return 2u;
                if (s == "JD" || s == "jd" || s == "3") return 3u;
                throw vzlab::ipc::Error("invalid pmod_ssd port: " + s);
            };
            vzlab::ipc::PmodSsdCommand cmd{};
            cmd.port = parse_port_arg(argv[3]);
            cmd.dual_port = (argc == 5) ? parse_port_arg(argv[4]) : vzlab::ipc::kPmodPortDetached;
            ack = client.command(vzlab::ipc::pack_pmod_ssd_set(cmd));
        } else {
            throw vzlab::ipc::Error("unknown action: " + action);
        }

        if (ack.status != vzlab::ipc::Status::ok) {
            std::cerr << "command failed status=" << ack.status << " diag=" << ack.diagnostic << '\n';
            return 1;
        }

        vzlab::ipc::Snapshot snap{};
        bool snap_ok = false;
        for (unsigned i = 0; i < 200 && !snap_ok; ++i) {
            snap_ok = client.snapshot(snap) &&
                      (!ack.command_id || (snap.serial >= ack.value && snap.boundary >= ack.boundary));
            if (!snap_ok) {
                vzlab::ipc::wait(client.event(), 10);
            }
        }
        if (!snap_ok) {
            throw vzlab::ipc::Error("snapshot synchronization timeout");
        }

        vzlab::ipc::BoardVisualState vst{};
        if (visual_attached && visual.region != nullptr) {
            bool vis_ok = false;
            for (unsigned i = 0; i < 200 && !vis_ok; ++i) {
                if (vzlab::ipc::read_board_visual(*visual.region, vst) &&
                    vst.generation == vgen &&
                    vst.sim_time_ps >= snap.time_ps) {
                    vis_ok = true;
                    break;
                }
                poll(nullptr, 0, 5);
            }
            if (!vis_ok) {
                throw vzlab::ipc::Error("visual synchronization timeout");
            }
        }

        print_json(snap, visual_attached, vst);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-user-rtl-probe: " << e.what() << '\n';
        return 1;
    }
}
