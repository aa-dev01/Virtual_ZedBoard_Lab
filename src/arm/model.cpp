#include "arm/model_abi.h"
#include <verilated.h>
#include "Vlab_axil.h"
#define VZLAB_VERILATED_DSO
#include "model/dso_bridge.hpp"

VZLAB_VERILATED_MODEL(Vlab_axil, vzlab_arm_api, vzlab_arm_pins, vzlab_arm_values,
                      vzlab_arm_model_entry_v1, "arm", {
    r.clk = in->clk; r.reset_n = in->reset_n;
    r.awaddr = in->awaddr; r.awvalid = in->awvalid; r.wdata = in->wdata; r.wstrb = in->wstrb;
    r.wvalid = in->wvalid; r.bready = in->bready; r.araddr = in->araddr; r.arvalid = in->arvalid;
    r.rready = in->rready; r.switches = in->switches; r.buttons = in->buttons;
    r.eval();
    *out = {r.rdata, r.gpio_observed, r.count_observed, r.ticks_observed,
            r.awready, r.wready, r.bvalid, r.bresp, r.arready, r.rvalid, r.rresp, r.irq};
})
