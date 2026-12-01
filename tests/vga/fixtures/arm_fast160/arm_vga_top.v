// Phase 7 M4 ARM fixture: minimal AXI4-Lite slave (ID + scratch) next to a
// free-running VZLab fast 160x120 VGA raster (DIV=4) from ../vga_bars_core.v.
module arm_vga_top (
    input  wire        clk,
    input  wire        reset_n,
    input  wire        awvalid,
    output wire        awready,
    input  wire [31:0] awaddr,
    input  wire        wvalid,
    output wire        wready,
    input  wire [31:0] wdata,
    input  wire [3:0]  wstrb,
    output wire        bvalid,
    input  wire        bready,
    output reg  [1:0]  bresp,
    input  wire        arvalid,
    output wire        arready,
    input  wire [31:0] araddr,
    output wire        rvalid,
    input  wire        rready,
    output reg  [31:0] rdata,
    output reg  [1:0]  rresp,
    output wire [3:0]  vga_r,
    output wire [3:0]  vga_g,
    output wire [3:0]  vga_b,
    output wire        vga_hs,
    output wire        vga_vs
);
    reg [31:0] scratch;
    reg        have_aw, have_w, bv, rv;
    reg [31:0] awaddr_lat, wdata_lat;

    assign awready = !have_aw && !bv;
    assign wready  = !have_w && !bv;
    assign bvalid  = bv;
    assign arready = !rv;
    assign rvalid  = rv;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            scratch    <= 32'h0;
            have_aw    <= 1'b0;
            have_w     <= 1'b0;
            bv         <= 1'b0;
            rv         <= 1'b0;
            awaddr_lat <= 32'h0;
            wdata_lat  <= 32'h0;
            bresp      <= 2'b00;
            rresp      <= 2'b00;
            rdata      <= 32'h0;
        end else begin
            if (bv && bready) bv <= 1'b0;
            if (rv && rready) rv <= 1'b0;
            if (awvalid && !have_aw && !bv) begin
                awaddr_lat <= awaddr;
                have_aw    <= 1'b1;
            end
            if (wvalid && !have_w && !bv) begin
                wdata_lat <= wdata;
                have_w    <= 1'b1;
            end
            if (have_aw && have_w && !bv) begin
                have_aw <= 1'b0;
                have_w  <= 1'b0;
                bv      <= 1'b1;
                bresp   <= 2'b00;
                if (awaddr_lat[11:0] == 12'h004) begin
                    scratch <= wdata_lat;
                end else begin
                    bresp <= 2'b10;
                end
            end
            if (arvalid && !rv) begin
                rv    <= 1'b1;
                rresp <= 2'b00;
                case (araddr[11:0])
                    12'h000: rdata <= 32'h56474131; // "VGA1"
                    12'h004: rdata <= scratch;
                    default: begin
                        rdata <= 32'h0;
                        rresp <= 2'b10;
                    end
                endcase
            end
        end
    end

    vga_bars_core #(
        .H_ACT(160), .H_FP(4), .H_SYNC(24), .H_BP(12),
        .V_ACT(120), .V_FP(3), .V_SYNC(2), .V_BP(7), .DIV(4)
    ) core (
        .clk(clk), .reset_n(reset_n),
        .vga_r(vga_r), .vga_g(vga_g), .vga_b(vga_b),
        .vga_hs(vga_hs), .vga_vs(vga_vs)
    );
endmodule
