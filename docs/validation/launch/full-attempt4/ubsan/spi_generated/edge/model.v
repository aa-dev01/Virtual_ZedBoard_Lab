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
  wire n82;
  wire n84;
  wire n87;
  wire [31:0] n90;
  wire [31:0] n92;
  wire [6:0] n94;
  wire [7:0] n95;
  wire [31:0] n96;
  wire n98;
  wire [31:0] n100;
  wire [31:0] n101;
  wire [31:0] n103;
  wire [2:0] n104;
  wire n106;
  wire [7:0] n107;
  wire [2:0] n108;
  wire [31:0] n110;
  wire [31:0] n111;
  wire n114;
  wire n115;
  wire n116;
  wire n118;
  wire [7:0] n119;
  wire [7:0] n120;
  wire [2:0] n121;
  wire [31:0] n122;
  wire n123;
  wire [31:0] n124;
  wire [15:0] n127;
  wire n129;
  wire n130;
  wire n131;
  wire n132;
  wire [7:0] n133;
  wire [7:0] n134;
  wire [15:0] n136;
  wire [2:0] n137;
  wire [31:0] n138;
  wire n139;
  wire [31:0] n140;
  wire n143;
  wire n145;
  wire n146;
  wire n147;
  wire n148;
  wire n149;
  wire [15:0] n150;
  wire n151;
  wire n152;
  wire n153;
  wire n154;
  wire n156;
  wire n158;
  wire n159;
  wire n161;
  wire n162;
  wire n163;
  wire n164;
  wire n165;
  wire n167;
  wire n169;
  wire n170;
  wire n171;
  wire n172;
  wire n174;
  wire n177;
  wire n178;
  wire n179;
  wire [11:0] n180;
  wire [30:0] n181;
  wire [1:0] n182;
  wire n184;
  wire n186;
  wire n188;
  wire n190;
  wire n191;
  wire n193;
  wire n194;
  wire n195;
  wire n197;
  wire n198;
  wire n200;
  wire n201;
  wire n203;
  wire [1:0] n206;
  wire [31:0] n208;
  wire [31:0] n211;
  wire [1:0] n213;
  wire n215;
  wire n217;
  wire [7:0] n219;
  wire [15:0] n221;
  wire [2:0] n223;
  wire [31:0] n225;
  wire [31:0] n227;
  wire [1:0] n229;
  wire n231;
  wire n232;
  wire n234;
  wire [7:0] n235;
  wire [15:0] n236;
  wire [2:0] n237;
  wire [31:0] n238;
  wire [31:0] n239;
  wire [1:0] n241;
  wire n243;
  wire n244;
  wire n246;
  wire [7:0] n247;
  wire [15:0] n248;
  wire [2:0] n250;
  wire [31:0] n251;
  wire [31:0] n252;
  wire [1:0] n254;
  wire n255;
  wire n256;
  wire n257;
  wire [7:0] n258;
  wire [15:0] n259;
  wire [2:0] n260;
  wire [31:0] n261;
  wire [31:0] n263;
  wire [1:0] n265;
  wire n267;
  wire n269;
  wire n271;
  wire [7:0] n272;
  wire [15:0] n273;
  wire [2:0] n274;
  wire [31:0] n276;
  wire [31:0] n278;
  wire [1:0] n280;
  wire n282;
  wire n284;
  wire n286;
  wire [7:0] n288;
  wire [7:0] n290;
  wire [7:0] n292;
  wire [15:0] n294;
  wire [15:0] n296;
  wire [2:0] n298;
  wire [31:0] n300;
  wire [31:0] n302;
  wire [31:0] n304;
  wire n306;
  wire n308;
  wire n309;
  wire [7:0] n310;
  wire [1:0] n313;
  wire [7:0] n314;
  wire [31:0] n316;
  wire n318;
  wire n320;
  wire n321;
  wire n323;
  wire n324;
  wire [15:0] n325;
  wire [1:0] n328;
  wire [15:0] n329;
  wire [31:0] n331;
  wire n333;
  wire [2:0] n334;
  reg [1:0] n336;
  reg n337;
  reg n338;
  reg n339;
  reg [7:0] n340;
  reg [7:0] n341;
  reg [7:0] n342;
  reg [15:0] n343;
  reg [15:0] n344;
  reg [2:0] n345;
  reg [31:0] n346;
  reg [31:0] n347;
  reg [31:0] n348;
  wire [1:0] n350;
  wire n351;
  wire n352;
  wire n353;
  wire [7:0] n354;
  wire [7:0] n355;
  wire [7:0] n356;
  wire [15:0] n357;
  wire [15:0] n358;
  wire [2:0] n359;
  wire [31:0] n360;
  wire [31:0] n362;
  wire [31:0] n363;
  wire [1:0] n365;
  wire n367;
  wire n368;
  wire n369;
  wire [7:0] n370;
  wire [7:0] n371;
  wire [7:0] n372;
  wire [15:0] n373;
  wire [15:0] n374;
  wire [2:0] n375;
  wire [31:0] n376;
  wire [31:0] n377;
  wire [31:0] n378;
  wire n381;
  wire n383;
  wire n385;
  wire n386;
  wire n387;
  wire n388;
  wire [7:0] n390;
  wire [7:0] n391;
  wire [15:0] n393;
  wire [2:0] n394;
  wire [31:0] n395;
  wire [31:0] n396;
  wire [31:0] n397;
  wire n399;
  wire n400;
  wire [11:0] n401;
  wire [30:0] n402;
  wire [1:0] n403;
  wire n405;
  wire n407;
  wire [31:0] n409;
  wire n411;
  wire [31:0] n413;
  wire n415;
  wire n417;
  wire [31:0] n419;
  wire n421;
  wire n423;
  wire n425;
  wire [6:0] n426;
  reg [31:0] n429;
  reg [1:0] n432;
  wire [31:0] n434;
  wire [1:0] n437;
  wire n442;
  wire [1:0] n522;
  reg [1:0] n523;
  wire [31:0] n524;
  reg [31:0] n525;
  wire [1:0] n526;
  reg [1:0] n527;
  reg n528;
  reg n529;
  reg n530;
  reg n531;
  reg n532;
  reg n533;
  reg n534;
  reg n535;
  wire [31:0] n536;
  reg [31:0] n537;
  wire [31:0] n538;
  reg [31:0] n539;
  wire [3:0] n540;
  reg [3:0] n541;
  wire [7:0] n542;
  reg [7:0] n543;
  reg [7:0] n544;
  reg [7:0] n545;
  wire [15:0] n546;
  reg [15:0] n547;
  reg [15:0] n548;
  reg [2:0] n549;
  reg [31:0] n550;
  reg [31:0] n551;
  reg [31:0] n552;
  wire n553;
  assign awready = n17; //(module output)
  assign wready = n20; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n523; //(module output)
  assign arready = n21; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n525; //(module output)
  assign rresp = n527; //(module output)
  assign cs_n = n22; //(module output)
  assign sclk = clock_level; //(module output)
  assign mosi = n25; //(module output)
  assign sample_observed = n528; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:9 */
  assign have_a = n529; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:16 */
  assign have_w = n530; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:23 */
  assign bv = n531; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:26 */
  assign rv = n532; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:29 */
  assign selected = n533; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:38 */
  assign busy = n534; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:43 */
  assign clock_level = n535; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:9 */
  assign address = n537; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:17 */
  assign data = n539; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:59 */
  assign strobes = n541; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:9 */
  assign tx = n543; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:12 */
  assign rx = n544; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:15 */
  assign shift_in = n545; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:9 */
  assign divider = n547; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:17 */
  assign ticks = n548; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:52 */
  assign bit_index = n549; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:9 */
  assign terminal = n550; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:18 */
  assign err = n551; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:22 */
  assign completed = n552; // (signal)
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
  assign n25 = selected ? n553 : 1'b0;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n82 = n145 ? 1'b0 : selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n84 = n78 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n87 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n90 = n78 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n92 = n153 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:54:42 */
  assign n94 = shift_in[6:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:54:54 */
  assign n95 = {n94, miso_i};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n96 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n98 = n96 == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:56:100 */
  assign n100 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n101 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n103 = n101 - 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:23 */
  assign n104 = n103[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n106 = n98 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n107 = n98 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n108 = n98 ? bit_index : n104;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n110 = n98 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n111 = n98 ? n100 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n114 = n76 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n115 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n116 = n76 ? n84 : n106;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n118 = n76 ? n87 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n119 = n76 ? rx : n107;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n120 = n76 ? shift_in : n95;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n121 = n76 ? bit_index : n108;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n122 = n76 ? n90 : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n123 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n124 = n76 ? completed : n111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:60:22 */
  assign n127 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n129 = n75 ? n114 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n130 = n115 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n131 = n146 ? n116 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n132 = n147 ? n118 : clock_level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n133 = n148 ? n119 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n134 = n149 ? n120 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n136 = n75 ? 16'b0000000000000000 : n127;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n137 = n151 ? n121 : bit_index;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n138 = n152 ? n122 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n139 = n123 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n140 = n154 ? n124 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n143 = n72 ? n129 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n145 = n130 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n146 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n147 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n148 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n149 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n150 = n72 ? n136 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n151 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n152 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n153 = n139 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n154 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:14 */
  assign n156 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:4 */
  assign n158 = n156 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:14 */
  assign n159 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:4 */
  assign n161 = n159 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:29 */
  assign n162 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:19 */
  assign n163 = n162 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:40 */
  assign n164 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:34 */
  assign n165 = n164 & n163;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:4 */
  assign n167 = n165 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:28 */
  assign n169 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:18 */
  assign n170 = n169 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:39 */
  assign n171 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:33 */
  assign n172 = n171 & n170;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:4 */
  assign n174 = n172 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:18 */
  assign n177 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:39 */
  assign n178 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:33 */
  assign n179 = n178 & n177;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:40 */
  assign n180 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:13 */
  assign n181 = {19'b0, n180};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:15 */
  assign n182 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:27 */
  assign n184 = n182 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:18 */
  assign n186 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:15 */
  assign n188 = data == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:18 */
  assign n190 = data == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:31 */
  assign n191 = busy & n190;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:18 */
  assign n193 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:43 */
  assign n194 = ~selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:31 */
  assign n195 = n194 & n193;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:18 */
  assign n197 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:31 */
  assign n198 = selected & n197;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:18 */
  assign n200 = data == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:31 */
  assign n201 = selected & n200;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:18 */
  assign n203 = data == 32'b00000000000000000000000000000110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n206 = n203 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n208 = n203 ? 32'b00000000000000000000000000000000 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n211 = n203 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n213 = n201 ? 2'b00 : n206;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n215 = n201 ? 1'b1 : n131;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n217 = n201 ? 1'b0 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n219 = n201 ? 8'b00000000 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n221 = n201 ? 16'b0000000000000000 : n150;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n223 = n201 ? 3'b111 : n137;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n225 = n201 ? 32'b00000000000000000000000000000000 : n208;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n227 = n201 ? 32'b00000000000000000000000000000000 : n211;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n229 = n198 ? 2'b00 : n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n231 = n198 ? 1'b0 : n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n232 = n198 ? n131 : n215;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n234 = n198 ? 1'b0 : n217;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n235 = n198 ? n134 : n219;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n236 = n198 ? n150 : n221;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n237 = n198 ? n137 : n223;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n238 = n198 ? n138 : n225;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n239 = n198 ? n92 : n227;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n241 = n195 ? 2'b00 : n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n243 = n195 ? 1'b1 : n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n244 = n195 ? n131 : n232;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n246 = n195 ? 1'b0 : n234;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n247 = n195 ? n134 : n235;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n248 = n195 ? n150 : n236;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n250 = n195 ? 3'b111 : n237;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n251 = n195 ? n138 : n238;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n252 = n195 ? n92 : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n254 = busy ? 2'b10 : n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n255 = busy ? n82 : n243;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n256 = busy ? n131 : n244;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n257 = busy ? n132 : n246;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n258 = busy ? n134 : n247;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n259 = busy ? n150 : n248;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n260 = busy ? n137 : n250;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n261 = busy ? n138 : n251;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n263 = busy ? 32'b00000000000000000000000000000001 : n252;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n265 = n191 ? 2'b00 : n254;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n267 = n191 ? 1'b0 : n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n269 = n191 ? 1'b0 : n256;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n271 = n191 ? 1'b0 : n257;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n272 = n191 ? n134 : n258;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n273 = n191 ? n150 : n259;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n274 = n191 ? n137 : n260;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n276 = n191 ? 32'b00000000000000000000000000001000 : n261;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n278 = n191 ? 32'b00000000000000000000000000000000 : n263;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n280 = n188 ? 2'b00 : n265;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n282 = n188 ? 1'b0 : n267;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n284 = n188 ? 1'b0 : n269;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n286 = n188 ? 1'b0 : n271;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n288 = n188 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n290 = n188 ? 8'b00000000 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n292 = n188 ? 8'b00000000 : n272;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n294 = n188 ? 16'b0000000000000010 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n296 = n188 ? 16'b0000000000000000 : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n298 = n188 ? 3'b111 : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n300 = n188 ? 32'b00000000000000000000000000000000 : n276;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n302 = n188 ? 32'b00000000000000000000000000000000 : n278;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n304 = n188 ? 32'b00000000000000000000000000000000 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:73:7 */
  assign n306 = n181 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:51 */
  assign n308 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:34 */
  assign n309 = busy | n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:103 */
  assign n310 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n313 = n309 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n314 = n309 ? tx : n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n316 = n309 ? 32'b00000000000000000000000000000001 : n92;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:7 */
  assign n318 = n181 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:56 */
  assign n320 = data == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:39 */
  assign n321 = busy | n320;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:76 */
  assign n323 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:59 */
  assign n324 = n321 | n323;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:144 */
  assign n325 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n328 = n324 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n329 = n324 ? divider : n325;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n331 = n324 ? 32'b00000000000000000000000000000001 : n92;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:7 */
  assign n333 = n181 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  assign n334 = {n333, n318, n306};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n336 = n328;
      3'b010: n336 = n313;
      3'b001: n336 = n280;
      default: n336 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n337 = n82;
      3'b010: n337 = n82;
      3'b001: n337 = n282;
      default: n337 = n82;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n338 = n131;
      3'b010: n338 = n131;
      3'b001: n338 = n284;
      default: n338 = n131;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n339 = n132;
      3'b010: n339 = n132;
      3'b001: n339 = n286;
      default: n339 = n132;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n340 = tx;
      3'b010: n340 = n314;
      3'b001: n340 = n288;
      default: n340 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n341 = n133;
      3'b010: n341 = n133;
      3'b001: n341 = n290;
      default: n341 = n133;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n342 = n134;
      3'b010: n342 = n134;
      3'b001: n342 = n292;
      default: n342 = n134;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n343 = n329;
      3'b010: n343 = divider;
      3'b001: n343 = n294;
      default: n343 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n344 = n150;
      3'b010: n344 = n150;
      3'b001: n344 = n296;
      default: n344 = n150;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n345 = n137;
      3'b010: n345 = n137;
      3'b001: n345 = n298;
      default: n345 = n137;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n346 = n138;
      3'b010: n346 = n138;
      3'b001: n346 = n300;
      default: n346 = n138;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n347 = n331;
      3'b010: n347 = n316;
      3'b001: n347 = n302;
      default: n347 = n92;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n334)
      3'b100: n348 = n140;
      3'b010: n348 = n140;
      3'b001: n348 = n304;
      default: n348 = n140;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n350 = n186 ? 2'b10 : n336;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n351 = n186 ? n82 : n337;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n352 = n186 ? n131 : n338;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n353 = n186 ? n132 : n339;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n354 = n186 ? tx : n340;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n355 = n186 ? n133 : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n356 = n186 ? n134 : n342;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n357 = n186 ? divider : n343;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n358 = n186 ? n150 : n344;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n359 = n186 ? n137 : n345;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n360 = n186 ? n138 : n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n362 = n186 ? 32'b00000000000000000000000000000001 : n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n363 = n186 ? n140 : n348;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n365 = n184 ? 2'b11 : n350;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n367 = n184 ? n82 : n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n368 = n184 ? n131 : n352;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n369 = n184 ? n132 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n370 = n184 ? tx : n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n371 = n184 ? n133 : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n372 = n184 ? n134 : n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n373 = n184 ? divider : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n374 = n184 ? n150 : n358;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n375 = n184 ? n137 : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n376 = n184 ? n138 : n360;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n377 = n184 ? n92 : n362;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n378 = n184 ? n140 : n363;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n381 = n179 ? 1'b0 : n167;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n383 = n179 ? 1'b0 : n174;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n385 = n179 ? 1'b1 : n158;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n386 = n179 ? n367 : n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n387 = n179 ? n368 : n131;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n388 = n179 ? n369 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n390 = n179 ? n371 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n391 = n179 ? n372 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n393 = n179 ? n374 : n150;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n394 = n179 ? n375 : n137;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n395 = n179 ? n376 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n396 = n179 ? n377 : n92;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n397 = n179 ? n378 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:25 */
  assign n399 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:19 */
  assign n400 = n399 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:80 */
  assign n401 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:54 */
  assign n402 = {19'b0, n401};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:14 */
  assign n403 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:26 */
  assign n405 = n403 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:94:6 */
  assign n407 = n402 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:35 */
  assign n409 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:6 */
  assign n411 = n402 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:68 */
  assign n413 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:39 */
  assign n415 = n402 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:6 */
  assign n417 = n402 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:69 */
  assign n419 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:37 */
  assign n421 = n402 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:6 */
  assign n423 = n402 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:39 */
  assign n425 = n402 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  assign n426 = {n425, n423, n421, n417, n415, n411, n407};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n426)
      7'b1000000: n429 = err;
      7'b0100000: n429 = completed;
      7'b0010000: n429 = n419;
      7'b0001000: n429 = status;
      7'b0000100: n429 = n413;
      7'b0000010: n429 = n409;
      7'b0000001: n429 = 32'b01010110010100110101000000110001;
      default: n429 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n426)
      7'b1000000: n432 = 2'b00;
      7'b0100000: n432 = 2'b00;
      7'b0010000: n432 = 2'b00;
      7'b0001000: n432 = 2'b00;
      7'b0000100: n432 = 2'b00;
      7'b0000010: n432 = 2'b00;
      7'b0000001: n432 = 2'b00;
      default: n432 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n434 = n405 ? 32'b00000000000000000000000000000000 : n429;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n437 = n405 ? 2'b11 : n432;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:4 */
  assign n442 = n400 ? 1'b1 : n161;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n522 = n179 ? n365 : n523;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n523 <= 2'b00;
    else
      n523 <= n522;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n524 = n400 ? n434 : n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n525 <= 32'b00000000000000000000000000000000;
    else
      n525 <= n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n526 = n400 ? n437 : n527;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n527 <= 2'b00;
    else
      n527 <= n526;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n528 <= 1'b0;
    else
      n528 <= n143;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n529 <= 1'b0;
    else
      n529 <= n381;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n530 <= 1'b0;
    else
      n530 <= n383;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n531 <= 1'b0;
    else
      n531 <= n385;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n532 <= 1'b0;
    else
      n532 <= n442;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n533 <= 1'b0;
    else
      n533 <= n386;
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
  assign n536 = n165 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n537 <= 32'b00000000000000000000000000000000;
    else
      n537 <= n536;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n538 = n172 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n539 <= 32'b00000000000000000000000000000000;
    else
      n539 <= n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n540 = n172 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n541 <= 4'b0000;
    else
      n541 <= n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n542 = n179 ? n370 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n543 <= 8'b00000000;
    else
      n543 <= n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n544 <= 8'b00000000;
    else
      n544 <= n390;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n545 <= 8'b00000000;
    else
      n545 <= n391;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n546 = n179 ? n373 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n547 <= 16'b0000000000000010;
    else
      n547 <= n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n548 <= 16'b0000000000000000;
    else
      n548 <= n393;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n549 <= 3'b111;
    else
      n549 <= n394;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n550 <= 32'b00000000000000000000000000000000;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:26:11 */
  assign n553 = tx[bit_index * 1 +: 1]; //(Bmux)
endmodule

