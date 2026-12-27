#include "spi/model_abi.h"
#include <verilated.h>
#include "Vlab_spi.h"
#define VZLAB_VERILATED_DSO
#include "model/dso_bridge.hpp"

VZLAB_VERILATED_MODEL(Vlab_spi, vzlab_spi_api, vzlab_spi_pins, vzlab_spi_values,
                      vzlab_spi_model_entry_v1, "SPI", {
    r.clk = in->clk; r.reset_n = in->reset_n;
    r.awaddr = in->awaddr; r.awvalid = in->awvalid; r.wdata = in->wdata; r.wstrb = in->wstrb;
    r.wvalid = in->wvalid; r.bready = in->bready; r.araddr = in->araddr; r.arvalid = in->arvalid;
    r.rready = in->rready; r.miso_i = in->miso_i; r.miso_known = in->miso_known;
    r.eval();
    *out = {r.rdata, r.status_observed, r.count_observed, r.error_observed,
            r.awready, r.wready, r.bvalid, r.bresp, r.arready, r.rvalid, r.rresp,
            r.cs_n, r.sclk, r.mosi, r.sample_observed};
})
