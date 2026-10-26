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
  wire [31:0] n81;
  wire n83;
  wire n85;
  wire [31:0] n87;
  wire n89;
  wire [7:0] n90;
  wire [31:0] n92;
  wire [31:0] n93;
  wire n96;
  wire n98;
  wire n100;
  wire n103;
  wire [7:0] n105;
  wire [7:0] n106;
  wire [31:0] n108;
  wire [31:0] n110;
  wire [31:0] n111;
  wire [31:0] n113;
  wire n115;
  wire [31:0] n117;
  wire [31:0] n118;
  wire [31:0] n120;
  wire [2:0] n121;
  wire n123;
  wire [7:0] n124;
  wire [2:0] n125;
  wire [31:0] n127;
  wire [31:0] n128;
  wire n130;
  wire n131;
  wire n132;
  wire n134;
  wire [7:0] n135;
  wire [7:0] n136;
  wire [2:0] n137;
  wire [31:0] n138;
  wire n139;
  wire [31:0] n140;
  wire [15:0] n143;
  wire n145;
  wire n146;
  wire n147;
  wire n148;
  wire [7:0] n149;
  wire n150;
  wire [15:0] n152;
  wire [2:0] n153;
  wire [31:0] n154;
  wire n155;
  wire [31:0] n156;
  wire n159;
  wire n161;
  wire n162;
  wire n163;
  wire n164;
  wire n165;
  wire [15:0] n166;
  wire n167;
  wire n168;
  wire n169;
  wire n170;
  wire n172;
  wire n174;
  wire n175;
  wire n177;
  wire n178;
  wire n179;
  wire n180;
  wire n181;
  wire n183;
  wire n185;
  wire n186;
  wire n187;
  wire n188;
  wire n190;
  wire n193;
  wire n194;
  wire n195;
  wire [11:0] n196;
  wire [30:0] n197;
  wire [1:0] n198;
  wire n200;
  wire n202;
  wire n204;
  wire n206;
  wire n207;
  wire n209;
  wire n210;
  wire n211;
  wire n213;
  wire n214;
  wire n216;
  wire n217;
  wire n219;
  wire [1:0] n222;
  wire [31:0] n224;
  wire [31:0] n227;
  wire [1:0] n229;
  wire n231;
  wire n233;
  wire [7:0] n235;
  wire [15:0] n237;
  wire [2:0] n239;
  wire [31:0] n241;
  wire [31:0] n243;
  wire [1:0] n245;
  wire n247;
  wire n248;
  wire n250;
  wire [7:0] n251;
  wire [15:0] n252;
  wire [2:0] n253;
  wire [31:0] n254;
  wire [31:0] n255;
  wire [1:0] n257;
  wire n259;
  wire n260;
  wire n262;
  wire [7:0] n263;
  wire [15:0] n264;
  wire [2:0] n266;
  wire [31:0] n267;
  wire [31:0] n268;
  wire [1:0] n270;
  wire n271;
  wire n272;
  wire n273;
  wire [7:0] n274;
  wire [15:0] n275;
  wire [2:0] n276;
  wire [31:0] n277;
  wire [31:0] n279;
  wire [1:0] n281;
  wire n283;
  wire n285;
  wire n287;
  wire [7:0] n288;
  wire [15:0] n289;
  wire [2:0] n290;
  wire [31:0] n292;
  wire [31:0] n294;
  wire [1:0] n296;
  wire n298;
  wire n300;
  wire n302;
  wire [7:0] n304;
  wire [7:0] n306;
  wire [7:0] n308;
  wire [15:0] n310;
  wire [15:0] n312;
  wire [2:0] n314;
  wire [31:0] n316;
  wire [31:0] n318;
  wire [31:0] n320;
  wire n322;
  wire n324;
  wire n325;
  wire [7:0] n326;
  wire [1:0] n329;
  wire [7:0] n330;
  wire [31:0] n332;
  wire n334;
  wire n336;
  wire n337;
  wire n339;
  wire n340;
  wire [15:0] n341;
  wire [1:0] n344;
  wire [15:0] n345;
  wire [31:0] n347;
  wire n349;
  wire [2:0] n350;
  reg [1:0] n352;
  reg n353;
  reg n354;
  reg n355;
  reg [7:0] n356;
  reg [7:0] n357;
  reg [7:0] n358;
  reg [15:0] n359;
  reg [15:0] n360;
  reg [2:0] n361;
  reg [31:0] n362;
  reg [31:0] n363;
  reg [31:0] n364;
  wire [1:0] n366;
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
  wire [31:0] n378;
  wire [31:0] n379;
  wire [1:0] n381;
  wire n383;
  wire n384;
  wire n385;
  wire [7:0] n386;
  wire [7:0] n387;
  wire [7:0] n388;
  wire [15:0] n389;
  wire [15:0] n390;
  wire [2:0] n391;
  wire [31:0] n392;
  wire [31:0] n393;
  wire [31:0] n394;
  wire n397;
  wire n399;
  wire n401;
  wire n402;
  wire n403;
  wire n404;
  wire [7:0] n406;
  wire [7:0] n407;
  wire [15:0] n409;
  wire [2:0] n410;
  wire [31:0] n411;
  wire [31:0] n412;
  wire [31:0] n413;
  wire n415;
  wire n416;
  wire [11:0] n417;
  wire [30:0] n418;
  wire [1:0] n419;
  wire n421;
  wire n423;
  wire [31:0] n425;
  wire n427;
  wire [31:0] n429;
  wire n431;
  wire n433;
  wire [31:0] n435;
  wire n437;
  wire n439;
  wire n441;
  wire [6:0] n442;
  reg [31:0] n445;
  reg [1:0] n448;
  wire [31:0] n450;
  wire [1:0] n453;
  wire n458;
  wire [1:0] n538;
  reg [1:0] n539;
  wire [31:0] n540;
  reg [31:0] n541;
  wire [1:0] n542;
  reg [1:0] n543;
  reg n544;
  reg n545;
  reg n546;
  reg n547;
  reg n548;
  reg n549;
  reg n550;
  reg n551;
  wire [31:0] n552;
  reg [31:0] n553;
  wire [31:0] n554;
  reg [31:0] n555;
  wire [3:0] n556;
  reg [3:0] n557;
  wire [7:0] n558;
  reg [7:0] n559;
  reg [7:0] n560;
  reg [7:0] n561;
  wire [15:0] n562;
  reg [15:0] n563;
  reg [15:0] n564;
  reg [2:0] n565;
  reg [31:0] n566;
  reg [31:0] n567;
  reg [31:0] n568;
  wire n569;
  assign awready = n17; //(module output)
  assign wready = n20; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n539; //(module output)
  assign arready = n21; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n541; //(module output)
  assign rresp = n543; //(module output)
  assign cs_n = n22; //(module output)
  assign sclk = clock_level; //(module output)
  assign mosi = n25; //(module output)
  assign sample_observed = n544; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:9 */
  assign have_a = n545; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:16 */
  assign have_w = n546; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:23 */
  assign bv = n547; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:26 */
  assign rv = n548; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:29 */
  assign selected = n549; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:38 */
  assign busy = n550; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:17:43 */
  assign clock_level = n551; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:9 */
  assign address = n553; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:17 */
  assign data = n555; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:18:59 */
  assign strobes = n557; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:9 */
  assign tx = n559; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:12 */
  assign rx = n560; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:19:15 */
  assign shift_in = n561; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:9 */
  assign divider = n563; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:17 */
  assign ticks = n564; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:20:52 */
  assign bit_index = n565; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:9 */
  assign terminal = n566; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:18 */
  assign err = n567; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:21:22 */
  assign completed = n568; // (signal)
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
  assign n25 = selected ? n569 : 1'b0;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:33 */
  assign n81 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:33 */
  assign n83 = n81 == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:20 */
  assign n85 = n83 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:132 */
  assign n87 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:8 */
  assign n89 = n85 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:8 */
  assign n90 = n85 ? n80 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:8 */
  assign n92 = n85 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:50:8 */
  assign n93 = n85 ? n87 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n96 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n98 = n161 ? 1'b0 : selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n100 = n78 ? 1'b0 : n89;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n103 = n78 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n105 = n78 ? rx : n90;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n106 = n78 ? shift_in : n80;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n108 = n78 ? 32'b00000000000000000000000000000100 : n92;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n110 = n169 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:46:7 */
  assign n111 = n78 ? completed : n93;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n113 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:19 */
  assign n115 = n113 == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:56:100 */
  assign n117 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n118 = {29'b0, bit_index};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:32 */
  assign n120 = n118 - 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:58:23 */
  assign n121 = n120[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n123 = n115 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n124 = n115 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n125 = n115 ? bit_index : n121;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n127 = n115 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:55:7 */
  assign n128 = n115 ? n117 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n130 = n76 ? n96 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n131 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n132 = n76 ? n100 : n123;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n134 = n76 ? n103 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n135 = n76 ? n105 : n124;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n136 = n165 ? n106 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n137 = n76 ? bit_index : n125;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n138 = n76 ? n108 : n127;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n139 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:44:6 */
  assign n140 = n76 ? n111 : n128;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:60:22 */
  assign n143 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n145 = n75 ? n130 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n146 = n131 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n147 = n162 ? n132 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n148 = n163 ? n134 : clock_level;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n149 = n164 ? n135 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n150 = n76 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n152 = n75 ? 16'b0000000000000000 : n143;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n153 = n167 ? n137 : bit_index;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n154 = n168 ? n138 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:42:5 */
  assign n155 = n139 & n75;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n156 = n170 ? n140 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n159 = n72 ? n145 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n161 = n146 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n162 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n163 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n164 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n165 = n150 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n166 = n72 ? n152 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n167 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n168 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n169 = n155 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:41:4 */
  assign n170 = n75 & n72;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:14 */
  assign n172 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:62:4 */
  assign n174 = n172 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:14 */
  assign n175 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:63:4 */
  assign n177 = n175 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:29 */
  assign n178 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:19 */
  assign n179 = n178 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:40 */
  assign n180 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:34 */
  assign n181 = n180 & n179;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:64:4 */
  assign n183 = n181 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:28 */
  assign n185 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:18 */
  assign n186 = n185 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:39 */
  assign n187 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:33 */
  assign n188 = n187 & n186;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:65:4 */
  assign n190 = n188 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:18 */
  assign n193 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:39 */
  assign n194 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:33 */
  assign n195 = n194 & n193;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:40 */
  assign n196 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:68:13 */
  assign n197 = {19'b0, n196};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:15 */
  assign n198 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:27 */
  assign n200 = n198 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:18 */
  assign n202 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:15 */
  assign n204 = data == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:18 */
  assign n206 = data == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:31 */
  assign n207 = busy & n206;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:18 */
  assign n209 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:43 */
  assign n210 = ~selected;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:31 */
  assign n211 = n210 & n209;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:18 */
  assign n213 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:31 */
  assign n214 = selected & n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:18 */
  assign n216 = data == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:31 */
  assign n217 = selected & n216;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:18 */
  assign n219 = data == 32'b00000000000000000000000000000110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n222 = n219 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n224 = n219 ? 32'b00000000000000000000000000000000 : n154;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:82:8 */
  assign n227 = n219 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n229 = n217 ? 2'b00 : n222;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n231 = n217 ? 1'b1 : n147;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n233 = n217 ? 1'b0 : n148;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n235 = n217 ? 8'b00000000 : n136;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n237 = n217 ? 16'b0000000000000000 : n166;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n239 = n217 ? 3'b111 : n153;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n241 = n217 ? 32'b00000000000000000000000000000000 : n224;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:81:8 */
  assign n243 = n217 ? 32'b00000000000000000000000000000000 : n227;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n245 = n214 ? 2'b00 : n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n247 = n214 ? 1'b0 : n98;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n248 = n214 ? n147 : n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n250 = n214 ? 1'b0 : n233;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n251 = n214 ? n136 : n235;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n252 = n214 ? n166 : n237;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n253 = n214 ? n153 : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n254 = n214 ? n154 : n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:80:8 */
  assign n255 = n214 ? n110 : n243;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n257 = n211 ? 2'b00 : n245;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n259 = n211 ? 1'b1 : n247;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n260 = n211 ? n147 : n248;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n262 = n211 ? 1'b0 : n250;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n263 = n211 ? n136 : n251;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n264 = n211 ? n166 : n252;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n266 = n211 ? 3'b111 : n253;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n267 = n211 ? n154 : n254;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:79:8 */
  assign n268 = n211 ? n110 : n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n270 = busy ? 2'b10 : n257;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n271 = busy ? n98 : n259;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n272 = busy ? n147 : n260;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n273 = busy ? n148 : n262;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n274 = busy ? n136 : n263;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n275 = busy ? n166 : n264;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n276 = busy ? n153 : n266;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n277 = busy ? n154 : n267;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:78:8 */
  assign n279 = busy ? 32'b00000000000000000000000000000001 : n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n281 = n207 ? 2'b00 : n270;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n283 = n207 ? 1'b0 : n271;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n285 = n207 ? 1'b0 : n272;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n287 = n207 ? 1'b0 : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n288 = n207 ? n136 : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n289 = n207 ? n166 : n275;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n290 = n207 ? n153 : n276;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n292 = n207 ? 32'b00000000000000000000000000001000 : n277;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:77:8 */
  assign n294 = n207 ? 32'b00000000000000000000000000000000 : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n296 = n204 ? 2'b00 : n281;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n298 = n204 ? 1'b0 : n283;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n300 = n204 ? 1'b0 : n285;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n302 = n204 ? 1'b0 : n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n304 = n204 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n306 = n204 ? 8'b00000000 : n149;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n308 = n204 ? 8'b00000000 : n288;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n310 = n204 ? 16'b0000000000000010 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n312 = n204 ? 16'b0000000000000000 : n289;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n314 = n204 ? 3'b111 : n290;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n316 = n204 ? 32'b00000000000000000000000000000000 : n292;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n318 = n204 ? 32'b00000000000000000000000000000000 : n294;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:74:8 */
  assign n320 = n204 ? 32'b00000000000000000000000000000000 : n156;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:73:7 */
  assign n322 = n197 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:51 */
  assign n324 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:34 */
  assign n325 = busy | n324;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:103 */
  assign n326 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n329 = n325 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n330 = n325 ? tx : n326;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:22 */
  assign n332 = n325 ? 32'b00000000000000000000000000000001 : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:84:7 */
  assign n334 = n197 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:56 */
  assign n336 = data == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:39 */
  assign n337 = busy | n336;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:76 */
  assign n339 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:59 */
  assign n340 = n337 | n339;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:144 */
  assign n341 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n344 = n340 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n345 = n340 ? divider : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:27 */
  assign n347 = n340 ? 32'b00000000000000000000000000000001 : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:85:7 */
  assign n349 = n197 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  assign n350 = {n349, n334, n322};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n352 = n344;
      3'b010: n352 = n329;
      3'b001: n352 = n296;
      default: n352 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n353 = n98;
      3'b010: n353 = n98;
      3'b001: n353 = n298;
      default: n353 = n98;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n354 = n147;
      3'b010: n354 = n147;
      3'b001: n354 = n300;
      default: n354 = n147;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n355 = n148;
      3'b010: n355 = n148;
      3'b001: n355 = n302;
      default: n355 = n148;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n356 = tx;
      3'b010: n356 = n330;
      3'b001: n356 = n304;
      default: n356 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n357 = n149;
      3'b010: n357 = n149;
      3'b001: n357 = n306;
      default: n357 = n149;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n358 = n136;
      3'b010: n358 = n136;
      3'b001: n358 = n308;
      default: n358 = n136;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n359 = n345;
      3'b010: n359 = divider;
      3'b001: n359 = n310;
      default: n359 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n360 = n166;
      3'b010: n360 = n166;
      3'b001: n360 = n312;
      default: n360 = n166;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n361 = n153;
      3'b010: n361 = n153;
      3'b001: n361 = n314;
      default: n361 = n153;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n362 = n154;
      3'b010: n362 = n154;
      3'b001: n362 = n316;
      default: n362 = n154;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n363 = n347;
      3'b010: n363 = n332;
      3'b001: n363 = n318;
      default: n363 = n110;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:72:6 */
  always @*
    case (n350)
      3'b100: n364 = n156;
      3'b010: n364 = n156;
      3'b001: n364 = n320;
      default: n364 = n156;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n366 = n202 ? 2'b10 : n352;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n367 = n202 ? n98 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n368 = n202 ? n147 : n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n369 = n202 ? n148 : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n370 = n202 ? tx : n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n371 = n202 ? n149 : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n372 = n202 ? n136 : n358;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n373 = n202 ? divider : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n374 = n202 ? n166 : n360;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n375 = n202 ? n153 : n361;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n376 = n202 ? n154 : n362;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n378 = n202 ? 32'b00000000000000000000000000000001 : n363;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:70:5 */
  assign n379 = n202 ? n156 : n364;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n381 = n200 ? 2'b11 : n366;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n383 = n200 ? n98 : n367;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n384 = n200 ? n147 : n368;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n385 = n200 ? n148 : n369;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n386 = n200 ? tx : n370;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n387 = n200 ? n149 : n371;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n388 = n200 ? n136 : n372;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n389 = n200 ? divider : n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n390 = n200 ? n166 : n374;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n391 = n200 ? n153 : n375;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n392 = n200 ? n154 : n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n393 = n200 ? n110 : n378;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:69:5 */
  assign n394 = n200 ? n156 : n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n397 = n195 ? 1'b0 : n183;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n399 = n195 ? 1'b0 : n190;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n401 = n195 ? 1'b1 : n174;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n402 = n195 ? n383 : n98;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n403 = n195 ? n384 : n147;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n404 = n195 ? n385 : n148;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n406 = n195 ? n387 : n149;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n407 = n195 ? n388 : n136;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n409 = n195 ? n390 : n166;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n410 = n195 ? n391 : n153;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n411 = n195 ? n392 : n154;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n412 = n195 ? n393 : n110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:66:4 */
  assign n413 = n195 ? n394 : n156;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:25 */
  assign n415 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:19 */
  assign n416 = n415 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:80 */
  assign n417 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:91:54 */
  assign n418 = {19'b0, n417};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:14 */
  assign n419 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:26 */
  assign n421 = n419 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:94:6 */
  assign n423 = n418 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:35 */
  assign n425 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:6 */
  assign n427 = n418 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:68 */
  assign n429 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:95:39 */
  assign n431 = n418 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:6 */
  assign n433 = n418 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:69 */
  assign n435 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:96:37 */
  assign n437 = n418 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:6 */
  assign n439 = n418 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:97:39 */
  assign n441 = n418 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  assign n442 = {n441, n439, n437, n433, n431, n427, n423};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n442)
      7'b1000000: n445 = err;
      7'b0100000: n445 = completed;
      7'b0010000: n445 = n435;
      7'b0001000: n445 = status;
      7'b0000100: n445 = n429;
      7'b0000010: n445 = n425;
      7'b0000001: n445 = 32'b01010110010100110101000000110001;
      default: n445 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:93:10 */
  always @*
    case (n442)
      7'b1000000: n448 = 2'b00;
      7'b0100000: n448 = 2'b00;
      7'b0010000: n448 = 2'b00;
      7'b0001000: n448 = 2'b00;
      7'b0000100: n448 = 2'b00;
      7'b0000010: n448 = 2'b00;
      7'b0000001: n448 = 2'b00;
      default: n448 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n450 = n421 ? 32'b00000000000000000000000000000000 : n445;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:92:5 */
  assign n453 = n421 ? 2'b11 : n448;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:90:4 */
  assign n458 = n416 ? 1'b1 : n177;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n538 = n195 ? n381 : n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n539 <= 2'b00;
    else
      n539 <= n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n540 = n416 ? n450 : n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n541 <= 32'b00000000000000000000000000000000;
    else
      n541 <= n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n542 = n416 ? n453 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n543 <= 2'b00;
    else
      n543 <= n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n544 <= 1'b0;
    else
      n544 <= n159;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n545 <= 1'b0;
    else
      n545 <= n397;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n546 <= 1'b0;
    else
      n546 <= n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n547 <= 1'b0;
    else
      n547 <= n401;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n548 <= 1'b0;
    else
      n548 <= n458;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n549 <= 1'b0;
    else
      n549 <= n402;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n550 <= 1'b0;
    else
      n550 <= n403;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n551 <= 1'b0;
    else
      n551 <= n404;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n552 = n181 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n553 <= 32'b00000000000000000000000000000000;
    else
      n553 <= n552;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n554 = n188 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n555 <= 32'b00000000000000000000000000000000;
    else
      n555 <= n554;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n556 = n188 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n557 <= 4'b0000;
    else
      n557 <= n556;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n558 = n195 ? n386 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n559 <= 8'b00000000;
    else
      n559 <= n558;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n560 <= 8'b00000000;
    else
      n560 <= n406;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n561 <= 8'b00000000;
    else
      n561 <= n407;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  assign n562 = n195 ? n389 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n563 <= 16'b0000000000000010;
    else
      n563 <= n562;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n564 <= 16'b0000000000000000;
    else
      n564 <= n409;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n565 <= 3'b111;
    else
      n565 <= n410;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n566 <= 32'b00000000000000000000000000000000;
    else
      n566 <= n411;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n567 <= 32'b00000000000000000000000000000000;
    else
      n567 <= n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:37:3 */
  always @(posedge clk or posedge n41)
    if (n41)
      n568 <= 32'b00000000000000000000000000000000;
    else
      n568 <= n413;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/spi/lab_spi.vhd:26:11 */
  assign n569 = tx[bit_index * 1 +: 1]; //(Bmux)
endmodule

