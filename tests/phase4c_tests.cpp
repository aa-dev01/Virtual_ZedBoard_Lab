#include "bench/workspace.hpp"
#include "control/client.hpp"
#include "ipc/protocol.hpp"
#include "ipc/transport.hpp"
#include "sim/net.hpp"
#include "sim/session.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <signal.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace vzlab;
using namespace vzlab::ipc;

namespace {

void check(bool condition, const std::string& msg) {
    if (!condition) {
        std::cerr << "ASSERT FAILED: " << msg << std::endl;
        throw std::runtime_error("ASSERT FAILED: " + msg);
    }
}

void child_ok(pid_t pid) {
    int status{};
    check(waitpid(pid, &status, 0) == pid, "waitpid supervisor");
    check(WIFEXITED(status) && !WEXITSTATUS(status), "supervisor clean exit");
}

struct Server {
    std::filesystem::path path, build;
    pid_t pid{-1};
    explicit Server(std::filesystem::path dir) : build(std::move(dir)) {
        path = build / ("phase4c-test-" + std::to_string(getpid()) + ".sock");
        pid = fork();
        check(pid >= 0, "fork supervisor");
        if (!pid) {
            execl((build / "vzlabctl").c_str(), "vzlabctl", "--socket", path.c_str(), "serve", nullptr);
            _exit(127);
        }
        for (unsigned n = 0; n < 150; ++n) {
            if (std::filesystem::exists(path)) return;
            poll(nullptr, 0, 20);
        }
        throw ipc::Error("supervisor startup timed out");
    }
    ~Server() {
        if (pid > 0) {
            kill(pid, SIGCONT);
            kill(pid, SIGTERM);
            int status{};
            for (unsigned n = 0; n < 100; ++n) {
                if (waitpid(pid, &status, WNOHANG) == pid) {
                    std::error_code ec;
                    std::filesystem::remove(path, ec);
                    return;
                }
                poll(nullptr, 0, 10);
            }
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    void stop() {
        vzlab::control::Client client(path);
        check(client.command(Op::server_stop).status == ok, "stop supervisor");
        child_ok(pid);
        pid = -1;
        check(!std::filesystem::exists(path), "socket cleanup");
    }
};

ipc::Snapshot confirmed(vzlab::control::Client& client, uint64_t boundary = 0, uint64_t serial = 0) {
    ipc::Snapshot snapshot;
    for (unsigned n = 0; n < 200; ++n) {
        if (client.snapshot(snapshot) && snapshot.boundary >= boundary && snapshot.serial >= serial) {
            return snapshot;
        }
        wait(client.event(), 20);
    }
    throw ipc::Error("settled snapshot timeout");
}

void test_four_state_pin_overrides() {
    ActivityGuard guard(128);
    Capture capture(true);

    // 1-bit net with pull-up
    Net wire("wire", 1, 1, Pull::up, guard, capture);
    const auto d1 = wire.bind(10, DriveMode::push_pull, Logic::known(0));

    // Multi-bit masked fault (8-bit bus)
    Net bus("bus", 2, 8, Pull::none, guard, capture);
    const auto dbus = bus.bind(20, DriveMode::push_pull, Logic::known(0x55, 8));
    (void)dbus;

    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 0, "normal resolution 0");
    check(bus.binary() == 0x55, "initial bus 0x55");

    // Stuck-1 fault
    wire.set_fault(FaultKind::stuck_1);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 1, "stuck-1 fault forces 1");

    // Drive 1, stuck-0 fault
    wire.drive(d1, 10, Logic::known(1));
    wire.set_fault(FaultKind::stuck_0);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 0, "stuck-0 fault forces 0");

    // Invert fault
    wire.set_fault(FaultKind::invert);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 0, "invert 1 -> 0");
    wire.drive(d1, 10, Logic::known(0));
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 1, "invert 0 -> 1");

    // Force X fault
    wire.set_fault(FaultKind::force_x);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.read().x != 0, "force-x sets x bit");
    check(wire.contention() > 0, "force-x increments contention");

    // Open Z fault
    wire.set_fault(FaultKind::open_z);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check((wire.read().z & 1) != 0, "open-z sets z bit");

    // Clear fault
    wire.clear_fault();
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(wire.binary() == 0, "clear_fault restores driver value 0");

    // Multi-bit masked fault (8-bit bus)

    // Masked stuck-1: mask 0x0F -> 0x55 becomes 0x5F
    bus.set_fault(FaultKind::stuck_1, 0x0F);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(bus.binary() == 0x5F, "masked stuck-1: 0x55 -> 0x5F");

    // Masked stuck-0: mask 0xF0 -> 0x55 becomes 0x05
    bus.set_fault(FaultKind::stuck_0, 0xF0);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(bus.binary() == 0x05, "masked stuck-0: 0x55 -> 0x05");

    // Masked invert: mask 0x33 -> 0x55 ^ 0x33 = 0x66
    bus.set_fault(FaultKind::invert, 0x33);
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(bus.binary() == 0x66, "masked invert: 0x55 ^ 0x33 = 0x66");

    bus.clear_fault();
    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(bus.binary() == 0x55, "clear_fault on bus restores 0x55");
    std::cout << "PASS four-state-pin-overrides\n";
}

void test_protocol_decoder_hazards() {
    // 1. SPI Decoder Hazard
    // Generate clean SPI Mode 0 transfer: CS=0, 8 clock pulses, MOSI=0xA5
    std::vector<EventSlot> spi_clean;
    uint64_t t = 1000;
    uint64_t seq = 1;

    EventSlot cs_low{}; cs_low.net_id = 22; cs_low.time_ps = t; cs_low.sequence = seq++;
    cs_low.value = {0, 0, 0, 1, 0}; spi_clean.push_back(cs_low);

    uint8_t tx = 0xA5;
    for (int b = 7; b >= 0; --b) {
        t += 100;
        EventSlot mosi{}; mosi.net_id = 23; mosi.time_ps = t; mosi.sequence = seq++;
        mosi.value = {static_cast<uint64_t>((tx >> b) & 1), 0, 0, 1, 0}; spi_clean.push_back(mosi);

        t += 50;
        EventSlot sclk_hi{}; sclk_hi.net_id = 21; sclk_hi.time_ps = t; sclk_hi.sequence = seq++;
        sclk_hi.value = {1, 0, 0, 1, 0}; spi_clean.push_back(sclk_hi);

        t += 100;
        EventSlot sclk_lo{}; sclk_lo.net_id = 21; sclk_lo.time_ps = t; sclk_lo.sequence = seq++;
        sclk_lo.value = {0, 0, 0, 1, 0}; spi_clean.push_back(sclk_lo);
    }
    t += 100;
    EventSlot cs_hi{}; cs_hi.net_id = 22; cs_hi.time_ps = t; cs_hi.sequence = seq++;
    cs_hi.value = {1, 0, 0, 1, 0}; spi_clean.push_back(cs_hi);

    trace::SpiDecodeConfig spi_cfg;
    auto ann_clean = trace::decode_spi(spi_clean, spi_cfg);
    check(ann_clean.size() >= 2, "clean SPI decoded");
    check(ann_clean[1].primary_byte == 0xA5, "clean SPI byte matches 0xA5");
    check(!ann_clean[1].has_unknown_x && !ann_clean[1].has_high_z, "clean has no X/Z");

    // Injected hazard: force X on MOSI
    auto spi_hazard = spi_clean;
    for (auto& ev : spi_hazard) {
        if (ev.net_id == 23) {
            ev.value.x = 1;
        }
    }
    auto ann_hazard = trace::decode_spi(spi_hazard, spi_cfg);
    check(ann_hazard.size() >= 2, "SPI hazard decoded");
    check(ann_hazard[1].has_unknown_x, "SPI hazard reports unknown X");

    // 2. UART Decoder Hazard
    // Generate clean 8N1 UART frame: start(0), 8 bits(0x5A), stop(1)
    std::vector<EventSlot> uart_clean;
    uint64_t bit_period = 8'680'555ULL;
    uint64_t t_frame = 10'000'000ULL;
    seq = 100;

    EventSlot idle{}; idle.net_id = 2; idle.time_ps = 0; idle.sequence = seq++;
    idle.value = {1, 0, 0, 1, 0}; uart_clean.push_back(idle);

    // Start bit (0)
    EventSlot start{}; start.net_id = 2; start.time_ps = t_frame; start.sequence = seq++;
    start.value = {0, 0, 0, 1, 0}; uart_clean.push_back(start);

    const uint8_t ubyte = 0x5A;
    uint64_t cur_val = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        uint64_t bit = (ubyte >> i) & 1;
        uint64_t t_bit = t_frame + (i + 1) * bit_period;
        if (bit != cur_val) {
            EventSlot db{}; db.net_id = 2; db.time_ps = t_bit; db.sequence = seq++;
            db.value = {bit, 0, 0, 1, 0};
            uart_clean.push_back(db);
            cur_val = bit;
        }
    }

    // Stop bit (1)
    uint64_t t_stop = t_frame + 9 * bit_period;
    EventSlot stop{}; stop.net_id = 2; stop.time_ps = t_stop; stop.sequence = seq++;
    stop.value = {1, 0, 0, 1, 0}; uart_clean.push_back(stop);

    // End of capture buffer
    EventSlot end_buf{}; end_buf.net_id = 2; end_buf.time_ps = t_frame + 12 * bit_period; end_buf.sequence = seq++;
    end_buf.value = {1, 0, 0, 1, 0}; uart_clean.push_back(end_buf);

    trace::UartDecodeConfig u_cfg;
    u_cfg.rx_net = 2;
    u_cfg.bit_period_ps = bit_period;
    auto u_ann_clean = trace::decode_uart(uart_clean, u_cfg);
    check(u_ann_clean.size() >= 3, "clean UART decoded at least 3 annotations");
    check(u_ann_clean[0].kind == trace::DecodeEventKind::uart_start_bit, "ann[0] is start bit");
    check(u_ann_clean[1].kind == trace::DecodeEventKind::uart_data_byte, "ann[1] is data byte");
    check(u_ann_clean[1].primary_byte == 0x5A, "clean UART byte matches 0x5A");

    // UART hazard: framing error (stop bit held at 0)
    auto uart_hazard = uart_clean;
    for (auto& ev : uart_hazard) {
        if (ev.time_ps >= t_stop) {
            ev.value = {0, 0, 0, 1, 0}; // stuck-0 on stop bit
        }
    }
    auto u_ann_hazard = trace::decode_uart(uart_hazard, u_cfg);
    check(!u_ann_hazard.empty(), "UART hazard decoded");
    bool saw_hazard = false;
    for (const auto& a : u_ann_hazard) {
        if (a.kind == trace::DecodeEventKind::uart_framing_error) saw_hazard = true;
    }
    check(saw_hazard, "UART hazard reports framing error");

    std::cout << "PASS protocol-decoder-hazards\n";
}

void test_worker_ipc_and_cli(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client client(server.path);
    auto initial_snap = confirmed(client);
    check(initial_snap.state == State::paused, "worker initial paused");

    // 1. Initial fault status is 0
    AnalyzerStatus st{};
    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st)) break;
        wait(client.event(), 10);
    }
    check(st.active_fault_mask == 0, "initial active_fault_mask is 0");

    // 2. Inject fault via IPC command
    FaultConfig fc{16, FaultKind::stuck_1, 0xFF}; // switches stuck-1
    auto reply = client.command(pack_fault_inject(fc));
    check(reply.status == ok, "fault_inject command ok");

    auto snap = confirmed(client, reply.boundary, reply.value);
    check(snap.signals[16].bits == 0xFF, "switches signal updated to stuck-1 0xFF");

    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st) && ((st.active_fault_mask & (1u << 16)) != 0)) break;
        wait(client.event(), 10);
    }
    check((st.active_fault_mask & (1u << 16)) != 0, "net 16 bit in active_fault_mask");
    check(st.net_fault_kind[16] == static_cast<uint8_t>(FaultKind::stuck_1), "net 16 fault kind recorded");

    // 3. Test CLI vzlabctl fault commands
    const std::string ctl = (build / "vzlabctl").string();
    std::string cmd = ctl + " --socket " + server.path.string() + " fault status";
    check(std::system(cmd.c_str()) == 0, "vzlabctl fault status ok");

    cmd = ctl + " --socket " + server.path.string() + " fault inject 18 stuck0";
    check(std::system(cmd.c_str()) == 0, "vzlabctl fault inject 18 stuck0 ok");

    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st) && ((st.active_fault_mask & (1u << 18)) != 0)) break;
        wait(client.event(), 10);
    }
    check((st.active_fault_mask & (1u << 18)) != 0, "net 18 bit in active_fault_mask");
    check(st.net_fault_kind[18] == static_cast<uint8_t>(FaultKind::stuck_0), "net 18 stuck_0 recorded");

    cmd = ctl + " --socket " + server.path.string() + " fault clear 16";
    check(std::system(cmd.c_str()) == 0, "vzlabctl fault clear 16 ok");

    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st) && ((st.active_fault_mask & (1u << 16)) == 0)) break;
        wait(client.event(), 10);
    }
    check((st.active_fault_mask & (1u << 16)) == 0, "net 16 cleared from active_fault_mask");
    check((st.active_fault_mask & (1u << 18)) != 0, "net 18 remains active");

    cmd = ctl + " --socket " + server.path.string() + " fault clear all";
    check(std::system(cmd.c_str()) == 0, "vzlabctl fault clear all ok");

    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st) && st.active_fault_mask == 0) break;
        wait(client.event(), 10);
    }
    check(st.active_fault_mask == 0, "active_fault_mask all cleared");

    server.stop();
    std::cout << "PASS worker-ipc-and-cli\n";
}

void test_json_roundtrip_and_atomic_save() {
    bench::WorkspaceConfig cfg{};
    cfg.schema_version = 1;
    cfg.profile = "linux";
    cfg.switches = 0x5A;
    cfg.buttons = 0x13;
    cfg.trigger.kind = TriggerKind::rising_edge;
    cfg.trigger.net_id = 13;
    cfg.trigger.mask = 1;
    cfg.trigger.expected = 1;
    cfg.trigger.qual_enabled = 1;
    cfg.trigger.qual_net_id = 16;
    cfg.trigger.qual_mask = 0xFF;
    cfg.trigger.qual_expected = 0x5A;
    cfg.trigger.post_trigger_limit = 2048;
    cfg.trigger.channel_mask = 0x07FFFFFFu;
    cfg.trigger.pause_on_trigger = 1;
    cfg.analyzer_armed = true;
    cfg.analyzer_freerun = false;
    cfg.channel_mask = 0x07FFFFFFu;
    cfg.view_start_ps = 50000;
    cfg.view_end_ps = 150000;
    cfg.pyramid_lod = 1;
    cfg.active_decoder = 2;
    cfg.uart_baud = 57600;
    cfg.uart_rx_net = 2;
    cfg.faults = {
        {16, FaultKind::stuck_1, 0x0F},
        {18, FaultKind::invert, 0xFF},
        {23, FaultKind::force_x, 1}
    };
    cfg.peripherals = {
        {"spi_eeprom", "/path/to/model", "/path/to/dev", 0x43c00000, 0}
    };

    std::string json = bench::serialize_workspace_json(cfg);
    bench::WorkspaceConfig loaded{};
    std::string err;
    check(bench::parse_workspace_json(json, loaded, err), "JSON parse success: " + err);
    check(loaded.schema_version == 1, "schema version");
    check(loaded.profile == "linux", "profile");
    check(loaded.switches == 0x5A, "switches");
    check(loaded.buttons == 0x13, "buttons");
    check(loaded.trigger.kind == TriggerKind::rising_edge, "trigger kind");
    check(loaded.trigger.net_id == 13, "trigger net");
    check(loaded.trigger.qual_enabled == 1, "qual enabled");
    check(loaded.trigger.qual_net_id == 16, "qual net");
    check(loaded.analyzer_armed, "analyzer armed");
    check(loaded.active_decoder == 2, "active decoder");
    check(loaded.faults.size() == 3, "faults count");
    check(loaded.faults[0].net_id == 16 && loaded.faults[0].kind == FaultKind::stuck_1, "fault 0");
    check(loaded.faults[1].net_id == 18 && loaded.faults[1].kind == FaultKind::invert, "fault 1");
    check(loaded.faults[2].net_id == 23 && loaded.faults[2].kind == FaultKind::force_x, "fault 2");
    check(loaded.peripherals.size() == 1 && loaded.peripherals[0].type == "spi_eeprom", "peripheral");

    // Atomic file save and load
    char tmpdir[] = "/tmp/vzlab-ws-XXXXXX";
    check(mkdtemp(tmpdir) != nullptr, "mkdtemp");
    std::filesystem::path ws_file = std::filesystem::path(tmpdir) / "test_workspace.json";
    check(bench::save_workspace_file(ws_file, cfg, err), "save_workspace_file: " + err);
    check(!std::filesystem::exists(ws_file.string() + ".tmp"), "tmp file was cleanly renamed");
    check(std::filesystem::exists(ws_file), "target file exists");

    bench::WorkspaceConfig file_loaded{};
    check(bench::load_workspace_file(ws_file, file_loaded, err), "load_workspace_file: " + err);
    check(file_loaded.switches == 0x5A, "file switches match");
    check(file_loaded.faults.size() == 3, "file faults match");

    // Strictness tests
    bench::WorkspaceConfig bad_cfg{};
    check(!bench::parse_workspace_json("{bad json", bad_cfg, err), "rejects malformed syntax");
    check(!bench::parse_workspace_json("{\"schema_version\": 99}", bad_cfg, err), "rejects unknown schema version");
    check(err.find("unsupported schema_version") != std::string::npos, "diagnostic mentions schema_version");
    check(!bench::parse_workspace_json("{\"schema_version\": 1, \"faults\": [{\"net_id\": 99, \"kind\": \"stuck_0\"}]}", bad_cfg, err), "rejects out-of-range net ID");
    check(err.find("out-of-range") != std::string::npos, "diagnostic mentions out-of-range");
    check(!bench::parse_workspace_json("{\"schema_version\": 1, \"faults\": [{\"net_id\": 1, \"kind\": \"unknown_magic\"}]}", bad_cfg, err), "rejects unknown fault kind");

    std::filesystem::remove_all(tmpdir);
    std::cout << "PASS workspace.json-roundtrip-and-atomic-save\n";
}

void test_live_session_restore(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client client(server.path);
    auto initial_snap = confirmed(client);
    check(initial_snap.state == State::paused, "worker initial paused");

    // 1. Set inputs: switches=0x42, buttons=0x07
    auto r1 = client.command(Op::inputs, 0x42, 0x07);
    confirmed(client, r1.boundary, r1.value);

    // 2. Inject faults on net 16 and net 18 (with non-default mask 0x0F on net 18)
    auto r2 = client.command(pack_fault_inject({16, FaultKind::stuck_1, 0xFF}));
    confirmed(client, r2.boundary, r2.value);
    auto r3 = client.command(pack_fault_inject({18, FaultKind::stuck_0, 0x0F}));
    confirmed(client, r3.boundary, r3.value);

    // 3. Configure trigger on net 13
    TriggerConfig tc{};
    tc.kind = TriggerKind::rising_edge;
    tc.net_id = 13;
    tc.mask = 1;
    tc.expected = 1;
    Message tmsg{};
    pack_analyzer_configure(tmsg, tc);
    auto r4 = client.command(tmsg);
    check(r4.status == ok, "analyzer configure");

    // Arm analyzer
    client.command(pack_analyzer_control(AnalyzerSubop::arm));

    AnalyzerStatus st_armed{};
    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st_armed) && st_armed.state == AnalyzerState::armed) break;
        wait(client.event(), 10);
    }
    check(st_armed.state == AnalyzerState::armed, "analyzer armed before save");

    // 4. Save workspace via CLI
    char tmpdir[] = "/tmp/vzlab-live-ws-XXXXXX";
    check(mkdtemp(tmpdir) != nullptr, "mkdtemp");
    std::filesystem::path ws_path = std::filesystem::path(tmpdir) / "live_ws.json";
    const std::string ctl = (build / "vzlabctl").string();
    std::string cmd = ctl + " --socket " + server.path.string() + " workspace save " + ws_path.string();
    check(std::system(cmd.c_str()) == 0, "vzlabctl workspace save ok");
    check(std::filesystem::exists(ws_path), "saved workspace file exists");

    // 5. Change live session state: reset switches/buttons, clear faults, disarm
    client.command(Op::inputs, 0, 0);
    client.command(pack_fault_clear(0xFFFFFFFFu));
    client.command(pack_analyzer_control(AnalyzerSubop::disarm));

    AnalyzerStatus st_changed{};
    for (int t = 0; t < 100; ++t) {
        if (latest_analyzer_status(client.region(), st_changed) && st_changed.state == AnalyzerState::disarmed) break;
        wait(client.event(), 10);
    }
    check(st_changed.active_fault_mask == 0, "faults cleared");
    check(st_changed.state == AnalyzerState::disarmed, "analyzer disarmed");

    // 6. Restore workspace via CLI
    cmd = ctl + " --socket " + server.path.string() + " workspace load " + ws_path.string();
    check(std::system(cmd.c_str()) == 0, "vzlabctl workspace load ok");

    // 7. Verify session state is restored!
    ipc::Snapshot restored_snap{};
    for (int t = 0; t < 50; ++t) {
        if (client.snapshot(restored_snap) && (restored_snap.signals[16].bits == 0xFF)) break;
        wait(client.event(), 20);
    }
    check(restored_snap.signals[16].bits == 0xFF, "switches restored with fault override");

    AnalyzerStatus st_restored{};
    for (int t = 0; t < 50; ++t) {
        if (latest_analyzer_status(client.region(), st_restored) && (st_restored.active_fault_mask != 0)) break;
        wait(client.event(), 20);
    }
    check((st_restored.active_fault_mask & (1u << 16)) != 0, "net 16 fault restored");
    check((st_restored.active_fault_mask & (1u << 18)) != 0, "net 18 fault restored");
    check(st_restored.net_fault_kind[16] == static_cast<uint8_t>(FaultKind::stuck_1), "net 16 stuck_1");
    check(st_restored.net_fault_kind[18] == static_cast<uint8_t>(FaultKind::stuck_0), "net 18 stuck_0");
    check(st_restored.net_fault_mask[18] == 0x0F, "net 18 fault mask 0x0F preserved across workspace save and load");
    check(st_restored.state == AnalyzerState::armed, "analyzer re-armed");
    check(st_restored.active_config.net_id == 13, "trigger net 13 restored");

    std::filesystem::remove_all(tmpdir);
    server.stop();
    std::cout << "PASS workspace.live-session-restore\n";
}

} // namespace

int sc_main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: vzlab-phase4c-tests <case> [build_dir]\n";
        return 1;
    }
    const std::string test_case = argv[1];
    std::filesystem::path build_dir = (argc >= 3) ? argv[2] : ".";

    try {
        if (test_case == "four-state-pin-overrides") {
            test_four_state_pin_overrides();
        } else if (test_case == "protocol-decoder-hazards") {
            test_protocol_decoder_hazards();
        } else if (test_case == "worker-ipc-and-cli") {
            test_worker_ipc_and_cli(build_dir);
        } else if (test_case == "json-roundtrip-and-atomic-save") {
            test_json_roundtrip_and_atomic_save();
        } else if (test_case == "live-session-restore") {
            test_live_session_restore(build_dir);
        } else {
            std::cerr << "unknown test case: " << test_case << "\n";
            return 1;
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << test_case << ": " << e.what() << "\n";
        return 1;
    }
}
