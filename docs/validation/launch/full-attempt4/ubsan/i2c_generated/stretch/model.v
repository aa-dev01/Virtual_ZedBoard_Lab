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
  wire [15:0] n286;
  wire n287;
  wire [31:0] n288;
  wire n290;
  wire [31:0] n291;
  wire n293;
  wire n294;
  wire [6:0] n295;
  wire [7:0] n296;
  wire [7:0] n297;
  wire [31:0] n298;
  wire n300;
  wire [31:0] n301;
  wire n303;
  wire n304;
  wire n305;
  wire [31:0] n306;
  wire n308;
  wire [31:0] n309;
  wire n311;
  wire [31:0] n312;
  wire [31:0] n314;
  wire [2:0] n315;
  wire n318;
  wire n320;
  wire [31:0] n321;
  wire n323;
  wire n325;
  wire n326;
  wire [31:0] n327;
  wire n329;
  wire n331;
  wire n332;
  wire n333;
  wire n334;
  wire [3:0] n338;
  wire n341;
  wire n343;
  wire n346;
  wire n349;
  wire [31:0] n351;
  wire [31:0] n353;
  wire [15:0] n355;
  wire n358;
  wire [3:0] n359;
  wire n360;
  wire n361;
  wire n362;
  wire n363;
  wire n364;
  wire [15:0] n366;
  wire n367;
  wire n368;
  wire n369;
  wire n372;
  wire n373;
  wire [31:0] n374;
  wire n376;
  wire [31:0] n377;
  wire n379;
  wire n380;
  wire [31:0] n382;
  wire [31:0] n383;
  wire n385;
  wire [7:0] n386;
  wire n388;
  wire n390;
  wire n392;
  wire [7:0] n393;
  wire [31:0] n396;
  wire [31:0] n398;
  wire [31:0] n399;
  wire [31:0] n400;
  wire [31:0] n402;
  wire [3:0] n403;
  wire [3:0] n406;
  wire n407;
  wire n409;
  wire n410;
  wire n411;
  wire [7:0] n412;
  wire [15:0] n414;
  wire [3:0] n415;
  wire [31:0] n416;
  wire n417;
  wire [31:0] n418;
  wire [3:0] n419;
  wire n420;
  wire n421;
  wire n422;
  wire n423;
  wire n424;
  wire [15:0] n425;
  wire [3:0] n426;
  wire n427;
  wire n428;
  wire n429;
  wire n431;
  wire [13:0] n432;
  reg n435;
  reg [3:0] n438;
  reg n440;
  reg n442;
  reg n444;
  reg n446;
  reg [7:0] n448;
  reg [7:0] n450;
  reg [15:0] n453;
  reg [3:0] n455;
  reg [31:0] n457;
  reg [31:0] n459;
  reg [31:0] n461;
  reg n463;
  wire n467;
  wire [3:0] n469;
  wire n471;
  wire n473;
  wire n475;
  wire n477;
  wire [7:0] n478;
  wire [7:0] n479;
  wire [15:0] n480;
  wire [15:0] n481;
  wire [3:0] n482;
  wire [31:0] n484;
  wire [31:0] n486;
  wire [31:0] n487;
  wire n488;
  wire n491;
  wire [3:0] n493;
  wire n495;
  wire n497;
  wire n499;
  wire n501;
  wire [7:0] n502;
  wire [7:0] n503;
  wire [15:0] n504;
  wire [15:0] n505;
  wire [3:0] n506;
  wire [31:0] n508;
  wire [31:0] n510;
  wire [31:0] n511;
  wire n512;
  wire n515;
  wire [3:0] n517;
  wire n518;
  wire n519;
  wire n520;
  wire n521;
  wire [7:0] n522;
  wire [7:0] n523;
  wire [15:0] n524;
  wire [15:0] n525;
  wire [3:0] n526;
  wire [31:0] n527;
  wire [31:0] n528;
  wire [31:0] n529;
  wire n530;
  wire n532;
  wire n534;
  wire n535;
  wire n537;
  wire n538;
  wire n539;
  wire n540;
  wire n541;
  wire n543;
  wire n545;
  wire n546;
  wire n547;
  wire n548;
  wire n550;
  wire n553;
  wire n554;
  wire n555;
  wire [11:0] n556;
  wire [30:0] n557;
  wire [1:0] n558;
  wire n560;
  wire n562;
  wire n564;
  wire n566;
  wire n568;
  wire [3:0] n571;
  wire n574;
  wire n576;
  wire n578;
  wire n579;
  wire n581;
  wire n582;
  wire [3:0] n583;
  wire [2:0] n585;
  wire n587;
  wire [3:0] n590;
  wire [7:0] n592;
  wire [3:0] n594;
  wire n596;
  wire [1:0] n599;
  wire [3:0] n600;
  wire n602;
  wire n604;
  wire [7:0] n605;
  wire [15:0] n607;
  wire [15:0] n609;
  wire [3:0] n610;
  wire [2:0] n611;
  wire [31:0] n613;
  wire [31:0] n616;
  wire n617;
  wire [1:0] n619;
  wire [3:0] n620;
  wire n622;
  wire n623;
  wire n624;
  wire [7:0] n625;
  wire [15:0] n627;
  wire [15:0] n629;
  wire [3:0] n630;
  wire [2:0] n632;
  wire [31:0] n634;
  wire [31:0] n636;
  wire n637;
  wire [1:0] n639;
  wire [3:0] n640;
  wire n641;
  wire n642;
  wire n643;
  wire [7:0] n644;
  wire [15:0] n645;
  wire [15:0] n646;
  wire [3:0] n647;
  wire [2:0] n648;
  wire [31:0] n650;
  wire [31:0] n652;
  wire n653;
  wire [1:0] n655;
  wire [3:0] n656;
  wire n657;
  wire n658;
  wire n659;
  wire [7:0] n660;
  wire [15:0] n661;
  wire [15:0] n662;
  wire [3:0] n663;
  wire [2:0] n664;
  wire [31:0] n665;
  wire [31:0] n667;
  wire n668;
  wire [1:0] n670;
  wire n673;
  wire [3:0] n675;
  wire n677;
  wire n679;
  wire n681;
  wire n683;
  wire [7:0] n684;
  wire [15:0] n685;
  wire [15:0] n686;
  wire [3:0] n687;
  wire [2:0] n688;
  wire [31:0] n690;
  wire [31:0] n692;
  wire n693;
  wire [1:0] n695;
  wire n697;
  wire [3:0] n699;
  wire n701;
  wire n703;
  wire n705;
  wire n707;
  wire [7:0] n709;
  wire [7:0] n711;
  wire [7:0] n713;
  wire [15:0] n715;
  wire [15:0] n717;
  wire [15:0] n719;
  wire [15:0] n721;
  wire [3:0] n723;
  wire [2:0] n725;
  wire [31:0] n727;
  wire [31:0] n729;
  wire [31:0] n731;
  wire n733;
  wire n735;
  wire n737;
  wire n738;
  wire [7:0] n739;
  wire [1:0] n742;
  wire [7:0] n743;
  wire [31:0] n745;
  wire n747;
  wire n749;
  wire n750;
  wire n752;
  wire n753;
  wire [15:0] n754;
  wire [1:0] n757;
  wire [15:0] n758;
  wire [31:0] n760;
  wire n762;
  wire n764;
  wire n765;
  wire n767;
  wire n768;
  wire [15:0] n769;
  wire [1:0] n772;
  wire [15:0] n773;
  wire [31:0] n775;
  wire n777;
  wire [3:0] n778;
  reg [1:0] n780;
  reg n782;
  reg [3:0] n783;
  reg n784;
  reg n785;
  reg n786;
  reg n787;
  reg [7:0] n788;
  reg [7:0] n789;
  reg [7:0] n790;
  reg [15:0] n791;
  reg [15:0] n792;
  reg [15:0] n793;
  reg [15:0] n794;
  reg [3:0] n795;
  reg [2:0] n796;
  reg [31:0] n797;
  reg [31:0] n798;
  reg [31:0] n799;
  reg n800;
  wire [1:0] n802;
  wire n804;
  wire [3:0] n805;
  wire n806;
  wire n807;
  wire n808;
  wire n809;
  wire [7:0] n810;
  wire [7:0] n811;
  wire [7:0] n812;
  wire [15:0] n813;
  wire [15:0] n814;
  wire [15:0] n815;
  wire [15:0] n816;
  wire [3:0] n817;
  wire [2:0] n818;
  wire [31:0] n819;
  wire [31:0] n821;
  wire [31:0] n822;
  wire n823;
  wire [1:0] n825;
  wire n828;
  wire [3:0] n829;
  wire n830;
  wire n831;
  wire n832;
  wire n833;
  wire [7:0] n834;
  wire [7:0] n835;
  wire [7:0] n836;
  wire [15:0] n837;
  wire [15:0] n838;
  wire [15:0] n839;
  wire [15:0] n840;
  wire [3:0] n841;
  wire [2:0] n842;
  wire [31:0] n843;
  wire [31:0] n844;
  wire [31:0] n845;
  wire n846;
  wire n849;
  wire [3:0] n851;
  wire n853;
  wire n855;
  wire n857;
  wire n858;
  wire n859;
  wire n860;
  wire n861;
  wire [7:0] n863;
  wire [7:0] n864;
  wire [15:0] n866;
  wire [15:0] n868;
  wire [3:0] n869;
  wire [31:0] n871;
  wire [31:0] n872;
  wire [31:0] n873;
  wire n874;
  wire n876;
  wire n877;
  wire [11:0] n878;
  wire [30:0] n879;
  wire [1:0] n880;
  wire n882;
  wire n884;
  wire [31:0] n886;
  wire n888;
  wire [31:0] n890;
  wire n892;
  wire n894;
  wire [31:0] n896;
  wire n898;
  wire [31:0] n900;
  wire n902;
  wire n904;
  wire n906;
  wire [7:0] n907;
  reg [31:0] n910;
  reg [1:0] n913;
  wire [31:0] n915;
  wire [1:0] n918;
  wire n923;
  wire [1:0] n1024;
  reg [1:0] n1025;
  wire [31:0] n1026;
  reg [31:0] n1027;
  wire [1:0] n1028;
  reg [1:0] n1029;
  reg n1030;
  reg n1031;
  reg [3:0] n1032;
  reg n1033;
  reg n1034;
  reg n1035;
  reg n1036;
  reg n1037;
  reg n1038;
  reg n1039;
  reg n1040;
  wire [31:0] n1041;
  reg [31:0] n1042;
  wire [31:0] n1043;
  reg [31:0] n1044;
  wire [3:0] n1045;
  reg [3:0] n1046;
  wire [7:0] n1047;
  reg [7:0] n1048;
  reg [7:0] n1049;
  reg [7:0] n1050;
  wire [15:0] n1051;
  reg [15:0] n1052;
  reg [15:0] n1053;
  wire [15:0] n1054;
  reg [15:0] n1055;
  reg [15:0] n1056;
  reg [3:0] n1057;
  wire [2:0] n1058;
  reg [2:0] n1059;
  reg [31:0] n1060;
  reg [31:0] n1061;
  reg [31:0] n1062;
  reg n1063;
  wire n1064;
  wire n1065;
  assign awready = n21; //(module output)
  assign wready = n24; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n1025; //(module output)
  assign arready = n25; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n1027; //(module output)
  assign rresp = n1029; //(module output)
  assign scl_o = n26; //(module output)
  assign scl_oe = scl_enable; //(module output)
  assign sda_o = n28; //(module output)
  assign sda_oe = sda_enable; //(module output)
  assign device_reset_n = n1030; //(module output)
  assign sample_observed = n1031; //(module output)
  assign high_observed = n34; //(module output)
  assign operation_observed = n37; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:21:9 */
  assign state = n1032; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:9 */
  assign have_a = n1033; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:16 */
  assign have_w = n1034; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:23 */
  assign bv = n1035; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:26 */
  assign rv = n1036; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:29 */
  assign active = n1037; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:36 */
  assign busy = n1038; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:41 */
  assign scl_enable = n1039; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:52 */
  assign sda_enable = n1040; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:9 */
  assign address = n1042; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:17 */
  assign data = n1044; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:59 */
  assign strobes = n1046; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:9 */
  assign tx = n1048; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:12 */
  assign rx = n1049; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:15 */
  assign shift_in = n1050; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:9 */
  assign divider = n1052; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:17 */
  assign ticks = n1053; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:23 */
  assign timeout = n1055; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:31 */
  assign age = n1056; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:9 */
  assign step = n1057; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:42 */
  assign operation = n1059; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:9 */
  assign terminal = n1060; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:18 */
  assign err = n1061; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:22 */
  assign completed = n1062; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:32 */
  assign status = n45; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:28:9 */
  assign nack = n1063; // (signal)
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
  assign n252 = ~n1064;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:92:7 */
  assign n283 = state == 4'b1011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:19 */
  assign n286 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:21 */
  assign n287 = n286 == divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:17 */
  assign n288 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:17 */
  assign n290 = $signed(n288) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:33 */
  assign n291 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:33 */
  assign n293 = n291 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:20 */
  assign n294 = n293 & n290;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:60 */
  assign n295 = shift_in[6:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:72 */
  assign n296 = {n295, sda_i};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n297 = n364 ? n296 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n298 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n300 = n298 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n301 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n303 = n301 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:19 */
  assign n304 = n303 & n300;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n305 = n369 ? sda_i : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n306 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n308 = $signed(n306) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n309 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n311 = n309 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n312 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n314 = 32'b00000000000000000000000000000111 - n312;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n315 = n314[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:45 */
  assign n318 = sda_i != n1065;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:10 */
  assign n320 = n311 ? n318 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n321 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n323 = n321 == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:46 */
  assign n325 = sda_i != 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:37 */
  assign n326 = n325 & n323;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n327 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n329 = n327 == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:78 */
  assign n331 = sda_i != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:69 */
  assign n332 = n331 & n329;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:53 */
  assign n333 = n326 | n332;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:9 */
  assign n334 = n308 ? n320 : n333;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n338 = n334 ? 4'b0000 : 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n341 = n360 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n343 = n361 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n346 = n334 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n349 = n363 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n351 = n367 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n353 = n368 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:111:25 */
  assign n355 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n358 = n287 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n359 = n287 ? n338 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n360 = n334 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n361 = n334 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n362 = n287 ? n346 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n363 = n334 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n364 = n294 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n366 = n287 ? 16'b0000000000000000 : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n367 = n334 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n368 = n334 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n369 = n304 & n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:94:7 */
  assign n372 = state == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:16 */
  assign n373 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n374 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n376 = n374 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n377 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n379 = n377 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:25 */
  assign n380 = nack & n379;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:84 */
  assign n382 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n383 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n385 = n383 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:88 */
  assign n386 = n385 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n388 = n420 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n390 = n422 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n392 = n423 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n393 = n380 ? rx : n386;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n396 = n380 ? 32'b00000000000000000000000000000100 : 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n398 = n428 ? 32'b00000000000000000000000000000001 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n399 = n380 ? completed : n382;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n400 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n402 = n400 + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:20 */
  assign n403 = n402[3:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n406 = n376 ? 4'b0000 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n407 = n380 & n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n409 = n421 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n410 = n380 & n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n411 = n380 & n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n412 = n424 ? n393 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n414 = n376 ? ticks : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n415 = n376 ? step : n403;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n416 = n427 ? n396 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n417 = n380 & n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n418 = n429 ? n399 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n419 = n373 ? n406 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n420 = n407 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n421 = n376 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n422 = n410 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n423 = n411 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n424 = n376 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n425 = n373 ? n414 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n426 = n373 ? n415 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n427 = n376 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n428 = n417 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n429 = n376 & n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:112:7 */
  assign n431 = state == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  assign n432 = {n431, n372, n283, n281, n237, n213, n194, n188, n168, n157, n144, n123, n116, n96};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n435 = 1'b0;
      14'b01000000000000: n435 = n358;
      14'b00100000000000: n435 = 1'b0;
      14'b00010000000000: n435 = 1'b0;
      14'b00001000000000: n435 = 1'b0;
      14'b00000100000000: n435 = 1'b0;
      14'b00000010000000: n435 = 1'b0;
      14'b00000001000000: n435 = 1'b0;
      14'b00000000100000: n435 = 1'b0;
      14'b00000000010000: n435 = 1'b0;
      14'b00000000001000: n435 = 1'b0;
      14'b00000000000100: n435 = 1'b0;
      14'b00000000000010: n435 = 1'b0;
      14'b00000000000001: n435 = 1'b0;
      default: n435 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n438 = n419;
      14'b01000000000000: n438 = n359;
      14'b00100000000000: n438 = 4'b1100;
      14'b00010000000000: n438 = n270;
      14'b00001000000000: n438 = n221;
      14'b00000100000000: n438 = n208;
      14'b00000010000000: n438 = n190;
      14'b00000001000000: n438 = n176;
      14'b00000000100000: n438 = n160;
      14'b00000000010000: n438 = n151;
      14'b00000000001000: n438 = n139;
      14'b00000000000100: n438 = n119;
      14'b00000000000010: n438 = n104;
      14'b00000000000001: n438 = state;
      default: n438 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n440 = n388;
      14'b01000000000000: n440 = n341;
      14'b00100000000000: n440 = active;
      14'b00010000000000: n440 = active;
      14'b00001000000000: n440 = n223;
      14'b00000100000000: n440 = active;
      14'b00000010000000: n440 = active;
      14'b00000001000000: n440 = active;
      14'b00000000100000: n440 = n162;
      14'b00000000010000: n440 = active;
      14'b00000000001000: n440 = active;
      14'b00000000000100: n440 = active;
      14'b00000000000010: n440 = active;
      14'b00000000000001: n440 = active;
      default: n440 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n442 = n409;
      14'b01000000000000: n442 = n343;
      14'b00100000000000: n442 = busy;
      14'b00010000000000: n442 = busy;
      14'b00001000000000: n442 = n225;
      14'b00000100000000: n442 = busy;
      14'b00000010000000: n442 = busy;
      14'b00000001000000: n442 = busy;
      14'b00000000100000: n442 = n164;
      14'b00000000010000: n442 = busy;
      14'b00000000001000: n442 = busy;
      14'b00000000000100: n442 = busy;
      14'b00000000000010: n442 = busy;
      14'b00000000000001: n442 = busy;
      default: n442 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n444 = n390;
      14'b01000000000000: n444 = n362;
      14'b00100000000000: n444 = scl_enable;
      14'b00010000000000: n444 = n272;
      14'b00001000000000: n444 = scl_enable;
      14'b00000100000000: n444 = scl_enable;
      14'b00000010000000: n444 = scl_enable;
      14'b00000001000000: n444 = n178;
      14'b00000000100000: n444 = scl_enable;
      14'b00000000010000: n444 = n153;
      14'b00000000001000: n444 = scl_enable;
      14'b00000000000100: n444 = scl_enable;
      14'b00000000000010: n444 = n106;
      14'b00000000000001: n444 = scl_enable;
      default: n444 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n446 = n392;
      14'b01000000000000: n446 = n349;
      14'b00100000000000: n446 = sda_enable;
      14'b00010000000000: n446 = n277;
      14'b00001000000000: n446 = sda_enable;
      14'b00000100000000: n446 = n209;
      14'b00000010000000: n446 = sda_enable;
      14'b00000001000000: n446 = n184;
      14'b00000000100000: n446 = sda_enable;
      14'b00000000010000: n446 = sda_enable;
      14'b00000000001000: n446 = n140;
      14'b00000000000100: n446 = sda_enable;
      14'b00000000000010: n446 = n112;
      14'b00000000000001: n446 = sda_enable;
      default: n446 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n448 = n412;
      14'b01000000000000: n448 = rx;
      14'b00100000000000: n448 = rx;
      14'b00010000000000: n448 = rx;
      14'b00001000000000: n448 = rx;
      14'b00000100000000: n448 = rx;
      14'b00000010000000: n448 = rx;
      14'b00000001000000: n448 = rx;
      14'b00000000100000: n448 = rx;
      14'b00000000010000: n448 = rx;
      14'b00000000001000: n448 = rx;
      14'b00000000000100: n448 = rx;
      14'b00000000000010: n448 = rx;
      14'b00000000000001: n448 = rx;
      default: n448 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n450 = shift_in;
      14'b01000000000000: n450 = n297;
      14'b00100000000000: n450 = shift_in;
      14'b00010000000000: n450 = shift_in;
      14'b00001000000000: n450 = shift_in;
      14'b00000100000000: n450 = shift_in;
      14'b00000010000000: n450 = shift_in;
      14'b00000001000000: n450 = shift_in;
      14'b00000000100000: n450 = shift_in;
      14'b00000000010000: n450 = shift_in;
      14'b00000000001000: n450 = shift_in;
      14'b00000000000100: n450 = shift_in;
      14'b00000000000010: n450 = shift_in;
      14'b00000000000001: n450 = shift_in;
      default: n450 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n453 = n425;
      14'b01000000000000: n453 = n366;
      14'b00100000000000: n453 = 16'b0000000000000000;
      14'b00010000000000: n453 = n279;
      14'b00001000000000: n453 = n234;
      14'b00000100000000: n453 = n211;
      14'b00000010000000: n453 = n192;
      14'b00000001000000: n453 = n186;
      14'b00000000100000: n453 = ticks;
      14'b00000000010000: n453 = n155;
      14'b00000000001000: n453 = n142;
      14'b00000000000100: n453 = n121;
      14'b00000000000010: n453 = n114;
      14'b00000000000001: n453 = ticks;
      default: n453 = 16'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n455 = n426;
      14'b01000000000000: n455 = step;
      14'b00100000000000: n455 = step;
      14'b00010000000000: n455 = step;
      14'b00001000000000: n455 = step;
      14'b00000100000000: n455 = step;
      14'b00000010000000: n455 = step;
      14'b00000001000000: n455 = step;
      14'b00000000100000: n455 = step;
      14'b00000000010000: n455 = step;
      14'b00000000001000: n455 = step;
      14'b00000000000100: n455 = step;
      14'b00000000000010: n455 = step;
      14'b00000000000001: n455 = step;
      default: n455 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n457 = n416;
      14'b01000000000000: n457 = n351;
      14'b00100000000000: n457 = terminal;
      14'b00010000000000: n457 = terminal;
      14'b00001000000000: n457 = n229;
      14'b00000100000000: n457 = terminal;
      14'b00000010000000: n457 = terminal;
      14'b00000001000000: n457 = terminal;
      14'b00000000100000: n457 = n166;
      14'b00000000010000: n457 = terminal;
      14'b00000000001000: n457 = terminal;
      14'b00000000000100: n457 = terminal;
      14'b00000000000010: n457 = terminal;
      14'b00000000000001: n457 = terminal;
      default: n457 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n459 = n398;
      14'b01000000000000: n459 = n353;
      14'b00100000000000: n459 = err;
      14'b00010000000000: n459 = err;
      14'b00001000000000: n459 = err;
      14'b00000100000000: n459 = err;
      14'b00000010000000: n459 = err;
      14'b00000001000000: n459 = err;
      14'b00000000100000: n459 = err;
      14'b00000000010000: n459 = err;
      14'b00000000001000: n459 = err;
      14'b00000000000100: n459 = err;
      14'b00000000000010: n459 = err;
      14'b00000000000001: n459 = err;
      default: n459 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n461 = n418;
      14'b01000000000000: n461 = completed;
      14'b00100000000000: n461 = completed;
      14'b00010000000000: n461 = completed;
      14'b00001000000000: n461 = completed;
      14'b00000100000000: n461 = completed;
      14'b00000010000000: n461 = completed;
      14'b00000001000000: n461 = completed;
      14'b00000000100000: n461 = completed;
      14'b00000000010000: n461 = completed;
      14'b00000000001000: n461 = completed;
      14'b00000000000100: n461 = completed;
      14'b00000000000010: n461 = completed;
      14'b00000000000001: n461 = completed;
      default: n461 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n432)
      14'b10000000000000: n463 = nack;
      14'b01000000000000: n463 = n305;
      14'b00100000000000: n463 = nack;
      14'b00010000000000: n463 = nack;
      14'b00001000000000: n463 = nack;
      14'b00000100000000: n463 = nack;
      14'b00000010000000: n463 = nack;
      14'b00000001000000: n463 = nack;
      14'b00000000100000: n463 = nack;
      14'b00000000010000: n463 = nack;
      14'b00000000001000: n463 = nack;
      14'b00000000000100: n463 = nack;
      14'b00000000000010: n463 = nack;
      14'b00000000000001: n463 = nack;
      default: n463 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n467 = n92 ? 1'b0 : n435;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n469 = n92 ? 4'b0000 : n438;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n471 = n92 ? 1'b0 : n440;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n473 = n92 ? 1'b0 : n442;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n475 = n92 ? 1'b0 : n444;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n477 = n92 ? 1'b0 : n446;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n478 = n92 ? rx : n448;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n479 = n92 ? shift_in : n450;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n480 = n92 ? ticks : n453;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n481 = n92 ? age : n94;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n482 = n92 ? step : n455;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n484 = n92 ? 32'b00000000000000000000000000000100 : n457;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n486 = n92 ? 32'b00000000000000000000000000000011 : n459;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n487 = n92 ? completed : n461;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n488 = n92 ? nack : n463;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n491 = n89 ? 1'b0 : n467;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n493 = n89 ? 4'b0000 : n469;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n495 = n89 ? 1'b0 : n471;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n497 = n89 ? 1'b0 : n473;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n499 = n89 ? 1'b0 : n475;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n501 = n89 ? 1'b0 : n477;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n502 = n89 ? rx : n478;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n503 = n89 ? shift_in : n479;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n504 = n89 ? ticks : n480;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n505 = n89 ? age : n481;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n506 = n89 ? step : n482;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n508 = n89 ? 32'b00000000000000000000000000000100 : n484;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n510 = n89 ? 32'b00000000000000000000000000000010 : n486;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n511 = n89 ? completed : n487;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n512 = n89 ? nack : n488;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n515 = n84 ? n491 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n517 = n84 ? n493 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n518 = n84 ? n495 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n519 = n84 ? n497 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n520 = n84 ? n499 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n521 = n84 ? n501 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n522 = n84 ? n502 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n523 = n84 ? n503 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n524 = n84 ? n504 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n525 = n84 ? n505 : age;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n526 = n84 ? n506 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n527 = n84 ? n508 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n528 = n84 ? n510 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n529 = n84 ? n511 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n530 = n84 ? n512 : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:14 */
  assign n532 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:4 */
  assign n534 = n532 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:14 */
  assign n535 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:4 */
  assign n537 = n535 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:29 */
  assign n538 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:19 */
  assign n539 = n538 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:40 */
  assign n540 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:34 */
  assign n541 = n540 & n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:4 */
  assign n543 = n541 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:28 */
  assign n545 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:18 */
  assign n546 = n545 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:39 */
  assign n547 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:33 */
  assign n548 = n547 & n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:4 */
  assign n550 = n548 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:18 */
  assign n553 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:39 */
  assign n554 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:33 */
  assign n555 = n554 & n553;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:84 */
  assign n556 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:57 */
  assign n557 = {19'b0, n556};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:15 */
  assign n558 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:27 */
  assign n560 = n558 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:18 */
  assign n562 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:14 */
  assign n564 = data == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:17 */
  assign n566 = data == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:17 */
  assign n568 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n571 = active ? 4'b0001 : 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n574 = active ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n576 = active ? n521 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:42 */
  assign n578 = $unsigned(data) >= $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:24 */
  assign n579 = n578 & active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:64 */
  assign n581 = $unsigned(data) <= $unsigned(32'b00000000000000000000000000000101);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:46 */
  assign n582 = n581 & n579;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:136 */
  assign n583 = data[3:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:112 */
  assign n585 = n583[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:15 */
  assign n587 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n590 = n587 ? 4'b0110 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n592 = n587 ? n523 : 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n594 = n587 ? n526 : 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n596 = n587 ? n530 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n599 = n582 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n600 = n582 ? n590 : n517;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n602 = n582 ? 1'b1 : n519;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n604 = n582 ? 1'b1 : n520;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n605 = n582 ? n592 : n523;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n607 = n582 ? 16'b0000000000000000 : n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n609 = n582 ? 16'b0000000000000000 : n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n610 = n582 ? n594 : n526;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n611 = n582 ? n585 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n613 = n582 ? 32'b00000000000000000000000000000000 : n527;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n616 = n582 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n617 = n582 ? n596 : n530;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n619 = n568 ? 2'b00 : n599;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n620 = n568 ? n571 : n600;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n622 = n568 ? 1'b1 : n602;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n623 = n568 ? n574 : n604;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n624 = n568 ? n576 : n521;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n625 = n568 ? n523 : n605;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n627 = n568 ? 16'b0000000000000000 : n607;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n629 = n568 ? 16'b0000000000000000 : n609;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n630 = n568 ? n526 : n610;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n632 = n568 ? 3'b001 : n611;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n634 = n568 ? 32'b00000000000000000000000000000000 : n613;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n636 = n568 ? 32'b00000000000000000000000000000000 : n616;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n637 = n568 ? n530 : n617;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n639 = n566 ? 2'b00 : n619;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n640 = n566 ? n517 : n620;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n641 = n566 ? n519 : n622;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n642 = n566 ? n520 : n623;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n643 = n566 ? n521 : n624;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n644 = n566 ? n523 : n625;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n645 = n566 ? n524 : n627;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n646 = n566 ? n525 : n629;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n647 = n566 ? n526 : n630;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n648 = n566 ? operation : n632;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n650 = n566 ? 32'b00000000000000000000000000000000 : n634;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n652 = n566 ? 32'b00000000000000000000000000000000 : n636;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n653 = n566 ? n530 : n637;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n655 = busy ? 2'b10 : n639;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n656 = busy ? n517 : n640;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n657 = busy ? n519 : n641;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n658 = busy ? n520 : n642;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n659 = busy ? n521 : n643;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n660 = busy ? n523 : n644;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n661 = busy ? n524 : n645;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n662 = busy ? n525 : n646;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n663 = busy ? n526 : n647;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n664 = busy ? operation : n648;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n665 = busy ? n527 : n650;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n667 = busy ? 32'b00000000000000000000000000000100 : n652;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n668 = busy ? n530 : n653;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n670 = n80 ? 2'b00 : n655;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n673 = n80 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n675 = n80 ? 4'b0000 : n656;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n677 = n80 ? 1'b0 : n518;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n679 = n80 ? 1'b0 : n657;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n681 = n80 ? 1'b0 : n658;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n683 = n80 ? 1'b0 : n659;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n684 = n80 ? n523 : n660;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n685 = n80 ? n524 : n661;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n686 = n80 ? n525 : n662;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n687 = n80 ? n526 : n663;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n688 = n80 ? operation : n664;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n690 = n80 ? 32'b00000000000000000000000000001000 : n665;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n692 = n80 ? 32'b00000000000000000000000000000000 : n667;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n693 = n80 ? n530 : n668;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n695 = n564 ? 2'b00 : n670;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n697 = n564 ? 1'b0 : n673;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n699 = n564 ? 4'b0000 : n675;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n701 = n564 ? 1'b0 : n677;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n703 = n564 ? 1'b0 : n679;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n705 = n564 ? 1'b0 : n681;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n707 = n564 ? 1'b0 : n683;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n709 = n564 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n711 = n564 ? 8'b00000000 : n522;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n713 = n564 ? 8'b00000000 : n684;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n715 = n564 ? 16'b0000000000000100 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n717 = n564 ? 16'b0000000000000000 : n685;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n719 = n564 ? 16'b0001000000000000 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n721 = n564 ? 16'b0000000000000000 : n686;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n723 = n564 ? 4'b0000 : n687;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n725 = n564 ? 3'b000 : n688;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n727 = n564 ? 32'b00000000000000000000000000000000 : n690;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n729 = n564 ? 32'b00000000000000000000000000000000 : n692;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n731 = n564 ? 32'b00000000000000000000000000000000 : n529;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n733 = n564 ? 1'b0 : n693;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:133:6 */
  assign n735 = n557 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:48 */
  assign n737 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:31 */
  assign n738 = busy | n737;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:100 */
  assign n739 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n742 = n738 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n743 = n738 ? tx : n739;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n745 = n738 ? 32'b00000000000000000000000000000100 : n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:6 */
  assign n747 = n557 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:53 */
  assign n749 = $unsigned(data) < $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:36 */
  assign n750 = busy | n749;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:73 */
  assign n752 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:56 */
  assign n753 = n750 | n752;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:141 */
  assign n754 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n757 = n753 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n758 = n753 ? divider : n754;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n760 = n753 ? 32'b00000000000000000000000000000100 : n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:6 */
  assign n762 = n557 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:53 */
  assign n764 = $unsigned(data) < $unsigned(32'b00000000000000000000000000010000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:36 */
  assign n765 = busy | n764;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:74 */
  assign n767 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:57 */
  assign n768 = n765 | n767;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:142 */
  assign n769 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n772 = n768 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n773 = n768 ? timeout : n769;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n775 = n768 ? 32'b00000000000000000000000000000100 : n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:6 */
  assign n777 = n557 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  assign n778 = {n777, n762, n747, n735};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n780 = n772;
      4'b0100: n780 = n757;
      4'b0010: n780 = n742;
      4'b0001: n780 = n695;
      default: n780 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n782 = 1'b1;
      4'b0100: n782 = 1'b1;
      4'b0010: n782 = 1'b1;
      4'b0001: n782 = n697;
      default: n782 = 1'b1;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n783 = n517;
      4'b0100: n783 = n517;
      4'b0010: n783 = n517;
      4'b0001: n783 = n699;
      default: n783 = n517;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n784 = n518;
      4'b0100: n784 = n518;
      4'b0010: n784 = n518;
      4'b0001: n784 = n701;
      default: n784 = n518;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n785 = n519;
      4'b0100: n785 = n519;
      4'b0010: n785 = n519;
      4'b0001: n785 = n703;
      default: n785 = n519;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n786 = n520;
      4'b0100: n786 = n520;
      4'b0010: n786 = n520;
      4'b0001: n786 = n705;
      default: n786 = n520;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n787 = n521;
      4'b0100: n787 = n521;
      4'b0010: n787 = n521;
      4'b0001: n787 = n707;
      default: n787 = n521;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n788 = tx;
      4'b0100: n788 = tx;
      4'b0010: n788 = n743;
      4'b0001: n788 = n709;
      default: n788 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n789 = n522;
      4'b0100: n789 = n522;
      4'b0010: n789 = n522;
      4'b0001: n789 = n711;
      default: n789 = n522;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n790 = n523;
      4'b0100: n790 = n523;
      4'b0010: n790 = n523;
      4'b0001: n790 = n713;
      default: n790 = n523;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n791 = divider;
      4'b0100: n791 = n758;
      4'b0010: n791 = divider;
      4'b0001: n791 = n715;
      default: n791 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n792 = n524;
      4'b0100: n792 = n524;
      4'b0010: n792 = n524;
      4'b0001: n792 = n717;
      default: n792 = n524;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n793 = n773;
      4'b0100: n793 = timeout;
      4'b0010: n793 = timeout;
      4'b0001: n793 = n719;
      default: n793 = timeout;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n794 = n525;
      4'b0100: n794 = n525;
      4'b0010: n794 = n525;
      4'b0001: n794 = n721;
      default: n794 = n525;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n795 = n526;
      4'b0100: n795 = n526;
      4'b0010: n795 = n526;
      4'b0001: n795 = n723;
      default: n795 = n526;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n796 = operation;
      4'b0100: n796 = operation;
      4'b0010: n796 = operation;
      4'b0001: n796 = n725;
      default: n796 = operation;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n797 = n527;
      4'b0100: n797 = n527;
      4'b0010: n797 = n527;
      4'b0001: n797 = n727;
      default: n797 = n527;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n798 = n775;
      4'b0100: n798 = n760;
      4'b0010: n798 = n745;
      4'b0001: n798 = n729;
      default: n798 = n528;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n799 = n529;
      4'b0100: n799 = n529;
      4'b0010: n799 = n529;
      4'b0001: n799 = n731;
      default: n799 = n529;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n778)
      4'b1000: n800 = n530;
      4'b0100: n800 = n530;
      4'b0010: n800 = n530;
      4'b0001: n800 = n733;
      default: n800 = n530;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n802 = n562 ? 2'b10 : n780;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n804 = n562 ? 1'b1 : n782;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n805 = n562 ? n517 : n783;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n806 = n562 ? n518 : n784;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n807 = n562 ? n519 : n785;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n808 = n562 ? n520 : n786;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n809 = n562 ? n521 : n787;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n810 = n562 ? tx : n788;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n811 = n562 ? n522 : n789;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n812 = n562 ? n523 : n790;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n813 = n562 ? divider : n791;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n814 = n562 ? n524 : n792;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n815 = n562 ? timeout : n793;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n816 = n562 ? n525 : n794;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n817 = n562 ? n526 : n795;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n818 = n562 ? operation : n796;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n819 = n562 ? n527 : n797;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n821 = n562 ? 32'b00000000000000000000000000000100 : n798;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n822 = n562 ? n529 : n799;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n823 = n562 ? n530 : n800;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n825 = n560 ? 2'b11 : n802;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n828 = n560 ? 1'b1 : n804;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n829 = n560 ? n517 : n805;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n830 = n560 ? n518 : n806;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n831 = n560 ? n519 : n807;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n832 = n560 ? n520 : n808;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n833 = n560 ? n521 : n809;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n834 = n560 ? tx : n810;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n835 = n560 ? n522 : n811;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n836 = n560 ? n523 : n812;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n837 = n560 ? divider : n813;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n838 = n560 ? n524 : n814;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n839 = n560 ? timeout : n815;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n840 = n560 ? n525 : n816;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n841 = n560 ? n526 : n817;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n842 = n560 ? operation : n818;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n843 = n560 ? n527 : n819;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n844 = n560 ? n528 : n821;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n845 = n560 ? n529 : n822;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n846 = n560 ? n530 : n823;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n849 = n555 ? n828 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n851 = n555 ? n829 : n517;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n853 = n555 ? 1'b0 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n855 = n555 ? 1'b0 : n550;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n857 = n555 ? 1'b1 : n534;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n858 = n555 ? n830 : n518;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n859 = n555 ? n831 : n519;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n860 = n555 ? n832 : n520;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n861 = n555 ? n833 : n521;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n863 = n555 ? n835 : n522;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n864 = n555 ? n836 : n523;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n866 = n555 ? n838 : n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n868 = n555 ? n840 : n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n869 = n555 ? n841 : n526;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n871 = n555 ? n843 : n527;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n872 = n555 ? n844 : n528;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n873 = n555 ? n845 : n529;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n874 = n555 ? n846 : n530;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:25 */
  assign n876 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:19 */
  assign n877 = n876 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:80 */
  assign n878 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:54 */
  assign n879 = {19'b0, n878};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:14 */
  assign n880 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:26 */
  assign n882 = n880 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:6 */
  assign n884 = n879 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:68 */
  assign n886 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:39 */
  assign n888 = n879 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:101 */
  assign n890 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:72 */
  assign n892 = n879 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:6 */
  assign n894 = n879 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:69 */
  assign n896 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:37 */
  assign n898 = n879 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:38 */
  assign n900 = {16'b0000000000000000, timeout};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:6 */
  assign n902 = n879 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:65 */
  assign n904 = n879 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:98 */
  assign n906 = n879 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  assign n907 = {n906, n904, n902, n898, n894, n892, n888, n884};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n907)
      8'b10000000: n910 = err;
      8'b01000000: n910 = completed;
      8'b00100000: n910 = n900;
      8'b00010000: n910 = n896;
      8'b00001000: n910 = status;
      8'b00000100: n910 = n890;
      8'b00000010: n910 = n886;
      8'b00000001: n910 = 32'b01010110010010010011001000110001;
      default: n910 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n907)
      8'b10000000: n913 = 2'b00;
      8'b01000000: n913 = 2'b00;
      8'b00100000: n913 = 2'b00;
      8'b00010000: n913 = 2'b00;
      8'b00001000: n913 = 2'b00;
      8'b00000100: n913 = 2'b00;
      8'b00000010: n913 = 2'b00;
      8'b00000001: n913 = 2'b00;
      default: n913 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n915 = n882 ? 32'b00000000000000000000000000000000 : n910;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n918 = n882 ? 2'b11 : n913;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:4 */
  assign n923 = n877 ? 1'b1 : n537;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1024 = n555 ? n825 : n1025;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1025 <= 2'b00;
    else
      n1025 <= n1024;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1026 = n877 ? n915 : n1027;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1027 <= 32'b00000000000000000000000000000000;
    else
      n1027 <= n1026;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1028 = n877 ? n918 : n1029;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1029 <= 2'b00;
    else
      n1029 <= n1028;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1030 <= 1'b0;
    else
      n1030 <= n849;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1031 <= 1'b0;
    else
      n1031 <= n515;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1032 <= 4'b0000;
    else
      n1032 <= n851;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1033 <= 1'b0;
    else
      n1033 <= n853;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1034 <= 1'b0;
    else
      n1034 <= n855;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1035 <= 1'b0;
    else
      n1035 <= n857;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1036 <= 1'b0;
    else
      n1036 <= n923;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1037 <= 1'b0;
    else
      n1037 <= n858;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1038 <= 1'b0;
    else
      n1038 <= n859;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1039 <= 1'b0;
    else
      n1039 <= n860;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1040 <= 1'b0;
    else
      n1040 <= n861;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1041 = n541 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1042 <= 32'b00000000000000000000000000000000;
    else
      n1042 <= n1041;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1043 = n548 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1044 <= 32'b00000000000000000000000000000000;
    else
      n1044 <= n1043;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1045 = n548 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1046 <= 4'b0000;
    else
      n1046 <= n1045;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1047 = n555 ? n834 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1048 <= 8'b00000000;
    else
      n1048 <= n1047;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1049 <= 8'b00000000;
    else
      n1049 <= n863;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1050 <= 8'b00000000;
    else
      n1050 <= n864;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1051 = n555 ? n837 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1052 <= 16'b0000000000000100;
    else
      n1052 <= n1051;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1053 <= 16'b0000000000000000;
    else
      n1053 <= n866;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1054 = n555 ? n839 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1055 <= 16'b0001000000000000;
    else
      n1055 <= n1054;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1056 <= 16'b0000000000000000;
    else
      n1056 <= n868;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1057 <= 4'b0000;
    else
      n1057 <= n869;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1058 = n555 ? n842 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1059 <= 3'b000;
    else
      n1059 <= n1058;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1060 <= 32'b00000000000000000000000000000000;
    else
      n1060 <= n871;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1061 <= 32'b00000000000000000000000000000000;
    else
      n1061 <= n872;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1062 <= 32'b00000000000000000000000000000000;
    else
      n1062 <= n873;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1063 <= 1'b0;
    else
      n1063 <= n874;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n1064 = tx[n249 * 1 +: 1]; //(Bmux)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n1065 = tx[n315 * 1 +: 1]; //(Bmux)
endmodule

