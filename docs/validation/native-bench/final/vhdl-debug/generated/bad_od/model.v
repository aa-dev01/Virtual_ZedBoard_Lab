module semantic_core
  (input  clk,
   input  reset_n,
   input  [7:0] rom_data,
   input  external_ff,
   input  stimulus,
   input  sda_i,
   input  pull_low,
   output [7:0] addr,
   output [7:0] comb,
   output [7:0] captured,
   output cross_capture,
   output stim_capture,
   output sda_o,
   output sda_oe,
   output sda_read,
   output [7:0] sync_count);
  wire [7:0] count;
  reg [7:0] sync_q;
  wire n12;
  wire n14;
  wire n16;
  wire [7:0] n18;
  wire [7:0] n20;
  wire n22;
  wire n24;
  wire [7:0] n26;
  wire n43;
  wire [7:0] n45;
  wire [7:0] n47;
  wire [7:0] n51;
  localparam n52 = 1'b0;
  wire n55;
  reg [7:0] n56;
  reg n57;
  reg n58;
  reg [7:0] n59;
  reg [7:0] n60;
  assign addr = count; //(module output)
  assign comb = n51; //(module output)
  assign captured = n56; //(module output)
  assign cross_capture = n57; //(module output)
  assign stim_capture = n58; //(module output)
  assign sda_o = n52; //(module output)
  assign sda_oe = n55; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n59; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n60; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n12 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n14 = n12 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n16 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n18 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n20 = n16 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n22 = n16 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n24 = n16 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n26 = n16 ? 8'b00000000 : n18;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n43 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n45 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n47 = n43 ? 8'b00000000 : n45;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n51 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n55 = 1'b1 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n14)
    if (n14)
      n56 <= 8'b00000000;
    else
      n56 <= n20;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n14)
    if (n14)
      n57 <= 1'b0;
    else
      n57 <= n22;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n14)
    if (n14)
      n58 <= 1'b0;
    else
      n58 <= n24;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n14)
    if (n14)
      n59 <= 8'b00000000;
    else
      n59 <= n26;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n60 <= n47;
  initial
    n60 = 8'b00000000;
endmodule

