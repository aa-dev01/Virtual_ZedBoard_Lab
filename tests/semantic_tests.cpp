#include "sim/session.hpp"
#include <chrono>
#include <functional>
#include <iostream>
#include <thread>

using namespace vzlab;
namespace {
void check(bool result, const std::string& message) { if (!result) throw Error("ASSERT " + message); }
void eq(uint64_t actual, uint64_t expected, const std::string& label) {
    check(actual == expected, label + ": expected " + std::to_string(expected) + ", got " + std::to_string(actual));
}
void throws(const std::function<void()>& action, const std::string& text) {
    try { action(); } catch (const std::exception& e) {
        check(std::string(e.what()).find(text) != std::string::npos, "wrong error: " + std::string(e.what())); return;
    }
    throw Error("ASSERT expected diagnostic: " + text);
}
void settle() { while (sc_core::sc_pending_activity_at_current_time()) sc_core::sc_start(sc_core::SC_ZERO_TIME); }
Logic scalar(char c) {
    if (c == 'X') return Logic::unknown();
    if (c == 'Z') return Logic::released();
    return Logic::known(c == '1');
}
void logic() {
    // Independent scalar resolution truth table; neither X nor Z is a wildcard.
    const char states[]{'0', '1', 'X', 'Z'};
    const char* table[]{"0XX0", "X1X1", "XXXX", "01XZ"};
    for (unsigned a = 0; a < 4; ++a) for (unsigned b = 0; b < 4; ++b) {
        const Logic drives[]{scalar(states[a]), scalar(states[b])};
        for (auto pull : {Pull::none, Pull::up, Pull::down}) {
            char expected = table[a][b];
            if (expected == 'Z' && pull != Pull::none) expected = pull == Pull::up ? '1' : '0';
            const auto r = resolve(1, pull, drives);
            check(r.value == scalar(expected), "four-state truth table");
            eq(r.contention, (a == 0 && b == 1) || (a == 1 && b == 0), "contention mask");
        }
    }
    const Logic wide[]{Logic::known(uint64_t{1} << 63, 64), Logic::released(64)};
    eq(resolve(64, Pull::none, wide).value.binary("wide"), uint64_t{1} << 63, "64-bit high bit");
    throws([] { Logic::known(2); }, "exceeds declared width");
    throws([] { Logic::mask(0); }, "width");
    throws([] { Logic::mask(65); }, "width");
    throws([] { Logic{0, 1, 1, 1}.validate(); }, "overlapping X/Z");
    throws([] { Logic::unknown().binary("unknown"); }, "binary RTL");
}
void resolution_or_handles(bool handles) {
    ActivityGuard guard(128); Capture capture(true);
    Net wire("wire", 1, 1, Pull::up, guard, capture);
    const auto sink = wire.bind(10, DriveMode::open_drain, Logic::released());
    const auto push = wire.bind(20, DriveMode::push_pull, Logic::released());
    if (handles) {
        throws([&] { wire.drive(sink, 20, Logic::known(0)); }, "unauthorized");
        throws([&] { wire.drive(sink ^ (uint64_t{1} << 16), 10, Logic::known(0)); }, "invalid driver");
        throws([&] { wire.drive(sink, 10, Logic::known(1)); }, "open-drain");
        wire.release(sink, 10);
        throws([&] { wire.drive(sink, 10, Logic::known(0)); }, "stale");
    }
    sc_core::sc_start(sc_core::SC_ZERO_TIME); settle();
    eq(wire.binary(), 1, "released pull-up");
    if (handles) return;
    wire.drive(sink, 10, Logic::known(0));
    eq(wire.binary(), 1, "drive must be deferred");
    settle(); eq(wire.binary(), 0, "open-drain low");
    wire.drive(push, 20, Logic::known(1)); settle();
    check(wire.read() == Logic::unknown(), "conflict resolves X");
    eq(wire.contention(), 1, "expected contention visible");
    check(!wire.diagnostics().empty(), "contention diagnostic");
    wire.drive(push, 20, Logic::released()); settle(); eq(wire.binary(), 0, "conflict removed");
    wire.drive(sink, 10, Logic::released()); settle(); eq(wire.binary(), 1, "release restores pull-up");
}
void feedback(Session& s) {
    auto state = s.initialize();
    eq(state.comb, 7 ^ 0xa5, "comb initialization after feedback settling");
    for (unsigned n = 1; n <= 300; ++n) {
        state = s.run_until(5 + (n - 1) * 10);
        eq(state.addr, n & 255, "address at exact edge endpoint");
        eq(state.rom_data, (n * 13 + 7) & 255, "external ROM current address");
        eq(state.comb, ((n * 13 + 7) & 255) ^ 0xa5, "comb same-timestamp feedback");
        eq(state.captured, (((n - 1) * 13 + 7) & 255), "pre-edge ROM captured");
        eq(state.external_ff, (n - 1) & 1, "external flop samples old address");
        eq(state.cross_capture, n < 2 ? 0 : (n - 2) & 1, "cross_capture two-flop latency");
        eq(state.sync_count, n & 255, "synchronous counter including wrap");
    }
}
void coincident(Session& s) {
    s.initialize();
    s.schedule(5, Input::stimulus, Logic::known(1));
    s.schedule(15, Input::stimulus, Logic::known(0));
    s.schedule(25, Input::stimulus, Logic::known(1));
    eq(s.run_until(5).stim_capture, 0, "post-edge stimulus at first edge");
    eq(s.net(NetId::stimulus).binary(), 1, "stimulus admitted at same physical timestamp");
    eq(s.run_until(15).stim_capture, 1, "post-edge stimulus at second edge");
    eq(s.run_until(25).stim_capture, 0, "post-edge stimulus at third edge");
    eq(s.run_until(35).stim_capture, 1, "post-edge stimulus eventually captured");
    s.schedule(44, Input::stimulus, Logic::known(0));
    eq(s.run_until(45).stim_capture, 0, "pre-edge setup captured normally");
}
void reset(Session& s) {
    auto state = s.initialize();
    eq(state.reset_n, 0, "initial reset asserted"); eq(state.addr, 0, "initial asynchronous reset");
    s.schedule(12, Input::reset_n, Logic::known(0));
    s.schedule(17, Input::reset_n, Logic::known(1));
    eq(s.run_until(5).addr, 1, "initial reset released before first edge");
    state = s.run_until(12);
    eq(state.addr, 0, "async reset between clock edges"); eq(state.captured, 0, "async reset captured output");
    eq(state.sync_count, 1, "synchronous reset waits for edge");
    eq(s.run_until(15).sync_count, 0, "synchronous reset on next edge");
    eq(s.run_until(17).addr, 0, "reset release does not fabricate edge");
    state = s.run_until(25); eq(state.addr, 1, "counter recovers after reset");
    eq(state.captured, 7, "reset-recovery ROM capture"); eq(state.sync_count, 1, "sync counter recovery");
}
}

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc < 3) throw Error("usage: vzlab-semantic-tests CASE MODEL [BROKEN] [ORDER]");
        const std::string test = argv[1];
        Config config; config.trace = true;
        if (argc > 3) {
            const std::string b = argv[3];
            if (b == "one-eval") config.broken = Broken::one_eval;
            else if (b == "skew") config.broken = Broken::skew_clock;
            else if (b == "pre-edge") config.broken = Broken::pre_edge;
            else if (b == "no-reset") config.broken = Broken::no_async_reset;
            else if (b != "none") throw Error("unknown broken control");
        }
        config.devices_first = argc > 4 && std::string(argv[4]) == "devices-first";
        if (test == "logic") logic();
        else if (test == "resolution" || test == "handles") resolution_or_handles(test == "handles");
        else {
            if (test == "oscillation") config.oscillate = true;
            if (test == "quiet") config.clock_enabled = false;
            if (test == "unknown-z") config.sda_pull = Pull::none;
            Session s(argv[2], config);
            if (test == "feedback") feedback(s);
            else if (test == "coincident") coincident(s);
            else if (test == "reset") reset(s);
            else if (test == "oscillation" || test == "unknown-z") s.initialize();
            else {
                s.initialize();
                if (test == "endpoint") {
                    auto state = s.run_until(5);
                    eq(state.addr, 1, "endpoint includes edge");
                    check(state.settled && state.paused && !sc_core::sc_pending_activity_at_current_time(), "settled publication");
                    const auto evaluations = s.eval_count();
                    eq(s.run_until(5).addr, 1, "repeat boundary stable"); eq(s.eval_count(), evaluations, "no extra evaluation at unchanged boundary");
                    eq(s.step_edge().stamp.time_ps, 10, "step next falling edge");
                    eq(s.step_edge().addr, 2, "step next rising edge");
                } else if (test == "pause" || test == "pause-before-reset") {
                    s.schedule(15, Input::stimulus, Logic::known(1));
                    s.schedule(12, Input::pull_low, Logic::known(1));
                    const auto t = test == "pause" ? 5 : 1;
                    auto before = s.run_until(t); s.pause();
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    eq(now_ps(), t, "pause does not advance simulated time");
                    eq(s.snapshot().addr, before.addr, "pause preserves model state");
                    auto after = s.run_until(15);
                    eq(after.addr, 2, "clock and reset timers survived pause"); eq(after.sda, 0, "pending drive survived pause");
                    eq(after.stim_capture, 0, "pending coincident input remains post-edge");
                    eq(s.run_until(25).stim_capture, 1, "resumed future input capture");
                } else if (test == "reset-postedge") {
                    s.schedule(5, Input::reset_n, Logic::known(0));
                    auto state = s.run_until(5);
                    eq(state.addr, 0, "post-edge asynchronous reset applied");
                    eq(state.sync_count, 1, "post-edge reset cannot retroactively reset sync register");
                    eq(s.run_until(15).sync_count, 0, "sync reset applies next edge");
                } else if (test == "open-drain") {
                    eq(s.snapshot().sda, 1, "released pull-up in compiled model");
                    s.schedule(7, Input::pull_low, Logic::known(1));
                    s.schedule(9, Input::pull_low, Logic::known(0));
                    s.schedule(12, Input::external_sda, Logic::known(0));
                    s.schedule(14, Input::external_sda, Logic::released());
                    eq(s.run_until(7).sda_read, 0, "model OE drives low and re-reads resolved pin");
                    eq(s.run_until(9).sda_read, 1, "model OE release restores pull-up");
                    eq(s.run_until(12).sda_read, 0, "external pull-low reaches model");
                    eq(s.run_until(14).sda_read, 1, "external release reaches model");
                } else if (test == "unknown-x") {
                    s.schedule(7, Input::external_sda, Logic::unknown()); s.run_until(7);
                } else if (test == "contention" || test == "fault-sticky") {
                    s.schedule(7, Input::pull_low, Logic::known(1));
                    s.schedule(7, Input::external_sda, Logic::known(1));
                    if (test == "contention") s.run_until(7);
                    else {
                        throws([&] { s.run_until(7); }, "binary RTL input sda received X");
                        check(s.faulted(), "session marked faulted");
                        const auto time = now_ps();
                        throws([&] { s.run_until(50); }, "session is faulted");
                        eq(now_ps(), time, "fault cannot advance time");
                        check(s.net(NetId::sda).contention() == 1, "contention remains inspectable after fault");
                    }
                } else if (test == "quiet") {
                    eq(s.run_until(100000).stamp.time_ps, 100000, "quiet kernel advances to endpoint");
                    check(s.max_activity() < 128 && s.eval_count() < 16, "no self-sustaining watchdog activity");
                } else if (test == "owner-thread") {
                    std::string diagnostic;
                    std::thread other([&] { try { s.schedule(5, Input::stimulus, Logic::known(1)); } catch (const std::exception& e) { diagnostic = e.what(); } });
                    other.join(); check(diagnostic.find("non-owner") != std::string::npos, "owner-thread enforcement");
                    eq(s.run_until(5).addr, 1, "owner can continue");
                } else if (test == "invalid-control") {
                    s.run_until(5);
                    throws([&] { s.run_until(4); }, "backwards");
                    throws([&] { s.schedule(5, Input::stimulus, Logic::known(1)); }, "committed boundary");
                    throws([&] { s.schedule(6, Input::stimulus, Logic::known(1, 8)); }, "width");
                    eq(s.run_until(15).addr, 2, "invalid control does not corrupt simulation");
                } else throw Error("unknown semantic case: " + test);
            }
        }
        std::cout << "PASS " << test << '\n'; return 0;
    } catch (const std::exception& e) { std::cerr << "semantic failure: " << e.what() << '\n'; return 1; }
}
