#pragma once
#include "arm/axi_signals.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "model/dso_bridge.hpp"
#include "plugin/host.hpp"
#include "spi/model_abi.h"
#include "spi_registers.h"
#include <array>
#include <fstream>
#include <utility>

namespace vzlab::spi {
class Engine : public sc_core::sc_module {
public:
    sc_core::sc_in<bool> clk{"clk"}, reset_n{"reset_n"};
    arm::AxiSignals pins;
    tlm2axilite_bridge<32, 32> bridge{"spi_axilite", false};
    Capture capture{false};
    ActivityGuard guard{4096};
    Net sclk{"sclk", 0, 1, Pull::none, guard, capture}, reset{"resolved_reset_n", 1, 1, Pull::none, guard, capture},
        cs{"cs_n", 2, 1, Pull::none, guard, capture}, mosi{"mosi", 3, 1, Pull::none, guard, capture},
        miso{"miso", 4, 1, Pull::none, guard, capture};
    plugin::Host devices;
    vzlab_spi_values values{};
    SC_HAS_PROCESS(Engine);
    Engine(sc_core::sc_module_name, const std::filesystem::path& model, const std::filesystem::path& device,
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
    std::array<std::pair<uint32_t, Net*>, 5> net_table() {
        return {{{21, &sclk}, {22, &cs}, {23, &mosi}, {24, &miso}, {25, &reset}}};
    }
    void evaluate();
    DriverHandle clock_driver_, reset_driver_, cs_driver_, mosi_driver_;
    dso::ModelHandle<vzlab_spi_api, Error> model_;
    std::ofstream* log_{};
    bool faulted_{}, previous_clk_{};
    std::string diagnostic_;
    unsigned rises_{}, falls_{};
    uint64_t records_{};
};
}
