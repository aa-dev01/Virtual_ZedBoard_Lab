// Phase 7 M4 VGA fixture core: parameterised colour bars + 1-px border + 1-px
// checker over the bottom eighth. hc==0 is the first active pixel; vc
// increments at the hc wrap. All outputs are registered from (hc, vc), so sync
// and RGB share one register stage (SKEW adds extra RGB stages).
module vga_bars_core #(
    parameter H_ACT = 160, parameter H_FP = 4, parameter H_SYNC = 24, parameter H_BP = 12,
    parameter V_ACT = 120, parameter V_FP = 3, parameter V_SYNC = 2, parameter V_BP = 7,
    parameter DIV = 4, parameter HPOL = 0, parameter VPOL = 0, parameter SKEW = 0
) (
    input  wire       clk,
    input  wire       reset_n,
    output reg  [3:0] vga_r,
    output reg  [3:0] vga_g,
    output reg  [3:0] vga_b,
    output reg        vga_hs,
    output reg        vga_vs
);
    localparam H_TOT = H_ACT + H_FP + H_SYNC + H_BP;
    localparam V_TOT = V_ACT + V_FP + V_SYNC + V_BP;

    reg [31:0] div;
    reg [31:0] hc;
    reg [31:0] vc;
    reg [11:0] rgb_d;

    wire        tick    = (div == DIV - 1);
    wire        active  = (hc < H_ACT) && (vc < V_ACT);
    wire        border  = (hc == 0) || (vc == 0) || (hc == H_ACT - 1) || (vc == V_ACT - 1);
    wire        in_checker = (vc >= V_ACT - V_ACT / 8);
    wire [31:0] bar     = (hc * 32'd8) / H_ACT;
    wire        hpulse  = (hc >= H_ACT + H_FP) && (hc < H_ACT + H_FP + H_SYNC);
    wire        vpulse  = (vc >= V_ACT + V_FP) && (vc < V_ACT + V_FP + V_SYNC);
    reg  [11:0] rgb;

    always @(*) begin
        rgb = 12'h000;
        if (active) begin
            if (border) begin
                rgb = 12'hFFF;
            end else if (in_checker) begin
                rgb = (hc[0] ^ vc[0]) ? 12'hFFF : 12'h000;
            end else begin
                case (bar[2:0])
                    3'd0: rgb = 12'hFFF;
                    3'd1: rgb = 12'hFF0;
                    3'd2: rgb = 12'h0FF;
                    3'd3: rgb = 12'h0F0;
                    3'd4: rgb = 12'hF0F;
                    3'd5: rgb = 12'hF00;
                    3'd6: rgb = 12'h00F;
                    default: rgb = 12'h000;
                endcase
            end
        end
    end

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            div    <= 32'd0;
            hc     <= 32'd0;
            vc     <= 32'd0;
            rgb_d  <= 12'h000;
            vga_r  <= 4'h0;
            vga_g  <= 4'h0;
            vga_b  <= 4'h0;
            vga_hs <= (HPOL != 0) ? 1'b0 : 1'b1;
            vga_vs <= (VPOL != 0) ? 1'b0 : 1'b1;
        end else begin
            if (tick) begin
                div <= 32'd0;
                if (hc == H_TOT - 1) begin
                    hc <= 32'd0;
                    vc <= (vc == V_TOT - 1) ? 32'd0 : vc + 32'd1;
                end else begin
                    hc <= hc + 32'd1;
                end
            end else begin
                div <= div + 32'd1;
            end
            rgb_d  <= rgb;
            vga_r  <= (SKEW != 0) ? rgb_d[11:8] : rgb[11:8];
            vga_g  <= (SKEW != 0) ? rgb_d[7:4]  : rgb[7:4];
            vga_b  <= (SKEW != 0) ? rgb_d[3:0]  : rgb[3:0];
            vga_hs <= (HPOL != 0) ? hpulse : !hpulse;
            vga_vs <= (VPOL != 0) ? vpulse : !vpulse;
        end
    end
endmodule
