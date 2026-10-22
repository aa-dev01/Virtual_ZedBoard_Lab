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
  wire n55;
  wire n57;
  wire n59;
  wire [7:0] n61;
  wire [7:0] n63;
  wire n65;
  wire n67;
  wire [7:0] n69;
  wire n86;
  wire [7:0] n88;
  wire [7:0] n90;
  wire [7:0] n94;
  localparam n95 = 1'b0;
  wire n98;
  reg [7:0] n99;
  reg n100;
  reg n101;
  reg [7:0] n102;
  reg [7:0] n103;
  assign addr = count; //(module output)
  assign comb = n94; //(module output)
  assign captured = n99; //(module output)
  assign cross_capture = n100; //(module output)
  assign stim_capture = n101; //(module output)
  assign sda_o = n95; //(module output)
  assign sda_oe = n98; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n102; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n103; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n55 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n57 = n55 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n59 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n61 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n63 = n59 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n65 = n59 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n67 = n59 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n69 = n59 ? 8'b00000000 : n61;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n86 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n88 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n90 = n86 ? 8'b00000000 : n88;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n94 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n98 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n57)
    if (n57)
      n99 <= 8'b00000000;
    else
      n99 <= n63;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n57)
    if (n57)
      n100 <= 1'b0;
    else
      n100 <= n65;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n57)
    if (n57)
      n101 <= 1'b0;
    else
      n101 <= n67;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n57)
    if (n57)
      n102 <= 8'b00000000;
    else
      n102 <= n69;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n103 <= n90;
  initial
    n103 = 8'b00000000;
endmodule

module counter_debounce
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
  wire level;
  wire [7:0] presses;
  wire [7:0] \core.addr ;
  wire [7:0] \core.comb ;
  wire [7:0] \core.captured ;
  wire \core.cross_capture ;
  wire \core.stim_capture ;
  wire \core.sda_o ;
  wire \core.sda_oe ;
  wire \core.sda_read ;
  wire [7:0] \core.sync_count ;
  wire n18;
  wire n20;
  wire n21;
  wire [7:0] n23;
  reg n40;
  wire [7:0] n41;
  reg [7:0] n42;
  assign addr = \core.addr ; //(module output)
  assign comb = \core.comb ; //(module output)
  assign captured = \core.captured ; //(module output)
  assign cross_capture = \core.cross_capture ; //(module output)
  assign stim_capture = level; //(module output)
  assign sda_o = \core.sda_o ; //(module output)
  assign sda_oe = \core.sda_oe ; //(module output)
  assign sda_read = \core.sda_read ; //(module output)
  assign sync_count = presses; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:28 */
  assign level = n40; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:18:10 */
  assign presses = n42; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:20:3 */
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
    .stim_capture(),
    .sda_o(\core.sda_o ),
    .sda_oe(\core.sda_oe ),
    .sda_read(\core.sda_read ),
    .sync_count());
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:25:16 */
  assign n18 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:32:37 */
  assign n20 = ~level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:32:27 */
  assign n21 = n20 & stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:32:67 */
  assign n23 = presses + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n40 <= 1'b0;
    else
      n40 <= stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  assign n41 = n21 ? n23 : presses;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n42 <= 8'b00000000;
    else
      n42 <= n41;
endmodule

