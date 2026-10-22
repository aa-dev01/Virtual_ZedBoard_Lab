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
  wire n217;
  wire n219;
  wire n221;
  wire [7:0] n223;
  wire [7:0] n225;
  wire n227;
  wire n229;
  wire [7:0] n231;
  wire n248;
  wire [7:0] n250;
  wire [7:0] n252;
  wire [7:0] n256;
  localparam n257 = 1'b0;
  wire n260;
  reg [7:0] n261;
  reg n262;
  reg n263;
  reg [7:0] n264;
  reg [7:0] n265;
  assign addr = count; //(module output)
  assign comb = n256; //(module output)
  assign captured = n261; //(module output)
  assign cross_capture = n262; //(module output)
  assign stim_capture = n263; //(module output)
  assign sda_o = n257; //(module output)
  assign sda_oe = n260; //(module output)
  assign sda_read = sda_i; //(module output)
  assign sync_count = sync_q; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:18:10 */
  assign count = n264; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:19:10 */
  always @*
    sync_q = n265; // (isignal)
  initial
    sync_q = 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:32 */
  assign n217 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:23:20 */
  assign n219 = n217 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:18 */
  assign n221 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:32:24 */
  assign n223 = count + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n225 = n221 ? 8'b00000000 : rom_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n227 = n221 ? 1'b0 : external_ff;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n229 = n221 ? 1'b0 : stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:28:7 */
  assign n231 = n221 ? 8'b00000000 : n223;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:18 */
  assign n248 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:42:29 */
  assign n250 = sync_q + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:41:7 */
  assign n252 = n248 ? 8'b00000000 : n250;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:47:20 */
  assign n256 = rom_data ^ 8'b10100101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:49:17 */
  assign n260 = 1'b0 ? 1'b1 : pull_low;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n219)
    if (n219)
      n261 <= 8'b00000000;
    else
      n261 <= n225;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n219)
    if (n219)
      n262 <= 1'b0;
    else
      n262 <= n227;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n219)
    if (n219)
      n263 <= 1'b0;
    else
      n263 <= n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:27:5 */
  always @(posedge clk or posedge n219)
    if (n219)
      n264 <= 8'b00000000;
    else
      n264 <= n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/semantic_core.vhd:40:5 */
  always @(posedge clk)
    n265 <= n252;
  initial
    n265 = 8'b00000000;
endmodule

module counter_debounce_Brtl_5ba93c9db0cff93f52b521d7420e43f6eda2784f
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
  wire n166;
  wire n168;
  wire n170;
  wire [7:0] n172;
  wire [7:0] n173;
  wire [1:0] n175;
  wire n176;
  wire [1:0] n178;
  wire n179;
  wire n180;
  wire [1:0] n182;
  wire [7:0] n183;
  reg n200;
  reg n201;
  reg n202;
  reg [1:0] n203;
  reg [7:0] n204;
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
  assign stage_a = n200; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:19 */
  assign stage_b = n201; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:16:28 */
  assign level = n202; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:17:10 */
  assign stable_ticks = n203; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:18:10 */
  assign presses = n204; // (signal)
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
  assign n166 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:21 */
  assign n168 = stage_b == level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:26 */
  assign n170 = stable_ticks == 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:36:50 */
  assign n172 = presses + 8'b00000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n173 = n179 ? n172 : presses;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:37:41 */
  assign n175 = stable_ticks + 2'b01;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n176 = n170 ? stage_b : level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n178 = n170 ? 2'b00 : n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:34:7 */
  assign n179 = stage_b & n170;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n180 = n168 ? level : n176;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n182 = n168 ? 2'b00 : n178;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:33:7 */
  assign n183 = n168 ? presses : n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n166)
    if (n166)
      n200 <= 1'b0;
    else
      n200 <= stimulus;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n166)
    if (n166)
      n201 <= 1'b0;
    else
      n201 <= stage_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n166)
    if (n166)
      n202 <= 1'b0;
    else
      n202 <= n180;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n166)
    if (n166)
      n203 <= 2'b00;
    else
      n203 <= n182;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/counter_debounce.vhd:28:5 */
  always @(posedge clk or posedge n166)
    if (n166)
      n204 <= 8'b00000000;
    else
      n204 <= n183;
endmodule

module native_bench
  (input  clk,
   input  reset_n,
   input  [7:0] rom_data,
   input  external_ff,
   input  stimulus,
   input  sda_i,
   input  pull_low,
   input  [7:0] switches,
   input  [4:0] buttons,
   output [7:0] addr,
   output [7:0] comb,
   output [7:0] captured,
   output cross_capture,
   output stim_capture,
   output sda_o,
   output sda_oe,
   output sda_read,
   output [7:0] sync_count,
   output [7:0] leds,
   output [6:0] segments_lo,
   output [6:0] segments_hi);
  wire [7:0] address_value;
  wire [7:0] presses;
  wire [7:0] display_value;
  wire [7:0] led_value;
  wire [7:0] \counter.comb ;
  wire [7:0] \counter.captured ;
  wire \counter.cross_capture ;
  wire \counter.stim_capture ;
  wire \counter.sda_o ;
  wire \counter.sda_oe ;
  wire \counter.sda_read ;
  wire n12;
  wire n13;
  wire n14;
  wire n15;
  wire [7:0] n25;
  wire n26;
  wire [7:0] n27;
  wire [7:0] n28;
  wire [7:0] n29;
  wire [7:0] n31;
  wire n32;
  wire [7:0] n33;
  wire n35;
  wire [6:0] n36;
  wire [3:0] n38;
  wire n45;
  wire n48;
  wire n51;
  wire n54;
  wire n57;
  wire n60;
  wire n63;
  wire n66;
  wire n69;
  wire n72;
  wire n75;
  wire n78;
  wire n81;
  wire n84;
  wire n87;
  wire [14:0] n89;
  reg [6:0] n90;
  wire n92;
  wire [6:0] n93;
  wire [3:0] n95;
  wire n102;
  wire n105;
  wire n108;
  wire n111;
  wire n114;
  wire n117;
  wire n120;
  wire n123;
  wire n126;
  wire n129;
  wire n132;
  wire n135;
  wire n138;
  wire n141;
  wire n144;
  wire [14:0] n146;
  reg [6:0] n147;
  assign addr = address_value; //(module output)
  assign comb = \counter.comb ; //(module output)
  assign captured = \counter.captured ; //(module output)
  assign cross_capture = \counter.cross_capture ; //(module output)
  assign stim_capture = \counter.stim_capture ; //(module output)
  assign sda_o = \counter.sda_o ; //(module output)
  assign sda_oe = \counter.sda_oe ; //(module output)
  assign sda_read = \counter.sda_read ; //(module output)
  assign sync_count = presses; //(module output)
  assign leds = n31; //(module output)
  assign segments_lo = n36; //(module output)
  assign segments_hi = n93; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:18:34 */
  assign display_value = n33; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:18:49 */
  assign led_value = n27; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:33:3 */
  counter_debounce_Brtl_5ba93c9db0cff93f52b521d7420e43f6eda2784f counter (
    .clk(clk),
    .reset_n(reset_n),
    .rom_data(rom_data),
    .external_ff(external_ff),
    .stimulus(n13),
    .sda_i(sda_i),
    .pull_low(n15),
    .addr(address_value),
    .comb(\counter.comb ),
    .captured(\counter.captured ),
    .cross_capture(\counter.cross_capture ),
    .stim_capture(\counter.stim_capture ),
    .sda_o(\counter.sda_o ),
    .sda_oe(\counter.sda_oe ),
    .sda_read(\counter.sda_read ),
    .sync_count(presses));
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:34:71 */
  assign n12 = buttons[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:34:61 */
  assign n13 = stimulus | n12;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:34:102 */
  assign n14 = buttons[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:34:92 */
  assign n15 = pull_low | n14;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:38:25 */
  assign n25 = switches ^ address_value;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:38:55 */
  assign n26 = buttons[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:38:43 */
  assign n27 = n26 ? n25 : n28;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:38:79 */
  assign n28 = switches ^ presses;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:39:11 */
  assign n29 = ~led_value;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:39:25 */
  assign n31 = 1'b1 ? n29 : led_value;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:40:41 */
  assign n32 = buttons[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:40:29 */
  assign n33 = n32 ? switches : presses;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:41:46 */
  assign n35 = buttons[4]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:41:34 */
  assign n36 = n35 ? 7'b0000000 : n90;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:41:83 */
  assign n38 = display_value[3:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:22:7 */
  assign n45 = n38 == 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:22:38 */
  assign n48 = n38 == 4'b0001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:23:7 */
  assign n51 = n38 == 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:23:38 */
  assign n54 = n38 == 4'b0011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:24:7 */
  assign n57 = n38 == 4'b0100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:24:38 */
  assign n60 = n38 == 4'b0101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:25:7 */
  assign n63 = n38 == 4'b0110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:25:38 */
  assign n66 = n38 == 4'b0111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:26:7 */
  assign n69 = n38 == 4'b1000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:26:38 */
  assign n72 = n38 == 4'b1001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:27:7 */
  assign n75 = n38 == 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:27:38 */
  assign n78 = n38 == 4'b1011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:28:7 */
  assign n81 = n38 == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:28:38 */
  assign n84 = n38 == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:29:7 */
  assign n87 = n38 == 4'b1110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:21:5 */
  assign n89 = {n87, n84, n81, n78, n75, n72, n69, n66, n63, n60, n57, n54, n51, n48, n45};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:21:5 */
  always @*
    case (n89)
      15'b100000000000000: n90 = 7'b1111001;
      15'b010000000000000: n90 = 7'b1011110;
      15'b001000000000000: n90 = 7'b0111001;
      15'b000100000000000: n90 = 7'b1111100;
      15'b000010000000000: n90 = 7'b1110111;
      15'b000001000000000: n90 = 7'b1101111;
      15'b000000100000000: n90 = 7'b1111111;
      15'b000000010000000: n90 = 7'b0000111;
      15'b000000001000000: n90 = 7'b1111101;
      15'b000000000100000: n90 = 7'b1101101;
      15'b000000000010000: n90 = 7'b1100110;
      15'b000000000001000: n90 = 7'b1001111;
      15'b000000000000100: n90 = 7'b1011011;
      15'b000000000000010: n90 = 7'b0000110;
      15'b000000000000001: n90 = 7'b0111111;
      default: n90 = 7'b1110001;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:42:46 */
  assign n92 = buttons[4]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:42:34 */
  assign n93 = n92 ? 7'b0000000 : n147;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:42:83 */
  assign n95 = display_value[7:4]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:22:7 */
  assign n102 = n95 == 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:22:38 */
  assign n105 = n95 == 4'b0001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:23:7 */
  assign n108 = n95 == 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:23:38 */
  assign n111 = n95 == 4'b0011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:24:7 */
  assign n114 = n95 == 4'b0100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:24:38 */
  assign n117 = n95 == 4'b0101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:25:7 */
  assign n120 = n95 == 4'b0110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:25:38 */
  assign n123 = n95 == 4'b0111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:26:7 */
  assign n126 = n95 == 4'b1000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:26:38 */
  assign n129 = n95 == 4'b1001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:27:7 */
  assign n132 = n95 == 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:27:38 */
  assign n135 = n95 == 4'b1011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:28:7 */
  assign n138 = n95 == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:28:38 */
  assign n141 = n95 == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:29:7 */
  assign n144 = n95 == 4'b1110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:21:5 */
  assign n146 = {n144, n141, n138, n135, n132, n129, n126, n123, n120, n117, n114, n111, n108, n105, n102};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/bench/native_bench.vhd:21:5 */
  always @*
    case (n146)
      15'b100000000000000: n147 = 7'b1111001;
      15'b010000000000000: n147 = 7'b1011110;
      15'b001000000000000: n147 = 7'b0111001;
      15'b000100000000000: n147 = 7'b1111100;
      15'b000010000000000: n147 = 7'b1110111;
      15'b000001000000000: n147 = 7'b1101111;
      15'b000000100000000: n147 = 7'b1111111;
      15'b000000010000000: n147 = 7'b0000111;
      15'b000000001000000: n147 = 7'b1111101;
      15'b000000000100000: n147 = 7'b1101101;
      15'b000000000010000: n147 = 7'b1100110;
      15'b000000000001000: n147 = 7'b1001111;
      15'b000000000000100: n147 = 7'b1011011;
      15'b000000000000010: n147 = 7'b0000110;
      15'b000000000000001: n147 = 7'b0111111;
      default: n147 = 7'b1110001;
    endcase
endmodule

