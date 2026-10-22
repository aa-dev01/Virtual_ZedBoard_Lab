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
  wire n69;
  wire n71;
  wire n73;
  wire [7:0] n75;
  wire [7:0] n77;
  wire n79;
  wire n81;
  wire [7:0] n83;
  wire n100;
  wire [7:0] n102;
  wire [7:0] n104;
  wire [7:0] n108;
  localparam n109 = 1'b0;
  wire n112;
  reg [7:0] n113;
  reg n114;
  reg n115;
  reg [7:0] n116;
  reg [7:0] n117;
  assign addr = count; //(module output)
  assign comb = n108; //(module output)
  assign captured = n113; //(module output)
  assign cross_capture = n114; //(module output)
  assign stim_capture = n115; //(module output)
  assign sda_o = n109; //(module output)
  assign sda_oe = n112; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n116; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n117; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n69 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n71 = n69 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n73 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n75 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n77 = n73 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n79 = n73 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n81 = n73 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n83 = n73 ? 8'b00000000 : n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n100 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n102 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n104 = n100 ? 8'b00000000 : n102;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n108 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n112 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n71)
    if (n71)
      n113 <= 8'b00000000;
    else
      n113 <= n77;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n71)
    if (n71)
      n114 <= 1'b0;
    else
      n114 <= n79;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n71)
    if (n71)
      n115 <= 1'b0;
    else
      n115 <= n81;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n71)
    if (n71)
      n116 <= 8'b00000000;
    else
      n116 <= n83;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n117 <= n104;
  initial
    n117 = 8'b00000000;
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
  wire stage_a;
  wire stage_b;
  wire level;
  wire [1:0] stable_ticks;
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
  wire n22;
  wire [7:0] n24;
  wire [7:0] n25;
  wire [1:0] n27;
  wire n28;
  wire [1:0] n30;
  wire n31;
  wire n32;
  wire [1:0] n34;
  wire [7:0] n35;
  reg n52;
  reg n53;
  reg n54;
  reg [1:0] n55;
  reg [7:0] n56;
  assign addr = \core.addr ; //(module output)
  assign comb = \core.comb ; //(module output)
  assign captured = \core.captured ; //(module output)
  assign cross_capture = \core.cross_capture ; //(module output)
  assign stim_capture = level; //(module output)
  assign sda_o = \core.sda_o ; //(module output)
  assign sda_oe = \core.sda_oe ; //(module output)
  assign sda_read = \core.sda_read ; //(module output)
  assign sync_count = presses; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:10 */
  assign stage_a = n52; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:19 */
  assign stage_b = n53; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:28 */
  assign level = n54; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:17:10 */
  assign stable_ticks = n55; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:18:10 */
  assign presses = n56; // (signal)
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:21 */
  assign n20 = stage_b == level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:26 */
  assign n22 = stable_ticks == 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:36:50 */
  assign n24 = presses + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n25 = n31 ? n24 : presses;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:37:41 */
  assign n27 = stable_ticks + 2'b01;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n28 = n22 ? stage_b : level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n30 = n22 ? 2'b00 : n27;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n31 = stage_b & n22;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n32 = n20 ? level : n28;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n34 = n20 ? 2'b00 : n30;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n35 = n20 ? presses : n25;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n52 <= 1'b0;
    else
      n52 <= stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n53 <= 1'b0;
    else
      n53 <= stage_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n54 <= 1'b0;
    else
      n54 <= n32;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n55 <= 2'b00;
    else
      n55 <= n34;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n18)
    if (n18)
      n56 <= 8'b00000000;
    else
      n56 <= n35;
endmodule

