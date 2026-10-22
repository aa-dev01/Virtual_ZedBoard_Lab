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
  wire n13;
  wire [7:0] n15;
  wire [7:0] n17;
  wire n19;
  wire n21;
  wire [7:0] n23;
  wire n32;
  wire [7:0] n34;
  wire [7:0] n36;
  wire [7:0] n40;
  localparam n41 = 1'b0;
  wire n44;
  reg [7:0] n45;
  reg n46;
  reg n47;
  reg [7:0] n48;
  reg [7:0] n49;
  assign addr = count; //(module output)
  assign comb = n40; //(module output)
  assign captured = n45; //(module output)
  assign cross_capture = n46; //(module output)
  assign stim_capture = n47; //(module output)
  assign sda_o = n41; //(module output)
  assign sda_oe = n44; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n48; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n49; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n13 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n15 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n17 = n13 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n19 = n13 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n21 = n13 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n23 = n13 ? 8'b00000000 : n15;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n32 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n34 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n36 = n32 ? 8'b00000000 : n34;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n40 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n44 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk)
    n45 <= n17;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk)
    n46 <= n19;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk)
    n47 <= n21;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk)
    n48 <= n23;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n49 <= n36;
  initial
    n49 = 8'b00000000;
endmodule

