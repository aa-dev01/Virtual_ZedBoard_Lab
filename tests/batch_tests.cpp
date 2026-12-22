// The batched fixture path must leave exactly the state that the event-driven kernel leaves.
// SystemC allows one graph per process, so each run is a forked child that reports its transcript.
#include "plugin/host.hpp"
#include <iostream>
#include <random>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

using namespace vzlab;
namespace {
struct Setup { const char* model; const char* rom{}; const char* open_drain{}; unsigned seed{}; };

std::string transcript(const Setup& setup, bool batched) {
    Config config;
    config.builtin_rom = !setup.rom;
    Session s(setup.model, config);
    if (setup.rom) {
        s.devices().add(setup.rom, "", {{"addr", NetId::addr, VZLAB_READ | VZLAB_SUBSCRIBE},
            {"reset_n", NetId::reset_n, VZLAB_READ}, {"rom_data", NetId::rom_data, VZLAB_DRIVE}});
        s.devices().add(setup.open_drain, "", {{"sda", NetId::sda, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE, VZLAB_OPEN_DRAIN}});
    }
    s.initialize();
    std::mt19937 random(setup.seed);
    std::ostringstream log;
    uint64_t high[8]{}, batched_cycles = 0;
    for (unsigned step = 0; step < 60; ++step) {
        // Any phase of the clock, any fixture input, including a reset held over whole batches.
        const Input inputs[]{Input::switches, Input::buttons, Input::stimulus, Input::pull_low, Input::reset_n};
        const unsigned widths[]{8, 5, 1, 1, 1};
        const auto pick = random() % std::size(inputs);
        const auto value = pick == 4 ? random() % 4 != 0 : random() & Logic::mask(widths[pick]);
        s.schedule(now_ps() + 1 + random() % 7, inputs[pick], Logic::known(value, widths[pick]));
        s.run_until(now_ps() + 40 + random() % 9);
        s.run_until((now_ps() / 10 + 1) * 10); // clk low: where batches start
        const uint64_t cycles = random() % 700;
        const uint64_t end = now_ps() + cycles * 10;
        while (now_ps() < end) {
            if (batched) {
                if (!s.is_fast_batch_aligned()) throw Error("the built-in fixture did not qualify for batching");
                vzlab_model_batch_result result{};
                s.step_fast_batch((end - now_ps()) / 10, random() % 2 ? VZLAB_BATCH_FLAG_BREAK_ON_LED : 0,
                                  nullptr, nullptr, nullptr, nullptr, nullptr, result);
                batched_cycles += result.cycles_run;
                for (unsigned bit = 0; bit < 8; ++bit) high[bit] += result.led_high_cycles[bit];
            } else {
                s.run_until(now_ps() + 10);
                for (unsigned bit = 0; bit < 8; ++bit) high[bit] += (s.net(NetId::leds).binary() >> bit) & 1;
            }
        }
        random.seed(setup.seed + step); // The two runs draw a different number of batch flags.
        log << now_ps();
        for (unsigned id = 0; id < net_count; ++id) log << ' ' << s.net(static_cast<NetId>(id)).read().str();
        for (auto count : high) log << ' ' << count;
        log << '\n';
    }
    if (batched && batched_cycles < 5000) throw Error("too few batched cycles to mean anything");
    return log.str();
}
std::string in_child(const Setup& setup, bool batched) {
    int pipes[2];
    if (pipe(pipes) != 0) throw Error("pipe failed");
    const auto child = fork();
    if (child < 0) throw Error("fork failed");
    if (child == 0) {
        close(pipes[0]);
        std::string text;
        try { text = transcript(setup, batched); }
        catch (const std::exception& e) { text = std::string("ERROR ") + e.what(); }
        for (size_t sent = 0; sent < text.size();) {
            const auto n = write(pipes[1], text.data() + sent, text.size() - sent);
            if (n <= 0) _exit(1);
            sent += static_cast<size_t>(n);
        }
        _exit(0);
    }
    close(pipes[1]);
    std::string text;
    char buffer[4096];
    for (ssize_t n; (n = read(pipes[0], buffer, sizeof(buffer))) > 0;) text.append(buffer, static_cast<size_t>(n));
    close(pipes[0]);
    int status = 0;
    if (waitpid(child, &status, 0) != child || status != 0 || text.starts_with("ERROR ")) throw Error("child failed: " + text);
    return text;
}
}

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc != 2 && argc != 4) throw Error("usage: vzlab-batch-tests MODEL [ROM OPEN_DRAIN]");
        for (unsigned seed = 1; seed <= 8; ++seed) {
            const Setup setup{argv[1], argc == 4 ? argv[2] : nullptr, argc == 4 ? argv[3] : nullptr, seed};
            const auto events = in_child(setup, false), batched = in_child(setup, true);
            if (events != batched) {
                size_t at = 0;
                while (at < std::min(events.size(), batched.size()) && events[at] == batched[at]) ++at;
                const auto line = [at](const std::string& s) { const auto b = s.rfind('\n', at) + 1; return s.substr(b, s.find('\n', at) - b); };
                throw Error("seed " + std::to_string(seed) + "\n events " + line(events) + "\nbatched " + line(batched));
            }
        }
        std::cout << "PASS batch parity\n"; return 0;
    } catch (const std::exception& e) { std::cerr << "batch failure: " << e.what() << '\n'; return 1; }
}
