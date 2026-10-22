module semantic_core_Brtl_1_165_3f29546453678b855931c174a97d6c0894b8f546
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
  wire n40;
  wire n42;
  wire n44;
  wire [7:0] n46;
  wire [7:0] n48;
  wire n50;
  wire n52;
  wire [7:0] n54;
  wire n71;
  wire [7:0] n73;
  wire [7:0] n75;
  wire [7:0] n79;
  localparam n80 = 1'b0;
  wire n83;
  reg [7:0] n84;
  reg n85;
  reg n86;
  reg [7:0] n87;
  reg [7:0] n88;
  assign addr = count; //(module output)
  assign comb = n79; //(module output)
  assign captured = n84; //(module output)
  assign cross_capture = n85; //(module output)
  assign stim_capture = n86; //(module output)
  assign sda_o = n80; //(module output)
  assign sda_oe = n83; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n87; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n88; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n40 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n42 = n40 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n44 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n46 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n48 = n44 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n50 = n44 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n52 = n44 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n54 = n44 ? 8'b00000000 : n46;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n71 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n73 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n75 = n71 ? 8'b00000000 : n73;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n79 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n83 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n42)
    if (n42)
      n84 <= 8'b00000000;
    else
      n84 <= n48;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n42)
    if (n42)
      n85 <= 1'b0;
    else
      n85 <= n50;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n42)
    if (n42)
      n86 <= 1'b0;
    else
      n86 <= n52;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n42)
    if (n42)
      n87 <= 8'b00000000;
    else
      n87 <= n54;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n88 <= n75;
  initial
    n88 = 8'b00000000;
endmodule

module explicit_initialization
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
  reg [7:0] initialized_q;
  wire [7:0] \core.addr ;
  wire [7:0] \core.comb ;
  wire [7:0] \core.captured ;
  wire \core.cross_capture ;
  wire \core.stim_capture ;
  wire \core.sda_o ;
  wire \core.sda_oe ;
  wire \core.sda_read ;
  wire [7:0] \core.sync_count ;
  wire [7:0] n23;
  wire [7:0] n26;
  reg [7:0] n27;
  assign addr = \core.addr ; //(module output)
  assign comb = \core.comb ; //(module output)
  assign captured = \core.captured ; //(module output)
  assign cross_capture = \core.cross_capture ; //(module output)
  assign stim_capture = \core.stim_capture ; //(module output)
  assign sda_o = \core.sda_o ; //(module output)
  assign sda_oe = \core.sda_oe ; //(module output)
  assign sda_read = \core.sda_read ; //(module output)
  assign sync_count = initialized_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/explicit_initialization.vhd:16:10 */
  always @*
    initialized_q = n27; // (isignal)
  initial
    initialized_q = 8'b10100110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/explicit_initialization.vhd:18:3 */
  semantic_core_Brtl_1_165_3f29546453678b855931c174a97d6c0894b8f546 core (
    .clk(clk),
    .reset_n(reset_n),
    .rom_data(rom_data),
    .external_ff(external_ff),
    .stimulus(stimulus),
    .sda_i(sda_i),
    .pull_low(pull_low),
    .addr(\core.addr ),
    .comb(\core.comb ),
    .captured(\core.captured ),
    .cross_capture(\core.cross_capture ),
    .stim_capture(\core.stim_capture ),
    .sda_o(\core.sda_o ),
    .sda_oe(\core.sda_oe ),
    .sda_read(\core.sda_read ),
    .sync_count());
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/explicit_initialization.vhd:23:80 */
  assign n23 = initialized_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/explicit_initialization.vhd:23:5 */
  assign n26 = stimulus ? n23 : initialized_q;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/explicit_initialization.vhd:23:5 */
  always @(posedge clk)
    n27 <= n26;
  initial
    n27 = 8'b10100110;
endmodule

