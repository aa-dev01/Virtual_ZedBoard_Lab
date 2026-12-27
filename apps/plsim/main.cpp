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
    ScopedRawFd() = default; explicit ScopedRawFd(int f) noexcept : fd(f) {}
    ~ScopedRawFd() { if (fd >= 0) ::close(fd); }
    ScopedRawFd(const ScopedRawFd&) = delete; ScopedRawFd& operator=(const ScopedRawFd&) = delete;
    int release() noexcept { return std::exchange(fd, -1); }
};
uint64_t number(std::string_view text) {
    uint64_t n{};
    const auto r = std::from_chars(text.data(), text.data() + text.size(), n);
    if (text.empty() || r.ec != std::errc{} || r.ptr != text.data() + text.size()) throw vzlab::Error("invalid unsigned integer: " + std::string(text));
    return n;
}
int parse_fd(std::string_view text) {
    const uint64_t raw = number(text);
    if (raw > static_cast<uint64_t>(std::numeric_limits<int>::max())) throw vzlab::Error("file descriptor out of range: " + std::string(text));
    return static_cast<int>(raw);
}
struct WorkerTailFds { ScopedRawFd visual, vga; };
bool parse_worker_tail(int argc, char** argv, int first, WorkerTailFds& tail) {
    bool hv = false, hg = false; int vis = -1, vga = -1;
    auto parse_one = [](const char* s, int& out) noexcept {
        std::string_view sv(s); uint64_t raw{};
        const auto r = std::from_chars(sv.data(), sv.data() + sv.size(), raw);
        if (sv.empty() || r.ec != std::errc{} || r.ptr != sv.data() + sv.size() || raw > static_cast<uint64_t>(std::numeric_limits<int>::max())) return false;
        out = static_cast<int>(raw); return true;
    };
    for (int i = first; i < argc; i += 2) {
        if (i + 1 >= argc) return false;
        const std::string_view f(argv[i]);
        if (f == "--visual-fd" && !hv && parse_one(argv[i + 1], vis)) hv = true;
        else if (f == "--vga-fd" && !hg && parse_one(argv[i + 1], vga)) hg = true;
        else return false;
    }
    tail.visual.fd = vis; tail.vga.fd = vga;
    return true;
}
void show(const vzlab::Snapshot& s) {
    std::cout << "settled time_ps=" << s.stamp.time_ps << " delta=" << s.stamp.local_delta
              << " boundary=" << s.boundary << " addr=" << unsigned(s.addr) << " rom=" << unsigned(s.rom_data)
              << " comb=" << unsigned(s.comb) << " captured=" << unsigned(s.captured)
              << " external_ff=" << unsigned(s.external_ff) << " cross=" << unsigned(s.cross_capture)
              << " stimulus_capture=" << unsigned(s.stim_capture) << " sda=" << unsigned(s.sda) << '\n';
}
void interactive(vzlab::Session& session) {
    std::cout << "Commands: run <absolute_ps>, step, pause, snapshot, drive <ps> <stimulus|pull_low|sda|reset_n> <0|1|X|Z>, trace <path>, quit\n";
    for (std::string line; std::cout << "vzlab> " && std::getline(std::cin, line);) {
        std::istringstream in(line); std::string cmd; in >> cmd;
        if (cmd == "quit") break;
        if (cmd == "run") { std::string t; in >> t; show(session.run_until(number(t))); }
        else if (cmd == "step") show(session.step_edge());
        else if (cmd == "pause") show(session.pause());
        else if (cmd == "snapshot") show(session.snapshot());
        else if (cmd == "trace") { std::string p; in >> p; session.capture().write_csv(p); }
        else if (cmd == "drive") {
            std::string t, tgt, val; in >> t >> tgt >> val;
            vzlab::Input port = tgt == "stimulus" ? vzlab::Input::stimulus : tgt == "pull_low" ? vzlab::Input::pull_low
                              : tgt == "sda" ? vzlab::Input::external_sda : tgt == "reset_n" ? vzlab::Input::reset_n
                              : throw vzlab::Error("unknown input: " + tgt);
            auto drive = val == "X" ? vzlab::Logic::unknown() : val == "Z" ? vzlab::Logic::released() : vzlab::Logic::known(number(val));
            session.schedule(number(t), port, drive);
        } else if (!cmd.empty()) throw vzlab::Error("unknown command: " + cmd);
    }
}
} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
#ifdef VZLAB_ARM_ENABLED
        if (WorkerTailFds tail; argc >= 7 && std::string_view(argv[1]) == "--arm-worker-fd" && std::string_view(argv[3]) == "--model" &&
            std::string_view(argv[5]) == "--remote-fd" && parse_worker_tail(argc, argv, 7, tail)) {
            const int wfd = parse_fd(argv[2]), rfd = parse_fd(argv[6]), vfd = tail.visual.release();
            return vzlab::arm::worker_main(wfd, rfd, argv[4], vfd, tail.vga.release());
        }
#endif
        if (WorkerTailFds tail; argc >= 5 && std::string_view(argv[1]) == "--worker-fd" && std::string_view(argv[3]) == "--model" &&
            parse_worker_tail(argc, argv, 5, tail)) {
            const int wfd = parse_fd(argv[2]), vfd = tail.visual.release();
            return vzlab::worker_main(wfd, argv[4], vzlab::installed_path(VZLAB_DEVICE_ROM),
                                      vzlab::installed_path(VZLAB_DEVICE_OD), vfd, tail.vga.release());
        }
        uint64_t cycles = 8;
        std::optional<uint64_t> until, pause_at, steps;
        std::filesystem::path model = vzlab::installed_path(VZLAB_DEFAULT_MODEL), trace;
        vzlab::Config config; config.half_period_ps = 5000; config.reset_release_ps = 2000;
        bool benchmark = false, repl = false, cycles_set = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto val = [&]() -> std::string { if (++i >= argc) throw vzlab::Error("missing value for " + arg); return argv[i]; };
            if (arg == "--cycles") { cycles = number(val()); cycles_set = true; }
            else if (arg == "--until-ps") until = number(val());
            else if (arg == "--step-edges") steps = number(val());
            else if (arg == "--pause-at-ps") pause_at = number(val());
            else if (arg == "--model") model = val();
            else if (arg == "--trace") { trace = val(); config.trace = true; }
            else if (arg == "--interactive") { repl = true; config.trace = true; }
            else if (arg == "--benchmark") benchmark = true;
            else if (arg == "--order") {
                const auto o = val();
                if (o != "rtl-first" && o != "devices-first") throw vzlab::Error("invalid construction order");
                config.devices_first = o == "devices-first";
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
        session.schedule(5000, vzlab::Input::stimulus, vzlab::Logic::known(1));
        session.schedule(25000, vzlab::Input::stimulus, vzlab::Logic::known(0));
        session.schedule(32000, vzlab::Input::pull_low, vzlab::Logic::known(1));
        session.schedule(42000, vzlab::Input::pull_low, vzlab::Logic::known(0));
        const auto start = std::chrono::steady_clock::now();
        if (repl) interactive(session);
        else if (steps) for (uint64_t i = 0; i < *steps; ++i) show(session.step_edge());
        else if (benchmark || until || pause_at) { if (pause_at) { session.run_until(*pause_at); show(session.pause()); } show(session.run_until(target)); }
        else for (uint64_t i = 1; i <= cycles; ++i) show(session.run_until(i * 10000));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const auto fin = session.snapshot();
        const auto edges = fin.stamp.time_ps / 10000 + (fin.stamp.time_ps % 10000 >= 5000 ? 1 : 0);
        std::cout << std::setprecision(9) << "metrics cycles=" << edges << " wall_seconds=" << seconds
                  << " cycles_per_second=" << edges / seconds << " simulated_seconds_per_wall_second=" << (fin.stamp.time_ps * 1e-12) / seconds
                  << " model_evaluations=" << session.eval_count() << " max_net_activity=" << session.max_activity()
                  << " trace=" << (config.trace ? "on" : "off") << '\n';
        if (!trace.empty()) { session.capture().write_csv(trace); std::cout << "trace=" << trace.string() << '\n'; }
        return 0;
    } catch (const std::exception& e) { std::cerr << "vzlab-plsim: " << e.what() << '\n'; return 1; }
}
