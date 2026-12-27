#include "i2c/model_abi.h"
#include <verilated.h>
#include "Vlab_i2c.h"
#define VZLAB_VERILATED_DSO
#include "model/dso_bridge.hpp"

VZLAB_VERILATED_MODEL(Vlab_i2c, vzlab_i2c_api, vzlab_i2c_pins, vzlab_i2c_values,
                      vzlab_i2c_model_entry_v1, "I2C", {
    r.clk = in->clk; r.reset_n = in->reset_n;
    r.awaddr = in->awaddr; r.awvalid = in->awvalid; r.wdata = in->wdata; r.wstrb = in->wstrb;
    r.wvalid = in->wvalid; r.bready = in->bready; r.araddr = in->araddr; r.arvalid = in->arvalid;
    r.rready = in->rready; r.scl_i = in->scl_i; r.sda_i = in->sda_i;
    r.scl_known = in->scl_known; r.sda_known = in->sda_known;
    r.eval();
    *out = {r.rdata, r.status_observed, r.count_observed, r.error_observed,
            r.awready, r.wready, r.bvalid, r.bresp, r.arready, r.rvalid, r.rresp,
            r.scl_o, r.scl_oe, r.sda_o, r.sda_oe, r.sample_observed, r.high_observed,
            r.operation_observed, r.device_reset_n};
})
