// Phase 7 M4 VGA fixture top (see ../vga_bars_core.v).
module vga_custom (
    input  wire       clk,
    input  wire       reset_n,
    output wire [3:0] vga_r,
    output wire [3:0] vga_g,
    output wire [3:0] vga_b,
    output wire       vga_hs,
    output wire       vga_vs
);
    vga_bars_core #(.H_ACT(100), .H_FP(6), .H_SYNC(10), .H_BP(14), .V_ACT(75), .V_FP(2), .V_SYNC(2), .V_BP(3), .DIV(4)) core (
        .clk(clk), .reset_n(reset_n),
        .vga_r(vga_r), .vga_g(vga_g), .vga_b(vga_b),
        .vga_hs(vga_hs), .vga_vs(vga_vs)
    );
endmodule
