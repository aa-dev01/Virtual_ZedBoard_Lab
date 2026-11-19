#include "ipc/protocol.hpp"
#include "sim/pmod_mux.hpp"
#include "trace/analyzer.hpp"
#include "trace/capture.hpp"
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <systemc>
#include <utility>

using namespace vzlab;
using namespace vzlab::sim;
using namespace vzlab::ipc;

namespace {

void check(bool condition, const std::string& msg) {
    if (!condition) {
        throw std::runtime_error("ASSERT FAILED: " + msg);
    }
}

template <class F>
void expect_out_of_range(F&& fn, const std::string& msg) {
    bool threw = false;
    try {
        fn();
    } catch (const std::out_of_range&) {
        threw = true;
    }
    check(threw, msg);
}

void test_mux_net_mapping() {
    static_assert(kBaseNetId == 27u);
    static_assert(kPinsPerHeader == 8u);
    static_assert(kHeaderCount == 4u);
    static_assert(kPinCount == 32u);
    static_assert(analyzer_max_nets == 64u);
    static_assert(version == 11u);

    const std::array<PmodHeader, 4> headers = {
        PmodHeader::JA, PmodHeader::JB, PmodHeader::JC, PmodHeader::JD
    };
    const std::array<const char*, 4> prefixes = {"ja", "jb", "jc", "jd"};

    ActivityGuard guard(256);
    Capture capture(false);
    PmodMux mux(guard, capture);

    std::size_t expected_idx = 0;
    for (std::size_t h = 0; h < headers.size(); ++h) {
        for (std::size_t s = 0; s < kPhysicalPins.size(); ++s) {
            const uint8_t phys = kPhysicalPins[s];
            const auto slot = pin_slot(phys);
            check(slot.has_value() && *slot == s, "pin_slot matches physical pin " + std::to_string(phys));

            const std::size_t idx = pin_index(headers[h], phys);
            check(idx == expected_idx, "pin_index monotonic");

            const uint32_t cid = canonical_net_id(headers[h], phys);
            check(cid == 27u + static_cast<uint32_t>(expected_idx), "canonical_net_id 27..58");

            const std::string expected_name = std::string(prefixes[h]) + std::to_string(phys);
            check(pin_name(idx) == expected_name, "pin_name matches " + expected_name);
            check(trace::analyzer_net_name(cid) == expected_name, "analyzer_net_name matches " + expected_name);
            check(trace::analyzer_net_name(cid, true) == expected_name, "analyzer_net_name(arm_mode) matches " + expected_name);

            const auto parsed_name = trace::parse_analyzer_net(expected_name);
            check(parsed_name.has_value() && *parsed_name == cid, "parse_analyzer_net name " + expected_name);

            const auto parsed_num = trace::parse_analyzer_net(std::to_string(cid));
            check(parsed_num.has_value() && *parsed_num == cid, "parse_analyzer_net numeric " + std::to_string(cid));

            check(static_cast<unsigned>(plugin_net_id(headers[h], phys)) == 2u + idx, "plugin_net_id offset +2");
            check(&mux.net(headers[h], phys) == &mux.net_by_index(idx), "net() == net_by_index()");
            check(&mux.net(headers[h], phys) == &mux.net_by_canonical_id(cid), "net() == net_by_canonical_id()");

            ++expected_idx;
        }
    }
    check(expected_idx == 32u, "all 32 Pmod pins verified");

    // Verify invalid physical pins (GND/VCC = 5, 6, 11, 12, plus 0 and 255) are rejected
    for (uint8_t bad_pin : {uint8_t{0}, uint8_t{5}, uint8_t{6}, uint8_t{11}, uint8_t{12}, uint8_t{255}}) {
        check(!pin_slot(bad_pin).has_value(), "pin_slot rejects invalid pin " + std::to_string(bad_pin));
        expect_out_of_range([&] { (void)pin_index(PmodHeader::JA, bad_pin); },
                            "pin_index rejects pin " + std::to_string(bad_pin));
        expect_out_of_range([&] { (void)canonical_net_id(PmodHeader::JD, bad_pin); },
                            "canonical_net_id rejects pin " + std::to_string(bad_pin));
    }

    // Verify invalid header & out-of-range indices / canonical IDs
    expect_out_of_range([&] { (void)pin_index(static_cast<PmodHeader>(4), 1); }, "invalid header throws");
    expect_out_of_range([&] { (void)pin_name(32); }, "pin_name(32) throws");
    expect_out_of_range([&] { (void)mux.net_by_index(32); }, "net_by_index(32) throws");
    expect_out_of_range([&] { (void)mux.net_by_canonical_id(26); }, "net_by_canonical_id(26) throws");
    expect_out_of_range([&] { (void)mux.net_by_canonical_id(59); }, "net_by_canonical_id(59) throws");

    // Verify OLED and ACL functional aliases
    const std::array<std::pair<const char*, uint32_t>, 16> aliases = {{
        {"oled_cs_n", 27}, {"oled_mosi", 28}, {"oled_miso", 29}, {"oled_sclk", 30},
        {"oled_dc_n", 31}, {"oled_res_n", 32}, {"oled_vbat_n", 33}, {"oled_vdd_n", 34},
        {"acl_cs_n", 35}, {"acl_sdo", 36}, {"acl_sda", 37}, {"acl_sdi", 37},
        {"acl_scl", 38}, {"acl_sclk", 38}, {"acl_int1", 39}, {"acl_int2", 40}
    }};
    for (const auto& [alias, expected_id] : aliases) {
        const auto parsed = trace::parse_analyzer_net(alias);
        check(parsed.has_value() && *parsed == expected_id, std::string("alias ") + alias);
    }
    check(trace::analyzer_net_name(59) == "unknown", "net 59 is unknown");
    check(!trace::parse_analyzer_net("64").has_value(), "net 64 rejected");

    // Verify plugin graph layout (34 nets: clk, reset_n, ja1..jd10)
    Net clk("clk", 0, 1, Pull::none, guard, capture);
    Net reset_n("reset_n", 1, 1, Pull::none, guard, capture);
    auto graph = mux.make_plugin_graph(clk, reset_n);
    check(graph.nets.size() == 34u, "plugin graph has 34 nets");
    check(graph.nets[0] == &clk, "graph.nets[0] == clk");
    check(graph.nets[1] == &reset_n, "graph.nets[1] == reset_n");
    check(graph.nets[static_cast<std::size_t>(plugin_net_id(PmodHeader::JA, 1))] == &mux.net(PmodHeader::JA, 1),
          "graph JA1 slot matches");
    check(graph.nets[static_cast<std::size_t>(plugin_net_id(PmodHeader::JD, 10))] == &mux.net(PmodHeader::JD, 10),
          "graph JD10 slot matches");
    check(!graph.faulted(), "default plugin graph not faulted");
    graph.fail("probe");
    check(graph.faulted() && graph.diagnostic() == "probe", "default plugin graph fault callbacks work");

    // Partial callback override (only faulted or only fail) must be rejected
    {
        bool threw_only_faulted = false;
        try {
            (void)mux.make_plugin_graph(clk, reset_n, []() { return false; });
        } catch (const std::invalid_argument&) {
            threw_only_faulted = true;
        }
        check(threw_only_faulted, "make_plugin_graph rejects faulted without fail");

        bool threw_only_fail = false;
        try {
            (void)mux.make_plugin_graph(clk, reset_n, {}, [](std::string) {});
        } catch (const std::invalid_argument&) {
            threw_only_fail = true;
        }
        check(threw_only_fail, "make_plugin_graph rejects fail without faulted");
    }
}

void test_mux_four_state_resolution() {
    ActivityGuard guard(256);
    Capture capture(false);

    std::array<Pull, kPinCount> pulls{};
    pulls[pin_index(PmodHeader::JB, 3)] = Pull::up; // Open-drain wired-AND SDA pin

    PmodMux mux(guard, capture, pulls);

    // 1. Floating pin (JA1, Pull::none) -> Z
    const auto d_float = mux.bind(PmodHeader::JA, 1, 10, DriveMode::push_pull, Logic::released());

    // 2. Push-pull contention on JA2 (driver A = 0, driver B = 1) -> X with contention > 0
    const auto d_pp_a = mux.bind(PmodHeader::JA, 2, 20, DriveMode::push_pull, Logic::known(0));
    const auto d_pp_b = mux.bind(PmodHeader::JA, 2, 21, DriveMode::push_pull, Logic::known(1));

    // 3. Open-drain wired-AND on JB3 with Pull::up
    const auto d_od_a = mux.bind(PmodHeader::JB, 3, 30, DriveMode::open_drain, Logic::released());
    const auto d_od_b = mux.bind(PmodHeader::JB, 3, 31, DriveMode::open_drain, Logic::released());

    sc_core::sc_start(sc_core::SC_ZERO_TIME);

    // Floating -> Z
    {
        const Logic v = mux.read(PmodHeader::JA, 1);
        check(v.z == 1 && v.x == 0 && v.bits == 0, "floating JA1 resolves to Z");
    }

    // Push-pull 0 vs 1 contention -> X
    {
        const Logic v = mux.read(PmodHeader::JA, 2);
        check(v.x == 1 && v.z == 0 && v.bits == 0, "push-pull 0 vs 1 contention resolves to X");
        check(mux.net(PmodHeader::JA, 2).contention() > 0, "contention counter incremented");
    }

    // Open-drain both released -> pulled up to 1
    {
        const Logic v = mux.read(PmodHeader::JB, 3);
        check(v.bits == 1 && v.x == 0 && v.z == 0, "open-drain with Pull::up resolves to 1 when released");
    }

    // Open-drain wired-AND: driver A pulls low -> 0
    mux.drive(PmodHeader::JB, 3, d_od_a, 30, Logic::known(0));
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JB, 3) == Logic::known(0), "open-drain driver A pulling 0 -> 0");

    // Both pull low -> 0 (no contention on open-drain 0+0)
    mux.drive(PmodHeader::JB, 3, d_od_b, 31, Logic::known(0));
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JB, 3) == Logic::known(0), "open-drain both pulling 0 -> 0");
    check(mux.net(PmodHeader::JB, 3).contention() == 0, "open-drain wired-AND has zero contention");

    // Release driver A -> driver B still holds 0
    mux.release(PmodHeader::JB, 3, d_od_a, 30);
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JB, 3) == Logic::known(0), "releasing one open-drain driver leaves 0");

    // Release driver B -> pull-up restores 1
    mux.release(PmodHeader::JB, 3, d_od_b, 31);
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JB, 3) == Logic::known(1), "releasing both open-drain drivers restores 1 via Pull::up");

    // Release both push-pull drivers on JA2 -> restores Z (Pull::none)
    mux.release(PmodHeader::JA, 2, d_pp_a, 20);
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 2) == Logic::known(1), "releasing 0-driver leaves 1-driver on JA2");

    mux.release(PmodHeader::JA, 2, d_pp_b, 21);
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 2) == Logic::released(), "releasing all drivers on JA2 restores Z");

    // Drive floating JA1 to 1, then release -> restores Z
    mux.drive(PmodHeader::JA, 1, d_float, 10, Logic::known(1));
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 1) == Logic::known(1), "driven JA1 reads 1");
    mux.release(PmodHeader::JA, 1, d_float, 10);
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 1) == Logic::released(), "released JA1 restores Z");
}

void test_mux_fault_injection() {
    ActivityGuard guard(256);
    Capture capture(false);
    trace::Analyzer analyzer;
    PmodMux mux(guard, capture);

    const uint32_t id_ja1 = canonical_net_id(PmodHeader::JA, 1);   // 27
    const uint32_t id_jb7 = canonical_net_id(PmodHeader::JB, 7);   // 39
    const uint32_t id_jd10 = canonical_net_id(PmodHeader::JD, 10); // 58
    check(id_ja1 == 27u && id_jb7 == 39u && id_jd10 == 58u, "canonical IDs 27, 39, 58");

    const auto d_ja1 = mux.bind(PmodHeader::JA, 1, 1, DriveMode::push_pull, Logic::known(1));
    const auto d_jb7 = mux.bind(PmodHeader::JB, 7, 1, DriveMode::push_pull, Logic::known(0));
    const auto d_jd10 = mux.bind(PmodHeader::JD, 10, 1, DriveMode::push_pull, Logic::known(1));
    (void)d_ja1;
    (void)d_jb7;
    (void)d_jd10;

    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    check(mux.read(PmodHeader::JA, 1) == Logic::known(1), "initial JA1 = 1");
    check(mux.read(PmodHeader::JB, 7) == Logic::known(0), "initial JB7 = 0");
    check(mux.read(PmodHeader::JD, 10) == Logic::known(1), "initial JD10 = 1");

    // Out-of-range fault calls rejected cleanly
    check(!mux.inject_fault(26u, FaultKind::stuck_0, 1ULL, &analyzer), "net 26 rejected by PmodMux");
    check(!mux.inject_fault(59u, FaultKind::stuck_0, 1ULL, &analyzer), "net 59 rejected by PmodMux");
    check(!mux.clear_fault(26u, &analyzer), "clear net 26 rejected by PmodMux");
    check(!mux.clear_fault(59u, &analyzer), "clear net 59 rejected by PmodMux");

    // Also set a non-Pmod fault (net 16) on analyzer to ensure Pmod global clear preserves it
    analyzer.set_fault_state(16u, FaultKind::stuck_1, 0xFFULL);

    // 1. stuck_0 on JA1 (27)
    check(mux.inject_fault(id_ja1, FaultKind::stuck_0, 1ULL, &analyzer), "inject stuck_0 on JA1");
    // 2. stuck_1 on JB7 (39)
    check(mux.inject_fault(id_jb7, FaultKind::stuck_1, 1ULL, &analyzer), "inject stuck_1 on JB7");
    // 3. force_x on JD10 (58)
    check(mux.inject_fault(id_jd10, FaultKind::force_x, 1ULL, &analyzer), "inject force_x on JD10");

    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 1) == Logic::known(0), "JA1 stuck_0 overrides 1 -> 0");
    check(mux.read(PmodHeader::JB, 7) == Logic::known(1), "JB7 stuck_1 overrides 0 -> 1");
    check(mux.read(PmodHeader::JD, 10) == Logic::unknown(), "JD10 force_x overrides 1 -> X");
    check(mux.net(PmodHeader::JD, 10).contention() > 0, "JD10 force_x increments contention");

    const auto& st = analyzer.status();
    const uint64_t expected_mask = (1ULL << 16) | (1ULL << 27) | (1ULL << 39) | (1ULL << 58);
    check(st.active_fault_mask == expected_mask, "64-bit active_fault_mask has bits 16, 27, 39, 58");
    check(st.net_fault_kind[27] == static_cast<uint8_t>(FaultKind::stuck_0), "net_fault_kind[27] == stuck_0");
    check(st.net_fault_kind[39] == static_cast<uint8_t>(FaultKind::stuck_1), "net_fault_kind[39] == stuck_1");
    check(st.net_fault_kind[58] == static_cast<uint8_t>(FaultKind::force_x), "net_fault_kind[58] == force_x");
    check(st.net_fault_mask[58] == 1ULL, "net_fault_mask[58] == 1");

    // 4. open_z (force_z) on JD10 (58)
    check(mux.inject_fault(id_jd10, FaultKind::open_z, 1ULL, &analyzer), "inject open_z on JD10");
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JD, 10) == Logic::released(), "JD10 open_z overrides 1 -> Z");
    check(analyzer.status().net_fault_kind[58] == static_cast<uint8_t>(FaultKind::open_z), "net_fault_kind[58] == open_z");

    // 5. Single-net clear on JB7 (39)
    check(mux.clear_fault(id_jb7, &analyzer), "single clear JB7");
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JB, 7) == Logic::known(0), "JB7 restored to driven 0");
    check((analyzer.active_fault_mask() & (1ULL << 39)) == 0, "bit 39 cleared in active_fault_mask");
    check((analyzer.active_fault_mask() & (1ULL << 27)) != 0, "bit 27 still active");
    check((analyzer.active_fault_mask() & (1ULL << 58)) != 0, "bit 58 still active");

    // 6. Global Pmod clear
    check(mux.clear_fault(0xFFFFFFFFu, &analyzer), "global Pmod clear");
    sc_core::sc_start(10, sc_core::SC_PS);
    check(mux.read(PmodHeader::JA, 1) == Logic::known(1), "JA1 restored to driven 1");
    check(mux.read(PmodHeader::JD, 10) == Logic::known(1), "JD10 restored to driven 1");
    check((analyzer.active_fault_mask() & ((1ULL << 27) | (1ULL << 39) | (1ULL << 58))) == 0,
          "all Pmod bits cleared in active_fault_mask");
    check((analyzer.active_fault_mask() & (1ULL << 16)) != 0,
          "non-Pmod fault bit 16 preserved across Pmod global clear");
}

void test_mux_analyzer_capture() {
    ActivityGuard guard(256);
    Capture initial_capture(false);
    Capture capture(false);
    trace::Analyzer analyzer;

    PmodMux mux(guard, initial_capture);
    mux.rebind_capture(capture);
    capture.attach_analyzer(&analyzer);

    // Low-index net 3 (external_ff) to verify net 35 (3 + 32) does NOT alias net 3
    Net low_net3("external_ff", 3, 1, Pull::none, guard, capture);

    const auto d_low3 = low_net3.bind(1, DriveMode::push_pull, Logic::known(0));
    const auto d_jb1 = mux.bind(PmodHeader::JB, 1, 1, DriveMode::push_pull, Logic::known(0));   // net 35
    const auto d_jd10 = mux.bind(PmodHeader::JD, 10, 1, DriveMode::push_pull, Logic::known(0)); // net 58

    sc_core::sc_start(sc_core::SC_ZERO_TIME);
    capture.commit();

    // Verify 64-bit IPC pack/unpack round-trip preserves upper bits (35, 58)
    {
        const uint64_t hi_mask = (1ULL << 35) | (1ULL << 58);
        const Message ctrl_msg = pack_analyzer_control(AnalyzerSubop::freerun, hi_mask);
        const auto [subop, mask_out] = unpack_analyzer_control(ctrl_msg);
        check(subop == AnalyzerSubop::freerun && mask_out == hi_mask, "pack/unpack_analyzer_control preserves 64-bit mask");

        TriggerConfig cfg{};
        cfg.kind = TriggerKind::rising_edge;
        cfg.net_id = 58;
        cfg.mask = 1;
        cfg.expected = 1;
        cfg.post_trigger_limit = 64;
        cfg.pause_on_trigger = 1;
        cfg.channel_mask = hi_mask;
        const Message cfg_msg = pack_analyzer_configure(cfg);
        const TriggerConfig unpacked = unpack_analyzer_configure(cfg_msg);
        check(unpacked.net_id == 58 && unpacked.channel_mask == hi_mask && unpacked.pause_on_trigger == 1,
              "pack/unpack_analyzer_configure preserves 64-bit channel_mask and fields");
    }

    // Part A: Enable ONLY net 35 (bit 35 set, bit 3 CLEAR). Both net 3 and net 35 toggle.
    analyzer.control(AnalyzerSubop::clear);
    analyzer.control(AnalyzerSubop::freerun, 1ULL << 35);

    low_net3.drive(d_low3, 1, Logic::known(1));
    mux.drive(PmodHeader::JB, 1, d_jb1, 1, Logic::known(1));
    sc_core::sc_start(10, sc_core::SC_PS);
    capture.commit();

    {
        const auto& evs = analyzer.internal_events();
        bool saw_35 = false;
        bool saw_3 = false;
        for (const auto& ev : evs) {
            if (ev.net_id == 35u) saw_35 = true;
            if (ev.net_id == 3u) saw_3 = true;
        }
        check(saw_35, "net 35 (JB1) captured when bit 35 is enabled");
        check(!saw_3, "net 3 must NOT be captured when only bit 35 is enabled (no mod-32 aliasing)");
    }

    // Part B: Enable ONLY net 3 (bit 3 set, bit 35 CLEAR). Both net 3 and net 35 toggle back.
    analyzer.control(AnalyzerSubop::clear);
    analyzer.control(AnalyzerSubop::freerun, 1ULL << 3);

    low_net3.drive(d_low3, 1, Logic::known(0));
    mux.drive(PmodHeader::JB, 1, d_jb1, 1, Logic::known(0));
    sc_core::sc_start(10, sc_core::SC_PS);
    capture.commit();

    {
        const auto& evs = analyzer.internal_events();
        bool saw_35 = false;
        bool saw_3 = false;
        for (const auto& ev : evs) {
            if (ev.net_id == 35u) saw_35 = true;
            if (ev.net_id == 3u) saw_3 = true;
        }
        check(saw_3, "net 3 captured when bit 3 is enabled");
        check(!saw_35, "net 35 (JB1) must NOT alias bit 3 when bit 35 is clear");
    }

    // Part C: Armed rising_edge trigger on high Pmod net 58 (JD10)
    analyzer.control(AnalyzerSubop::clear);
    mux.seed_analyzer(analyzer);

    TriggerConfig trig{};
    trig.kind = TriggerKind::rising_edge;
    trig.net_id = 58u; // JD10
    trig.mask = 1ULL;
    trig.expected = 1ULL;
    trig.post_trigger_limit = 4u;
    trig.channel_mask = (1ULL << 58);
    analyzer.configure(trig);

    check(analyzer.status().state == AnalyzerState::armed, "analyzer armed for JD10 rising_edge");
    check(analyzer.status().trigger_hit == 0, "no trigger hit before rising edge");

    const uint64_t expected_trig_ps = now_ps();
    mux.drive(PmodHeader::JD, 10, d_jd10, 1, Logic::known(1));
    sc_core::sc_start(10, sc_core::SC_PS);
    capture.commit();

    const auto& st = analyzer.status();
    check(st.trigger_hit == 1, "rising_edge on JD10 (net 58) triggered analyzer");
    check(st.trigger_net_id == 58u, "trigger_net_id == 58");
    check(st.trigger_time_ps == expected_trig_ps, "trigger_time_ps matches transition time");

    bool found_flagged_58 = false;
    for (const auto& ev : analyzer.internal_events()) {
        if (ev.net_id == 58u && (ev.flags & event_flag_trigger_hit) != 0) {
            found_flagged_58 = true;
            check(ev.value.bits == 1 && ev.value.x == 0 && ev.value.z == 0, "triggered JD10 value is clean 1");
        }
    }
    check(found_flagged_58, "JD10 rising_edge event flagged with event_flag_trigger_hit");
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        check(argc >= 2, "usage: vzlab-pmod-mux-tests CASE");
        const std::string test = argv[1];
        if (test == "mux-net-mapping") test_mux_net_mapping();
        else if (test == "mux-four-state-resolution") test_mux_four_state_resolution();
        else if (test == "mux-fault-injection") test_mux_fault_injection();
        else if (test == "mux-analyzer-capture") test_mux_analyzer_capture();
        else throw std::runtime_error("unknown pmod mux test case: " + test);

        std::cout << "PASS pmod." << test << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL pmod: " << e.what() << '\n';
        return 1;
    }
}
