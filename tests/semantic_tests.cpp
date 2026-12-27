#include "sim/session.hpp"
#include <chrono>
#include <functional>
#include <iostream>
#include <thread>

using namespace vzlab;
namespace {
void check(bool r, const std::string& msg) { if (!r) throw Error("ASSERT " + msg); }
void eq(uint64_t a, uint64_t e, const std::string& l) { check(a == e, l + ": expected " + std::to_string(e) + ", got " + std::to_string(a)); }
void throws(const std::function<void()>& fn, const std::string& text) {
    try { fn(); } catch (const std::exception& e) { check(std::string(e.what()).find(text) != std::string::npos, "wrong error: " + std::string(e.what())); return; }
    throw Error("ASSERT expected diagnostic: " + text);
}
void settle() { while (sc_core::sc_pending_activity_at_current_time()) sc_core::sc_start(sc_core::SC_ZERO_TIME); }
Logic scalar(char c) { return c == 'X' ? Logic::unknown() : c == 'Z' ? Logic::released() : Logic::known(c == '1'); }

void logic() {
    const char st[]{'0', '1', 'X', 'Z'}, *tbl[]{"0XX0", "X1X1", "XXXX", "01XZ"};
    for (unsigned a = 0; a < 4; ++a) for (unsigned b = 0; b < 4; ++b) {
        const Logic dr[]{scalar(st[a]), scalar(st[b])};
        for (auto pull : {Pull::none, Pull::up, Pull::down}) {
            char exp = tbl[a][b];
            if (exp == 'Z' && pull != Pull::none) exp = pull == Pull::up ? '1' : '0';
            const auto r = resolve(1, pull, dr);
            check(r.value == scalar(exp), "four-state truth table");
            eq(r.contention, (a == 0 && b == 1) || (a == 1 && b == 0), "contention mask");
        }
    }
    const Logic wide[]{Logic::known(uint64_t{1} << 63, 64), Logic::released(64)};
    eq(resolve(64, Pull::none, wide).value.binary("wide"), uint64_t{1} << 63, "64-bit high bit");
    throws([] { Logic::known(2); }, "exceeds declared width");
    throws([] { Logic::mask(0); }, "width"); throws([] { Logic::mask(65); }, "width");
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
        wire.release(sink, 10); throws([&] { wire.drive(sink, 10, Logic::known(0)); }, "stale");
    }
    sc_core::sc_start(sc_core::SC_ZERO_TIME); settle(); eq(wire.binary(), 1, "released pull-up");
    if (handles) return;
    wire.drive(sink, 10, Logic::known(0)); eq(wire.binary(), 1, "deferred"); settle(); eq(wire.binary(), 0, "open-drain low");
    wire.drive(push, 20, Logic::known(1)); settle();
    check(wire.read() == Logic::unknown() && !wire.diagnostics().empty(), "conflict resolves X"); eq(wire.contention(), 1, "contention");
    wire.drive(push, 20, Logic::released()); settle(); eq(wire.binary(), 0, "conflict removed");
    wire.drive(sink, 10, Logic::released()); settle(); eq(wire.binary(), 1, "pull-up restored");
}
} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc < 3) throw Error("usage: vzlab-semantic-tests CASE MODEL [BROKEN] [ORDER]");
        const std::string t = argv[1]; Config cfg; cfg.trace = true;
        if (argc > 3) {
            const std::string b = argv[3];
            cfg.broken = b == "one-eval" ? Broken::one_eval : b == "skew" ? Broken::skew_clock
                       : b == "pre-edge" ? Broken::pre_edge : b == "no-reset" ? Broken::no_async_reset
                       : b == "none" ? Broken::none : throw Error("unknown broken control");
        }
        cfg.devices_first = argc > 4 && std::string(argv[4]) == "devices-first";
        if (t == "logic") logic();
        else if (t == "resolution" || t == "handles") resolution_or_handles(t == "handles");
        else {
            if (t == "oscillation") cfg.oscillate = true;
            if (t == "quiet") cfg.clock_enabled = false;
            if (t == "unknown-z") cfg.sda_pull = Pull::none;
            Session s(argv[2], cfg);
            auto st = s.initialize();
            if (t == "feedback") {
                eq(st.comb, 7 ^ 0xa5, "comb initialization");
                for (unsigned n = 1; n <= 300; ++n) {
                    st = s.run_until(5 + (n - 1) * 10);
                    eq(st.addr, n & 255, "addr"); eq(st.rom_data, (n * 13 + 7) & 255, "rom");
                    eq(st.comb, ((n * 13 + 7) & 255) ^ 0xa5, "comb"); eq(st.captured, ((n - 1) * 13 + 7) & 255, "cap");
                    eq(st.external_ff, (n - 1) & 1, "ff"); eq(st.cross_capture, n < 2 ? 0 : (n - 2) & 1, "cross_capture"); eq(st.sync_count, n & 255, "sync");
                }
            } else if (t == "coincident") {
                s.schedule(5, Input::stimulus, Logic::known(1)); s.schedule(15, Input::stimulus, Logic::known(0)); s.schedule(25, Input::stimulus, Logic::known(1));
                eq(s.run_until(5).stim_capture, 0, "post-edge stimulus at first edge"); eq(s.net(NetId::stimulus).binary(), 1, "admitted");
                eq(s.run_until(15).stim_capture, 1, "post-edge stimulus at second edge"); eq(s.run_until(25).stim_capture, 0, "post-edge stimulus at third edge"); eq(s.run_until(35).stim_capture, 1, "post-edge stimulus eventually captured");
                s.schedule(44, Input::stimulus, Logic::known(0)); eq(s.run_until(45).stim_capture, 0, "pre-edge");
            } else if (t == "reset") {
                eq(st.reset_n, 0, "rst0"); eq(st.addr, 0, "addr0");
                s.schedule(12, Input::reset_n, Logic::known(0)); s.schedule(17, Input::reset_n, Logic::known(1));
                eq(s.run_until(5).addr, 1, "released"); st = s.run_until(12);
                eq(st.addr, 0, "async reset between clock edges"); eq(st.captured, 0, "async reset captured output"); eq(st.sync_count, 1, "sync waits");
                eq(s.run_until(15).sync_count, 0, "sync rst"); eq(s.run_until(17).addr, 0, "no fake edge");
                st = s.run_until(25); eq(st.addr, 1, "recov"); eq(st.captured, 7, "recov rom"); eq(st.sync_count, 1, "recov sync");
            } else if (t == "oscillation" || t == "unknown-z") {
            } else if (t == "endpoint") {
                st = s.run_until(5); eq(st.addr, 1, "edge");
                check(st.settled && st.paused && !sc_core::sc_pending_activity_at_current_time(), "settled");
                const auto ev = s.eval_count(); eq(s.run_until(5).addr, 1, "repeat"); eq(s.eval_count(), ev, "no extra eval");
                eq(s.step_edge().stamp.time_ps, 10, "fall"); eq(s.step_edge().addr, 2, "rise");
            } else if (t == "pause" || t == "pause-before-reset") {
                s.schedule(15, Input::stimulus, Logic::known(1)); s.schedule(12, Input::pull_low, Logic::known(1));
                const uint64_t tp = t == "pause" ? 5 : 1; auto bef = s.run_until(tp); s.pause();
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                eq(now_ps(), tp, "pause frozen"); eq(s.snapshot().addr, bef.addr, "state preserved");
                auto aft = s.run_until(15); eq(aft.addr, 2, "clocks"); eq(aft.sda, 0, "drive"); eq(aft.stim_capture, 0, "post-edge");
                eq(s.run_until(25).stim_capture, 1, "resumed");
            } else if (t == "reset-postedge") {
                s.schedule(5, Input::reset_n, Logic::known(0)); st = s.run_until(5);
                eq(st.addr, 0, "async"); eq(st.sync_count, 1, "sync stays"); eq(s.run_until(15).sync_count, 0, "sync next");
            } else if (t == "open-drain") {
                eq(s.snapshot().sda, 1, "pull-up");
                s.schedule(7, Input::pull_low, Logic::known(1)); s.schedule(9, Input::pull_low, Logic::known(0));
                s.schedule(12, Input::external_sda, Logic::known(0)); s.schedule(14, Input::external_sda, Logic::released());
                eq(s.run_until(7).sda_read, 0, "oe low"); eq(s.run_until(9).sda_read, 1, "oe rel");
                eq(s.run_until(12).sda_read, 0, "ext low"); eq(s.run_until(14).sda_read, 1, "ext rel");
            } else if (t == "unknown-x") {
                s.schedule(7, Input::external_sda, Logic::unknown()); s.run_until(7);
            } else if (t == "contention" || t == "fault-sticky") {
                s.schedule(7, Input::pull_low, Logic::known(1)); s.schedule(7, Input::external_sda, Logic::known(1));
                if (t == "contention") s.run_until(7);
                else {
                    throws([&] { s.run_until(7); }, "binary RTL input sda received X"); check(s.faulted(), "faulted");
                    const auto tm = now_ps(); throws([&] { s.run_until(50); }, "session is faulted");
                    eq(now_ps(), tm, "frozen"); check(s.net(NetId::sda).contention() == 1, "contention inspectable");
                }
            } else if (t == "quiet") {
                eq(s.run_until(100000).stamp.time_ps, 100000, "quiet advance");
                check(s.max_activity() < 128 && s.eval_count() < 16, "no watchdog");
            } else if (t == "owner-thread") {
                std::string diag;
                std::thread([&] { try { s.schedule(5, Input::stimulus, Logic::known(1)); } catch (const std::exception& e) { diag = e.what(); } }).join();
                check(diag.find("non-owner") != std::string::npos, "owner-thread"); eq(s.run_until(5).addr, 1, "owner continues");
            } else if (t == "invalid-control") {
                s.run_until(5);
                throws([&] { s.run_until(4); }, "backwards");
                throws([&] { s.schedule(5, Input::stimulus, Logic::known(1)); }, "committed boundary");
                throws([&] { s.schedule(6, Input::stimulus, Logic::known(1, 8)); }, "width");
                eq(s.run_until(15).addr, 2, "uncorrupted");
            } else throw Error("unknown semantic case: " + t);
        }
        std::cout << "PASS " << t << '\n'; return 0;
    } catch (const std::exception& e) { std::cerr << "semantic failure: " << e.what() << '\n'; return 1; }
}
