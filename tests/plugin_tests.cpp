#include "plugin/host.hpp"
#include "plugins/probe.h"
#include "plugins/timer_pool.h"
#include <functional>
#include <iostream>

using namespace vzlab;
namespace {
void check(bool v, const std::string& msg) { if (!v) throw Error("ASSERT " + msg); }
void eq(uint64_t a, uint64_t e, const std::string& msg) { check(a == e, msg + " expected=" + std::to_string(e) + " actual=" + std::to_string(a)); }
void throws(const std::function<void()>& f, const std::string& diag) {
    try { f(); } catch (const std::exception& e) { check(std::string(e.what()).find(diag) != std::string::npos, e.what()); return; }
    throw Error("ASSERT missed expected rejection: " + diag);
}
std::vector<plugin::Grant> grants(NetId probe = NetId::skew_clk, bool push = false) {
    return {{"reset_n", NetId::reset_n, VZLAB_READ}, {"probe", probe, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE},
            {"sda", NetId::sda, VZLAB_READ | VZLAB_DRIVE, push ? uint32_t(VZLAB_PUSH_PULL) : uint32_t(VZLAB_OPEN_DRAIN)}};
}
const probe_api& inspector(Session& s, size_t id) {
    const auto* api = static_cast<const probe_api*>(s.devices().library(id).extension("vzlab.test.probe/1"));
    check(api && api->header.abi_major == 1 && api->header.struct_bytes >= sizeof(probe_api), "probe extension");
    return *api;
}
probe_stats stats(Session& s, size_t id) { probe_stats o{}; inspector(s, id).snapshot(s.devices().instance(id), &o); return o; }
void fault_sticky(Session& s) {
    check(s.faulted(), "session fault recorded");
    const auto t = now_ps();
    throws([&] { s.run_until(t + 10); }, "faulted"); throws([&] { s.schedule(t + 1, Input::stimulus, Logic::known(0)); }, "faulted");
    throws([&] { s.pause(); }, "faulted"); throws([&] { s.step_edge(); }, "faulted");
    throws([&] { s.snapshot(); }, "faulted"); eq(now_ps(), t, "fault freezes time");
}
} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc != 7 && argc != 8) throw Error("usage: plugin-tests CASE MODEL ROM OD PROBE BUILD [TRACE_DIR]");
        const std::string test = argv[1]; const std::filesystem::path build = argv[6];
        const std::filesystem::path trace_dir = argc == 8 ? std::filesystem::path(argv[7]) : (build / "plugin-traces");
        Config cfg; cfg.trace = true;
        if (test.find("feedback") != std::string::npos || test == "cold") cfg.builtin_rom = false;
        cfg.devices_first = test == "feedback.devices-first";
        if (test == "oscillate") cfg.activity_budget = 64;
        if (test == "released") cfg.sda_pull = Pull::none;
        Session s(argv[2], cfg);
        auto add_rom = [&] { s.devices().add(argv[3], "", {{"addr", NetId::addr, VZLAB_READ | VZLAB_SUBSCRIBE}, {"reset_n", NetId::reset_n, VZLAB_READ}, {"rom_data", NetId::rom_data, VZLAB_DRIVE}}); };
        auto add_od = [&] { return s.devices().add(argv[4], "", {{"sda", NetId::sda, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE, VZLAB_OPEN_DRAIN}}); };

        if (test == "loader") {
            throws([&] { plugin::Library l(build / "missing-device.so"); }, "cannot load device plugin");
            const char* diags[]{"missing required plugin callback", "ABI major mismatch", "table truncated", "returned NULL", "missing vzlab_plugin_entry_v1", "unsupported plugin ABI flags"};
            for (unsigned n = 0; n < 6; ++n) throws([&] { plugin::Library l(build / ("vzlab_bad_abi_" + std::to_string(n) + ".so")); }, diags[n]);
        } else if (test == "negotiation") {
            auto id = s.devices().add(build / "vzlab_probe_prefix.so", "quiet", grants());
            eq(s.devices().library(id).api().header.abi_minor, 77, "minor prefix");
            check(!s.devices().library(id).extension("vzlab.test.probe/1"), "optional tail skipped");
            s.initialize(); eq(s.run_until(25).addr, 3, "prefix device runs");
        } else if (test == "create-failure") {
            throws([&] { s.devices().add(argv[5], "fail-create", grants()); }, "create failed status -11");
            throws([&] { s.devices().add(argv[5], "empty-create", grants()); }, "OK without instance");
            eq(s.devices().active_bindings(), 0, "no bindings"); check(!s.faulted(), "cold create allows retry");
            s.devices().add(argv[5], "quiet", grants()); s.initialize(); eq(s.run_until(5).addr, 1, "fresh instance");
        } else if (test == "rollback") {
            throws([&] { s.devices().add(argv[5], "fail-connect", grants()); }, "connect failed status -10");
            eq(s.devices().active_bindings(), 0, "connect rollback");
            auto id = s.devices().add(argv[5], "stale", grants());
            probe_stats tot{}; inspector(s, id).totals(&tot); eq(tot.destroyed, 1, "destroyed"); eq(tot.stops, 0, "not stopped");
            s.initialize(); eq(static_cast<uint32_t>(stats(s, id).codes[2]), static_cast<uint32_t>(VZLAB_E_STALE), "stale handle");
        } else if (test == "handles") {
            auto id = s.devices().add(argv[5], "checks", grants()); s.initialize(); auto st = stats(s, id);
            const int exp[]{VZLAB_E_WIDTH, VZLAB_E_RIGHTS, VZLAB_E_HANDLE, VZLAB_E_STALE, VZLAB_E_RIGHTS, VZLAB_E_RIGHTS, VZLAB_E_WIDTH, VZLAB_E_ARGUMENT, VZLAB_E_ARGUMENT, VZLAB_E_STATE, VZLAB_E_ARGUMENT};
            for (unsigned n = 0; n < std::size(exp); ++n) check(st.codes[n] == exp[n], "handle check " + std::to_string(n));
            eq(s.net(NetId::skew_clk).binary(), 0, "drive unchanged"); eq(s.devices().timer_count(), 0, "timer unchanged");
        } else if (test == "owner") {
            s.devices().add(argv[5], "quiet", grants());
            auto id = s.devices().add(argv[5], "foreign", grants(NetId::stimulus)); s.initialize();
            auto st = stats(s, id); check(st.codes[2] == VZLAB_E_OWNER && st.codes[3] == VZLAB_E_OWNER, "foreign rejected");
        } else if (test == "owner-thread") {
            auto id = s.devices().add(argv[5], "quiet", grants()); s.initialize(); const auto& api = inspector(s, id);
            check(api.outside_read(s.devices().instance(id)) == VZLAB_E_OWNER, "outside read rejected");
            vzlab_status res = VZLAB_OK; std::thread([&] { res = api.outside_read(s.devices().instance(id)); }).join();
            check(res == VZLAB_E_OWNER, "foreign thread rejected");
        } else if (test == "cold" || test.find("feedback") != std::string::npos) {
            add_rom(); size_t id = test == "cold" ? s.devices().add(argv[5], "quiet", grants()) : 0;
            auto st = s.initialize(); eq(st.rom_data, 7, "plugin ROM cold"); eq(st.comb, 7 ^ 0xa5, "ROM comb"); eq(st.reset_n, 0, "reset"); eq(now_ps(), 0, "t=0");
            if (test == "cold") { auto p = stats(s, id); eq(p.observed_reset, 0, "rst"); eq(p.resets, 1, "resets"); eq(p.starts, 1, "starts"); }
            else for (unsigned n = 1; n <= 300; ++n) {
                st = s.run_until(5 + (n - 1) * 10);
                eq(st.addr, n & 255, "addr"); eq(st.rom_data, (n * 13 + 7) & 255, "plugin ROM");
                eq(st.comb, ((n * 13 + 7) & 255) ^ 0xa5, "comb"); eq(st.captured, ((n - 1) * 13 + 7) & 255, "cap");
                eq(st.cross_capture, n < 2 ? 0 : (n - 2) & 1, "cross"); check(st.settled, "settled");
            }
            std::filesystem::create_directories(trace_dir); s.capture().write_csv(trace_dir / (test + ".csv"));
        } else if (test == "open-drain" || test == "pause" || test == "stale-events") {
            auto id = add_od(); s.initialize(); eq(s.snapshot().sda, 1, "plugin release");
            s.run_until(6); const auto pend = s.devices().next_deadline(); s.pause(); s.pause();
            eq(now_ps(), 6, "pause time"); eq(s.devices().next_deadline(), pend, "pause timer");
            if (test == "stale-events") {
                s.devices().stop(id); eq(s.devices().timer_count(), 0, "cancelled"); s.run_until(20);
                eq(s.devices().publications().size(), 0, "retired quiet"); eq(s.devices().stale_events(), 1, "stale count");
                check(sc_core::sc_get_status() != sc_core::SC_STOPPED, "kernel alive");
            } else {
                eq(s.run_until(7).sda, 0, "od low"); s.schedule(9, Input::pull_low, Logic::known(1)); s.schedule(14, Input::pull_low, Logic::known(0));
                eq(s.run_until(12).sda, 0, "other holds low"); eq(s.run_until(14).sda, 1, "both released");
                eq(s.run_until(17).sda, 0, "second low"); eq(s.run_until(22).sda, 1, "second release");
                auto msgs = s.devices().publications(); eq(msgs.size(), 4, "pub count"); eq(msgs[0].time_ps, 7, "pub time"); eq(msgs[0].message.value.logic.bits, 1, "old SDA");
                s.devices().stop(id); s.run_until(25); eq(s.snapshot().addr, 3, "survives stop");
                throws([&] { add_od(); }, "cold process restart");
            }
        } else if (test.starts_with("timer-retirement")) {
            const auto path = build / "vzlab_device_timer_pool.so";
            const auto fill = s.devices().add(path, "fill", {});
            const auto obs = s.devices().add(path, test == "timer-retirement-zero" ? "observe-zero" : test == "timer-retirement-full" ? "observe-full" : "observe",
                                             {{"clk", NetId::clk, VZLAB_READ | VZLAB_SUBSCRIBE}});
            const auto* ins = static_cast<const timer_pool_api*>(s.devices().library(obs).extension("vzlab.test.timer-pool/1"));
            check(ins && ins->header.abi_major == 1 && ins->header.struct_bytes == sizeof(*ins), "timer-pool ext");
            s.initialize(); s.pause(); eq(s.devices().timer_count(), 64, "pool full");
            timer_pool_stats val{}; ins->snapshot(s.devices().instance(fill), &val); eq(val.accepted, 64, "64 admitted");
            s.devices().stop(fill); s.devices().stop(fill);
            eq(now_ps(), 0, "stop t=0"); eq(s.devices().timer_count(), 0, "0 live"); eq(s.devices().next_deadline(), UINT64_MAX, "no deadline");
            s.run_until(8);
            const uint64_t cnt = test == "timer-retirement-full" ? 64 : 1, tm = test == "timer-retirement-zero" ? 5 : 7;
            ins->snapshot(s.devices().instance(obs), &val);
            eq(val.status, VZLAB_OK, "obs ok"); eq(val.accepted, cnt, "reused"); eq(val.fired, cnt, "fired"); eq(val.last_time, tm, "fire time");
            auto msgs = s.devices().publications(); eq(msgs.size(), cnt, "pubs");
            for (size_t n = 0; n < msgs.size(); ++n) {
                eq(msgs[n].owner, obs, "owner"); eq(msgs[n].time_ps, tm, "ts"); eq(msgs[n].message.value.logic.bits, tm, "ev ts"); eq(msgs[n].message.cookie, 99 + n, "order");
            }
            eq(s.devices().stale_events(), 64, "stale 64"); s.run_until(1064);
            eq(s.devices().publications().size(), cnt, "no dup"); eq(s.devices().timer_count(), 0, "no hidden"); eq(s.devices().stale_events(), 64, "not double");
            timer_pool_totals tot{}; ins->totals(&tot); eq(tot.created, 2, "created"); eq(tot.destroyed, 1, "destroyed"); eq(tot.stops, 1, "stops"); eq(tot.retired_callbacks, 0, "retired cb");
            check(!s.faulted() && sc_core::sc_get_status() != sc_core::SC_STOPPED, "live");
        } else if (test == "dispatch-failure" || test == "fail-reset" || test == "fail-start" || test == "stop-failure") {
            auto id = s.devices().add(argv[5], test == "dispatch-failure" ? "fail-dispatch" : test.c_str(), grants());
            const auto& ins = inspector(s, id);
            if (test == "dispatch-failure") {
                s.initialize(); throws([&] { s.run_until(3); }, "dispatch failed status -11");
                eq(stats(s, id).mutations, 1, "mutations"); eq(s.devices().timer_count(), 1, "timers kept");
                check(s.diagnostic().find("staged effects discarded") != std::string::npos, "diag");
            } else if (test == "stop-failure") { s.initialize(); throws([&] { s.devices().stop(id); }, "stop failed status -11"); }
            else throws([&] { s.initialize(); }, test == "fail-reset" ? "reset failed status -11" : "start failed status -11");
            eq(s.net(NetId::skew_clk).binary(), 0, "d1 discarded"); eq(s.net(NetId::sda).binary(), 1, "d2 discarded");
            eq(s.devices().publications().size(), 0, "pub discarded"); fault_sticky(s);
            s.devices().stop(id); s.devices().stop(id); probe_stats tot{}; ins.totals(&tot);
            eq(tot.stops, 1, "stop once"); eq(tot.destroyed, 1, "destroy once"); eq(s.devices().active_bindings(), 0, "released");
        } else if (test == "unknown" || test == "released" || test == "contention" || test == "oscillate") {
            auto id = s.devices().add(argv[5], test, grants(NetId::skew_clk, test != "oscillate"));
            s.initialize(); if (test == "contention") s.schedule(3, Input::pull_low, Logic::known(1));
            throws([&] { s.run_until(5); }, test == "oscillate" ? "zero-time plugin activity" : test == "released" ? "binary RTL input sda received Z" : "binary RTL input sda received X");
            if (test == "contention") check(!s.net(NetId::sda).diagnostics().empty(), "contention diag");
            fault_sticky(s); const auto& ins = inspector(s, id); s.devices().stop(id); probe_stats tot{}; ins.totals(&tot);
            eq(tot.stops, 1, "stop"); eq(tot.destroyed, 1, "destroy");
        } else if (test == "batch") {
            auto id = s.devices().add(argv[5], "batch", grants()); s.initialize();
            struct Rec { vzlab_event event; uint64_t future[2]; };
            std::vector<Rec> evs(4096); for (size_t n = 0; n < evs.size(); ++n) { evs[n].event.kind = VZLAB_EVENT_PIN; evs[n].event.cookie = n; }
            auto disp = [&](vzlab_batch_v1& b) { return s.devices().library(id).api().dispatch(s.devices().instance(id), &b); };
            vzlab_batch_v1 b{VZLAB_HEADER(vzlab_batch_v1), evs.data(), 4096, sizeof(Rec)};
            eq(disp(b), VZLAB_OK, "4096 batch"); auto v = stats(s, id); eq(v.records, 4096, "recs"); eq(v.checksum, 4096ULL * 4095 / 2, "sum");
            b.stride = 81; check(disp(b) == VZLAB_E_ABI, "stride"); b.stride = sizeof(Rec); b.count = 4097; check(disp(b) == VZLAB_E_ABI, "oversize");
            b.count = 4096; b.header.struct_bytes = 16; check(disp(b) == VZLAB_E_ABI, "trunc"); eq(stats(s, id).records, 4096, "no effect");
        } else {
            plugin::Limits lim;
            if (test == "capacity") lim.operations = 2; else if (test == "timer-limit") lim.timers = 1; else if (test == "publication-limit") lim.publications = 1;
            auto r = grants(test == "postedge" || test == "dynamic-zero" ? NetId::stimulus : NetId::skew_clk);
            if (test == "dynamic-timer" || test == "dynamic-zero") r.push_back({"trigger", NetId::clk, VZLAB_READ | VZLAB_SUBSCRIBE});
            auto id = s.devices().add(argv[5], test, std::move(r), lim); s.initialize();
            if (test == "reads") { s.run_until(3); auto v = stats(s, id); eq(v.before, 0, "old"); eq(v.after, 1, "new"); }
            else if (test == "capacity") {
                s.run_until(3); check(stats(s, id).codes[2] == VZLAB_E_CAPACITY, "cap"); eq(s.net(NetId::skew_clk).binary(), 1, "d1");
                eq(s.devices().timer_count(), 1, "t1"); eq(s.devices().publications().size(), 0, "p0"); s.run_until(12); eq(s.devices().timer_count(), 0, "t0");
            } else if (test == "timer-limit") {
                s.run_until(10); auto v = stats(s, id); check(v.codes[2] == VZLAB_E_CAPACITY, "tlim"); eq(v.timer_count, 1, "cnt"); eq(v.timer_cookies[0], 2, "cookie");
            } else if (test == "publication-limit") {
                check(stats(s, id).codes[2] == VZLAB_E_CAPACITY, "plim"); eq(s.devices().publications().size(), 1, "p1"); eq(s.devices().publications()[0].message.cookie, 101, "c101");
            } else if (test == "timers") {
                s.run_until(20); auto v = stats(s, id); eq(v.timer_count, 3, "t3"); eq(v.timer_cookies[0], 44, "c44"); eq(v.timer_times[0], 0, "t0");
                eq(v.timer_cookies[1], 11, "c11"); eq(v.timer_cookies[2], 22, "c22");
                auto p = s.devices().publications(); eq(p[1].message.value.logic.bits, 0, "p1"); eq(p[2].message.value.logic.bits, 1, "p2");
            } else if (test == "dynamic-timer") {
                s.run_until(30); auto v = stats(s, id); eq(v.timer_count, 3, "dt3"); eq(v.timer_times[0], 7, "7"); eq(v.timer_times[1], 17, "17"); eq(v.timer_times[2], 27, "27");
            } else if (test == "postedge" || test == "dynamic-zero") {
                s.schedule(1, Input::stimulus, Logic::released());
                eq(s.run_until(5).stim_capture, 0, "postedge"); eq(s.net(NetId::stimulus).binary(), 1, "visible"); eq(s.run_until(15).stim_capture, 1, "next edge");
            } else throw Error("unknown plugin test");
        }
        std::cout << "PASS public plugin " << test << '\n'; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
