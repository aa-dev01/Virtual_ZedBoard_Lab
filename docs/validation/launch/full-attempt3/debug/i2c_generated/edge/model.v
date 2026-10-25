module lab_i2c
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
   input  scl_i,
   input  sda_i,
   input  scl_known,
   input  sda_known,
   output scl_o,
   output scl_oe,
   output sda_o,
   output sda_oe,
   output device_reset_n,
   output sample_observed,
   output high_observed,
   output [3:0] operation_observed,
   output [31:0] status_observed,
   output [31:0] count_observed,
   output [31:0] error_observed);
  wire [3:0] state;
  wire have_a;
  wire have_w;
  wire bv;
  wire rv;
  wire active;
  wire busy;
  wire scl_enable;
  wire sda_enable;
  wire [31:0] address;
  wire [31:0] data;
  wire [3:0] strobes;
  wire [7:0] tx;
  wire [7:0] rx;
  wire [7:0] shift_in;
  wire [15:0] divider;
  wire [15:0] ticks;
  wire [15:0] timeout;
  wire [15:0] age;
  wire [3:0] step;
  wire [2:0] operation;
  wire [31:0] terminal;
  wire [31:0] err;
  wire [31:0] completed;
  wire [31:0] status;
  wire nack;
  wire n19;
  wire n20;
  wire n21;
  wire n22;
  wire n23;
  wire n24;
  wire n25;
  localparam n26 = 1'b0;
  wire n28;
  wire n32;
  wire n33;
  wire n34;
  wire [3:0] n37;
  wire [31:0] n39;
  wire [31:0] n40;
  wire [27:0] n42;
  wire [31:0] n44;
  wire [31:0] n45;
  wire n52;
  wire n54;
  wire n55;
  wire n56;
  wire [11:0] n57;
  wire n59;
  wire n60;
  wire n62;
  wire n63;
  wire n65;
  wire n66;
  wire n67;
  wire n68;
  wire n69;
  wire [11:0] n70;
  wire n72;
  wire n73;
  wire n75;
  wire n76;
  wire n78;
  wire n79;
  wire n80;
  wire n81;
  wire n82;
  wire n83;
  wire n84;
  wire n86;
  wire n88;
  wire n89;
  wire [15:0] n91;
  wire n92;
  wire [15:0] n94;
  wire n96;
  wire n97;
  wire [15:0] n99;
  wire n100;
  wire [15:0] n102;
  wire [3:0] n104;
  wire n106;
  wire [15:0] n108;
  wire n109;
  wire n110;
  wire n112;
  wire [15:0] n114;
  wire n116;
  wire n117;
  wire [3:0] n119;
  wire [15:0] n121;
  wire n123;
  wire n124;
  wire n125;
  wire n126;
  wire [15:0] n128;
  wire n129;
  wire [15:0] n131;
  wire [3:0] n133;
  wire n135;
  wire [15:0] n137;
  wire [3:0] n139;
  wire n140;
  wire [15:0] n142;
  wire n144;
  wire [15:0] n146;
  wire n147;
  wire [15:0] n149;
  wire [3:0] n151;
  wire n153;
  wire [15:0] n155;
  wire n157;
  wire n158;
  wire [3:0] n160;
  wire n162;
  wire n164;
  wire [31:0] n166;
  wire n168;
  wire n169;
  wire [15:0] n171;
  wire n172;
  wire [15:0] n174;
  wire [3:0] n176;
  wire n178;
  wire [15:0] n180;
  wire n181;
  wire n182;
  wire n184;
  wire [15:0] n186;
  wire n188;
  wire [3:0] n190;
  wire [15:0] n192;
  wire n194;
  wire n195;
  wire [15:0] n197;
  wire n198;
  wire [15:0] n200;
  wire [3:0] n202;
  wire n204;
  wire [15:0] n206;
  wire [3:0] n208;
  wire n209;
  wire [15:0] n211;
  wire n213;
  wire n214;
  wire [15:0] n216;
  wire n217;
  wire [15:0] n219;
  wire [3:0] n221;
  wire n223;
  wire n225;
  wire [15:0] n227;
  wire [31:0] n229;
  wire n230;
  wire n231;
  wire n232;
  wire [15:0] n234;
  wire n235;
  wire n237;
  wire n238;
  wire [31:0] n239;
  wire n241;
  wire [31:0] n242;
  wire n244;
  wire n245;
  wire [31:0] n246;
  wire [31:0] n248;
  wire [2:0] n249;
  wire n252;
  wire [31:0] n253;
  wire n255;
  wire [31:0] n256;
  wire n258;
  wire n259;
  wire n262;
  wire n263;
  wire [15:0] n265;
  wire n266;
  wire [15:0] n268;
  wire [3:0] n270;
  wire n272;
  wire [15:0] n274;
  wire n275;
  wire n276;
  wire n277;
  wire [15:0] n279;
  wire n281;
  wire n283;
  wire [3:0] n285;
  wire [15:0] n287;
  wire n289;
  wire n290;
  wire n292;
  wire [15:0] n294;
  wire n295;
  wire [31:0] n296;
  wire n298;
  wire [31:0] n299;
  wire n301;
  wire n302;
  wire n303;
  wire [31:0] n304;
  wire n306;
  wire [31:0] n307;
  wire n309;
  wire [31:0] n310;
  wire [31:0] n312;
  wire [2:0] n313;
  wire n316;
  wire n318;
  wire [31:0] n319;
  wire n321;
  wire n323;
  wire n324;
  wire [31:0] n325;
  wire n327;
  wire n329;
  wire n330;
  wire n331;
  wire n332;
  wire [3:0] n336;
  wire n339;
  wire n341;
  wire n344;
  wire n347;
  wire [31:0] n349;
  wire [31:0] n351;
  wire [15:0] n353;
  wire [3:0] n354;
  wire n355;
  wire n356;
  wire n357;
  wire n358;
  wire [15:0] n360;
  wire n361;
  wire n362;
  wire n363;
  wire [3:0] n366;
  wire n367;
  wire n368;
  wire n369;
  wire n370;
  wire [15:0] n372;
  wire [31:0] n373;
  wire [31:0] n374;
  wire n375;
  wire n378;
  wire n379;
  wire [31:0] n380;
  wire n382;
  wire [31:0] n383;
  wire n385;
  wire n386;
  wire [6:0] n387;
  wire [7:0] n388;
  wire [7:0] n389;
  wire [31:0] n390;
  wire n392;
  wire [31:0] n393;
  wire n395;
  wire n396;
  wire [31:0] n398;
  wire [31:0] n399;
  wire n401;
  wire [7:0] n402;
  wire n404;
  wire n406;
  wire n408;
  wire [7:0] n409;
  wire [31:0] n412;
  wire [31:0] n414;
  wire [31:0] n415;
  wire [31:0] n416;
  wire [31:0] n418;
  wire [3:0] n419;
  wire [3:0] n422;
  wire n423;
  wire n425;
  wire n426;
  wire n427;
  wire [7:0] n428;
  wire [15:0] n430;
  wire [3:0] n431;
  wire [31:0] n432;
  wire n433;
  wire [31:0] n434;
  wire n437;
  wire [3:0] n438;
  wire n439;
  wire n440;
  wire n441;
  wire n442;
  wire n443;
  wire n444;
  wire [15:0] n445;
  wire [3:0] n446;
  wire n447;
  wire n448;
  wire n449;
  wire n451;
  wire [13:0] n452;
  reg n455;
  reg [3:0] n457;
  reg n459;
  reg n461;
  reg n463;
  reg n465;
  reg [7:0] n467;
  reg [7:0] n469;
  reg [15:0] n471;
  reg [3:0] n473;
  reg [31:0] n475;
  reg [31:0] n477;
  reg [31:0] n479;
  reg n481;
  wire n485;
  wire [3:0] n487;
  wire n489;
  wire n491;
  wire n493;
  wire n495;
  wire [7:0] n496;
  wire [7:0] n497;
  wire [15:0] n498;
  wire [15:0] n499;
  wire [3:0] n500;
  wire [31:0] n502;
  wire [31:0] n504;
  wire [31:0] n505;
  wire n506;
  wire n509;
  wire [3:0] n511;
  wire n513;
  wire n515;
  wire n517;
  wire n519;
  wire [7:0] n520;
  wire [7:0] n521;
  wire [15:0] n522;
  wire [15:0] n523;
  wire [3:0] n524;
  wire [31:0] n526;
  wire [31:0] n528;
  wire [31:0] n529;
  wire n530;
  wire n533;
  wire [3:0] n535;
  wire n536;
  wire n537;
  wire n538;
  wire n539;
  wire [7:0] n540;
  wire [7:0] n541;
  wire [15:0] n542;
  wire [15:0] n543;
  wire [3:0] n544;
  wire [31:0] n545;
  wire [31:0] n546;
  wire [31:0] n547;
  wire n548;
  wire n550;
  wire n552;
  wire n553;
  wire n555;
  wire n556;
  wire n557;
  wire n558;
  wire n559;
  wire n561;
  wire n563;
  wire n564;
  wire n565;
  wire n566;
  wire n568;
  wire n571;
  wire n572;
  wire n573;
  wire [11:0] n574;
  wire [30:0] n575;
  wire [1:0] n576;
  wire n578;
  wire n580;
  wire n582;
  wire n584;
  wire n586;
  wire [3:0] n589;
  wire n592;
  wire n594;
  wire n596;
  wire n597;
  wire n599;
  wire n600;
  wire [3:0] n601;
  wire [2:0] n603;
  wire n605;
  wire [3:0] n608;
  wire [7:0] n610;
  wire [3:0] n612;
  wire n614;
  wire [1:0] n617;
  wire [3:0] n618;
  wire n620;
  wire n622;
  wire [7:0] n623;
  wire [15:0] n625;
  wire [15:0] n627;
  wire [3:0] n628;
  wire [2:0] n629;
  wire [31:0] n631;
  wire [31:0] n634;
  wire n635;
  wire [1:0] n637;
  wire [3:0] n638;
  wire n640;
  wire n641;
  wire n642;
  wire [7:0] n643;
  wire [15:0] n645;
  wire [15:0] n647;
  wire [3:0] n648;
  wire [2:0] n650;
  wire [31:0] n652;
  wire [31:0] n654;
  wire n655;
  wire [1:0] n657;
  wire [3:0] n658;
  wire n659;
  wire n660;
  wire n661;
  wire [7:0] n662;
  wire [15:0] n663;
  wire [15:0] n664;
  wire [3:0] n665;
  wire [2:0] n666;
  wire [31:0] n668;
  wire [31:0] n670;
  wire n671;
  wire [1:0] n673;
  wire [3:0] n674;
  wire n675;
  wire n676;
  wire n677;
  wire [7:0] n678;
  wire [15:0] n679;
  wire [15:0] n680;
  wire [3:0] n681;
  wire [2:0] n682;
  wire [31:0] n683;
  wire [31:0] n685;
  wire n686;
  wire [1:0] n688;
  wire n691;
  wire [3:0] n693;
  wire n695;
  wire n697;
  wire n699;
  wire n701;
  wire [7:0] n702;
  wire [15:0] n703;
  wire [15:0] n704;
  wire [3:0] n705;
  wire [2:0] n706;
  wire [31:0] n708;
  wire [31:0] n710;
  wire n711;
  wire [1:0] n713;
  wire n715;
  wire [3:0] n717;
  wire n719;
  wire n721;
  wire n723;
  wire n725;
  wire [7:0] n727;
  wire [7:0] n729;
  wire [7:0] n731;
  wire [15:0] n733;
  wire [15:0] n735;
  wire [15:0] n737;
  wire [15:0] n739;
  wire [3:0] n741;
  wire [2:0] n743;
  wire [31:0] n745;
  wire [31:0] n747;
  wire [31:0] n749;
  wire n751;
  wire n753;
  wire n755;
  wire n756;
  wire [7:0] n757;
  wire [1:0] n760;
  wire [7:0] n761;
  wire [31:0] n763;
  wire n765;
  wire n767;
  wire n768;
  wire n770;
  wire n771;
  wire [15:0] n772;
  wire [1:0] n775;
  wire [15:0] n776;
  wire [31:0] n778;
  wire n780;
  wire n782;
  wire n783;
  wire n785;
  wire n786;
  wire [15:0] n787;
  wire [1:0] n790;
  wire [15:0] n791;
  wire [31:0] n793;
  wire n795;
  wire [3:0] n796;
  reg [1:0] n798;
  reg n800;
  reg [3:0] n801;
  reg n802;
  reg n803;
  reg n804;
  reg n805;
  reg [7:0] n806;
  reg [7:0] n807;
  reg [7:0] n808;
  reg [15:0] n809;
  reg [15:0] n810;
  reg [15:0] n811;
  reg [15:0] n812;
  reg [3:0] n813;
  reg [2:0] n814;
  reg [31:0] n815;
  reg [31:0] n816;
  reg [31:0] n817;
  reg n818;
  wire [1:0] n820;
  wire n822;
  wire [3:0] n823;
  wire n824;
  wire n825;
  wire n826;
  wire n827;
  wire [7:0] n828;
  wire [7:0] n829;
  wire [7:0] n830;
  wire [15:0] n831;
  wire [15:0] n832;
  wire [15:0] n833;
  wire [15:0] n834;
  wire [3:0] n835;
  wire [2:0] n836;
  wire [31:0] n837;
  wire [31:0] n839;
  wire [31:0] n840;
  wire n841;
  wire [1:0] n843;
  wire n846;
  wire [3:0] n847;
  wire n848;
  wire n849;
  wire n850;
  wire n851;
  wire [7:0] n852;
  wire [7:0] n853;
  wire [7:0] n854;
  wire [15:0] n855;
  wire [15:0] n856;
  wire [15:0] n857;
  wire [15:0] n858;
  wire [3:0] n859;
  wire [2:0] n860;
  wire [31:0] n861;
  wire [31:0] n862;
  wire [31:0] n863;
  wire n864;
  wire n867;
  wire [3:0] n869;
  wire n871;
  wire n873;
  wire n875;
  wire n876;
  wire n877;
  wire n878;
  wire n879;
  wire [7:0] n881;
  wire [7:0] n882;
  wire [15:0] n884;
  wire [15:0] n886;
  wire [3:0] n887;
  wire [31:0] n889;
  wire [31:0] n890;
  wire [31:0] n891;
  wire n892;
  wire n894;
  wire n895;
  wire [11:0] n896;
  wire [30:0] n897;
  wire [1:0] n898;
  wire n900;
  wire n902;
  wire [31:0] n904;
  wire n906;
  wire [31:0] n908;
  wire n910;
  wire n912;
  wire [31:0] n914;
  wire n916;
  wire [31:0] n918;
  wire n920;
  wire n922;
  wire n924;
  wire [7:0] n925;
  reg [31:0] n928;
  reg [1:0] n931;
  wire [31:0] n933;
  wire [1:0] n936;
  wire n941;
  wire [1:0] n1042;
  reg [1:0] n1043;
  wire [31:0] n1044;
  reg [31:0] n1045;
  wire [1:0] n1046;
  reg [1:0] n1047;
  reg n1048;
  reg n1049;
  reg [3:0] n1050;
  reg n1051;
  reg n1052;
  reg n1053;
  reg n1054;
  reg n1055;
  reg n1056;
  reg n1057;
  reg n1058;
  wire [31:0] n1059;
  reg [31:0] n1060;
  wire [31:0] n1061;
  reg [31:0] n1062;
  wire [3:0] n1063;
  reg [3:0] n1064;
  wire [7:0] n1065;
  reg [7:0] n1066;
  reg [7:0] n1067;
  reg [7:0] n1068;
  wire [15:0] n1069;
  reg [15:0] n1070;
  reg [15:0] n1071;
  wire [15:0] n1072;
  reg [15:0] n1073;
  reg [15:0] n1074;
  reg [3:0] n1075;
  wire [2:0] n1076;
  reg [2:0] n1077;
  reg [31:0] n1078;
  reg [31:0] n1079;
  reg [31:0] n1080;
  reg n1081;
  wire n1082;
  wire n1083;
  assign awready = n21; //(module output)
  assign wready = n24; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n1043; //(module output)
  assign arready = n25; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n1045; //(module output)
  assign rresp = n1047; //(module output)
  assign scl_o = n26; //(module output)
  assign scl_oe = scl_enable; //(module output)
  assign sda_o = n28; //(module output)
  assign sda_oe = sda_enable; //(module output)
  assign device_reset_n = n1048; //(module output)
  assign sample_observed = n1049; //(module output)
  assign high_observed = n34; //(module output)
  assign operation_observed = n37; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:21:9 */
  assign state = n1050; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:9 */
  assign have_a = n1051; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:16 */
  assign have_w = n1052; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:23 */
  assign bv = n1053; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:26 */
  assign rv = n1054; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:29 */
  assign active = n1055; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:36 */
  assign busy = n1056; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:41 */
  assign scl_enable = n1057; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:52 */
  assign sda_enable = n1058; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:9 */
  assign address = n1060; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:17 */
  assign data = n1062; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:59 */
  assign strobes = n1064; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:9 */
  assign tx = n1066; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:12 */
  assign rx = n1067; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:15 */
  assign shift_in = n1068; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:9 */
  assign divider = n1070; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:17 */
  assign ticks = n1071; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:23 */
  assign timeout = n1073; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:31 */
  assign age = n1074; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:9 */
  assign step = n1075; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:42 */
  assign operation = n1077; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:9 */
  assign terminal = n1078; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:18 */
  assign err = n1079; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:22 */
  assign completed = n1080; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:32 */
  assign status = n45; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:28:9 */
  assign nack = n1081; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:11 */
  assign n19 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:26 */
  assign n20 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:22 */
  assign n21 = n19 & n20;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:41 */
  assign n22 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:56 */
  assign n23 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:30:52 */
  assign n24 = n22 & n23;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:31:11 */
  assign n25 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:32:31 */
  assign n28 = 1'b0 ? sda_enable : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:33:31 */
  assign n32 = state == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:33:42 */
  assign n33 = busy & n32;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:33:21 */
  assign n34 = n33 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:34:39 */
  assign n37 = {1'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:35:42 */
  assign n39 = {31'b0000000000000000000000000000000, busy};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:35:19 */
  assign n40 = terminal | n39;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:35:72 */
  assign n42 = {27'b000000000000000000000000000, active};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:35:81 */
  assign n44 = {n42, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:35:50 */
  assign n45 = n40 | n44;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:40:13 */
  assign n52 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:26 */
  assign n54 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:47 */
  assign n55 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:41 */
  assign n56 = n55 & n54;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:63 */
  assign n57 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:76 */
  assign n59 = n57 == 12'b000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:52 */
  assign n60 = n59 & n56;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:134 */
  assign n62 = strobes == 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:123 */
  assign n63 = n62 & n60;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:150 */
  assign n65 = data == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:47:142 */
  assign n66 = n65 & n63;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:27 */
  assign n67 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:48 */
  assign n68 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:42 */
  assign n69 = n68 & n67;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:64 */
  assign n70 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:77 */
  assign n72 = n70 == 12'b000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:53 */
  assign n73 = n72 & n69;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:135 */
  assign n75 = strobes == 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:124 */
  assign n76 = n75 & n73;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:151 */
  assign n78 = data == 32'b00000000000000000000000000000110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:143 */
  assign n79 = n78 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:48:164 */
  assign n80 = busy & n79;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:20 */
  assign n81 = ~n66;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:16 */
  assign n82 = n81 & busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:38 */
  assign n83 = ~n80;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:34 */
  assign n84 = n83 & n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:17 */
  assign n86 = scl_known != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:35 */
  assign n88 = sda_known != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:23 */
  assign n89 = n86 | n88;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:14 */
  assign n91 = age + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:16 */
  assign n92 = $unsigned(n91) >= $unsigned(timeout);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:55:14 */
  assign n94 = age + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:57:7 */
  assign n96 = state == 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:16 */
  assign n97 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:60:17 */
  assign n99 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:60:19 */
  assign n100 = n99 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:60:106 */
  assign n102 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n104 = n109 ? 4'b0010 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n106 = n110 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:60:9 */
  assign n108 = n100 ? 16'b0000000000000000 : n102;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n109 = n100 & n97;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n110 = n100 & n97;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n112 = n97 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:59:8 */
  assign n114 = n97 ? n108 : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:58:7 */
  assign n116 = state == 4'b0001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:63:21 */
  assign n117 = sda_i & scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:63:8 */
  assign n119 = n117 ? 4'b0011 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:63:8 */
  assign n121 = n117 ? 16'b0000000000000000 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:62:7 */
  assign n123 = state == 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:16 */
  assign n124 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:29 */
  assign n125 = ~sda_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:21 */
  assign n126 = n124 | n125;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:66:19 */
  assign n128 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:66:21 */
  assign n129 = n128 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:67:25 */
  assign n131 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:66:8 */
  assign n133 = n129 ? 4'b0100 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:66:8 */
  assign n135 = n129 ? 1'b1 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:66:8 */
  assign n137 = n129 ? 16'b0000000000000000 : n131;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:8 */
  assign n139 = n126 ? 4'b0010 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:8 */
  assign n140 = n126 ? sda_enable : n135;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:65:8 */
  assign n142 = n126 ? 16'b0000000000000000 : n137;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:64:7 */
  assign n144 = state == 4'b0011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:69:16 */
  assign n146 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:69:18 */
  assign n147 = n146 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:71:25 */
  assign n149 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:69:8 */
  assign n151 = n147 ? 4'b0101 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:69:8 */
  assign n153 = n147 ? 1'b1 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:69:8 */
  assign n155 = n147 ? 16'b0000000000000000 : n149;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:68:7 */
  assign n157 = state == 4'b0100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:34 */
  assign n158 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:26 */
  assign n160 = n158 ? 4'b0000 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:26 */
  assign n162 = n158 ? 1'b1 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:26 */
  assign n164 = n158 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:26 */
  assign n166 = n158 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:72:7 */
  assign n168 = state == 4'b0101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:16 */
  assign n169 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:75:17 */
  assign n171 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:75:19 */
  assign n172 = n171 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:75:105 */
  assign n174 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n176 = n181 ? 4'b0111 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n178 = n182 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:75:9 */
  assign n180 = n172 ? 16'b0000000000000000 : n174;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n181 = n172 & n169;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n182 = n172 & n169;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n184 = n169 ? 1'b1 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:74:8 */
  assign n186 = n169 ? n180 : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:73:7 */
  assign n188 = state == 4'b0110;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:77:24 */
  assign n190 = scl_i ? 4'b1000 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:77:24 */
  assign n192 = scl_i ? 16'b0000000000000000 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:77:7 */
  assign n194 = state == 4'b0111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:79:16 */
  assign n195 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:80:19 */
  assign n197 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:80:21 */
  assign n198 = n197 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:81:25 */
  assign n200 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:80:8 */
  assign n202 = n198 ? 4'b1001 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:80:8 */
  assign n204 = n198 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:80:8 */
  assign n206 = n198 ? 16'b0000000000000000 : n200;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:79:8 */
  assign n208 = n195 ? 4'b0111 : n202;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:79:8 */
  assign n209 = n195 ? sda_enable : n204;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:79:8 */
  assign n211 = n195 ? 16'b0000000000000000 : n206;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:78:7 */
  assign n213 = state == 4'b1000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:21 */
  assign n214 = sda_i & scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:84:17 */
  assign n216 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:84:19 */
  assign n217 = n216 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:84:127 */
  assign n219 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n221 = n230 ? 4'b0000 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n223 = n231 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n225 = n232 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:84:9 */
  assign n227 = n217 ? 16'b0000000000000000 : n219;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n229 = n235 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n230 = n217 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n231 = n217 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n232 = n217 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n234 = n214 ? n227 : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:83:8 */
  assign n235 = n217 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:82:7 */
  assign n237 = state == 4'b1001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:16 */
  assign n238 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:16 */
  assign n239 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:16 */
  assign n241 = $signed(n239) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:32 */
  assign n242 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:32 */
  assign n244 = n242 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:19 */
  assign n245 = n244 & n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n246 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n248 = 32'b00000000000000000000000000000111 - n246;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n249 = n248[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:52 */
  assign n252 = ~n1082;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:19 */
  assign n253 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:19 */
  assign n255 = n253 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:35 */
  assign n256 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:35 */
  assign n258 = n256 == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:22 */
  assign n259 = n258 & n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:89:9 */
  assign n262 = n259 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:9 */
  assign n263 = n245 ? n252 : n262;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:90:17 */
  assign n265 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:90:19 */
  assign n266 = n265 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:90:104 */
  assign n268 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n270 = n275 ? 4'b1011 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n272 = n276 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:90:9 */
  assign n274 = n266 ? 16'b0000000000000000 : n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n275 = n266 & n238;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n276 = n266 & n238;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n277 = n238 ? n263 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:87:8 */
  assign n279 = n238 ? n274 : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:86:7 */
  assign n281 = state == 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:93:21 */
  assign n283 = scl_i | 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:93:8 */
  assign n285 = n283 ? 4'b1100 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:93:8 */
  assign n287 = n283 ? 16'b0000000000000000 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:92:7 */
  assign n289 = state == 4'b1011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:16 */
  assign n290 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:21 */
  assign n292 = 1'b1 & n290;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:19 */
  assign n294 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:21 */
  assign n295 = n294 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n296 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n298 = n296 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n299 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n301 = n299 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:19 */
  assign n302 = n301 & n298;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n303 = n363 ? sda_i : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n304 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n306 = $signed(n304) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n307 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n309 = n307 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n310 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n312 = 32'b00000000000000000000000000000111 - n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n313 = n312[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:45 */
  assign n316 = sda_i != n1083;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:10 */
  assign n318 = n309 ? n316 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n319 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n321 = n319 == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:46 */
  assign n323 = sda_i != 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:37 */
  assign n324 = n323 & n321;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n325 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n327 = n325 == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:78 */
  assign n329 = sda_i != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:69 */
  assign n330 = n329 & n327;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:53 */
  assign n331 = n324 | n330;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:9 */
  assign n332 = n306 ? n318 : n331;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n336 = n332 ? 4'b0000 : 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n339 = n355 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n341 = n356 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n344 = n332 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n347 = n358 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n349 = n361 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n351 = n362 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:111:25 */
  assign n353 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n354 = n295 ? n336 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n355 = n332 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n356 = n332 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n357 = n295 ? n344 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n358 = n332 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n360 = n295 ? 16'b0000000000000000 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n361 = n332 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n362 = n332 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n363 = n302 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n366 = n292 ? 4'b1011 : n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n367 = n292 ? active : n339;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n368 = n292 ? busy : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n369 = n292 ? scl_enable : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n370 = n292 ? sda_enable : n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n372 = n292 ? 16'b0000000000000000 : n360;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n373 = n292 ? terminal : n349;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n374 = n292 ? err : n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n375 = n292 ? nack : n303;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:94:7 */
  assign n378 = state == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:16 */
  assign n379 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:54 */
  assign n380 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:54 */
  assign n382 = $signed(n380) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:70 */
  assign n383 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:70 */
  assign n385 = n383 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:57 */
  assign n386 = n385 & n382;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:97 */
  assign n387 = shift_in[6:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:114:109 */
  assign n388 = {n387, sda_i};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n389 = n444 ? n388 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n390 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n392 = n390 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n393 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n395 = n393 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:25 */
  assign n396 = nack & n395;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:84 */
  assign n398 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n399 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n401 = n399 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:88 */
  assign n402 = n401 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n404 = n439 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n406 = n441 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n408 = n442 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n409 = n396 ? rx : n402;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n412 = n396 ? 32'b00000000000000000000000000000100 : 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n414 = n448 ? 32'b00000000000000000000000000000001 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n415 = n396 ? completed : n398;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n416 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n418 = n416 + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:20 */
  assign n419 = n418[3:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n422 = n392 ? 4'b0000 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n423 = n396 & n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n425 = n440 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n426 = n396 & n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n427 = n396 & n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n428 = n443 ? n409 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n430 = n392 ? ticks : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n431 = n392 ? step : n419;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n432 = n447 ? n412 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n433 = n396 & n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n434 = n449 ? n415 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n437 = n379 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n438 = n379 ? n422 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n439 = n423 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n440 = n392 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n441 = n426 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n442 = n427 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n443 = n392 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n444 = n386 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n445 = n379 ? n430 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n446 = n379 ? n431 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n447 = n392 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n448 = n433 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n449 = n392 & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:112:7 */
  assign n451 = state == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  assign n452 = {n451, n378, n289, n281, n237, n213, n194, n188, n168, n157, n144, n123, n116, n96};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n455 = n437;
      14'b01000000000000: n455 = 1'b0;
      14'b00100000000000: n455 = 1'b0;
      14'b00010000000000: n455 = 1'b0;
      14'b00001000000000: n455 = 1'b0;
      14'b00000100000000: n455 = 1'b0;
      14'b00000010000000: n455 = 1'b0;
      14'b00000001000000: n455 = 1'b0;
      14'b00000000100000: n455 = 1'b0;
      14'b00000000010000: n455 = 1'b0;
      14'b00000000001000: n455 = 1'b0;
      14'b00000000000100: n455 = 1'b0;
      14'b00000000000010: n455 = 1'b0;
      14'b00000000000001: n455 = 1'b0;
      default: n455 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n457 = n438;
      14'b01000000000000: n457 = n366;
      14'b00100000000000: n457 = n285;
      14'b00010000000000: n457 = n270;
      14'b00001000000000: n457 = n221;
      14'b00000100000000: n457 = n208;
      14'b00000010000000: n457 = n190;
      14'b00000001000000: n457 = n176;
      14'b00000000100000: n457 = n160;
      14'b00000000010000: n457 = n151;
      14'b00000000001000: n457 = n139;
      14'b00000000000100: n457 = n119;
      14'b00000000000010: n457 = n104;
      14'b00000000000001: n457 = state;
      default: n457 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n459 = n404;
      14'b01000000000000: n459 = n367;
      14'b00100000000000: n459 = active;
      14'b00010000000000: n459 = active;
      14'b00001000000000: n459 = n223;
      14'b00000100000000: n459 = active;
      14'b00000010000000: n459 = active;
      14'b00000001000000: n459 = active;
      14'b00000000100000: n459 = n162;
      14'b00000000010000: n459 = active;
      14'b00000000001000: n459 = active;
      14'b00000000000100: n459 = active;
      14'b00000000000010: n459 = active;
      14'b00000000000001: n459 = active;
      default: n459 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n461 = n425;
      14'b01000000000000: n461 = n368;
      14'b00100000000000: n461 = busy;
      14'b00010000000000: n461 = busy;
      14'b00001000000000: n461 = n225;
      14'b00000100000000: n461 = busy;
      14'b00000010000000: n461 = busy;
      14'b00000001000000: n461 = busy;
      14'b00000000100000: n461 = n164;
      14'b00000000010000: n461 = busy;
      14'b00000000001000: n461 = busy;
      14'b00000000000100: n461 = busy;
      14'b00000000000010: n461 = busy;
      14'b00000000000001: n461 = busy;
      default: n461 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n463 = n406;
      14'b01000000000000: n463 = n369;
      14'b00100000000000: n463 = scl_enable;
      14'b00010000000000: n463 = n272;
      14'b00001000000000: n463 = scl_enable;
      14'b00000100000000: n463 = scl_enable;
      14'b00000010000000: n463 = scl_enable;
      14'b00000001000000: n463 = n178;
      14'b00000000100000: n463 = scl_enable;
      14'b00000000010000: n463 = n153;
      14'b00000000001000: n463 = scl_enable;
      14'b00000000000100: n463 = scl_enable;
      14'b00000000000010: n463 = n106;
      14'b00000000000001: n463 = scl_enable;
      default: n463 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n465 = n408;
      14'b01000000000000: n465 = n370;
      14'b00100000000000: n465 = sda_enable;
      14'b00010000000000: n465 = n277;
      14'b00001000000000: n465 = sda_enable;
      14'b00000100000000: n465 = n209;
      14'b00000010000000: n465 = sda_enable;
      14'b00000001000000: n465 = n184;
      14'b00000000100000: n465 = sda_enable;
      14'b00000000010000: n465 = sda_enable;
      14'b00000000001000: n465 = n140;
      14'b00000000000100: n465 = sda_enable;
      14'b00000000000010: n465 = n112;
      14'b00000000000001: n465 = sda_enable;
      default: n465 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n467 = n428;
      14'b01000000000000: n467 = rx;
      14'b00100000000000: n467 = rx;
      14'b00010000000000: n467 = rx;
      14'b00001000000000: n467 = rx;
      14'b00000100000000: n467 = rx;
      14'b00000010000000: n467 = rx;
      14'b00000001000000: n467 = rx;
      14'b00000000100000: n467 = rx;
      14'b00000000010000: n467 = rx;
      14'b00000000001000: n467 = rx;
      14'b00000000000100: n467 = rx;
      14'b00000000000010: n467 = rx;
      14'b00000000000001: n467 = rx;
      default: n467 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n469 = n389;
      14'b01000000000000: n469 = shift_in;
      14'b00100000000000: n469 = shift_in;
      14'b00010000000000: n469 = shift_in;
      14'b00001000000000: n469 = shift_in;
      14'b00000100000000: n469 = shift_in;
      14'b00000010000000: n469 = shift_in;
      14'b00000001000000: n469 = shift_in;
      14'b00000000100000: n469 = shift_in;
      14'b00000000010000: n469 = shift_in;
      14'b00000000001000: n469 = shift_in;
      14'b00000000000100: n469 = shift_in;
      14'b00000000000010: n469 = shift_in;
      14'b00000000000001: n469 = shift_in;
      default: n469 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n471 = n445;
      14'b01000000000000: n471 = n372;
      14'b00100000000000: n471 = n287;
      14'b00010000000000: n471 = n279;
      14'b00001000000000: n471 = n234;
      14'b00000100000000: n471 = n211;
      14'b00000010000000: n471 = n192;
      14'b00000001000000: n471 = n186;
      14'b00000000100000: n471 = ticks;
      14'b00000000010000: n471 = n155;
      14'b00000000001000: n471 = n142;
      14'b00000000000100: n471 = n121;
      14'b00000000000010: n471 = n114;
      14'b00000000000001: n471 = ticks;
      default: n471 = 16'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n473 = n446;
      14'b01000000000000: n473 = step;
      14'b00100000000000: n473 = step;
      14'b00010000000000: n473 = step;
      14'b00001000000000: n473 = step;
      14'b00000100000000: n473 = step;
      14'b00000010000000: n473 = step;
      14'b00000001000000: n473 = step;
      14'b00000000100000: n473 = step;
      14'b00000000010000: n473 = step;
      14'b00000000001000: n473 = step;
      14'b00000000000100: n473 = step;
      14'b00000000000010: n473 = step;
      14'b00000000000001: n473 = step;
      default: n473 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n475 = n432;
      14'b01000000000000: n475 = n373;
      14'b00100000000000: n475 = terminal;
      14'b00010000000000: n475 = terminal;
      14'b00001000000000: n475 = n229;
      14'b00000100000000: n475 = terminal;
      14'b00000010000000: n475 = terminal;
      14'b00000001000000: n475 = terminal;
      14'b00000000100000: n475 = n166;
      14'b00000000010000: n475 = terminal;
      14'b00000000001000: n475 = terminal;
      14'b00000000000100: n475 = terminal;
      14'b00000000000010: n475 = terminal;
      14'b00000000000001: n475 = terminal;
      default: n475 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n477 = n414;
      14'b01000000000000: n477 = n374;
      14'b00100000000000: n477 = err;
      14'b00010000000000: n477 = err;
      14'b00001000000000: n477 = err;
      14'b00000100000000: n477 = err;
      14'b00000010000000: n477 = err;
      14'b00000001000000: n477 = err;
      14'b00000000100000: n477 = err;
      14'b00000000010000: n477 = err;
      14'b00000000001000: n477 = err;
      14'b00000000000100: n477 = err;
      14'b00000000000010: n477 = err;
      14'b00000000000001: n477 = err;
      default: n477 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n479 = n434;
      14'b01000000000000: n479 = completed;
      14'b00100000000000: n479 = completed;
      14'b00010000000000: n479 = completed;
      14'b00001000000000: n479 = completed;
      14'b00000100000000: n479 = completed;
      14'b00000010000000: n479 = completed;
      14'b00000001000000: n479 = completed;
      14'b00000000100000: n479 = completed;
      14'b00000000010000: n479 = completed;
      14'b00000000001000: n479 = completed;
      14'b00000000000100: n479 = completed;
      14'b00000000000010: n479 = completed;
      14'b00000000000001: n479 = completed;
      default: n479 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n452)
      14'b10000000000000: n481 = nack;
      14'b01000000000000: n481 = n375;
      14'b00100000000000: n481 = nack;
      14'b00010000000000: n481 = nack;
      14'b00001000000000: n481 = nack;
      14'b00000100000000: n481 = nack;
      14'b00000010000000: n481 = nack;
      14'b00000001000000: n481 = nack;
      14'b00000000100000: n481 = nack;
      14'b00000000010000: n481 = nack;
      14'b00000000001000: n481 = nack;
      14'b00000000000100: n481 = nack;
      14'b00000000000010: n481 = nack;
      14'b00000000000001: n481 = nack;
      default: n481 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n485 = n92 ? 1'b0 : n455;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n487 = n92 ? 4'b0000 : n457;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n489 = n92 ? 1'b0 : n459;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n491 = n92 ? 1'b0 : n461;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n493 = n92 ? 1'b0 : n463;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n495 = n92 ? 1'b0 : n465;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n496 = n92 ? rx : n467;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n497 = n92 ? shift_in : n469;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n498 = n92 ? ticks : n471;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n499 = n92 ? age : n94;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n500 = n92 ? step : n473;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n502 = n92 ? 32'b00000000000000000000000000000100 : n475;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n504 = n92 ? 32'b00000000000000000000000000000011 : n477;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n505 = n92 ? completed : n479;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n506 = n92 ? nack : n481;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n509 = n89 ? 1'b0 : n485;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n511 = n89 ? 4'b0000 : n487;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n513 = n89 ? 1'b0 : n489;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n515 = n89 ? 1'b0 : n491;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n517 = n89 ? 1'b0 : n493;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n519 = n89 ? 1'b0 : n495;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n520 = n89 ? rx : n496;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n521 = n89 ? shift_in : n497;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n522 = n89 ? ticks : n498;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n523 = n89 ? age : n499;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n524 = n89 ? step : n500;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n526 = n89 ? 32'b00000000000000000000000000000100 : n502;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n528 = n89 ? 32'b00000000000000000000000000000010 : n504;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n529 = n89 ? completed : n505;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n530 = n89 ? nack : n506;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n533 = n84 ? n509 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n535 = n84 ? n511 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n536 = n84 ? n513 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n537 = n84 ? n515 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n538 = n84 ? n517 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n539 = n84 ? n519 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n540 = n84 ? n520 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n541 = n84 ? n521 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n542 = n84 ? n522 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n543 = n84 ? n523 : age;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n544 = n84 ? n524 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n545 = n84 ? n526 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n546 = n84 ? n528 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n547 = n84 ? n529 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n548 = n84 ? n530 : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:14 */
  assign n550 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:4 */
  assign n552 = n550 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:14 */
  assign n553 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:4 */
  assign n555 = n553 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:29 */
  assign n556 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:19 */
  assign n557 = n556 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:40 */
  assign n558 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:34 */
  assign n559 = n558 & n557;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:4 */
  assign n561 = n559 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:28 */
  assign n563 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:18 */
  assign n564 = n563 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:39 */
  assign n565 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:33 */
  assign n566 = n565 & n564;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:4 */
  assign n568 = n566 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:18 */
  assign n571 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:39 */
  assign n572 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:33 */
  assign n573 = n572 & n571;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:84 */
  assign n574 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:57 */
  assign n575 = {19'b0, n574};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:15 */
  assign n576 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:27 */
  assign n578 = n576 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:18 */
  assign n580 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:14 */
  assign n582 = data == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:17 */
  assign n584 = data == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:17 */
  assign n586 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n589 = active ? 4'b0001 : 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n592 = active ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n594 = active ? n539 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:42 */
  assign n596 = $unsigned(data) >= $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:24 */
  assign n597 = n596 & active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:64 */
  assign n599 = $unsigned(data) <= $unsigned(32'b00000000000000000000000000000101);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:46 */
  assign n600 = n599 & n597;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:136 */
  assign n601 = data[3:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:112 */
  assign n603 = n601[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:15 */
  assign n605 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n608 = n605 ? 4'b0110 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n610 = n605 ? n541 : 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n612 = n605 ? n544 : 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n614 = n605 ? n548 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n617 = n600 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n618 = n600 ? n608 : n535;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n620 = n600 ? 1'b1 : n537;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n622 = n600 ? 1'b1 : n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n623 = n600 ? n610 : n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n625 = n600 ? 16'b0000000000000000 : n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n627 = n600 ? 16'b0000000000000000 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n628 = n600 ? n612 : n544;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n629 = n600 ? n603 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n631 = n600 ? 32'b00000000000000000000000000000000 : n545;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n634 = n600 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n635 = n600 ? n614 : n548;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n637 = n586 ? 2'b00 : n617;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n638 = n586 ? n589 : n618;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n640 = n586 ? 1'b1 : n620;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n641 = n586 ? n592 : n622;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n642 = n586 ? n594 : n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n643 = n586 ? n541 : n623;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n645 = n586 ? 16'b0000000000000000 : n625;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n647 = n586 ? 16'b0000000000000000 : n627;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n648 = n586 ? n544 : n628;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n650 = n586 ? 3'b001 : n629;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n652 = n586 ? 32'b00000000000000000000000000000000 : n631;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n654 = n586 ? 32'b00000000000000000000000000000000 : n634;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n655 = n586 ? n548 : n635;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n657 = n584 ? 2'b00 : n637;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n658 = n584 ? n535 : n638;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n659 = n584 ? n537 : n640;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n660 = n584 ? n538 : n641;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n661 = n584 ? n539 : n642;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n662 = n584 ? n541 : n643;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n663 = n584 ? n542 : n645;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n664 = n584 ? n543 : n647;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n665 = n584 ? n544 : n648;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n666 = n584 ? operation : n650;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n668 = n584 ? 32'b00000000000000000000000000000000 : n652;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n670 = n584 ? 32'b00000000000000000000000000000000 : n654;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n671 = n584 ? n548 : n655;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n673 = busy ? 2'b10 : n657;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n674 = busy ? n535 : n658;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n675 = busy ? n537 : n659;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n676 = busy ? n538 : n660;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n677 = busy ? n539 : n661;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n678 = busy ? n541 : n662;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n679 = busy ? n542 : n663;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n680 = busy ? n543 : n664;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n681 = busy ? n544 : n665;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n682 = busy ? operation : n666;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n683 = busy ? n545 : n668;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n685 = busy ? 32'b00000000000000000000000000000100 : n670;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n686 = busy ? n548 : n671;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n688 = n80 ? 2'b00 : n673;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n691 = n80 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n693 = n80 ? 4'b0000 : n674;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n695 = n80 ? 1'b0 : n536;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n697 = n80 ? 1'b0 : n675;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n699 = n80 ? 1'b0 : n676;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n701 = n80 ? 1'b0 : n677;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n702 = n80 ? n541 : n678;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n703 = n80 ? n542 : n679;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n704 = n80 ? n543 : n680;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n705 = n80 ? n544 : n681;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n706 = n80 ? operation : n682;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n708 = n80 ? 32'b00000000000000000000000000001000 : n683;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n710 = n80 ? 32'b00000000000000000000000000000000 : n685;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n711 = n80 ? n548 : n686;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n713 = n582 ? 2'b00 : n688;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n715 = n582 ? 1'b0 : n691;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n717 = n582 ? 4'b0000 : n693;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n719 = n582 ? 1'b0 : n695;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n721 = n582 ? 1'b0 : n697;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n723 = n582 ? 1'b0 : n699;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n725 = n582 ? 1'b0 : n701;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n727 = n582 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n729 = n582 ? 8'b00000000 : n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n731 = n582 ? 8'b00000000 : n702;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n733 = n582 ? 16'b0000000000000100 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n735 = n582 ? 16'b0000000000000000 : n703;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n737 = n582 ? 16'b0001000000000000 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n739 = n582 ? 16'b0000000000000000 : n704;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n741 = n582 ? 4'b0000 : n705;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n743 = n582 ? 3'b000 : n706;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n745 = n582 ? 32'b00000000000000000000000000000000 : n708;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n747 = n582 ? 32'b00000000000000000000000000000000 : n710;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n749 = n582 ? 32'b00000000000000000000000000000000 : n547;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n751 = n582 ? 1'b0 : n711;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:133:6 */
  assign n753 = n575 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:48 */
  assign n755 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:31 */
  assign n756 = busy | n755;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:100 */
  assign n757 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n760 = n756 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n761 = n756 ? tx : n757;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n763 = n756 ? 32'b00000000000000000000000000000100 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:6 */
  assign n765 = n575 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:53 */
  assign n767 = $unsigned(data) < $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:36 */
  assign n768 = busy | n767;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:73 */
  assign n770 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:56 */
  assign n771 = n768 | n770;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:141 */
  assign n772 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n775 = n771 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n776 = n771 ? divider : n772;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n778 = n771 ? 32'b00000000000000000000000000000100 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:6 */
  assign n780 = n575 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:53 */
  assign n782 = $unsigned(data) < $unsigned(32'b00000000000000000000000000010000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:36 */
  assign n783 = busy | n782;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:74 */
  assign n785 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:57 */
  assign n786 = n783 | n785;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:142 */
  assign n787 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n790 = n786 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n791 = n786 ? timeout : n787;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n793 = n786 ? 32'b00000000000000000000000000000100 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:6 */
  assign n795 = n575 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  assign n796 = {n795, n780, n765, n753};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n798 = n790;
      4'b0100: n798 = n775;
      4'b0010: n798 = n760;
      4'b0001: n798 = n713;
      default: n798 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n800 = 1'b1;
      4'b0100: n800 = 1'b1;
      4'b0010: n800 = 1'b1;
      4'b0001: n800 = n715;
      default: n800 = 1'b1;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n801 = n535;
      4'b0100: n801 = n535;
      4'b0010: n801 = n535;
      4'b0001: n801 = n717;
      default: n801 = n535;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n802 = n536;
      4'b0100: n802 = n536;
      4'b0010: n802 = n536;
      4'b0001: n802 = n719;
      default: n802 = n536;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n803 = n537;
      4'b0100: n803 = n537;
      4'b0010: n803 = n537;
      4'b0001: n803 = n721;
      default: n803 = n537;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n804 = n538;
      4'b0100: n804 = n538;
      4'b0010: n804 = n538;
      4'b0001: n804 = n723;
      default: n804 = n538;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n805 = n539;
      4'b0100: n805 = n539;
      4'b0010: n805 = n539;
      4'b0001: n805 = n725;
      default: n805 = n539;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n806 = tx;
      4'b0100: n806 = tx;
      4'b0010: n806 = n761;
      4'b0001: n806 = n727;
      default: n806 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n807 = n540;
      4'b0100: n807 = n540;
      4'b0010: n807 = n540;
      4'b0001: n807 = n729;
      default: n807 = n540;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n808 = n541;
      4'b0100: n808 = n541;
      4'b0010: n808 = n541;
      4'b0001: n808 = n731;
      default: n808 = n541;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n809 = divider;
      4'b0100: n809 = n776;
      4'b0010: n809 = divider;
      4'b0001: n809 = n733;
      default: n809 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n810 = n542;
      4'b0100: n810 = n542;
      4'b0010: n810 = n542;
      4'b0001: n810 = n735;
      default: n810 = n542;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n811 = n791;
      4'b0100: n811 = timeout;
      4'b0010: n811 = timeout;
      4'b0001: n811 = n737;
      default: n811 = timeout;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n812 = n543;
      4'b0100: n812 = n543;
      4'b0010: n812 = n543;
      4'b0001: n812 = n739;
      default: n812 = n543;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n813 = n544;
      4'b0100: n813 = n544;
      4'b0010: n813 = n544;
      4'b0001: n813 = n741;
      default: n813 = n544;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n814 = operation;
      4'b0100: n814 = operation;
      4'b0010: n814 = operation;
      4'b0001: n814 = n743;
      default: n814 = operation;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n815 = n545;
      4'b0100: n815 = n545;
      4'b0010: n815 = n545;
      4'b0001: n815 = n745;
      default: n815 = n545;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n816 = n793;
      4'b0100: n816 = n778;
      4'b0010: n816 = n763;
      4'b0001: n816 = n747;
      default: n816 = n546;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n817 = n547;
      4'b0100: n817 = n547;
      4'b0010: n817 = n547;
      4'b0001: n817 = n749;
      default: n817 = n547;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n796)
      4'b1000: n818 = n548;
      4'b0100: n818 = n548;
      4'b0010: n818 = n548;
      4'b0001: n818 = n751;
      default: n818 = n548;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n820 = n580 ? 2'b10 : n798;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n822 = n580 ? 1'b1 : n800;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n823 = n580 ? n535 : n801;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n824 = n580 ? n536 : n802;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n825 = n580 ? n537 : n803;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n826 = n580 ? n538 : n804;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n827 = n580 ? n539 : n805;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n828 = n580 ? tx : n806;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n829 = n580 ? n540 : n807;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n830 = n580 ? n541 : n808;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n831 = n580 ? divider : n809;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n832 = n580 ? n542 : n810;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n833 = n580 ? timeout : n811;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n834 = n580 ? n543 : n812;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n835 = n580 ? n544 : n813;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n836 = n580 ? operation : n814;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n837 = n580 ? n545 : n815;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n839 = n580 ? 32'b00000000000000000000000000000100 : n816;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n840 = n580 ? n547 : n817;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n841 = n580 ? n548 : n818;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n843 = n578 ? 2'b11 : n820;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n846 = n578 ? 1'b1 : n822;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n847 = n578 ? n535 : n823;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n848 = n578 ? n536 : n824;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n849 = n578 ? n537 : n825;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n850 = n578 ? n538 : n826;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n851 = n578 ? n539 : n827;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n852 = n578 ? tx : n828;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n853 = n578 ? n540 : n829;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n854 = n578 ? n541 : n830;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n855 = n578 ? divider : n831;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n856 = n578 ? n542 : n832;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n857 = n578 ? timeout : n833;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n858 = n578 ? n543 : n834;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n859 = n578 ? n544 : n835;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n860 = n578 ? operation : n836;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n861 = n578 ? n545 : n837;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n862 = n578 ? n546 : n839;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n863 = n578 ? n547 : n840;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n864 = n578 ? n548 : n841;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n867 = n573 ? n846 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n869 = n573 ? n847 : n535;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n871 = n573 ? 1'b0 : n561;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n873 = n573 ? 1'b0 : n568;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n875 = n573 ? 1'b1 : n552;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n876 = n573 ? n848 : n536;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n877 = n573 ? n849 : n537;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n878 = n573 ? n850 : n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n879 = n573 ? n851 : n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n881 = n573 ? n853 : n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n882 = n573 ? n854 : n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n884 = n573 ? n856 : n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n886 = n573 ? n858 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n887 = n573 ? n859 : n544;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n889 = n573 ? n861 : n545;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n890 = n573 ? n862 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n891 = n573 ? n863 : n547;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n892 = n573 ? n864 : n548;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:25 */
  assign n894 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:19 */
  assign n895 = n894 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:80 */
  assign n896 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:54 */
  assign n897 = {19'b0, n896};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:14 */
  assign n898 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:26 */
  assign n900 = n898 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:6 */
  assign n902 = n897 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:68 */
  assign n904 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:39 */
  assign n906 = n897 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:101 */
  assign n908 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:72 */
  assign n910 = n897 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:6 */
  assign n912 = n897 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:69 */
  assign n914 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:37 */
  assign n916 = n897 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:38 */
  assign n918 = {16'b0000000000000000, timeout};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:6 */
  assign n920 = n897 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:65 */
  assign n922 = n897 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:98 */
  assign n924 = n897 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  assign n925 = {n924, n922, n920, n916, n912, n910, n906, n902};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n925)
      8'b10000000: n928 = err;
      8'b01000000: n928 = completed;
      8'b00100000: n928 = n918;
      8'b00010000: n928 = n914;
      8'b00001000: n928 = status;
      8'b00000100: n928 = n908;
      8'b00000010: n928 = n904;
      8'b00000001: n928 = 32'b01010110010010010011001000110001;
      default: n928 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n925)
      8'b10000000: n931 = 2'b00;
      8'b01000000: n931 = 2'b00;
      8'b00100000: n931 = 2'b00;
      8'b00010000: n931 = 2'b00;
      8'b00001000: n931 = 2'b00;
      8'b00000100: n931 = 2'b00;
      8'b00000010: n931 = 2'b00;
      8'b00000001: n931 = 2'b00;
      default: n931 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n933 = n900 ? 32'b00000000000000000000000000000000 : n928;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n936 = n900 ? 2'b11 : n931;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:4 */
  assign n941 = n895 ? 1'b1 : n555;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1042 = n573 ? n843 : n1043;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1043 <= 2'b00;
    else
      n1043 <= n1042;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1044 = n895 ? n933 : n1045;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1045 <= 32'b00000000000000000000000000000000;
    else
      n1045 <= n1044;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1046 = n895 ? n936 : n1047;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1047 <= 2'b00;
    else
      n1047 <= n1046;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1048 <= 1'b0;
    else
      n1048 <= n867;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1049 <= 1'b0;
    else
      n1049 <= n533;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1050 <= 4'b0000;
    else
      n1050 <= n869;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1051 <= 1'b0;
    else
      n1051 <= n871;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1052 <= 1'b0;
    else
      n1052 <= n873;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1053 <= 1'b0;
    else
      n1053 <= n875;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1054 <= 1'b0;
    else
      n1054 <= n941;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1055 <= 1'b0;
    else
      n1055 <= n876;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1056 <= 1'b0;
    else
      n1056 <= n877;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1057 <= 1'b0;
    else
      n1057 <= n878;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1058 <= 1'b0;
    else
      n1058 <= n879;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1059 = n559 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1060 <= 32'b00000000000000000000000000000000;
    else
      n1060 <= n1059;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1061 = n566 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1062 <= 32'b00000000000000000000000000000000;
    else
      n1062 <= n1061;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1063 = n566 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1064 <= 4'b0000;
    else
      n1064 <= n1063;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1065 = n573 ? n852 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1066 <= 8'b00000000;
    else
      n1066 <= n1065;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1067 <= 8'b00000000;
    else
      n1067 <= n881;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1068 <= 8'b00000000;
    else
      n1068 <= n882;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1069 = n573 ? n855 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1070 <= 16'b0000000000000100;
    else
      n1070 <= n1069;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1071 <= 16'b0000000000000000;
    else
      n1071 <= n884;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1072 = n573 ? n857 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1073 <= 16'b0001000000000000;
    else
      n1073 <= n1072;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1074 <= 16'b0000000000000000;
    else
      n1074 <= n886;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1075 <= 4'b0000;
    else
      n1075 <= n887;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1076 = n573 ? n860 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1077 <= 3'b000;
    else
      n1077 <= n1076;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1078 <= 32'b00000000000000000000000000000000;
    else
      n1078 <= n889;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1079 <= 32'b00000000000000000000000000000000;
    else
      n1079 <= n890;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1080 <= 32'b00000000000000000000000000000000;
    else
      n1080 <= n891;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1081 <= 1'b0;
    else
      n1081 <= n892;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n1082 = tx[n249 * 1 +: 1]; //(Bmux)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n1083 = tx[n313 * 1 +: 1]; //(Bmux)
endmodule

