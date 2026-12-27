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
    template <class Bridge> void bind(Bridge& b) {
        b.awvalid(awvalid); b.awready(awready); b.awaddr(awaddr); b.awprot(awprot);
        b.wvalid(wvalid); b.wready(wready); b.wdata(wdata); b.wstrb(wstrb);
        b.bvalid(bvalid); b.bready(bready); b.bresp(bresp);
        b.arvalid(arvalid); b.arready(arready); b.araddr(araddr); b.arprot(arprot);
        b.rvalid(rvalid); b.rready(rready); b.rdata(rdata); b.rresp(rresp);
    }
    template <class Values> void drive_responses(const Values& v) {
        awready = bool(v.awready); wready = bool(v.wready); bvalid = bool(v.bvalid); bresp = v.bresp;
        arready = bool(v.arready); rvalid = bool(v.rvalid); rresp = v.rresp; rdata = v.rdata;
    }
};
}
