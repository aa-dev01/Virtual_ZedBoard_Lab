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
  wire n37;
  wire n39;
  wire n41;
  wire [7:0] n43;
  wire [7:0] n45;
  wire n47;
  wire n49;
  wire [7:0] n51;
  wire n68;
  wire [7:0] n70;
  wire [7:0] n72;
  wire [7:0] n76;
  localparam n77 = 1'b0;
  wire n80;
  reg [7:0] n81;
  reg n82;
  reg n83;
  reg [7:0] n84;
  reg [7:0] n85;
  assign addr = count; //(module output)
  assign comb = n76; //(module output)
  assign captured = n81; //(module output)
  assign cross_capture = n82; //(module output)
  assign stim_capture = n83; //(module output)
  assign sda_o = n77; //(module output)
  assign sda_oe = n80; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n84; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n85; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n37 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n39 = n37 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n41 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n43 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n45 = n41 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n47 = n41 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n49 = n41 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n51 = n41 ? 8'b00000000 : n43;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n68 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n70 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n72 = n68 ? 8'b00000000 : n70;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n76 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n80 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n39)
    if (n39)
      n81 <= 8'b00000000;
    else
      n81 <= n45;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n39)
    if (n39)
      n82 <= 1'b0;
    else
      n82 <= n47;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n39)
    if (n39)
      n83 <= 1'b0;
    else
      n83 <= n49;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n39)
    if (n39)
      n84 <= 8'b00000000;
    else
      n84 <= n51;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n85 <= n72;
  initial
    n85 = 8'b00000000;
endmodule

module unknown_reference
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
  wire [7:0] unreset_q;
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
  reg [7:0] n24;
  assign addr = \core.addr ; //(module output)
  assign comb = \core.comb ; //(module output)
  assign captured = unreset_q; //(module output)
  assign cross_capture = \core.cross_capture ; //(module output)
  assign stim_capture = \core.stim_capture ; //(module output)
  assign sda_o = \core.sda_o ; //(module output)
  assign sda_oe = \core.sda_oe ; //(module output)
  assign sda_read = \core.sda_read ; //(module output)
  assign sync_count = \core.sync_count ; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unknown_reference.vhd:12:10 */
  assign unreset_q = n24; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unknown_reference.vhd:14:3 */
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
    .captured(),
    .cross_capture(\core.cross_capture ),
    .stim_capture(\core.stim_capture ),
    .sda_o(\core.sda_o ),
    .sda_oe(\core.sda_oe ),
    .sda_read(\core.sda_read ),
    .sync_count(\core.sync_count ));
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unknown_reference.vhd:19:5 */
  assign n23 = stimulus ? rom_data : unreset_q;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unknown_reference.vhd:19:5 */
  always @(posedge clk)
    n24 <= n23;
endmodule

