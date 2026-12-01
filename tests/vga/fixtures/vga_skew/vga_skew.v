// Phase 7 M4 VGA fixture top (see ../vga_bars_core.v).
module vga_skew (
    input  wire       clk,
    input  wire       reset_n,
    output wire [3:0] vga_r,
    output wire [3:0] vga_g,
    output wire [3:0] vga_b,
    output wire       vga_hs,
    output wire       vga_vs
);
    vga_bars_core #(.H_ACT(640), .H_FP(16), .H_SYNC(96), .H_BP(48), .V_ACT(480), .V_FP(10), .V_SYNC(2), .V_BP(33), .DIV(4), .SKEW(1)) core (
        .clk(clk), .reset_n(reset_n),
        .vga_r(vga_r), .vga_g(vga_g), .vga_b(vga_b),
        .vga_hs(vga_hs), .vga_vs(vga_vs)
    );
endmodule
