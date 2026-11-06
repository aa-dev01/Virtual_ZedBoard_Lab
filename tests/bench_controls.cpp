#include "bench/controls.hpp"
#include "bench/waveform.hpp"
#include <iostream>
#include <string>

namespace {
using namespace vzlab;

void test_input_backpressure() {
    bench::Controls controls;
    for(unsigned n=0;n<5;++n) if(!controls.button(n,true)) throw ipc::Error("press admission");
    while(controls.toggle(0)) {}
    if(controls.queue.size()!=59 || controls.buttons!=31) throw ipc::Error("release reservations");
    controls.release();
    if(controls.queue.size()!=64 || controls.buttons) throw ipc::Error("release transitions lost under full pressure");
    for(unsigned n=0;n<5;++n) {
        const auto& action=controls.queue[59+n];
        if(action.message.extra!=(31u&~((1u<<(n+1))-1))) throw ipc::Error("release order changed");
    }
    if(controls.toggle(1) || controls.command(ipc::Op::resume)) throw ipc::Error("full queue not rejected");
    ipc::Value unknown{0,1,2,2,0}; if(bench::value(unknown)!="ZX") throw ipc::Error("four-state presentation");
    controls.lost+=controls.queue.size(); controls.reset();
    if(controls.lost!=64 || !controls.queue.empty() || controls.switches || controls.buttons) throw ipc::Error("restart must discard, never replay, old pending actions");
    std::cout<<"PASS native control queue, ordered reserved releases, explicit rejection and X/Z presentation\n";
}

void test_waveform_pyramid() {
    std::vector<ipc::EventSlot> events;
    auto add_event = [&](uint64_t t, uint32_t net, uint64_t b, uint64_t x, uint64_t z, uint32_t flags = 0) {
        ipc::EventSlot s{};
        s.time_ps = t;
        s.net_id = net;
        s.flags = flags;
        s.value.bits = b;
        s.value.x = x;
        s.value.z = z;
        events.push_back(s);
    };

    // Net 0: Static 0
    add_event(0, 0, 0, 0, 0);

    // Net 1: Static 1
    add_event(0, 1, 1, 0, 0);

    // Net 2: X hazard at 25,000 ps
    add_event(0, 2, 0, 0, 0);
    add_event(25000, 2, 0, 1, 0);

    // Net 3: Z state at 35,000 ps
    add_event(0, 3, 0, 0, 0);
    add_event(35000, 3, 0, 0, 1);

    // Net 4: Rapid multi-transitions (10 toggles between 40,000 and 45,000 ps)
    for (int i = 0; i < 10; ++i) {
        add_event(40000 + i * 500, 4, (i % 2), 0, 0);
    }

    // Net 5: Trigger hit at 55,000 ps
    add_event(0, 5, 0, 0, 0);
    add_event(55000, 5, 1, 0, 0, ipc::event_flag_trigger_hit);

    const uint64_t view_start = 0;
    const uint64_t view_end = 100000;
    const uint32_t width = 100;

    // Test Net 0 (Static 0)
    auto w0 = bench::build_channel_waveform(events, 0, 0, view_start, view_end, width);
    if (w0.columns.size() != width) throw ipc::Error("w0 columns size mismatch");
    for (const auto& col : w0.columns) {
        if (col.first_state != trace::BitState::zero || col.last_state != trace::BitState::zero)
            throw ipc::Error("w0 state mismatch");
        if (col.transition_count != 0) throw ipc::Error("w0 transition count != 0");
        if (col.state_mask != 0x01) throw ipc::Error("w0 state_mask != 0x01");
    }

    // Test Net 1 (Static 1)
    auto w1 = bench::build_channel_waveform(events, 1, 0, view_start, view_end, width);
    for (const auto& col : w1.columns) {
        if (col.first_state != trace::BitState::one || col.last_state != trace::BitState::one)
            throw ipc::Error("w1 state mismatch");
        if (col.state_mask != 0x02) throw ipc::Error("w1 state_mask != 0x02");
    }

    // Test Net 2 (X hazard)
    auto w2 = bench::build_channel_waveform(events, 2, 0, view_start, view_end, width);
    bool saw_x = false;
    for (const auto& col : w2.columns) {
        if (col.state_mask & 0x04) saw_x = true;
    }
    if (!saw_x) throw ipc::Error("w2 did not record X hazard mask");

    // Test Net 3 (Z state)
    auto w3 = bench::build_channel_waveform(events, 3, 0, view_start, view_end, width);
    bool saw_z = false;
    for (const auto& col : w3.columns) {
        if (col.state_mask & 0x08) saw_z = true;
    }
    if (!saw_z) throw ipc::Error("w3 did not record Z state mask");

    // Test Net 4 (Multi-transition compression)
    auto w4 = bench::build_channel_waveform(events, 4, 0, view_start, view_end, 10);
    if (w4.columns[4].transition_count <= 1)
        throw ipc::Error("w4 failed to detect multi-transition envelope in column 4");

    // Test Net 5 (Trigger marker)
    auto w5 = bench::build_channel_waveform(events, 5, 0, view_start, view_end, width, 55000);
    bool saw_trigger = false;
    for (size_t col = 0; col < width; ++col) {
        if (w5.columns[col].contains_trigger) {
            saw_trigger = true;
            if (col != 55) throw ipc::Error("trigger column index != 55");
        }
    }
    if (!saw_trigger) throw ipc::Error("w5 did not record trigger marker");

    // Test Pyramid construction
    auto pyramid = bench::build_waveform_pyramid(w4, 3);
    if (pyramid.size() != 3) throw ipc::Error("pyramid level count != 3");
    if (pyramid[0].columns.size() != 10) throw ipc::Error("pyramid L0 width != 10");
    if (pyramid[1].columns.size() != 5) throw ipc::Error("pyramid L1 width != 5");
    if (pyramid[2].columns.size() != 3) throw ipc::Error("pyramid L2 width != 3");

    // Verify pairwise merge properties on L1
    for (size_t i = 0; i < pyramid[1].columns.size(); ++i) {
        const auto& merged = pyramid[1].columns[i];
        const auto& cA = pyramid[0].columns[2 * i];
        if (2 * i + 1 < pyramid[0].columns.size()) {
            const auto& cB = pyramid[0].columns[2 * i + 1];
            if (merged.first_state != cA.first_state) throw ipc::Error("L1 first_state mismatch");
            if (merged.last_state != cB.last_state) throw ipc::Error("L1 last_state mismatch");
            if (merged.state_mask != (cA.state_mask | cB.state_mask)) throw ipc::Error("L1 state_mask mismatch");
            const uint32_t expected_trans = cA.transition_count + cB.transition_count +
                (cA.last_state != cB.first_state ? 1 : 0);
            if (merged.transition_count != expected_trans) throw ipc::Error("L1 transition_count mismatch");
        }
    }

    // Edge cases: width 0, levels 0
    auto w_empty = bench::build_channel_waveform(events, 0, 0, view_start, view_end, 0);
    if (!w_empty.columns.empty()) throw ipc::Error("width 0 did not yield empty columns");
    auto pyr_empty = bench::build_waveform_pyramid(w4, 0);
    if (!pyr_empty.empty()) throw ipc::Error("levels 0 did not yield empty pyramid");

    std::cout << "PASS waveform pyramid multi-resolution 0/1/X/Z and trigger qualification\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 1) {
            const std::string arg = argv[1];
            if (arg == "input-backpressure") {
                test_input_backpressure();
            } else if (arg == "waveform-pyramid") {
                test_waveform_pyramid();
            } else {
                throw vzlab::ipc::Error("unknown test case: " + arg);
            }
        } else {
            test_input_backpressure();
            test_waveform_pyramid();
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
