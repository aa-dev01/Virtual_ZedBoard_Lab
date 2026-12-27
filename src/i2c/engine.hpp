#pragma once
#include "arm/axi_signals.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "i2c/model_abi.h"
#include "i2c_registers.h"
#include "model/dso_bridge.hpp"
#include "plugin/host.hpp"
#include <array>
#include <fstream>
#include <utility>

namespace vzlab::i2c {
class Engine : public sc_module {
public:
    sc_in<bool> clk{"clk"}, reset_n{"reset_n"};
    arm::AxiSignals pins;
    tlm2axilite_bridge<32, 32> bridge{"i2c_axilite", false};
    Capture capture{false};
    ActivityGuard guard{4096};
    Net scl{"scl", 0, 1, Pull::up, guard, capture}, reset{"resolved_reset_n", 1, 1, Pull::none, guard, capture},
        sda{"sda", 2, 1, Pull::up, guard, capture};
    plugin::Host devices;
    vzlab_i2c_values values{};
    uint64_t starts{}, stops{}, rises{}, falls{}, stretch_waits{};
    SC_HAS_PROCESS(Engine);
    Engine(sc_module_name, const std::filesystem::path&, const std::filesystem::path&,
           std::ofstream* log = nullptr, unsigned mode = 1, unsigned seed = 1);
    ~Engine();
    void cold_start() { devices.cold_start(); }
    void attach_capture(Capture* ext) {
        if (!ext) return;
        for (auto [id, n] : net_table()) n->rebind_capture(*ext, id);
    }
    bool inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = ~0ULL) {
        for (auto [id, n] : net_table()) if (id == net_id) { n->set_fault(kind, bit_mask); return true; }
        return false;
    }
    void clear_fault(uint32_t net_id = 0xFFFFFFFFu) {
        for (auto [id, n] : net_table()) if (net_id == 0xFFFFFFFFu || id == net_id) n->clear_fault();
    }
private:
    std::array<std::pair<uint32_t, Net*>, 3> net_table() { return {{{10, &scl}, {11, &sda}, {26, &reset}}}; }
    void evaluate(); void observe();
    DriverHandle scl_driver_, sda_driver_, reset_driver_;
    dso::ModelHandle<vzlab_i2c_api, Error> model_;
    std::ofstream* log_{};
    bool faulted_{}, previous_clk_{}, last_scl_{true}, last_sda_{true};
    std::string diagnostic_;
    uint64_t byte_rises_{}, byte_falls_{};
};
}
