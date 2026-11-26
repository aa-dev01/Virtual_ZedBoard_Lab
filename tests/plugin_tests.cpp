#include "plugin/host.hpp"
#include "plugins/probe.h"
#include "plugins/timer_pool.h"
#include <functional>
#include <iostream>

using namespace vzlab;
namespace {
void check(bool value, const std::string& text) { if (!value) throw Error("ASSERT " + text); }
void eq(uint64_t value, uint64_t expected, const std::string& text) { check(value == expected, text + " expected=" + std::to_string(expected) + " actual=" + std::to_string(value)); }
void throws(const std::function<void()>& f, const std::string& diagnostic) {
    try { f(); } catch (const std::exception& e) { check(std::string(e.what()).find(diagnostic) != std::string::npos, e.what()); return; }
    throw Error("ASSERT missed expected rejection: " + diagnostic);
}
std::vector<plugin::Grant> grants(NetId probe = NetId::skew_clk, bool push = false) {
    return {{"reset_n", NetId::reset_n, VZLAB_READ}, {"probe", probe, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE},
        {"sda", NetId::sda, VZLAB_READ | VZLAB_DRIVE, push ? uint32_t(VZLAB_PUSH_PULL) : uint32_t(VZLAB_OPEN_DRAIN)}};
}
const probe_api& inspector(Session& s, size_t id) {
    const auto* api = static_cast<const probe_api*>(s.devices().library(id).extension("vzlab.test.probe/1"));
    check(api && api->header.abi_major == 1 && api->header.struct_bytes >= sizeof(probe_api), "probe extension negotiation");
    return *api;
}
probe_stats stats(Session& s, size_t id) { probe_stats out{}; inspector(s,id).snapshot(s.devices().instance(id), &out); return out; }
void add_rom(Session& s, const char* path) {
    s.devices().add(path, "", {{"addr", NetId::addr, VZLAB_READ | VZLAB_SUBSCRIBE}, {"reset_n", NetId::reset_n, VZLAB_READ}, {"rom_data", NetId::rom_data, VZLAB_DRIVE}});
}
size_t add_od(Session& s, const char* path) { return s.devices().add(path, "", {{"sda", NetId::sda, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE, VZLAB_OPEN_DRAIN}}); }
void fault_sticky(Session& s) {
    check(s.faulted(), "session fault recorded");
    const auto time = now_ps();
    throws([&] { s.run_until(time + 10); }, "faulted");
    throws([&] { s.schedule(time + 1, Input::stimulus, Logic::known(0)); }, "faulted");
    throws([&] { s.pause(); }, "faulted"); throws([&] { s.step_edge(); }, "faulted");
    throws([&] { s.snapshot(); }, "faulted"); eq(now_ps(),time,"fault prevents time advancement");
}
}
int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc != 7 && argc != 8) throw Error("usage: plugin-tests CASE MODEL ROM OD PROBE BUILD [TRACE_DIR]");
        std::string test = argv[1]; const std::filesystem::path build = argv[6];
        const std::filesystem::path trace_dir = (argc == 8) ? std::filesystem::path(argv[7]) : (build / "plugin-traces");
        Config config; config.trace = true;
        if (test.find("feedback") != std::string::npos || test == "cold") config.builtin_rom = false;
        config.devices_first = test == "feedback.devices-first";
        if (test == "oscillate") config.activity_budget = 64;
        if (test == "released") config.sda_pull = Pull::none;
        Session s(argv[2],config);
        if (test == "loader") {
            throws([&] { plugin::Library l(build / "missing-device.so"); }, "cannot load device plugin");
            const char* diagnostics[]{"missing required plugin callback", "ABI major mismatch", "table truncated", "returned NULL", "missing vzlab_plugin_entry_v1", "unsupported plugin ABI flags"};
            for (unsigned n=0;n<6;++n) throws([&] { plugin::Library l(build / ("vzlab_bad_abi_" + std::to_string(n) + ".so")); },diagnostics[n]);
        } else if (test == "negotiation") {
            auto id=s.devices().add(build/"vzlab_probe_prefix.so","quiet",grants());
            eq(s.devices().library(id).api().header.abi_minor,77,"newer minor prefix accepted");
            check(!s.devices().library(id).extension("vzlab.test.probe/1"),"optional tail not read beyond size");
            s.initialize(); eq(s.run_until(25).addr,3,"prefix-only device runs");
        } else if(test == "create-failure") {
            throws([&] { s.devices().add(argv[5],"fail-create",grants()); },"create failed status -11");
            throws([&] { s.devices().add(argv[5],"empty-create",grants()); },"OK without instance");
            eq(s.devices().active_bindings(),0,"failed create has no bindings"); check(!s.faulted(),"cold create failure permits corrected setup");
            s.devices().add(argv[5],"quiet",grants()); s.initialize(); eq(s.run_until(5).addr,1,"fresh cold instance after create failure");
        } else if (test == "rollback") {
            throws([&] { s.devices().add(argv[5],"fail-connect",grants()); },"connect failed status -10");
            eq(s.devices().active_bindings(),0,"failed connect released all public bindings/driver rights");
            auto id=s.devices().add(argv[5],"stale",grants());
            const auto& inspect=inspector(s,id); probe_stats totals{}; inspect.totals(&totals);
            eq(totals.destroyed,1,"failed connect safe to destroy"); eq(totals.stops,0,"unconnected instance not stopped");
            s.initialize(); eq(static_cast<uint32_t>(stats(s,id).codes[2]),static_cast<uint32_t>(VZLAB_E_STALE),"rolled-back handle remains stale after slot reuse");
        } else if (test == "handles") {
            auto id=s.devices().add(argv[5],"checks",grants()); s.initialize(); auto state=stats(s,id);
            const int expected[]{VZLAB_E_WIDTH,VZLAB_E_RIGHTS,VZLAB_E_HANDLE,VZLAB_E_STALE,VZLAB_E_RIGHTS,VZLAB_E_RIGHTS,VZLAB_E_WIDTH,VZLAB_E_ARGUMENT,VZLAB_E_ARGUMENT,VZLAB_E_STATE,VZLAB_E_ARGUMENT};
            for (unsigned n=0;n<std::size(expected);++n) check(state.codes[n]==expected[n],"specific handle/phase/value rejection " + std::to_string(n));
            eq(s.net(NetId::skew_clk).binary(),0,"rejected services leave drive unchanged"); eq(s.devices().timer_count(),0,"rejected timer overflow has no effect");
        } else if (test == "owner") {
            s.devices().add(argv[5],"quiet",grants());
            auto id=s.devices().add(argv[5],"foreign",grants(NetId::stimulus)); s.initialize();
            auto state=stats(s,id); check(state.codes[2]==VZLAB_E_OWNER && state.codes[3]==VZLAB_E_OWNER,"foreign handle and foreign service context rejected");
        } else if(test == "owner-thread") {
            auto id=s.devices().add(argv[5],"quiet",grants()); s.initialize(); const auto& api=inspector(s,id);
            check(api.outside_read(s.devices().instance(id))==VZLAB_E_OWNER,"outside-callback service rejected");
            vzlab_status result=VZLAB_OK; void* state=s.devices().instance(id);
            std::thread worker([&] { result=api.outside_read(state); }); worker.join();
            check(result==VZLAB_E_OWNER,"foreign thread cannot enter host services");
        } else if (test == "cold" || test.find("feedback") != std::string::npos) {
            add_rom(s,argv[3]);
            size_t id=0; if(test=="cold") id=s.devices().add(argv[5],"quiet",grants());
            auto state=s.initialize(); eq(state.rom_data,7,"plugin ROM cold setup"); eq(state.comb,7^0xa5,"plugin ROM combinational feedback");
            eq(state.reset_n,0,"cold reset asserted"); eq(now_ps(),0,"no clock progression during cold setup");
            if(test=="cold") { auto p=stats(s,id); eq(p.observed_reset,0,"plugin sees asserted reset"); eq(p.resets,1,"cold reset callback"); eq(p.starts,1,"cold start callback"); }
            else for(unsigned n=1;n<=300;++n) {
                state=s.run_until(5+(n-1)*10);
                eq(state.addr,n&255,"plugin ROM address"); eq(state.rom_data,(n*13+7)&255,"plugin ROM feedback");
                eq(state.comb,((n*13+7)&255)^0xa5,"plugin ROM settled comb"); eq(state.captured,((n-1)*13+7)&255,"plugin ROM pre-edge capture");
                eq(state.cross_capture,n<2?0:(n-2)&1,"external flop equivalent clock path");
                check(state.settled,"publication boundary settled");
            }
            std::filesystem::create_directories(trace_dir);
            s.capture().write_csv(trace_dir / (test + ".csv"));
        } else if (test == "open-drain" || test == "pause" || test == "stale-events") {
            auto id=add_od(s,argv[4]); s.initialize(); eq(s.snapshot().sda,1,"plugin release restores pull-up");
            s.run_until(6); const auto pending=s.devices().next_deadline(); s.pause(); s.pause();
            eq(now_ps(),6,"pause does not advance"); eq(s.devices().next_deadline(),pending,"pause preserves timer");
            if(test=="stale-events") {
                s.devices().stop(id); eq(s.devices().timer_count(),0,"stop cancels work"); s.run_until(20);
                eq(s.devices().publications().size(),0,"retired timer not dispatched"); eq(s.devices().stale_events(),1,"generation rejects stale queued event");
                check(sc_core::sc_get_status()!=sc_core::SC_STOPPED,"plugin stop does not call sc_stop");
            } else {
                eq(s.run_until(7).sda,0,"open drain low at timer");
                s.schedule(9,Input::pull_low,Logic::known(1)); s.schedule(14,Input::pull_low,Logic::known(0));
                eq(s.run_until(12).sda,0,"release by one driver preserves other low"); eq(s.run_until(14).sda,1,"both released");
                eq(s.run_until(17).sda,0,"second plugin low"); eq(s.run_until(22).sda,1,"second plugin release");
                auto messages=s.devices().publications(); eq(messages.size(),4,"inline telemetry count"); eq(messages[0].time_ps,7,"telemetry timestamp");
                eq(messages[0].message.value.logic.bits,1,"read sees old committed SDA before low");
                s.devices().stop(id); s.run_until(25); eq(s.snapshot().addr,3,"normal simulation survives plugin stop");
                throws([&] { add_od(s,argv[4]); },"cold process restart");
            }
        } else if (test == "timer-retirement" || test == "timer-retirement-zero" || test == "timer-retirement-full") {
            const auto path = build / "vzlab_device_timer_pool.so";
            const auto fill = s.devices().add(path, "fill", {});
            const auto observer = s.devices().add(path, test == "timer-retirement-zero" ? "observe-zero" :
                test == "timer-retirement-full" ? "observe-full" : "observe", {{"clk", NetId::clk, VZLAB_READ | VZLAB_SUBSCRIBE}});
            const auto* inspect = static_cast<const timer_pool_api*>(s.devices().library(observer).extension("vzlab.test.timer-pool/1"));
            check(inspect && inspect->header.abi_major == 1 && inspect->header.struct_bytes == sizeof(*inspect), "timer-pool inspection extension");
            s.initialize(); s.pause();
            eq(s.devices().timer_count(),64,"first device fills shared timer pool");
            timer_pool_stats value{}; inspect->snapshot(s.devices().instance(fill), &value);
            eq(value.accepted,64,"all cold-start timer requests admitted");
            s.devices().stop(fill); s.devices().stop(fill);
            eq(now_ps(),0,"stop does not advance physical time");
            eq(s.devices().timer_count(),0,"stop removes live timers");
            eq(s.devices().next_deadline(),UINT64_MAX,"stop cancels retired wakeup");
            // No settle/pause/step between stop and resume: the next callback
            // runs inside sc_start, before owner-side timer scavenging can run.
            s.run_until(8);
            const uint64_t count = test == "timer-retirement-full" ? 64 : 1;
            const uint64_t time = test == "timer-retirement-zero" ? 5 : 7;
            inspect->snapshot(s.devices().instance(observer), &value);
            eq(value.status,VZLAB_OK,"surviving device timer admission succeeds");
            eq(value.accepted,count,"all requested retired slots reusable"); eq(value.fired,count,"all new timers fired");
            eq(value.last_time,time,"pin-armed timer fires at intended physical time");
            auto messages = s.devices().publications(); eq(messages.size(),count,"only surviving device publishes");
            for (size_t n = 0; n < messages.size(); ++n) {
                eq(messages[n].owner,observer,"retired instance cannot publish");
                eq(messages[n].time_ps,time,"host timer timestamp"); eq(messages[n].message.value.logic.bits,time,"public event timestamp");
                eq(messages[n].message.cookie,99+n,"equal-deadline insertion order after reuse");
            }
            eq(s.devices().stale_events(),64,"every retired entry diagnosed once");
            s.run_until(1064); // Past every retired deadline, with many resumed clocks.
            eq(s.devices().publications().size(),count,"no retired or duplicate timer delivery");
            eq(s.devices().timer_count(),0,"no hidden timer remains"); eq(s.devices().stale_events(),64,"retirement not counted twice");
            timer_pool_totals total{}; inspect->totals(&total);
            eq(total.created,2,"independent device instances"); eq(total.destroyed,1,"stopped instance destroyed once");
            eq(total.stops,1,"stop idempotent"); eq(total.retired_callbacks,0,"no retired callback executed");
            check(!s.faulted(),"resumed session remains live");
            check(sc_core::sc_get_status()!=sc_core::SC_STOPPED,"device retirement does not stop SystemC");
        } else if (test == "dispatch-failure" || test == "fail-reset" || test == "fail-start" || test == "stop-failure") {
            const auto mode=test=="dispatch-failure"?"fail-dispatch":test.c_str();
            auto id=s.devices().add(argv[5],mode,grants()); const auto& inspect=inspector(s,id);
            if(test=="dispatch-failure") {
                s.initialize(); throws([&] { s.run_until(3); },"dispatch failed status -11");
                eq(stats(s,id).mutations,1,"private state not rolled back"); eq(s.devices().timer_count(),1,"timer cancellation/addition discarded");
                check(s.diagnostic().find("staged effects discarded")!=std::string::npos,"fault diagnostic retained");
            } else if(test=="stop-failure") { s.initialize(); throws([&] { s.devices().stop(id); },"stop failed status -11"); }
            else throws([&] { s.initialize(); },test=="fail-reset"?"reset failed status -11":"start failed status -11");
            eq(s.net(NetId::skew_clk).binary(),0,"first staged drive discarded"); eq(s.net(NetId::sda).binary(),1,"second staged drive discarded");
            eq(s.devices().publications().size(),0,"staged publication discarded"); fault_sticky(s);
            s.devices().stop(id); s.devices().stop(id); probe_stats total{}; inspect.totals(&total);
            eq(total.stops,1,"stop exactly once"); eq(total.destroyed,1,"destroy exactly once"); eq(s.devices().active_bindings(),0,"cleanup releases all rights");
        } else if (test == "unknown" || test == "released" || test == "contention" || test == "oscillate") {
            auto id=s.devices().add(argv[5],test,grants(NetId::skew_clk,test!="oscillate")); (void)id;
            s.initialize(); if(test=="contention")s.schedule(3,Input::pull_low,Logic::known(1));
            throws([&] { s.run_until(5); },test=="oscillate"?"zero-time plugin activity":test=="released"?"binary RTL input sda received Z":"binary RTL input sda received X");
            if(test=="contention") check(!s.net(NetId::sda).diagnostics().empty(),"central resolver contention diagnostic");
            fault_sticky(s);
            const auto& inspect=inspector(s,id); s.devices().stop(id); probe_stats total{}; inspect.totals(&total);
            eq(total.stops,1,"fault cleanup still invokes stop after activity exhaustion"); eq(total.destroyed,1,"fault cleanup destroys instance");
        } else if (test == "batch") {
            auto id=s.devices().add(argv[5],"batch",grants()); s.initialize();
            struct Record { vzlab_event event; uint64_t future[2]; };
            std::vector<Record> events(4096);
            for(size_t n=0;n<events.size();++n){events[n].event.kind=VZLAB_EVENT_PIN;events[n].event.cookie=n;}
            vzlab_batch_v1 batch{VZLAB_HEADER(vzlab_batch_v1),events.data(),4096,sizeof(Record)};
            eq(s.devices().library(id).api().dispatch(s.devices().instance(id),&batch),VZLAB_OK,"4096 inline records with future stride");
            auto value=stats(s,id); eq(value.records,4096,"all inline events consumed"); eq(value.checksum,4096ULL*4095/2,"independent event checksum");
            batch.stride=81; check(s.devices().library(id).api().dispatch(s.devices().instance(id),&batch)==VZLAB_E_ABI,"unaligned event stride rejected");
            batch.stride=sizeof(Record); batch.count=4097;
            check(s.devices().library(id).api().dispatch(s.devices().instance(id),&batch)==VZLAB_E_ABI,"oversized batch rejected before reading events");
            batch.count=4096; batch.header.struct_bytes=16;
            check(s.devices().library(id).api().dispatch(s.devices().instance(id),&batch)==VZLAB_E_ABI,"truncated batch rejected");
            eq(stats(s,id).records,4096,"invalid batches have no consumption effects");
        } else {
            plugin::Limits limits;
            if(test=="capacity")limits.operations=2;
            if(test=="timer-limit")limits.timers=1;
            if(test=="publication-limit")limits.publications=1;
            auto rights=grants(test=="postedge" || test=="dynamic-zero"?NetId::stimulus:NetId::skew_clk);
            if(test=="dynamic-timer" || test=="dynamic-zero") rights.push_back({"trigger",NetId::clk,VZLAB_READ|VZLAB_SUBSCRIBE});
            auto id=s.devices().add(argv[5],test,std::move(rights),limits);
            s.initialize();
            if(test=="reads") { s.run_until(3); auto v=stats(s,id); eq(v.before,0,"callback reads committed old drive"); eq(v.after,1,"next zero timer sees committed new drive"); }
            else if(test=="capacity") {
                s.run_until(3); check(stats(s,id).codes[2]==VZLAB_E_CAPACITY,"request rejected before partial effects");
                eq(s.net(NetId::skew_clk).binary(),1,"accepted drive commits despite later request rejection"); eq(s.devices().timer_count(),1,"accepted timer reserved capacity");
                eq(s.devices().publications().size(),0,"rejected publication absent"); s.run_until(12); eq(s.devices().timer_count(),0,"accepted timer executes");
            } else if(test=="timer-limit") {
                s.run_until(10); auto v=stats(s,id); check(v.codes[2]==VZLAB_E_CAPACITY,"timer pool admission"); eq(v.timer_count,1,"rejected/cancelled timers absent"); eq(v.timer_cookies[0],2,"only admitted timer observed");
            } else if(test=="publication-limit") {
                check(stats(s,id).codes[2]==VZLAB_E_CAPACITY,"publication pool admission"); eq(s.devices().publications().size(),1,"accepted publication commits"); eq(s.devices().publications()[0].message.cookie,101,"rejected publication not substituted");
            } else if(test=="timers") {
                s.run_until(20); auto v=stats(s,id); eq(v.timer_count,3,"timer ordering/cancellation count");
                eq(v.timer_cookies[0],44,"zero timer deferred in cold settling"); eq(v.timer_times[0],0,"zero timer physical time");
                eq(v.timer_cookies[1],11,"equal-deadline insertion order first"); eq(v.timer_cookies[2],22,"equal-deadline insertion order second");
                auto p=s.devices().publications(); eq(p[1].message.value.logic.bits,0,"same callback old state"); eq(p[2].message.value.logic.bits,1,"successor timer settled state");
            } else if(test=="dynamic-timer") {
                s.run_until(30); auto v=stats(s,id); eq(v.timer_count,3,"pin-armed deadlines not delayed to run target");
                eq(v.timer_times[0],7,"first dynamically armed timer"); eq(v.timer_times[1],17,"second dynamically armed timer"); eq(v.timer_times[2],27,"third dynamically armed timer");
            } else if(test=="postedge" || test=="dynamic-zero") {
                s.schedule(1,Input::stimulus,Logic::released());
                eq(s.run_until(5).stim_capture,0,"timer coincident with rising edge admitted after capture"); eq(s.net(NetId::stimulus).binary(),1,"timer drive visible at same physical time");
                eq(s.run_until(15).stim_capture,1,"timer value captured at next edge");
            } else throw Error("unknown plugin test");
        }
        std::cout << "PASS public plugin " << test << '\n'; return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
