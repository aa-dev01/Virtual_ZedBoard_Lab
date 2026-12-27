#include "sim/session.hpp"
#include <bitset>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {
uint64_t integer(const std::string& t) {
    uint64_t v{}; auto r = std::from_chars(t.data(), t.data() + t.size(), v);
    if (r.ec != std::errc{} || r.ptr != t.data() + t.size()) throw vzlab::Error("invalid integer: " + t);
    return v;
}
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out; std::istringstream in(line);
    for (std::string v; std::getline(in, v, ',');) out.push_back(v);
    return out;
}
void sample(std::ostream& out, const vzlab::Snapshot& s) {
    auto b8 = [](uint8_t v) { return std::bitset<8>(v).to_string(); };
    out << s.stamp.time_ps << ',' << b8(s.addr) << ',' << b8(s.rom_data) << ',' << b8(s.comb) << ',' << b8(s.captured)
        << ',' << unsigned(s.external_ff) << ',' << unsigned(s.cross_capture) << ',' << unsigned(s.stim_capture)
        << ',' << unsigned(s.reset_n) << ',' << b8(s.sync_count) << ',' << unsigned(s.sda) << ',' << unsigned(s.sda_read)
        << ',' << unsigned(s.sda_o) << ',' << unsigned(s.sda_oe) << ',' << (s.sda_oe ? (s.sda_o ? '1' : '0') : 'Z') << '\n';
    if (!out) throw vzlab::Error("observation write failed");
}
}

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        std::filesystem::path model, scenario, output, trace;
        vzlab::Config config; config.initialization = vzlab::ModelInitialization{};
        uint64_t cycles = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto val = [&]() -> std::string { if (++i == argc) throw vzlab::Error("missing value: " + arg); return argv[i]; };
            if (arg == "--model") model = val();
            else if (arg == "--scenario") scenario = val();
            else if (arg == "--output") output = val();
            else if (arg == "--trace") { trace = val(); config.trace = true; }
            else if (arg == "--init") {
                auto m = val();
                if (m != "zero" && m != "one" && m != "random") throw vzlab::Error("invalid initialization mode");
                config.initialization->mode = m == "zero" ? 0 : m == "one" ? 1 : 2;
            } else if (arg == "--seed") {
                auto n = integer(val()); if (n > INT32_MAX) throw vzlab::Error("seed must fit positive int32");
                config.initialization->seed = static_cast<uint32_t>(n);
            } else if (arg == "--devices-first") config.devices_first = true;
            else if (arg == "--cycles") cycles = integer(val());
            else throw vzlab::Error("unknown argument: " + arg);
        }
        if (model.empty()) throw vzlab::Error("--model is required");
        std::vector<std::vector<std::string>> drives; std::vector<uint64_t> observations;
        if (!scenario.empty()) {
            std::ifstream file(scenario); if (!file) throw vzlab::Error("cannot open scenario");
            for (std::string line; std::getline(file, line);) {
                if (line.empty()) continue;
                auto f = fields(line); if (f.size() < 3) throw vzlab::Error("invalid scenario record");
                if (f[0] == "config" && f[1] == "half_period_ps") config.half_period_ps = integer(f[2]);
                else if (f[0] == "config" && f[1] == "reset_release_ps") config.reset_release_ps = integer(f[2]);
                else if (f[0] == "drive" && f.size() == 4) drives.push_back(std::move(f));
                else if (f[0] == "observe") observations.push_back(integer(f[1]));
                else throw vzlab::Error("unsupported scenario record");
            }
        } else {
            if (!cycles || cycles > UINT64_MAX / 10000) throw vzlab::Error("provide a scenario or bounded --cycles");
            config.half_period_ps = 5000; config.reset_release_ps = 2000;
        }
        if (config.half_period_ps > UINT64_MAX / 2) throw vzlab::Error("clock period overflow");
        vzlab::Session session(model, config); session.initialize();
        for (const auto& d : drives) {
            auto port = d[2] == "stimulus" ? vzlab::Input::stimulus : d[2] == "pull_low" ? vzlab::Input::pull_low
                      : d[2] == "external_sda" ? vzlab::Input::external_sda : d[2] == "reset_n" ? vzlab::Input::reset_n
                      : throw vzlab::Error("unknown stimulus target");
            session.schedule(integer(d[1]), port, d[3] == "Z" ? vzlab::Logic::released() : d[3] == "X" ? vzlab::Logic::unknown() : vzlab::Logic::known(integer(d[3])));
        }
        if (scenario.empty()) for (uint64_t c = 20; c + 80 < cycles; c += 200) {
            session.schedule(c * 10000 + 2000, vzlab::Input::stimulus, vzlab::Logic::known(1));
            session.schedule((c + 60) * 10000 + 2000, vzlab::Input::stimulus, vzlab::Logic::known(0));
        }
        std::ofstream file;
        if (!output.empty()) {
            file.open(output); if (!file) throw vzlab::Error("cannot open observation output");
            file << "time_ps,addr,rom_data,comb,captured,external_ff,cross_capture,stim_capture,reset_n,sync_count,sda,sda_read,sda_o,sda_oe,drive\n";
        }
        const auto start = std::chrono::steady_clock::now();
        if (scenario.empty()) session.run_until(cycles * 10000);
        else for (auto t : observations) { auto st = session.run_until(t); if (file.is_open()) sample(file, st); }
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (file.is_open()) file.close();
        const auto fin = session.snapshot(); const auto period = config.half_period_ps * 2;
        const auto edges = fin.stamp.time_ps / period + (fin.stamp.time_ps % period >= config.half_period_ps ? 1 : 0);
        std::cout << std::setprecision(10) << "metrics cycles=" << edges << " wall_seconds=" << seconds
                  << " cycles_per_second=" << edges / seconds << " simulated_seconds_per_wall_second=" << (fin.stamp.time_ps * 1e-12) / seconds
                  << " model_evaluations=" << session.eval_count() << " trace=" << (config.trace ? "on" : "off") << '\n';
        if (!trace.empty()) session.capture().write_csv(trace);
        return 0;
    } catch (const std::exception& e) { std::cerr << "vhdl runner: " << e.what() << '\n'; return 1; }
}
