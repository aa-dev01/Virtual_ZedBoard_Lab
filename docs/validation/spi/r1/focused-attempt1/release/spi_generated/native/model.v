module lab_spi
  (input  clk,
   input  reset_n,
   input  awvalid,
   output awready,
   input  [31:0] awaddr,
   input  wvalid,
   output wready,
   input  [31:0] wdata,
   input  [3:0] wstrb,
   output bvalid,
   input  bready,
   output [1:0] bresp,
   input  arvalid,
   output arready,
   input  [31:0] araddr,
   output rvalid,
   input  rready,
   output [31:0] rdata,
   output [1:0] rresp,
   input  miso_i,
   input  miso_known,
   output cs_n,
   output sclk,
   output mosi,
   output sample_observed,
   output [31:0] status_observed,
   output [31:0] count_observed,
   output [31:0] error_observed);
  wire have_a;
  wire have_w;
  wire bv;
  wire rv;
  wire selected;
  wire busy;
  wire clock_level;
  wire [31:0] address;
  wire [31:0] data;
  wire [3:0] strobes;
  wire [7:0] tx;
  wire [7:0] rx;
  wire [7:0] shift_in;
  wire [15:0] divider;
  wire [15:0] ticks;
  wire [2:0] bit_index;
  wire [31:0] terminal;
  wire [31:0] err;
  wire [31:0] completed;
  wire [31:0] status;
  wire n15;
  wire n16;
  wire n17;
  wire n18;
  wire n19;
  wire n20;
  wire n21;
  wire n22;
  wire n25;
  wire [31:0] n28;
  wire [31:0] n29;
  wire [27:0] n31;
  wire [31:0] n33;
  wire [31:0] n34;
  wire n41;
  wire n43;
  wire n44;
  wire n45;
  wire [11:0] n46;
  wire n48;
  wire n49;
  wire n51;
  wire n52;
  wire n54;
  wire n55;
  wire n56;
  wire n57;
  wire n58;
  wire [11:0] n59;
  wire n61;
  wire n62;
  wire n64;
  wire n65;
  wire n67;
  wire n68;
  wire n69;
  wire n70;
  wire n71;
  wire n72;
  wire [15:0] n74;
  wire n75;
  wire n76;
  wire n78;
  wire [6:0] n79;
  wire [7:0] n80;
  wire n83;
  wire n85;
  wire n87;
  wire n90;
  wire [7:0] n92;
  wire [31:0] n94;
  wire [31:0] n96;
  wire [31:0] n98;
  wire n100;
  wire [31:0] n102;
  wire [31:0] n103;
  wire [31:0] n105;
  wire [2:0] n106;
  wire n108;
  wire [7:0] n109;
  wire [2:0] n110;
  wire [31:0] n112;
  wire [31:0] n113;
  wire n115;
  wire n116;
  wire n117;
  wire n119;
  wire [7:0] n120;
  wire [7:0] n121;
  wire [2:0] n122;
  wire [31:0] n123;
  wire n124;
  wire [31:0] n125;
  wire [15:0] n128;
  wire n130;
  wire n131;
  wire n132;
  wire n133;
  wire [7:0] n134;
  wire n135;
  wire [15:0] n137;
  wire [2:0] n138;
  wire [31:0] n139;
  wire n140;
  wire [31:0] n141;
  wire n144;
  wire n146;
  wire n147;
  wire n148;
  wire n149;
  wire n150;
  wire [15:0] n151;
  wire n152;
  wire n153;
  wire n154;
  wire n155;
  wire n157;
  wire n159;
  wire n160;
  wire n162;
  wire n163;
  wire n164;
  wire n165;
  wire n166;
  wire n168;
  wire n170;
  wire n171;
  wire n172;
  wire n173;
  wire n175;
  wire n178;
  wire n179;
  wire n180;
  wire [11:0] n181;
  wire [30:0] n182;
  wire [1:0] n183;
  wire n185;
  wire n187;
  wire n189;
  wire n191;
  wire n192;
  wire n194;
  wire n195;
  wire n196;
  wire n198;
  wire n199;
  wire n201;
  wire n202;
  wire n204;
  wire [1:0] n207;
  wire [31:0] n209;
  wire [31:0] n212;
  wire [1:0] n214;
  wire n216;
  wire n218;
  wire [7:0] n220;
  wire [15:0] n222;
  wire [2:0] n224;
  wire [31:0] n226;
  wire [31:0] n228;
  wire [1:0] n230;
  wire n232;
  wire n233;
  wire n235;
  wire [7:0] n236;
  wire [15:0] n237;
  wire [2:0] n238;
  wire [31:0] n239;
  wire [31:0] n240;
  wire [1:0] n242;
  wire n244;
  wire n245;
  wire n247;
  wire [7:0] n248;
  wire [15:0] n249;
  wire [2:0] n251;
  wire [31:0] n252;
  wire [31:0] n253;
  wire [1:0] n255;
  wire n256;
  wire n257;
  wire n258;
  wire [7:0] n259;
  wire [15:0] n260;
  wire [2:0] n261;
  wire [31:0] n262;
  wire [31:0] n264;
  wire [1:0] n266;
  wire n268;
  wire n270;
  wire n272;
  wire [7:0] n273;
  wire [15:0] n274;
  wire [2:0] n275;
  wire [31:0] n277;
  wire [31:0] n279;
  wire [1:0] n281;
  wire n283;
  wire n285;
  wire n287;
  wire [7:0] n289;
  wire [7:0] n291;
  wire [7:0] n293;
  wire [15:0] n295;
  wire [15:0] n297;
  wire [2:0] n299;
  wire [31:0] n301;
  wire [31:0] n303;
  wire [31:0] n305;
  wire n307;
  wire n309;
  wire n310;
  wire [7:0] n311;
  wire [1:0] n314;
  wire [7:0] n315;
  wire [31:0] n317;
  wire n319;
  wire n321;
  wire n322;
  wire n324;
  wire n325;
  wire [15:0] n326;
  wire [1:0] n329;
  wire [15:0] n330;
  wire [31:0] n332;
  wire n334;
  wire [2:0] n335;
  reg [1:0] n337;
  reg n338;
  reg n339;
  reg n340;
  reg [7:0] n341;
  reg [7:0] n342;
  reg [7:0] n343;
  reg [15:0] n344;
  reg [15:0] n345;
  reg [2:0] n346;
  reg [31:0] n347;
  reg [31:0] n348;
  reg [31:0] n349;
  wire [1:0] n351;
  wire n352;
  wire n353;
  wire n354;
  wire [7:0] n355;
  wire [7:0] n356;
  wire [7:0] n357;
  wire [15:0] n358;
  wire [15:0] n359;
  wire [2:0] n360;
  wire [31:0] n361;
  wire [31:0] n363;
  wire [31:0] n364;
  wire [1:0] n366;
  wire n368;
  wire n369;
  wire n370;
  wire [7:0] n371;
  wire [7:0] n372;
  wire [7:0] n373;
  wire [15:0] n374;
  wire [15:0] n375;
  wire [2:0] n376;
  wire [31:0] n377;
  wire [31:0] n378;
  wire [31:0] n379;
  wire n382;
  wire n384;
  wire n386;
  wire n387;
  wire n388;
  wire n389;
  wire [7:0] n391;
  wire [7:0] n392;
  wire [15:0] n394;
  wire [2:0] n395;
  wire [31:0] n396;
  wire [31:0] n397;
  wire [31:0] n398;
  wire n400;
  wire n401;
  wire [11:0] n402;
  wire [30:0] n403;
  wire [1:0] n404;
  wire n406;
  wire n408;
  wire [31:0] n410;
  wire n412;
  wire [31:0] n414;
  wire n416;
  wire n418;
  wire [31:0] n420;
  wire n422;
  wire n424;
  wire n426;
  wire [6:0] n427;
  reg [31:0] n430;
  reg [1:0] n433;
  wire [31:0] n435;
  wire [1:0] n438;
  wire n443;
  wire [1:0] n523;
  reg [1:0] n524;
  wire [31:0] n525;
  reg [31:0] n526;
  wire [1:0] n527;
  reg [1:0] n528;
  reg n529;
  reg n530;
  reg n531;
  reg n532;
  reg n533;
  reg n534;
  reg n535;
  reg n536;
  wire [31:0] n537;
  reg [31:0] n538;
  wire [31:0] n539;
  reg [31:0] n540;
  wire [3:0] n541;
  reg [3:0] n542;
  wire [7:0] n543;
  reg [7:0] n544;
  reg [7:0] n545;
  reg [7:0] n546;
  wire [15:0] n547;
  reg [15:0] n548;
  reg [15:0] n549;
  reg [2:0] n550;
  reg [31:0] n551;
  reg [31:0] n552;
  reg [31:0] n553;
  wire n554;
  assign awready = n17; //(module output)
  assign wready = n20; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n524; //(module output)
  assign arready = n21; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n526; //(module output)
  assign rresp = n528; //(module output)
  assign cs_n = n22; //(module output)
  assign sclk = clock_level; //(module output)
  assign mosi = n25; //(module output)
  assign sample_observed = n529; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:9 */
  assign have_a = n530; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:16 */
  assign have_w = n531; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:23 */
  assign bv = n532; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:26 */
  assign rv = n533; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:29 */
  assign selected = n534; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:38 */
  assign busy = n535; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:43 */
  assign clock_level = n536; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:9 */
  assign address = n538; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:17 */
  assign data = n540; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:59 */
  assign strobes = n542; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:9 */
  assign tx = n544; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:12 */
  assign rx = n545; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:15 */
  assign shift_in = n546; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:9 */
  assign divider = n548; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:17 */
  assign ticks = n549; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:52 */
  assign bit_index = n550; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:9 */
  assign terminal = n551; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:18 */
  assign err = n552; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:22 */
  assign completed = n553; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:32 */
  assign status = n34; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:11 */
  assign n15 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:26 */
  assign n16 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:22 */
  assign n17 = n15 & n16;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:41 */
  assign n18 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:56 */
  assign n19 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:23:52 */
  assign n20 = n18 & n19;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:24:11 */
  assign n21 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:25:8 */
  assign n22 = ~selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:26:22 */
  assign n25 = selected ? n554 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:27:42 */
  assign n28 = {31'b0000000000000000000000000000000, busy};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:27:19 */
  assign n29 = terminal | n28;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:27:72 */
  assign n31 = {27'b000000000000000000000000000, selected};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:27:83 */
  assign n33 = {n31, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:27:50 */
  assign n34 = n29 | n33;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:32:13 */
  assign n41 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:26 */
  assign n43 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:47 */
  assign n44 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:41 */
  assign n45 = n44 & n43;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:63 */
  assign n46 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:76 */
  assign n48 = n46 == 12'b000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:52 */
  assign n49 = n48 & n45;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:134 */
  assign n51 = strobes == 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:123 */
  assign n52 = n51 & n49;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:150 */
  assign n54 = data == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:39:142 */
  assign n55 = n54 & n52;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:40 */
  assign n56 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:61 */
  assign n57 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:55 */
  assign n58 = n57 & n56;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:77 */
  assign n59 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:90 */
  assign n61 = n59 == 12'b000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:66 */
  assign n62 = n61 & n58;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:148 */
  assign n64 = strobes == 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:137 */
  assign n65 = n64 & n62;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:164 */
  assign n67 = data == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:156 */
  assign n68 = n67 & n65;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:177 */
  assign n69 = busy & n68;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:40:25 */
  assign n70 = n55 | n69;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:20 */
  assign n71 = ~n70;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:16 */
  assign n72 = n71 & busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:13 */
  assign n74 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:15 */
  assign n75 = n74 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:20 */
  assign n76 = ~clock_level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:20 */
  assign n78 = miso_known != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:48:25 */
  assign n79 = shift_in[6:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:48:37 */
  assign n80 = {n79, miso_i};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n83 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n85 = n146 ? 1'b0 : selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n87 = n78 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n90 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n92 = n78 ? shift_in : n80;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n94 = n78 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n96 = n154 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n98 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n100 = n98 == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:56:100 */
  assign n102 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n103 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n105 = n103 - 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:23 */
  assign n106 = n105[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n108 = n100 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n109 = n100 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n110 = n100 ? bit_index : n106;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n112 = n100 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n113 = n100 ? n102 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n115 = n76 ? n83 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n116 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n117 = n76 ? n87 : n108;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n119 = n76 ? n90 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n120 = n76 ? rx : n109;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n121 = n150 ? n92 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n122 = n76 ? bit_index : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n123 = n76 ? n94 : n112;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n124 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n125 = n76 ? completed : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:60:22 */
  assign n128 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n130 = n75 ? n115 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n131 = n116 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n132 = n147 ? n117 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n133 = n148 ? n119 : clock_level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n134 = n149 ? n120 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n135 = n76 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n137 = n75 ? 16'b0000000000000000 : n128;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n138 = n152 ? n122 : bit_index;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n139 = n153 ? n123 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n140 = n124 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n141 = n155 ? n125 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n144 = n72 ? n130 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n146 = n131 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n147 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n148 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n149 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n150 = n135 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n151 = n72 ? n137 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n152 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n153 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n154 = n140 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n155 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:14 */
  assign n157 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:4 */
  assign n159 = n157 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:14 */
  assign n160 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:4 */
  assign n162 = n160 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:29 */
  assign n163 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:19 */
  assign n164 = n163 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:40 */
  assign n165 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:34 */
  assign n166 = n165 & n164;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:4 */
  assign n168 = n166 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:28 */
  assign n170 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:18 */
  assign n171 = n170 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:39 */
  assign n172 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:33 */
  assign n173 = n172 & n171;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:4 */
  assign n175 = n173 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:18 */
  assign n178 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:39 */
  assign n179 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:33 */
  assign n180 = n179 & n178;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:40 */
  assign n181 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:13 */
  assign n182 = {19'b0, n181};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:15 */
  assign n183 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:27 */
  assign n185 = n183 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:18 */
  assign n187 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:15 */
  assign n189 = data == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:18 */
  assign n191 = data == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:31 */
  assign n192 = busy & n191;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:18 */
  assign n194 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:43 */
  assign n195 = ~selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:31 */
  assign n196 = n195 & n194;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:18 */
  assign n198 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:31 */
  assign n199 = selected & n198;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:18 */
  assign n201 = data == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:31 */
  assign n202 = selected & n201;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:18 */
  assign n204 = data == 32'b00000000000000000000000000000110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n207 = n204 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n209 = n204 ? 32'b00000000000000000000000000000000 : n139;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n212 = n204 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n214 = n202 ? 2'b00 : n207;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n216 = n202 ? 1'b1 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n218 = n202 ? 1'b0 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n220 = n202 ? 8'b00000000 : n121;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n222 = n202 ? 16'b0000000000000000 : n151;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n224 = n202 ? 3'b111 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n226 = n202 ? 32'b00000000000000000000000000000000 : n209;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n228 = n202 ? 32'b00000000000000000000000000000000 : n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n230 = n199 ? 2'b00 : n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n232 = n199 ? 1'b0 : n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n233 = n199 ? n132 : n216;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n235 = n199 ? 1'b0 : n218;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n236 = n199 ? n121 : n220;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n237 = n199 ? n151 : n222;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n238 = n199 ? n138 : n224;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n239 = n199 ? n139 : n226;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n240 = n199 ? n96 : n228;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n242 = n196 ? 2'b00 : n230;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n244 = n196 ? 1'b1 : n232;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n245 = n196 ? n132 : n233;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n247 = n196 ? 1'b0 : n235;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n248 = n196 ? n121 : n236;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n249 = n196 ? n151 : n237;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n251 = n196 ? 3'b111 : n238;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n252 = n196 ? n139 : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n253 = n196 ? n96 : n240;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n255 = busy ? 2'b10 : n242;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n256 = busy ? n85 : n244;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n257 = busy ? n132 : n245;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n258 = busy ? n133 : n247;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n259 = busy ? n121 : n248;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n260 = busy ? n151 : n249;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n261 = busy ? n138 : n251;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n262 = busy ? n139 : n252;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n264 = busy ? 32'b00000000000000000000000000000001 : n253;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n266 = n192 ? 2'b00 : n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n268 = n192 ? 1'b0 : n256;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n270 = n192 ? 1'b0 : n257;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n272 = n192 ? 1'b0 : n258;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n273 = n192 ? n121 : n259;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n274 = n192 ? n151 : n260;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n275 = n192 ? n138 : n261;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n277 = n192 ? 32'b00000000000000000000000000001000 : n262;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n279 = n192 ? 32'b00000000000000000000000000000000 : n264;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n281 = n189 ? 2'b00 : n266;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n283 = n189 ? 1'b0 : n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n285 = n189 ? 1'b0 : n270;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n287 = n189 ? 1'b0 : n272;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n289 = n189 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n291 = n189 ? 8'b00000000 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n293 = n189 ? 8'b00000000 : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n295 = n189 ? 16'b0000000000000010 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n297 = n189 ? 16'b0000000000000000 : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n299 = n189 ? 3'b111 : n275;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n301 = n189 ? 32'b00000000000000000000000000000000 : n277;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n303 = n189 ? 32'b00000000000000000000000000000000 : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n305 = n189 ? 32'b00000000000000000000000000000000 : n141;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:73:7 */
  assign n307 = n182 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:51 */
  assign n309 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:34 */
  assign n310 = busy | n309;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:103 */
  assign n311 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n314 = n310 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n315 = n310 ? tx : n311;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n317 = n310 ? 32'b00000000000000000000000000000001 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:7 */
  assign n319 = n182 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:56 */
  assign n321 = data == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:39 */
  assign n322 = busy | n321;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:76 */
  assign n324 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:59 */
  assign n325 = n322 | n324;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:144 */
  assign n326 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n329 = n325 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n330 = n325 ? divider : n326;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n332 = n325 ? 32'b00000000000000000000000000000001 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:7 */
  assign n334 = n182 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  assign n335 = {n334, n319, n307};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n337 = n329;
      3'b010: n337 = n314;
      3'b001: n337 = n281;
      default: n337 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n338 = n85;
      3'b010: n338 = n85;
      3'b001: n338 = n283;
      default: n338 = n85;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n339 = n132;
      3'b010: n339 = n132;
      3'b001: n339 = n285;
      default: n339 = n132;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n340 = n133;
      3'b010: n340 = n133;
      3'b001: n340 = n287;
      default: n340 = n133;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n341 = tx;
      3'b010: n341 = n315;
      3'b001: n341 = n289;
      default: n341 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n342 = n134;
      3'b010: n342 = n134;
      3'b001: n342 = n291;
      default: n342 = n134;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n343 = n121;
      3'b010: n343 = n121;
      3'b001: n343 = n293;
      default: n343 = n121;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n344 = n330;
      3'b010: n344 = divider;
      3'b001: n344 = n295;
      default: n344 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n345 = n151;
      3'b010: n345 = n151;
      3'b001: n345 = n297;
      default: n345 = n151;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n346 = n138;
      3'b010: n346 = n138;
      3'b001: n346 = n299;
      default: n346 = n138;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n347 = n139;
      3'b010: n347 = n139;
      3'b001: n347 = n301;
      default: n347 = n139;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n348 = n332;
      3'b010: n348 = n317;
      3'b001: n348 = n303;
      default: n348 = n96;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n335)
      3'b100: n349 = n141;
      3'b010: n349 = n141;
      3'b001: n349 = n305;
      default: n349 = n141;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n351 = n187 ? 2'b10 : n337;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n352 = n187 ? n85 : n338;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n353 = n187 ? n132 : n339;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n354 = n187 ? n133 : n340;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n355 = n187 ? tx : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n356 = n187 ? n134 : n342;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n357 = n187 ? n121 : n343;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n358 = n187 ? divider : n344;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n359 = n187 ? n151 : n345;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n360 = n187 ? n138 : n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n361 = n187 ? n139 : n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n363 = n187 ? 32'b00000000000000000000000000000001 : n348;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n364 = n187 ? n141 : n349;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n366 = n185 ? 2'b11 : n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n368 = n185 ? n85 : n352;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n369 = n185 ? n132 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n370 = n185 ? n133 : n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n371 = n185 ? tx : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n372 = n185 ? n134 : n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n373 = n185 ? n121 : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n374 = n185 ? divider : n358;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n375 = n185 ? n151 : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n376 = n185 ? n138 : n360;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n377 = n185 ? n139 : n361;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n378 = n185 ? n96 : n363;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n379 = n185 ? n141 : n364;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n382 = n180 ? 1'b0 : n168;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n384 = n180 ? 1'b0 : n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n386 = n180 ? 1'b1 : n159;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n387 = n180 ? n368 : n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n388 = n180 ? n369 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n389 = n180 ? n370 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n391 = n180 ? n372 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n392 = n180 ? n373 : n121;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n394 = n180 ? n375 : n151;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n395 = n180 ? n376 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n396 = n180 ? n377 : n139;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n397 = n180 ? n378 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n398 = n180 ? n379 : n141;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:25 */
  assign n400 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:19 */
  assign n401 = n400 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:80 */
  assign n402 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:54 */
  assign n403 = {19'b0, n402};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:14 */
  assign n404 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:26 */
  assign n406 = n404 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:94:6 */
  assign n408 = n403 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:35 */
  assign n410 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:6 */
  assign n412 = n403 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:68 */
  assign n414 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:39 */
  assign n416 = n403 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:6 */
  assign n418 = n403 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:69 */
  assign n420 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:37 */
  assign n422 = n403 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:6 */
  assign n424 = n403 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:39 */
  assign n426 = n403 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  assign n427 = {n426, n424, n422, n418, n416, n412, n408};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n427)
      7'b1000000: n430 = err;
      7'b0100000: n430 = completed;
      7'b0010000: n430 = n420;
      7'b0001000: n430 = status;
      7'b0000100: n430 = n414;
      7'b0000010: n430 = n410;
      7'b0000001: n430 = 32'b01010110010100110101000000110001;
      default: n430 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n427)
      7'b1000000: n433 = 2'b00;
      7'b0100000: n433 = 2'b00;
      7'b0010000: n433 = 2'b00;
      7'b0001000: n433 = 2'b00;
      7'b0000100: n433 = 2'b00;
      7'b0000010: n433 = 2'b00;
      7'b0000001: n433 = 2'b00;
      default: n433 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n435 = n406 ? 32'b00000000000000000000000000000000 : n430;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n438 = n406 ? 2'b11 : n433;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:4 */
  assign n443 = n401 ? 1'b1 : n162;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n523 = n180 ? n366 : n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n524 <= 2'b00;
    else
      n524 <= n523;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n525 = n401 ? n435 : n526;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n526 <= 32'b00000000000000000000000000000000;
    else
      n526 <= n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n527 = n401 ? n438 : n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n528 <= 2'b00;
    else
      n528 <= n527;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n529 <= 1'b0;
    else
      n529 <= n144;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n530 <= 1'b0;
    else
      n530 <= n382;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n531 <= 1'b0;
    else
      n531 <= n384;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n532 <= 1'b0;
    else
      n532 <= n386;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n533 <= 1'b0;
    else
      n533 <= n443;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n534 <= 1'b0;
    else
      n534 <= n387;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n535 <= 1'b0;
    else
      n535 <= n388;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n536 <= 1'b0;
    else
      n536 <= n389;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n537 = n166 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n538 <= 32'b00000000000000000000000000000000;
    else
      n538 <= n537;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n539 = n173 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n540 <= 32'b00000000000000000000000000000000;
    else
      n540 <= n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n541 = n173 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n542 <= 4'b0000;
    else
      n542 <= n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n543 = n180 ? n371 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n544 <= 8'b00000000;
    else
      n544 <= n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n545 <= 8'b00000000;
    else
      n545 <= n391;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n546 <= 8'b00000000;
    else
      n546 <= n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n547 = n180 ? n374 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n548 <= 16'b0000000000000010;
    else
      n548 <= n547;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n549 <= 16'b0000000000000000;
    else
      n549 <= n394;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n550 <= 3'b111;
    else
      n550 <= n395;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n551 <= 32'b00000000000000000000000000000000;
    else
      n551 <= n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n552 <= 32'b00000000000000000000000000000000;
    else
      n552 <= n397;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n553 <= 32'b00000000000000000000000000000000;
    else
      n553 <= n398;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:26:11 */
  assign n554 = tx[bit_index * 1 +: 1]; //(Bmux)
endmodule

