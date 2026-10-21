// Fresh Phase-1A fixture derived from documented contracts, not Claude's E1/E2.
`timescale 1ps/1ps
module semantic_top (
    // This fixture deliberately compares synchronous and asynchronous reset behavior.
    /* verilator lint_off SYNCASYNCNET */
    input wire clk, reset_n,
    /* verilator lint_on SYNCASYNCNET */
    input wire [7:0] rom_data,
    input wire external_ff, stimulus,
    input wire sda_i, pull_low,
    output reg [7:0] addr, captured,
    output wire [7:0] comb,
    output reg cross_capture, stim_capture,
    output wire sda_o, sda_oe, sda_read,
    output reg [7:0] sync_count
);
    // Explicit fixture initialization; never supplied by the host for user registers.
    initial sync_count = 8'd0;
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            addr <= 8'd0;
            captured <= 8'd0;
            cross_capture <= 1'b0;
            stim_capture <= 1'b0;
        end else begin
            addr <= addr + 8'd1;
            captured <= rom_data;
            cross_capture <= external_ff;
            stim_capture <= stimulus;
        end
    end
    always @(posedge clk) begin
        if (!reset_n) sync_count <= 8'd0;
        else sync_count <= sync_count + 8'd1;
    end
    assign comb = rom_data ^ 8'ha5;
    assign sda_o = 1'b0;
    assign sda_oe = pull_low;
    assign sda_read = sda_i;
endmodule
