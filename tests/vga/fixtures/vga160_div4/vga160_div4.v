// Phase 7 M4 VGA fixture top (see ../vga_bars_core.v).
module vga160_div4 (
    input  wire       clk,
    input  wire       reset_n,
    output wire [3:0] vga_r,
    output wire [3:0] vga_g,
    output wire [3:0] vga_b,
    output wire       vga_hs,
    output wire       vga_vs
);
    vga_bars_core #(.H_ACT(160), .H_FP(4), .H_SYNC(24), .H_BP(12), .V_ACT(120), .V_FP(3), .V_SYNC(2), .V_BP(7), .DIV(4)) core (
        .clk(clk), .reset_n(reset_n),
        .vga_r(vga_r), .vga_g(vga_g), .vga_b(vga_b),
        .vga_hs(vga_hs), .vga_vs(vga_vs)
    );
endmodule
