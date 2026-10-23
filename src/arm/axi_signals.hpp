#pragma once
#include <systemc>

namespace vzlab::arm {
// Private, same-process pin bundle. Never an IPC/public plugin record.
struct AxiSignals {
    sc_core::sc_signal<bool> awvalid, awready, wvalid, wready, bvalid, bready;
    sc_core::sc_signal<bool> arvalid, arready, rvalid, rready;
    sc_core::sc_signal<sc_dt::sc_bv<32>> awaddr, wdata, araddr, rdata;
    sc_core::sc_signal<sc_dt::sc_bv<3>> awprot, arprot;
    sc_core::sc_signal<sc_dt::sc_bv<4>> wstrb;
    sc_core::sc_signal<sc_dt::sc_bv<2>> bresp, rresp;
    template<class Bridge> void bind(Bridge& b) {
#define PIN(n) b.n(n)
        PIN(awvalid); PIN(awready); PIN(awaddr); PIN(awprot);
        PIN(wvalid); PIN(wready); PIN(wdata); PIN(wstrb);
        PIN(bvalid); PIN(bready); PIN(bresp);
        PIN(arvalid); PIN(arready); PIN(araddr); PIN(arprot);
        PIN(rvalid); PIN(rready); PIN(rdata); PIN(rresp);
#undef PIN
    }
};
}
