#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/capture.hpp"
#include <systemc>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
#include "spi/engine.hpp"
#include "i2c/engine.hpp"
#include "spi_registers.h"
#include "i2c_registers.h"
#endif

using namespace vzlab;
using namespace vzlab::ipc;

namespace {
using vzlab::ipc::Error;

void check(bool condition, const std::string& msg) {
    if (!condition) {
        throw Error("ASSERT " + msg);
    }
}

void child_ok(pid_t child) {
    int status{};
    check(waitpid(child, &status, 0) == child && status == 0, "child process result");
}

struct Server {
    std::filesystem::path path, build;
    pid_t pid{-1};
    explicit Server(std::filesystem::path dir) : build(std::move(dir)) {
        path = build / ("analyzer-test-" + std::to_string(getpid()) + ".sock");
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
        throw Error("supervisor startup timed out");
    }
    ~Server() {
        if (pid > 0) {
            kill(pid, SIGCONT);
            kill(pid, SIGTERM);
            int status{};
            for (unsigned n = 0; n < 100; ++n) {
                if (waitpid(pid, &status, WNOHANG) == pid) return;
                poll(nullptr, 0, 10);
            }
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
    }
    void stop() {
        vzlab::control::Client client(path);
        check(client.command(Op::server_stop).status == ok, "stop supervisor");
        child_ok(pid);
        pid = -1;
        check(!std::filesystem::exists(path), "socket cleanup");
    }
};

vzlab::ipc::Snapshot confirmed(vzlab::control::Client& client, uint64_t boundary = 0, uint64_t serial = 0) {
    vzlab::ipc::Snapshot snapshot;
    for (unsigned n = 0; n < 200; ++n) {
        if (client.snapshot(snapshot) && snapshot.boundary >= boundary && snapshot.serial >= serial) {
            return snapshot;
        }
        wait(client.event(), 20);
    }
    throw Error("settled snapshot timeout");
}

void test_canonical_ordering() {
    const char* expected_names[] = {
        "clk", "reset_n", "rom_data", "external_ff", "stimulus",
        "pull_low", "sda", "addr", "comb", "captured",
        "cross_capture", "stim_capture", "sda_read", "sync_count", "skew_clk",
        "loop", "switches", "buttons", "leds", "segments_lo",
        "segments_hi", "spi_sclk", "spi_cs_n", "spi_mosi", "spi_miso",
        "spi_reset_n", "i2c_reset_n"
    };
    for (uint32_t i = 0; i < 27; ++i) {
        check(std::string(trace::analyzer_net_name(i)) == expected_names[i],
              "canonical net name mismatch for id " + std::to_string(i));
    }
    check(std::string(trace::analyzer_net_name(27)) == "ja1", "net 27 should be ja1");
    check(std::string(trace::analyzer_net_name(58)) == "jd10", "net 58 should be jd10");
    check(std::string(trace::analyzer_net_name(59)) == "unknown", "net 59 should be unknown");
    check(std::string(trace::analyzer_net_name(999)) == "unknown", "out-of-bounds net should be unknown");

    for (uint32_t i = 0; i < 27; ++i) {
        auto parsed = trace::parse_analyzer_net(expected_names[i]);
        check(parsed.has_value() && *parsed == i, "parse canonical name " + std::string(expected_names[i]));
        auto parsed_num = trace::parse_analyzer_net(std::to_string(i));
        check(parsed_num.has_value() && *parsed_num == i, "parse numeric string " + std::to_string(i));
    }
    check(trace::parse_analyzer_net("fabric_reset") == 1, "alias fabric_reset -> 1");
    check(trace::parse_analyzer_net("i2c_scl") == 10, "alias i2c_scl -> 10");
    check(trace::parse_analyzer_net("i2c_sda") == 11, "alias i2c_sda -> 11");
    check(trace::parse_analyzer_net("irq") == 12, "alias irq -> 12");
    check(trace::parse_analyzer_net("gpio") == 18, "alias gpio -> 18");
    check(trace::parse_analyzer_net("spi_cs") == 22, "alias spi_cs -> 22");
    check(trace::parse_analyzer_net("oled_cs_n") == 27, "alias oled_cs_n -> 27");
    check(trace::parse_analyzer_net("acl_int1") == 39, "alias acl_int1 -> 39");

    check(!trace::parse_analyzer_net(""), "empty string rejected");
    check(!trace::parse_analyzer_net("nonexistent_net"), "invalid net name rejected");
    check(!trace::parse_analyzer_net("64"), "net 64 rejected (>= 64)");
    check(!trace::parse_analyzer_net("999"), "net 999 rejected");

    trace::Analyzer analyzer;
    Capture capture{false};
    capture.attach_analyzer(&analyzer);
    analyzer.configure_control(AnalyzerSubop::freerun, 0xFFFFFFFFu);

    capture.record(200, 1, 2, "rom_data", Logic::known(1, 8));
    capture.record(100, 2, 5, "pull_low", Logic::known(1, 1));
    capture.record(100, 1, 8, "comb", Logic::known(1, 1));
    capture.record(100, 1, 1, "reset_n", Logic::known(1, 1));
    capture.record(200, 0, 0, "clk", Logic::known(1, 1));

    capture.commit();

    const auto& events = analyzer.internal_events();
    check(events.size() == 5, "all 5 events ingested");
    check(events[0].time_ps == 100 && events[0].local_delta == 1 && events[0].net_id == 1, "event 0 ordering");
    check(events[1].time_ps == 100 && events[1].local_delta == 1 && events[1].net_id == 8, "event 1 ordering");
    check(events[2].time_ps == 100 && events[2].local_delta == 2 && events[2].net_id == 5, "event 2 ordering");
    check(events[3].time_ps == 200 && events[3].local_delta == 0 && events[3].net_id == 0, "event 3 ordering");
    check(events[4].time_ps == 200 && events[4].local_delta == 1 && events[4].net_id == 2, "event 4 ordering");
}

void test_four_state_triggers() {
    // 1. rising_edge
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::rising_edge;
        cfg.net_id = 13;
        cfg.mask = 1;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "initial value not a rising edge");

        analyzer.ingest_batch({{20, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "0 -> 0 no trigger");

        analyzer.ingest_batch({{30, 0, 13, Logic::unknown()}});
        check(analyzer.status().trigger_hit == 0, "0 -> X no trigger");

        analyzer.ingest_batch({{40, 0, 13, Logic::known(1)}});
        check(analyzer.status().trigger_hit == 0, "X -> 1 no trigger");

        analyzer.ingest_batch({{50, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "1 -> 0 no trigger");

        analyzer.ingest_batch({{60, 0, 13, Logic::known(1)}});
        check(analyzer.status().trigger_hit == 1, "0 -> 1 must trigger rising_edge");
        check(analyzer.status().trigger_time_ps == 60, "trigger time 60ps");
    }

    // 2. falling_edge
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::falling_edge;
        cfg.net_id = 13;
        cfg.mask = 1;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 13, Logic::known(1)}});
        check(analyzer.status().trigger_hit == 0, "initial 1 no trigger");

        analyzer.ingest_batch({{20, 0, 13, Logic::released()}});
        check(analyzer.status().trigger_hit == 0, "1 -> Z no trigger");

        analyzer.ingest_batch({{30, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "Z -> 0 no trigger");

        analyzer.ingest_batch({{40, 0, 13, Logic::known(1)}});
        check(analyzer.status().trigger_hit == 0, "0 -> 1 no trigger for falling_edge");

        analyzer.ingest_batch({{50, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 1, "1 -> 0 must trigger falling_edge");
        check(analyzer.status().trigger_time_ps == 50, "trigger time 50ps");
    }

    // 3. any_edge
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::any_edge;
        cfg.net_id = 13;
        cfg.mask = 1;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 13, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "initial 0 no trigger");

        analyzer.ingest_batch({{20, 0, 13, Logic::unknown()}});
        check(analyzer.status().trigger_hit == 1, "0 -> X must trigger any_edge");
    }

    // 4. value_eq
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::value_eq;
        cfg.net_id = 16;
        cfg.mask = 0xFF;
        cfg.expected = 0xA5;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 16, Logic::known(0x55, 8)}});
        check(analyzer.status().trigger_hit == 0, "0x55 != 0xA5");

        Logic bad = Logic::known(0xA5, 8);
        bad.x = 1;
        analyzer.ingest_batch({{20, 0, 16, bad}});
        check(analyzer.status().trigger_hit == 0, "value with X does not match value_eq");

        analyzer.ingest_batch({{30, 0, 16, Logic::known(0xA5, 8)}});
        check(analyzer.status().trigger_hit == 1, "clean 0xA5 must trigger value_eq");
        check(analyzer.status().trigger_time_ps == 30, "trigger time 30ps");
    }

    // 5. has_unknown_x
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::has_unknown_x;
        cfg.net_id = 6;
        cfg.mask = 1;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 6, Logic::known(0)}});
        analyzer.ingest_batch({{20, 0, 6, Logic::known(1)}});
        check(analyzer.status().trigger_hit == 0, "clean 0 and 1 do not trigger has_unknown_x");

        analyzer.ingest_batch({{30, 0, 6, Logic::unknown()}});
        check(analyzer.status().trigger_hit == 1, "X must trigger has_unknown_x");
    }

    // 6. has_high_z
    {
        trace::Analyzer analyzer;
        TriggerConfig cfg{};
        cfg.kind = TriggerKind::has_high_z;
        cfg.net_id = 6;
        cfg.mask = 1;
        analyzer.configure_trigger(cfg);

        analyzer.ingest_batch({{10, 0, 6, Logic::known(0)}});
        check(analyzer.status().trigger_hit == 0, "clean 0 does not trigger has_high_z");

        analyzer.ingest_batch({{20, 0, 6, Logic::released()}});
        check(analyzer.status().trigger_hit == 1, "Z must trigger has_high_z");
    }
}

void test_qualified_protocol() {
    trace::Analyzer analyzer;
    TriggerConfig cfg{};
    cfg.kind = TriggerKind::falling_edge;
    cfg.net_id = 11; // SDA
    cfg.mask = 1;
    cfg.qual_enabled = 1;
    cfg.qual_net_id = 10; // SCL
    cfg.qual_mask = 1;
    cfg.qual_expected = 1;
    analyzer.configure_trigger(cfg);

    analyzer.ingest_batch({
        {100, 0, 10, Logic::known(0)},
        {100, 0, 11, Logic::known(1)}
    });
    check(analyzer.status().trigger_hit == 0, "initial setup no trigger");

    // Negative: SDA falls while SCL = 0
    analyzer.ingest_batch({{200, 0, 11, Logic::known(0)}});
    check(analyzer.status().trigger_hit == 0, "SDA fall while SCL == 0 must NOT trigger");

    // Restore SDA = 1
    analyzer.ingest_batch({{300, 0, 11, Logic::known(1)}});
    check(analyzer.status().trigger_hit == 0, "SDA rise no trigger");

    // SCL goes high
    analyzer.ingest_batch({{400, 0, 10, Logic::known(1)}});
    check(analyzer.status().trigger_hit == 0, "SCL high alone no trigger");

    // Positive: SDA falls while SCL = 1
    analyzer.ingest_batch({{500, 0, 11, Logic::known(0)}});
    check(analyzer.status().trigger_hit == 1, "SDA fall while SCL == 1 MUST trigger");
    check(analyzer.status().trigger_time_ps == 500, "trigger time 500ps");

    // Same-delta qualifier resolution test
    analyzer.configure_trigger(cfg);
    analyzer.ingest_batch({
        {550, 0, 10, Logic::known(0)},
        {550, 0, 11, Logic::known(1)}
    });
    analyzer.ingest_batch({
        {600, 0, 11, Logic::known(0)},
        {600, 0, 10, Logic::known(1)}
    });
    check(analyzer.status().trigger_hit == 1, "same-delta post_delta must resolve SCL qualifier correctly");
    check(analyzer.status().trigger_time_ps == 600, "trigger time 600ps");
}

void test_ring_wrap_and_freeze() {
    auto shared = create_shared(generation(), 1);
    auto& r = shared.region();

    trace::Analyzer analyzer;
    analyzer.bind_region(&r, append_analyzer_event, publish_analyzer_status);

    // 1. Freerun wrap
    analyzer.configure_control(AnalyzerSubop::freerun, 0xFFFFFFFFu);

    constexpr size_t total_ev = 10000;
    std::vector<trace::RawEvent> batch;
    batch.reserve(total_ev);
    for (size_t i = 0; i < total_ev; ++i) {
        batch.push_back({1000 + i * 10, 0, static_cast<uint32_t>(i % 27), Logic::known(i & 1)});
    }
    analyzer.ingest_batch(batch);

    auto st = latest_analyzer_status(r);
    check(st.total_events == total_ev, "total_events must be 10000");
    check(st.written_events == analyzer_capacity, "written_events must be capped at 8192");
    check(st.overwritten_events == total_ev - analyzer_capacity, "overwritten_events must be 1808");

    std::vector<EventSlot> read_events;
    size_t count = read_analyzer_events(r, read_events, analyzer_capacity);
    check(count == analyzer_capacity, "read exactly 8192 events");
    check(read_events[0].sequence == total_ev - analyzer_capacity, "oldest event sequence");
    check(read_events.back().sequence == total_ev - 1, "newest event sequence");

    for (size_t i = 1; i < count; ++i) {
        check(read_events[i].sequence == read_events[i - 1].sequence + 1, "sequential event numbering");
        check(read_events[i].time_ps > read_events[i - 1].time_ps, "monotonically increasing time");
    }

    // 2. Post-trigger freeze
    analyzer.configure_control(AnalyzerSubop::clear);
    st = latest_analyzer_status(r);
    check(st.total_events == 0 && st.written_events == 0 && st.state == AnalyzerState::disarmed, "clear resets status");

    TriggerConfig cfg{};
    cfg.kind = TriggerKind::rising_edge;
    cfg.net_id = 1;
    cfg.mask = 1;
    cfg.post_trigger_limit = 10;
    analyzer.configure_trigger(cfg);

    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::armed, "analyzer is armed");

    std::vector<trace::RawEvent> pre;
    for (size_t i = 0; i < 5; ++i) {
        pre.push_back({20000 + i * 10, 0, 0, Logic::known(i & 1)});
    }
    analyzer.ingest_batch(pre);
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::armed && st.trigger_hit == 0, "pre-trigger still armed");

    analyzer.ingest_batch({{20050, 0, 1, Logic::known(0)}});
    analyzer.ingest_batch({{20060, 0, 1, Logic::known(1)}});
    st = latest_analyzer_status(r);
    check(st.trigger_hit == 1 && st.state == AnalyzerState::triggered, "analyzer triggered");

    std::vector<trace::RawEvent> post;
    for (size_t i = 0; i < 10; ++i) {
        post.push_back({20070 + i * 10, 0, 0, Logic::known(i & 1)});
    }
    analyzer.ingest_batch(post);
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::captured, "analyzer transitioned to captured");

    std::vector<trace::RawEvent> extra;
    for (size_t i = 0; i < 25; ++i) {
        extra.push_back({20200 + i * 10, 0, 0, Logic::known(i & 1)});
    }
    analyzer.ingest_batch(extra);
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::captured, "state remains captured");
    check(st.dropped_after_freeze == 25, "dropped 25 events after freeze");

    read_events.clear();
    count = read_analyzer_events(r, read_events, 100);
    check(count == 17, "exact frozen event count 17");
    bool trig_found = false;
    for (const auto& ev : read_events) {
        if (ev.flags & event_flag_trigger_hit) {
            trig_found = true;
            check(ev.net_id == 1 && ev.time_ps == 20060, "trigger event details");
        }
    }
    check(trig_found, "trigger hit event flagged in ring");

    // 3. Masked-out net transitions during triggered state must NOT consume post_trigger_limit
    analyzer.configure_control(AnalyzerSubop::clear);
    TriggerConfig masked_cfg{};
    masked_cfg.kind = TriggerKind::rising_edge;
    masked_cfg.net_id = 1;
    masked_cfg.mask = 1;
    masked_cfg.post_trigger_limit = 2;
    masked_cfg.channel_mask = (1ULL << 0) | (1ULL << 1); // net 2 is masked out
    analyzer.configure_trigger(masked_cfg);

    analyzer.ingest_batch({{30000, 0, 1, Logic::known(0)}});
    analyzer.ingest_batch({{30010, 0, 1, Logic::known(1)}});
    st = latest_analyzer_status(r);
    check(st.trigger_hit == 1 && st.state == AnalyzerState::triggered, "masked test triggered");

    // 5 transitions on masked-out net 2 must not consume post_trigger_limit
    for (size_t i = 0; i < 5; ++i) {
        analyzer.ingest_batch({{30020 + i * 10, 0, 2, Logic::known(i & 1)}});
    }
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::triggered,
          "masked-out events must not transition triggered -> captured");

    // 1st selected post-trigger event on net 0 -> still triggered (1 remaining)
    analyzer.ingest_batch({{30100, 0, 0, Logic::known(1)}});
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::triggered,
          "still triggered after 1 of 2 selected post-trigger events");

    // Another masked-out net 2 event -> still triggered
    analyzer.ingest_batch({{30110, 0, 2, Logic::known(0)}});
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::triggered,
          "masked-out event between selected events must not consume post_trigger_limit");

    // 2nd selected post-trigger event on net 0 -> now captured
    analyzer.ingest_batch({{30120, 0, 0, Logic::known(0)}});
    st = latest_analyzer_status(r);
    check(st.state == AnalyzerState::captured,
          "captured after 2 selected post-trigger events");

    read_events.clear();
    count = read_analyzer_events(r, read_events, 100);
    check(count == 4, "exact 4 selected events recorded (pre-trigger 1=0, hit 1=1, 2 post on net 0)");
    for (const auto& ev : read_events) {
        check(ev.net_id != 2, "masked-out net 2 never recorded");
    }
}

void test_pl_worker_pause_on_trigger(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client client(server.path);
    auto initial_snap = confirmed(client);
    check(initial_snap.state == State::paused, "worker starts paused");

    TriggerConfig cfg{};
    cfg.kind = TriggerKind::rising_edge;
    cfg.net_id = 13; // sync_count
    cfg.mask = 1;
    cfg.expected = 1;
    cfg.post_trigger_limit = 32;
    cfg.channel_mask = 0x07FFFFFFu;
    cfg.pause_on_trigger = 1;

    Message req{};
    pack_analyzer_configure(req, cfg);
    auto reply = client.command(req);
    check(reply.status == ok, "analyzer_configure accepted");

    AnalyzerStatus st{};
    for (int t = 0; t < 100; ++t) {
        st = latest_analyzer_status(client.region());
        if (st.state == AnalyzerState::armed) break;
        wait(client.event(), 10);
    }
    check(st.state == AnalyzerState::armed, "analyzer armed in worker");

    auto res_reply = client.command(Op::resume);
    check(res_reply.status == ok, "resume accepted");

    // Send button input to cause sync counter increment
    client.command(Op::inputs, 1, 1);

    bool paused = false;
    vzlab::ipc::Snapshot snap;
    for (unsigned n = 0; n < 200 && !paused; ++n) {
        if (client.snapshot(snap) && snap.state == State::paused && snap.time_ps > 0) {
            paused = true;
            break;
        }
        wait(client.event(), 25);
    }
    check(paused, "worker paused on analyzer trigger");

    st = latest_analyzer_status(client.region());
    check(st.trigger_hit == 1, "trigger hit reported in status");
    check(st.pause_triggered == 1, "pause_triggered reported in status");
    check(st.trigger_net_id == 13, "trigger net is 13 (sync_count)");

    std::vector<EventSlot> events;
    size_t count = read_analyzer_events(client.region(), events, 200);
    check(count > 0, "events recorded around trigger");

    bool has_trig_event = false;
    for (size_t i = 0; i < count; ++i) {
        if (events[i].flags & event_flag_trigger_hit) {
            has_trig_event = true;
            check(events[i].net_id == 13, "event net_id is 13");
            check(events[i].time_ps == st.trigger_time_ps, "event timestamp matches status trigger time");
        }
    }
    check(has_trig_event, "trigger event exists in event ring");

    client.command(Op::shutdown);
    server.stop();
}

void test_cold_restart_isolation(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client client(server.path);
    check(confirmed(client).state == State::paused, "initial paused state");
    const uint64_t gen1 = client.generation();

    TriggerConfig cfg{};
    cfg.kind = TriggerKind::rising_edge;
    cfg.net_id = 0;
    cfg.post_trigger_limit = 100;
    Message req{};
    pack_analyzer_configure(req, cfg);
    client.command(req);

    client.command(Op::resume);
    poll(nullptr, 0, 30);
    client.command(Op::pause);

    auto st1 = latest_analyzer_status(client.region());
    check(st1.total_events > 0, "generation 1 recorded events");

    auto restart_rep = client.command(Op::restart);
    check(restart_rep.status == ok, "restart accepted");

    vzlab::control::Client fresh(server.path);
    check(fresh.generation() != gen1, "cold restart advances generation");
    auto fresh_snap = confirmed(fresh);
    check(fresh_snap.state == State::paused && fresh_snap.time_ps == 0, "cold paused state");

    auto st2 = latest_analyzer_status(fresh.region());
    check(st2.state == AnalyzerState::disarmed, "new session analyzer is disarmed");
    check(st2.total_events == 0, "new session total_events is 0");
    check(st2.written_events == 0, "new session written_events is 0");
    check(st2.overwritten_events == 0, "new session overwritten_events is 0");
    check(st2.dropped_after_freeze == 0, "new session dropped_after_freeze is 0");
    check(st2.trigger_hit == 0, "new session trigger_hit is 0");
    check(st2.pause_triggered == 0, "new session pause_triggered is 0");

    std::vector<EventSlot> ev2;
    size_t count = read_analyzer_events(fresh.region(), ev2, 100);
    check(count == 0, "no residual events in fresh session SHM ring");

    fresh.command(Op::shutdown);
    server.stop();
}

#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
struct SpiI2cTestModule : sc_core::sc_module {
    sc_core::sc_clock clk{"clk", sc_core::sc_time(10, sc_core::SC_NS)};
    sc_core::sc_signal<bool> rst{"rst"};
    Capture capture{false};
    trace::Analyzer analyzer;
    spi::Engine spi;
    i2c::Engine i2c;
    tlm_utils::simple_initiator_socket<SpiI2cTestModule> spi_mmio{"spi_mmio"};
    tlm_utils::simple_initiator_socket<SpiI2cTestModule> i2c_mmio{"i2c_mmio"};

    SC_HAS_PROCESS(SpiI2cTestModule);
    SpiI2cTestModule(sc_core::sc_module_name nm, const char* spi_mod, const char* spi_dev,
                     const char* i2c_mod, const char* i2c_dev)
        : sc_core::sc_module(nm),
          spi("spi", spi_mod, spi_dev),
          i2c("i2c", i2c_mod, i2c_dev)
    {
        capture.attach_analyzer(&analyzer);
        spi.attach_capture(&capture);
        i2c.attach_capture(&capture);
        spi.clk(clk);
        spi.reset_n(rst);
        i2c.clk(clk);
        i2c.reset_n(rst);
        spi_mmio.bind(spi.bridge.tgt_socket);
        i2c_mmio.bind(i2c.bridge.tgt_socket);
        SC_THREAD(run);
    }

    void put_spi(uint32_t reg, uint32_t val) {
        tlm::tlm_generic_payload p;
        sc_core::sc_time d = sc_core::SC_ZERO_TIME;
        p.set_address(SPI_BASE + reg);
        p.set_command(tlm::TLM_WRITE_COMMAND);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        p.set_data_length(4);
        p.set_streaming_width(4);
        spi_mmio->b_transport(p, d);
    }

    void put_i2c(uint32_t reg, uint32_t val) {
        tlm::tlm_generic_payload p;
        sc_core::sc_time d = sc_core::SC_ZERO_TIME;
        p.set_address(I2C_BASE + reg);
        p.set_command(tlm::TLM_WRITE_COMMAND);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        p.set_data_length(4);
        p.set_streaming_width(4);
        i2c_mmio->b_transport(p, d);
    }

    void run() {
        rst = false;
        sc_core::wait(20, sc_core::SC_NS);
        rst = true;
        sc_core::wait(40, sc_core::SC_NS);

        TriggerConfig cfg{};
        cfg.kind = TriggerKind::falling_edge;
        cfg.net_id = 22; // spi_cs_n
        cfg.mask = 1;
        cfg.post_trigger_limit = 100;
        analyzer.configure_trigger(cfg);

        put_spi(SPI_COMMAND, SPI_SELECT);
        sc_core::wait(30, sc_core::SC_NS);

        put_spi(SPI_TX, 0xA5);
        put_spi(SPI_COMMAND, SPI_START);
        sc_core::wait(500, sc_core::SC_NS);

        put_spi(SPI_COMMAND, SPI_DESELECT);
        sc_core::wait(50, sc_core::SC_NS);

        put_i2c(I2C_COMMAND, I2C_START);
        sc_core::wait(500, sc_core::SC_NS);

        capture.commit();
    }
};

void test_arm_spi_i2c_pin_capture(const char* spi_mod, const char* spi_dev,
                                  const char* i2c_mod, const char* i2c_dev) {
    SpiI2cTestModule tb("spi_i2c_tb", spi_mod, spi_dev, i2c_mod, i2c_dev);
    sc_core::sc_start(2000, sc_core::SC_NS);

    check(tb.analyzer.status().trigger_hit == 1, "trigger hit on spi_cs_n");
    check(tb.analyzer.status().trigger_net_id == 22, "trigger net is 22");

    const auto& events = tb.analyzer.internal_events();
    bool saw_cs = false, saw_sclk = false, saw_mosi = false, saw_i2c_scl = false;
    for (const auto& ev : events) {
        if (ev.net_id == 22) saw_cs = true;
        if (ev.net_id == 21) saw_sclk = true;
        if (ev.net_id == 23) saw_mosi = true;
        if (ev.net_id == 10) saw_i2c_scl = true;
    }
    check(saw_cs, "saw spi_cs_n transitions");
    check(saw_sclk, "saw spi_sclk transitions");
    check(saw_mosi, "saw spi_mosi transitions");
    check(saw_i2c_scl, "saw i2c_scl transitions");
}
#endif

} // namespace

int sc_main(int argc, char** argv) {
    using vzlab::ipc::Error;
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        check(argc >= 2, "usage: vzlab-analyzer-tests CASE [BUILD]");
        const std::string test = argv[1];
        if (test == "canonical-ordering") test_canonical_ordering();
        else if (test == "four-state-triggers") test_four_state_triggers();
        else if (test == "qualified-protocol") test_qualified_protocol();
        else if (test == "ring-wrap-and-freeze") test_ring_wrap_and_freeze();
        else if (test == "pl-worker-pause-on-trigger") {
            check(argc >= 3, "missing build path");
            test_pl_worker_pause_on_trigger(argv[2]);
        }
        else if (test == "cold-restart-isolation") {
            check(argc >= 3, "missing build path");
            test_cold_restart_isolation(argv[2]);
        }
#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
        else if (test == "arm-spi-i2c-pin-capture") {
            test_arm_spi_i2c_pin_capture(VZLAB_SPI_MODEL, VZLAB_SPI_DEVICE,
                                         VZLAB_I2C_MODEL, VZLAB_I2C_DEVICE);
        }
#endif
        else throw Error("unknown analyzer test case: " + test);

        std::cout << "PASS analyzer " << test << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "analyzer failure: " << e.what() << '\n';
        return 1;
    }
}
