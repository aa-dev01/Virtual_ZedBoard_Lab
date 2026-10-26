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
  wire [7:0] n103;
  wire [31:0] n104;
  wire [31:0] n106;
  wire [2:0] n107;
  wire n109;
  wire [7:0] n110;
  wire [2:0] n111;
  wire [31:0] n113;
  wire [31:0] n114;
  wire n116;
  wire n117;
  wire n118;
  wire n120;
  wire [7:0] n121;
  wire [7:0] n122;
  wire [2:0] n123;
  wire [31:0] n124;
  wire n125;
  wire [31:0] n126;
  wire [15:0] n129;
  wire n131;
  wire n132;
  wire n133;
  wire n134;
  wire [7:0] n135;
  wire n136;
  wire [15:0] n138;
  wire [2:0] n139;
  wire [31:0] n140;
  wire n141;
  wire [31:0] n142;
  wire n145;
  wire n147;
  wire n148;
  wire n149;
  wire n150;
  wire n151;
  wire [15:0] n152;
  wire n153;
  wire n154;
  wire n155;
  wire n156;
  wire n158;
  wire n160;
  wire n161;
  wire n163;
  wire n164;
  wire n165;
  wire n166;
  wire n167;
  wire n169;
  wire n171;
  wire n172;
  wire n173;
  wire n174;
  wire n176;
  wire n179;
  wire n180;
  wire n181;
  wire [11:0] n182;
  wire [30:0] n183;
  wire [1:0] n184;
  wire n186;
  wire n188;
  wire n190;
  wire n192;
  wire n193;
  wire n195;
  wire n196;
  wire n197;
  wire n199;
  wire n200;
  wire n202;
  wire n203;
  wire n205;
  wire [1:0] n208;
  wire [31:0] n210;
  wire [31:0] n213;
  wire [1:0] n215;
  wire n217;
  wire n219;
  wire [7:0] n221;
  wire [15:0] n223;
  wire [2:0] n225;
  wire [31:0] n227;
  wire [31:0] n229;
  wire [1:0] n231;
  wire n233;
  wire n234;
  wire n236;
  wire [7:0] n237;
  wire [15:0] n238;
  wire [2:0] n239;
  wire [31:0] n240;
  wire [31:0] n241;
  wire [1:0] n243;
  wire n245;
  wire n246;
  wire n248;
  wire [7:0] n249;
  wire [15:0] n250;
  wire [2:0] n252;
  wire [31:0] n253;
  wire [31:0] n254;
  wire [1:0] n256;
  wire n257;
  wire n258;
  wire n259;
  wire [7:0] n260;
  wire [15:0] n261;
  wire [2:0] n262;
  wire [31:0] n263;
  wire [31:0] n265;
  wire [1:0] n267;
  wire n269;
  wire n271;
  wire n273;
  wire [7:0] n274;
  wire [15:0] n275;
  wire [2:0] n276;
  wire [31:0] n278;
  wire [31:0] n280;
  wire [1:0] n282;
  wire n284;
  wire n286;
  wire n288;
  wire [7:0] n290;
  wire [7:0] n292;
  wire [7:0] n294;
  wire [15:0] n296;
  wire [15:0] n298;
  wire [2:0] n300;
  wire [31:0] n302;
  wire [31:0] n304;
  wire [31:0] n306;
  wire n308;
  wire n310;
  wire n311;
  wire [7:0] n312;
  wire [1:0] n315;
  wire [7:0] n316;
  wire [31:0] n318;
  wire n320;
  wire n322;
  wire n323;
  wire n325;
  wire n326;
  wire [15:0] n327;
  wire [1:0] n330;
  wire [15:0] n331;
  wire [31:0] n333;
  wire n335;
  wire [2:0] n336;
  reg [1:0] n338;
  reg n339;
  reg n340;
  reg n341;
  reg [7:0] n342;
  reg [7:0] n343;
  reg [7:0] n344;
  reg [15:0] n345;
  reg [15:0] n346;
  reg [2:0] n347;
  reg [31:0] n348;
  reg [31:0] n349;
  reg [31:0] n350;
  wire [1:0] n352;
  wire n353;
  wire n354;
  wire n355;
  wire [7:0] n356;
  wire [7:0] n357;
  wire [7:0] n358;
  wire [15:0] n359;
  wire [15:0] n360;
  wire [2:0] n361;
  wire [31:0] n362;
  wire [31:0] n364;
  wire [31:0] n365;
  wire [1:0] n367;
  wire n369;
  wire n370;
  wire n371;
  wire [7:0] n372;
  wire [7:0] n373;
  wire [7:0] n374;
  wire [15:0] n375;
  wire [15:0] n376;
  wire [2:0] n377;
  wire [31:0] n378;
  wire [31:0] n379;
  wire [31:0] n380;
  wire n383;
  wire n385;
  wire n387;
  wire n388;
  wire n389;
  wire n390;
  wire [7:0] n392;
  wire [7:0] n393;
  wire [15:0] n395;
  wire [2:0] n396;
  wire [31:0] n397;
  wire [31:0] n398;
  wire [31:0] n399;
  wire n401;
  wire n402;
  wire [11:0] n403;
  wire [30:0] n404;
  wire [1:0] n405;
  wire n407;
  wire n409;
  wire [31:0] n411;
  wire n413;
  wire [31:0] n415;
  wire n417;
  wire n419;
  wire [31:0] n421;
  wire n423;
  wire n425;
  wire n427;
  wire [6:0] n428;
  reg [31:0] n431;
  reg [1:0] n434;
  wire [31:0] n436;
  wire [1:0] n439;
  wire n444;
  wire [1:0] n524;
  reg [1:0] n525;
  wire [31:0] n526;
  reg [31:0] n527;
  wire [1:0] n528;
  reg [1:0] n529;
  reg n530;
  reg n531;
  reg n532;
  reg n533;
  reg n534;
  reg n535;
  reg n536;
  reg n537;
  wire [31:0] n538;
  reg [31:0] n539;
  wire [31:0] n540;
  reg [31:0] n541;
  wire [3:0] n542;
  reg [3:0] n543;
  wire [7:0] n544;
  reg [7:0] n545;
  reg [7:0] n546;
  reg [7:0] n547;
  wire [15:0] n548;
  reg [15:0] n549;
  reg [15:0] n550;
  reg [2:0] n551;
  reg [31:0] n552;
  reg [31:0] n553;
  reg [31:0] n554;
  wire n555;
  assign awready = n17; //(module output)
  assign wready = n20; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n525; //(module output)
  assign arready = n21; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n527; //(module output)
  assign rresp = n529; //(module output)
  assign cs_n = n22; //(module output)
  assign sclk = clock_level; //(module output)
  assign mosi = n25; //(module output)
  assign sample_observed = n530; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:9 */
  assign have_a = n531; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:16 */
  assign have_w = n532; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:23 */
  assign bv = n533; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:26 */
  assign rv = n534; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:29 */
  assign selected = n535; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:38 */
  assign busy = n536; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:43 */
  assign clock_level = n537; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:9 */
  assign address = n539; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:17 */
  assign data = n541; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:59 */
  assign strobes = n543; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:9 */
  assign tx = n545; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:12 */
  assign rx = n546; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:15 */
  assign shift_in = n547; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:9 */
  assign divider = n549; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:17 */
  assign ticks = n550; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:52 */
  assign bit_index = n551; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:9 */
  assign terminal = n552; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:18 */
  assign err = n553; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:22 */
  assign completed = n554; // (signal)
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
  assign n25 = selected ? n555 : 1'b0;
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
  assign n85 = n147 ? 1'b0 : selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n87 = n78 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n90 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n92 = n78 ? shift_in : n80;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n94 = n78 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n96 = n155 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n98 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n100 = n98 == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:56:100 */
  assign n102 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:57:29 */
  assign n103 = ~shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n104 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n106 = n104 - 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:23 */
  assign n107 = n106[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n109 = n100 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n110 = n100 ? n103 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n111 = n100 ? bit_index : n107;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n113 = n100 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n114 = n100 ? n102 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n116 = n76 ? n83 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n117 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n118 = n76 ? n87 : n109;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n120 = n76 ? n90 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n121 = n76 ? rx : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n122 = n151 ? n92 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n123 = n76 ? bit_index : n111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n124 = n76 ? n94 : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n125 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n126 = n76 ? completed : n114;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:60:22 */
  assign n129 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n131 = n75 ? n116 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n132 = n117 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n133 = n148 ? n118 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n134 = n149 ? n120 : clock_level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n135 = n150 ? n121 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n136 = n76 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n138 = n75 ? 16'b0000000000000000 : n129;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n139 = n153 ? n123 : bit_index;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n140 = n154 ? n124 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n141 = n125 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n142 = n156 ? n126 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n145 = n72 ? n131 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n147 = n132 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n148 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n149 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n150 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n151 = n136 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n152 = n72 ? n138 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n153 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n154 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n155 = n141 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n156 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:14 */
  assign n158 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:4 */
  assign n160 = n158 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:14 */
  assign n161 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:4 */
  assign n163 = n161 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:29 */
  assign n164 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:19 */
  assign n165 = n164 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:40 */
  assign n166 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:34 */
  assign n167 = n166 & n165;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:4 */
  assign n169 = n167 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:28 */
  assign n171 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:18 */
  assign n172 = n171 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:39 */
  assign n173 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:33 */
  assign n174 = n173 & n172;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:4 */
  assign n176 = n174 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:18 */
  assign n179 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:39 */
  assign n180 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:33 */
  assign n181 = n180 & n179;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:40 */
  assign n182 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:13 */
  assign n183 = {19'b0, n182};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:15 */
  assign n184 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:27 */
  assign n186 = n184 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:18 */
  assign n188 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:15 */
  assign n190 = data == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:18 */
  assign n192 = data == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:31 */
  assign n193 = busy & n192;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:18 */
  assign n195 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:43 */
  assign n196 = ~selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:31 */
  assign n197 = n196 & n195;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:18 */
  assign n199 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:31 */
  assign n200 = selected & n199;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:18 */
  assign n202 = data == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:31 */
  assign n203 = selected & n202;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:18 */
  assign n205 = data == 32'b00000000000000000000000000000110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n208 = n205 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n210 = n205 ? 32'b00000000000000000000000000000000 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n213 = n205 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n215 = n203 ? 2'b00 : n208;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n217 = n203 ? 1'b1 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n219 = n203 ? 1'b0 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n221 = n203 ? 8'b00000000 : n122;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n223 = n203 ? 16'b0000000000000000 : n152;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n225 = n203 ? 3'b111 : n139;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n227 = n203 ? 32'b00000000000000000000000000000000 : n210;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n229 = n203 ? 32'b00000000000000000000000000000000 : n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n231 = n200 ? 2'b00 : n215;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n233 = n200 ? 1'b0 : n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n234 = n200 ? n133 : n217;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n236 = n200 ? 1'b0 : n219;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n237 = n200 ? n122 : n221;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n238 = n200 ? n152 : n223;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n239 = n200 ? n139 : n225;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n240 = n200 ? n140 : n227;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n241 = n200 ? n96 : n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n243 = n197 ? 2'b00 : n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n245 = n197 ? 1'b1 : n233;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n246 = n197 ? n133 : n234;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n248 = n197 ? 1'b0 : n236;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n249 = n197 ? n122 : n237;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n250 = n197 ? n152 : n238;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n252 = n197 ? 3'b111 : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n253 = n197 ? n140 : n240;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n254 = n197 ? n96 : n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n256 = busy ? 2'b10 : n243;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n257 = busy ? n85 : n245;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n258 = busy ? n133 : n246;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n259 = busy ? n134 : n248;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n260 = busy ? n122 : n249;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n261 = busy ? n152 : n250;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n262 = busy ? n139 : n252;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n263 = busy ? n140 : n253;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n265 = busy ? 32'b00000000000000000000000000000001 : n254;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n267 = n193 ? 2'b00 : n256;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n269 = n193 ? 1'b0 : n257;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n271 = n193 ? 1'b0 : n258;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n273 = n193 ? 1'b0 : n259;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n274 = n193 ? n122 : n260;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n275 = n193 ? n152 : n261;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n276 = n193 ? n139 : n262;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n278 = n193 ? 32'b00000000000000000000000000001000 : n263;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n280 = n193 ? 32'b00000000000000000000000000000000 : n265;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n282 = n190 ? 2'b00 : n267;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n284 = n190 ? 1'b0 : n269;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n286 = n190 ? 1'b0 : n271;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n288 = n190 ? 1'b0 : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n290 = n190 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n292 = n190 ? 8'b00000000 : n135;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n294 = n190 ? 8'b00000000 : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n296 = n190 ? 16'b0000000000000010 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n298 = n190 ? 16'b0000000000000000 : n275;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n300 = n190 ? 3'b111 : n276;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n302 = n190 ? 32'b00000000000000000000000000000000 : n278;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n304 = n190 ? 32'b00000000000000000000000000000000 : n280;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n306 = n190 ? 32'b00000000000000000000000000000000 : n142;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:73:7 */
  assign n308 = n183 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:51 */
  assign n310 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:34 */
  assign n311 = busy | n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:103 */
  assign n312 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n315 = n311 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n316 = n311 ? tx : n312;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n318 = n311 ? 32'b00000000000000000000000000000001 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:7 */
  assign n320 = n183 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:56 */
  assign n322 = data == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:39 */
  assign n323 = busy | n322;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:76 */
  assign n325 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:59 */
  assign n326 = n323 | n325;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:144 */
  assign n327 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n330 = n326 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n331 = n326 ? divider : n327;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n333 = n326 ? 32'b00000000000000000000000000000001 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:7 */
  assign n335 = n183 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  assign n336 = {n335, n320, n308};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n338 = n330;
      3'b010: n338 = n315;
      3'b001: n338 = n282;
      default: n338 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n339 = n85;
      3'b010: n339 = n85;
      3'b001: n339 = n284;
      default: n339 = n85;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n340 = n133;
      3'b010: n340 = n133;
      3'b001: n340 = n286;
      default: n340 = n133;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n341 = n134;
      3'b010: n341 = n134;
      3'b001: n341 = n288;
      default: n341 = n134;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n342 = tx;
      3'b010: n342 = n316;
      3'b001: n342 = n290;
      default: n342 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n343 = n135;
      3'b010: n343 = n135;
      3'b001: n343 = n292;
      default: n343 = n135;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n344 = n122;
      3'b010: n344 = n122;
      3'b001: n344 = n294;
      default: n344 = n122;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n345 = n331;
      3'b010: n345 = divider;
      3'b001: n345 = n296;
      default: n345 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n346 = n152;
      3'b010: n346 = n152;
      3'b001: n346 = n298;
      default: n346 = n152;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n347 = n139;
      3'b010: n347 = n139;
      3'b001: n347 = n300;
      default: n347 = n139;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n348 = n140;
      3'b010: n348 = n140;
      3'b001: n348 = n302;
      default: n348 = n140;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n349 = n333;
      3'b010: n349 = n318;
      3'b001: n349 = n304;
      default: n349 = n96;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n336)
      3'b100: n350 = n142;
      3'b010: n350 = n142;
      3'b001: n350 = n306;
      default: n350 = n142;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n352 = n188 ? 2'b10 : n338;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n353 = n188 ? n85 : n339;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n354 = n188 ? n133 : n340;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n355 = n188 ? n134 : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n356 = n188 ? tx : n342;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n357 = n188 ? n135 : n343;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n358 = n188 ? n122 : n344;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n359 = n188 ? divider : n345;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n360 = n188 ? n152 : n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n361 = n188 ? n139 : n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n362 = n188 ? n140 : n348;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n364 = n188 ? 32'b00000000000000000000000000000001 : n349;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n365 = n188 ? n142 : n350;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n367 = n186 ? 2'b11 : n352;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n369 = n186 ? n85 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n370 = n186 ? n133 : n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n371 = n186 ? n134 : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n372 = n186 ? tx : n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n373 = n186 ? n135 : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n374 = n186 ? n122 : n358;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n375 = n186 ? divider : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n376 = n186 ? n152 : n360;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n377 = n186 ? n139 : n361;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n378 = n186 ? n140 : n362;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n379 = n186 ? n96 : n364;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n380 = n186 ? n142 : n365;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n383 = n181 ? 1'b0 : n169;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n385 = n181 ? 1'b0 : n176;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n387 = n181 ? 1'b1 : n160;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n388 = n181 ? n369 : n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n389 = n181 ? n370 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n390 = n181 ? n371 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n392 = n181 ? n373 : n135;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n393 = n181 ? n374 : n122;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n395 = n181 ? n376 : n152;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n396 = n181 ? n377 : n139;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n397 = n181 ? n378 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n398 = n181 ? n379 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n399 = n181 ? n380 : n142;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:25 */
  assign n401 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:19 */
  assign n402 = n401 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:80 */
  assign n403 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:54 */
  assign n404 = {19'b0, n403};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:14 */
  assign n405 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:26 */
  assign n407 = n405 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:94:6 */
  assign n409 = n404 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:35 */
  assign n411 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:6 */
  assign n413 = n404 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:68 */
  assign n415 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:39 */
  assign n417 = n404 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:6 */
  assign n419 = n404 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:69 */
  assign n421 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:37 */
  assign n423 = n404 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:6 */
  assign n425 = n404 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:39 */
  assign n427 = n404 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  assign n428 = {n427, n425, n423, n419, n417, n413, n409};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n428)
      7'b1000000: n431 = err;
      7'b0100000: n431 = completed;
      7'b0010000: n431 = n421;
      7'b0001000: n431 = status;
      7'b0000100: n431 = n415;
      7'b0000010: n431 = n411;
      7'b0000001: n431 = 32'b01010110010100110101000000110001;
      default: n431 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n428)
      7'b1000000: n434 = 2'b00;
      7'b0100000: n434 = 2'b00;
      7'b0010000: n434 = 2'b00;
      7'b0001000: n434 = 2'b00;
      7'b0000100: n434 = 2'b00;
      7'b0000010: n434 = 2'b00;
      7'b0000001: n434 = 2'b00;
      default: n434 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n436 = n407 ? 32'b00000000000000000000000000000000 : n431;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n439 = n407 ? 2'b11 : n434;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:4 */
  assign n444 = n402 ? 1'b1 : n163;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n524 = n181 ? n367 : n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n525 <= 2'b00;
    else
      n525 <= n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n526 = n402 ? n436 : n527;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n527 <= 32'b00000000000000000000000000000000;
    else
      n527 <= n526;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n528 = n402 ? n439 : n529;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n529 <= 2'b00;
    else
      n529 <= n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n530 <= 1'b0;
    else
      n530 <= n145;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n531 <= 1'b0;
    else
      n531 <= n383;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n532 <= 1'b0;
    else
      n532 <= n385;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n533 <= 1'b0;
    else
      n533 <= n387;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n534 <= 1'b0;
    else
      n534 <= n444;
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
  always @(posedge clk or posedge n41)
    if (n41)
      n537 <= 1'b0;
    else
      n537 <= n390;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n538 = n167 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n539 <= 32'b00000000000000000000000000000000;
    else
      n539 <= n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n540 = n174 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n541 <= 32'b00000000000000000000000000000000;
    else
      n541 <= n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n542 = n174 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n543 <= 4'b0000;
    else
      n543 <= n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n544 = n181 ? n372 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n545 <= 8'b00000000;
    else
      n545 <= n544;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n546 <= 8'b00000000;
    else
      n546 <= n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n547 <= 8'b00000000;
    else
      n547 <= n393;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n548 = n181 ? n375 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n549 <= 16'b0000000000000010;
    else
      n549 <= n548;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n550 <= 16'b0000000000000000;
    else
      n550 <= n395;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n551 <= 3'b111;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n554 <= 32'b00000000000000000000000000000000;
    else
      n554 <= n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:26:11 */
  assign n555 = tx[bit_index * 1 +: 1]; //(Bmux)
endmodule

