#include "common/installed_path.hpp"
#include "sim/session.hpp"
#include "worker/worker.hpp"
#ifdef VZLAB_ARM_ENABLED
#include "arm/worker.hpp"
#endif
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string_view>
#include <unistd.h>

namespace {
struct ScopedRawFd {
    int fd{-1};
    ScopedRawFd() = default;
    explicit ScopedRawFd(int f) noexcept : fd(f) {}
    ~ScopedRawFd() {
        if (fd >= 0) ::close(fd);
    }
    ScopedRawFd(const ScopedRawFd&) = delete;
    ScopedRawFd& operator=(const ScopedRawFd&) = delete;
    int release() noexcept {
        const int f = fd;
        fd = -1;
        return f;
    }
};
uint64_t number(const std::string& text) {
    uint64_t n{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), n);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) throw vzlab::Error("invalid unsigned integer: " + text);
    return n;
}
int parse_fd(const std::string& text) {
    const uint64_t raw = number(text);
    if (raw > static_cast<uint64_t>(std::numeric_limits<int>::max())) {
        throw vzlab::Error("file descriptor out of range: " + text);
    }
    return static_cast<int>(raw);
}
// Optional supervisor-provided descriptors after the fixed worker prefix, in
// any order, each at most once. Any other tail falls through to the CLI parser.
struct WorkerTailFds {
    ScopedRawFd visual;
    ScopedRawFd vga;
};
bool parse_tail_fd(const char* text, int& out) noexcept {
    const std::string_view sv(text);
    uint64_t raw{};
    const auto result = std::from_chars(sv.data(), sv.data() + sv.size(), raw);
    if (sv.empty() || result.ec != std::errc{} || result.ptr != sv.data() + sv.size() ||
        raw > static_cast<uint64_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(raw);
    return true;
}
bool parse_worker_tail(int argc, char** argv, int first, WorkerTailFds& tail) {
    bool have_visual = false, have_vga = false;
    int visual = -1, vga = -1;
    for (int i = first; i < argc; i += 2) {
        if (i + 1 >= argc) return false;
        const std::string_view flag(argv[i]);
        if (flag == "--visual-fd" && !have_visual) {
            if (!parse_tail_fd(argv[i + 1], visual)) return false;
            have_visual = true;
        } else if (flag == "--vga-fd" && !have_vga) {
            if (!parse_tail_fd(argv[i + 1], vga)) return false;
            have_vga = true;
        } else {
            return false;
        }
    }
    // Take ownership only once the whole tail is valid, so a rejected tail
    // never closes descriptors it does not own.
    tail.visual.fd = visual;
    tail.vga.fd = vga;
    return true;
}
void show(const vzlab::Snapshot& s) {
    std::cout << "settled time_ps=" << s.stamp.time_ps << " delta=" << s.stamp.local_delta
              << " boundary=" << s.boundary << " addr=" << unsigned(s.addr)
              << " rom=" << unsigned(s.rom_data) << " comb=" << unsigned(s.comb)
              << " captured=" << unsigned(s.captured) << " external_ff=" << unsigned(s.external_ff)
              << " cross=" << unsigned(s.cross_capture) << " stimulus_capture=" << unsigned(s.stim_capture)
              << " sda=" << unsigned(s.sda) << '\n';
}
void interactive(vzlab::Session& session) {
    std::cout << "Commands: run <absolute_ps>, step, pause, snapshot, drive <ps> <stimulus|pull_low|sda|reset_n> <0|1|X|Z>, trace <path>, quit\n";
    std::string line;
    while (std::cout << "vzlab> " && std::getline(std::cin, line)) {
        std::istringstream input(line);
        std::string command;
        input >> command;
        if (command == "quit") break;
        if (command == "run") { std::string time; input >> time; show(session.run_until(number(time))); }
        else if (command == "step") show(session.step_edge());
        else if (command == "pause") show(session.pause());
        else if (command == "snapshot") show(session.snapshot());
        else if (command == "trace") { std::string path; input >> path; session.capture().write_csv(path); }
        else if (command == "drive") {
            std::string time, target, value; input >> time >> target >> value;
            vzlab::Input port;
            if (target == "stimulus") port = vzlab::Input::stimulus;
            else if (target == "pull_low") port = vzlab::Input::pull_low;
            else if (target == "sda") port = vzlab::Input::external_sda;
            else if (target == "reset_n") port = vzlab::Input::reset_n;
            else throw vzlab::Error("unknown input: " + target);
            vzlab::Logic drive;
            if (value == "X") drive = vzlab::Logic::unknown();
            else if (value == "Z") drive = vzlab::Logic::released();
            else drive = vzlab::Logic::known(number(value));
            session.schedule(number(time), port, drive);
        } else if (!command.empty()) throw vzlab::Error("unknown command: " + command);
    }
}
}

int sc_main(int argc, char** argv) {
    try {
        // This precedes all kernel time objects and graph construction.
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
#ifdef VZLAB_ARM_ENABLED
        if (WorkerTailFds tail; argc >= 7 && std::string(argv[1]) == "--arm-worker-fd" && std::string(argv[3]) == "--model" &&
            std::string(argv[5]) == "--remote-fd" && parse_worker_tail(argc, argv, 7, tail)) {
            const int worker_fd = parse_fd(argv[2]);
            const int remote_fd = parse_fd(argv[6]);
            const int visual_fd = tail.visual.release();
            return vzlab::arm::worker_main(worker_fd, remote_fd, argv[4], visual_fd, tail.vga.release());
        }
#endif
        if (WorkerTailFds tail; argc >= 5 && std::string(argv[1]) == "--worker-fd" && std::string(argv[3]) == "--model" &&
            parse_worker_tail(argc, argv, 5, tail)) {
            const int worker_fd = parse_fd(argv[2]);
            const int visual_fd = tail.visual.release();
            return vzlab::worker_main(worker_fd, argv[4], vzlab::installed_path(VZLAB_DEVICE_ROM),
                vzlab::installed_path(VZLAB_DEVICE_OD), visual_fd, tail.vga.release());
        }
        uint64_t cycles = 8;
        std::optional<uint64_t> until, pause_at, steps;
        std::filesystem::path model = vzlab::installed_path(VZLAB_DEFAULT_MODEL), trace;
        vzlab::Config config;
        config.half_period_ps = 5000; config.reset_release_ps = 2000;
        bool benchmark = false, repl = false, cycles_set = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&]() -> std::string { if (++i >= argc) throw vzlab::Error("missing value for " + arg); return argv[i]; };
            if (arg == "--cycles") { cycles = number(value()); cycles_set = true; }
            else if (arg == "--until-ps") until = number(value());
            else if (arg == "--step-edges") steps = number(value());
            else if (arg == "--pause-at-ps") pause_at = number(value());
            else if (arg == "--model") model = value();
            else if (arg == "--trace") { trace = value(); config.trace = true; }
            else if (arg == "--interactive") { repl = true; config.trace = true; }
            else if (arg == "--benchmark") benchmark = true;
            else if (arg == "--order") {
                const auto order = value();
                if (order != "rtl-first" && order != "devices-first") throw vzlab::Error("invalid construction order");
                config.devices_first = order == "devices-first";
            } else if (arg == "--help") {
                std::cout << "vzlab-plsim [--cycles N | --until-ps T | --step-edges N] [--pause-at-ps T]\n"
                             "             [--trace FILE.csv] [--order rtl-first|devices-first] [--model FILE.so]\n"
                             "             [--benchmark] [--interactive]\n"
                             "Fresh semantic fixture; native compiled RTL, external ROM/flop, 100 MHz clock.\n";
                return 0;
            } else throw vzlab::Error("unknown option: " + arg);
        }
        if (unsigned(cycles_set) + unsigned(until.has_value()) + unsigned(steps.has_value()) > 1)
            throw vzlab::Error("choose one of --cycles, --until-ps or --step-edges");
        if (repl && (cycles_set || until || steps || pause_at || benchmark))
            throw vzlab::Error("interactive mode cannot be combined with batch run controls");
        if (steps && (pause_at || benchmark)) throw vzlab::Error("edge stepping cannot be combined with pause/benchmark controls");
        if (cycles > UINT64_MAX / 10000) throw vzlab::Error("cycle count overflows simulation time");
        const uint64_t target = until.value_or(cycles * 10000);
        if (pause_at && *pause_at > target) throw vzlab::Error("pause boundary exceeds run endpoint");
        vzlab::Session session(model, config);
        auto initial = session.initialize();
        std::cout << "model=" << session.model_identity() << " clock_hz=100000000 resolution_ps=1\n";
        if (!benchmark) show(initial);
        // Exact edge timestamp: explicit post-edge admission captures it at the following edge.
        session.schedule(5000, vzlab::Input::stimulus, vzlab::Logic::known(1));
        session.schedule(25000, vzlab::Input::stimulus, vzlab::Logic::known(0));
        session.schedule(32000, vzlab::Input::pull_low, vzlab::Logic::known(1));
        session.schedule(42000, vzlab::Input::pull_low, vzlab::Logic::known(0));
        const auto start = std::chrono::steady_clock::now();
        if (repl) interactive(session);
        else if (steps) { for (uint64_t i = 0; i < *steps; ++i) show(session.step_edge()); }
        else if (benchmark || until || pause_at) {
            if (pause_at) { session.run_until(*pause_at); show(session.pause()); }
            show(session.run_until(target));
        } else {
            for (uint64_t i = 1; i <= cycles; ++i) show(session.run_until(i * 10000));
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const auto final = session.snapshot();
        const auto rising_edges = final.stamp.time_ps / 10000 + (final.stamp.time_ps % 10000 >= 5000 ? 1 : 0);
        std::cout << std::setprecision(9) << "metrics cycles=" << rising_edges << " wall_seconds=" << seconds
                  << " cycles_per_second=" << rising_edges / seconds
                  << " simulated_seconds_per_wall_second=" << (final.stamp.time_ps * 1e-12) / seconds
                  << " model_evaluations=" << session.eval_count() << " max_net_activity=" << session.max_activity()
                  << " trace=" << (config.trace ? "on" : "off") << '\n';
        if (!trace.empty()) { session.capture().write_csv(trace); std::cout << "trace=" << trace.string() << '\n'; }
        return 0;
    } catch (const std::exception& e) { std::cerr << "vzlab-plsim: " << e.what() << '\n'; return 1; }
}
