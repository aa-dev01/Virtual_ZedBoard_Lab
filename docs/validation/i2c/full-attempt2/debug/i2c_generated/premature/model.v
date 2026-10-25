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
  wire [6:0] n303;
  wire [7:0] n304;
  wire [7:0] n305;
  wire [31:0] n306;
  wire n308;
  wire [31:0] n309;
  wire n311;
  wire n312;
  wire n313;
  wire [31:0] n314;
  wire n316;
  wire [31:0] n317;
  wire n319;
  wire [31:0] n320;
  wire [31:0] n322;
  wire [2:0] n323;
  wire n326;
  wire n328;
  wire [31:0] n329;
  wire n331;
  wire n333;
  wire n334;
  wire [31:0] n335;
  wire n337;
  wire n339;
  wire n340;
  wire n341;
  wire n342;
  wire [3:0] n346;
  wire n349;
  wire n351;
  wire n354;
  wire n357;
  wire [31:0] n359;
  wire [31:0] n361;
  wire [31:0] n362;
  wire n364;
  wire n366;
  wire [31:0] n368;
  wire [3:0] n370;
  wire n372;
  wire [31:0] n374;
  wire [31:0] n375;
  wire [15:0] n377;
  wire n380;
  wire [3:0] n381;
  wire n382;
  wire n383;
  wire n384;
  wire n385;
  wire n386;
  wire [15:0] n388;
  wire [31:0] n389;
  wire n390;
  wire n391;
  wire n392;
  wire n395;
  wire [3:0] n397;
  wire n398;
  wire n399;
  wire n400;
  wire n401;
  wire [7:0] n402;
  wire [15:0] n404;
  wire [31:0] n405;
  wire [31:0] n406;
  wire [31:0] n407;
  wire n408;
  wire n411;
  wire n412;
  wire [31:0] n413;
  wire n415;
  wire [31:0] n416;
  wire n418;
  wire n419;
  wire [31:0] n421;
  wire [31:0] n422;
  wire n424;
  wire [7:0] n425;
  wire n427;
  wire n429;
  wire n431;
  wire [7:0] n432;
  wire [31:0] n435;
  wire [31:0] n437;
  wire [31:0] n438;
  wire [31:0] n439;
  wire [31:0] n441;
  wire [3:0] n442;
  wire [3:0] n445;
  wire n446;
  wire n448;
  wire n449;
  wire n450;
  wire [7:0] n451;
  wire [15:0] n453;
  wire [3:0] n454;
  wire [31:0] n455;
  wire n456;
  wire [31:0] n457;
  wire [3:0] n458;
  wire n459;
  wire n460;
  wire n461;
  wire n462;
  wire n463;
  wire [15:0] n464;
  wire [3:0] n465;
  wire n466;
  wire n467;
  wire n468;
  wire n470;
  wire [13:0] n471;
  reg n474;
  reg [3:0] n476;
  reg n478;
  reg n480;
  reg n482;
  reg n484;
  reg [7:0] n486;
  reg [7:0] n488;
  reg [15:0] n490;
  reg [3:0] n492;
  reg [31:0] n494;
  reg [31:0] n496;
  reg [31:0] n498;
  reg n500;
  wire n504;
  wire [3:0] n506;
  wire n508;
  wire n510;
  wire n512;
  wire n514;
  wire [7:0] n515;
  wire [7:0] n516;
  wire [15:0] n517;
  wire [15:0] n518;
  wire [3:0] n519;
  wire [31:0] n521;
  wire [31:0] n523;
  wire [31:0] n524;
  wire n525;
  wire n528;
  wire [3:0] n530;
  wire n532;
  wire n534;
  wire n536;
  wire n538;
  wire [7:0] n539;
  wire [7:0] n540;
  wire [15:0] n541;
  wire [15:0] n542;
  wire [3:0] n543;
  wire [31:0] n545;
  wire [31:0] n547;
  wire [31:0] n548;
  wire n549;
  wire n552;
  wire [3:0] n554;
  wire n555;
  wire n556;
  wire n557;
  wire n558;
  wire [7:0] n559;
  wire [7:0] n560;
  wire [15:0] n561;
  wire [15:0] n562;
  wire [3:0] n563;
  wire [31:0] n564;
  wire [31:0] n565;
  wire [31:0] n566;
  wire n567;
  wire n569;
  wire n571;
  wire n572;
  wire n574;
  wire n575;
  wire n576;
  wire n577;
  wire n578;
  wire n580;
  wire n582;
  wire n583;
  wire n584;
  wire n585;
  wire n587;
  wire n590;
  wire n591;
  wire n592;
  wire [11:0] n593;
  wire [30:0] n594;
  wire [1:0] n595;
  wire n597;
  wire n599;
  wire n601;
  wire n603;
  wire n605;
  wire [3:0] n608;
  wire n611;
  wire n613;
  wire n615;
  wire n616;
  wire n618;
  wire n619;
  wire [3:0] n620;
  wire [2:0] n622;
  wire n624;
  wire [3:0] n627;
  wire [7:0] n629;
  wire [3:0] n631;
  wire n633;
  wire [1:0] n636;
  wire [3:0] n637;
  wire n639;
  wire n641;
  wire [7:0] n642;
  wire [15:0] n644;
  wire [15:0] n646;
  wire [3:0] n647;
  wire [2:0] n648;
  wire [31:0] n650;
  wire [31:0] n653;
  wire n654;
  wire [1:0] n656;
  wire [3:0] n657;
  wire n659;
  wire n660;
  wire n661;
  wire [7:0] n662;
  wire [15:0] n664;
  wire [15:0] n666;
  wire [3:0] n667;
  wire [2:0] n669;
  wire [31:0] n671;
  wire [31:0] n673;
  wire n674;
  wire [1:0] n676;
  wire [3:0] n677;
  wire n678;
  wire n679;
  wire n680;
  wire [7:0] n681;
  wire [15:0] n682;
  wire [15:0] n683;
  wire [3:0] n684;
  wire [2:0] n685;
  wire [31:0] n687;
  wire [31:0] n689;
  wire n690;
  wire [1:0] n692;
  wire [3:0] n693;
  wire n694;
  wire n695;
  wire n696;
  wire [7:0] n697;
  wire [15:0] n698;
  wire [15:0] n699;
  wire [3:0] n700;
  wire [2:0] n701;
  wire [31:0] n702;
  wire [31:0] n704;
  wire n705;
  wire [1:0] n707;
  wire n710;
  wire [3:0] n712;
  wire n714;
  wire n716;
  wire n718;
  wire n720;
  wire [7:0] n721;
  wire [15:0] n722;
  wire [15:0] n723;
  wire [3:0] n724;
  wire [2:0] n725;
  wire [31:0] n727;
  wire [31:0] n729;
  wire n730;
  wire [1:0] n732;
  wire n734;
  wire [3:0] n736;
  wire n738;
  wire n740;
  wire n742;
  wire n744;
  wire [7:0] n746;
  wire [7:0] n748;
  wire [7:0] n750;
  wire [15:0] n752;
  wire [15:0] n754;
  wire [15:0] n756;
  wire [15:0] n758;
  wire [3:0] n760;
  wire [2:0] n762;
  wire [31:0] n764;
  wire [31:0] n766;
  wire [31:0] n768;
  wire n770;
  wire n772;
  wire n774;
  wire n775;
  wire [7:0] n776;
  wire [1:0] n779;
  wire [7:0] n780;
  wire [31:0] n782;
  wire n784;
  wire n786;
  wire n787;
  wire n789;
  wire n790;
  wire [15:0] n791;
  wire [1:0] n794;
  wire [15:0] n795;
  wire [31:0] n797;
  wire n799;
  wire n801;
  wire n802;
  wire n804;
  wire n805;
  wire [15:0] n806;
  wire [1:0] n809;
  wire [15:0] n810;
  wire [31:0] n812;
  wire n814;
  wire [3:0] n815;
  reg [1:0] n817;
  reg n819;
  reg [3:0] n820;
  reg n821;
  reg n822;
  reg n823;
  reg n824;
  reg [7:0] n825;
  reg [7:0] n826;
  reg [7:0] n827;
  reg [15:0] n828;
  reg [15:0] n829;
  reg [15:0] n830;
  reg [15:0] n831;
  reg [3:0] n832;
  reg [2:0] n833;
  reg [31:0] n834;
  reg [31:0] n835;
  reg [31:0] n836;
  reg n837;
  wire [1:0] n839;
  wire n841;
  wire [3:0] n842;
  wire n843;
  wire n844;
  wire n845;
  wire n846;
  wire [7:0] n847;
  wire [7:0] n848;
  wire [7:0] n849;
  wire [15:0] n850;
  wire [15:0] n851;
  wire [15:0] n852;
  wire [15:0] n853;
  wire [3:0] n854;
  wire [2:0] n855;
  wire [31:0] n856;
  wire [31:0] n858;
  wire [31:0] n859;
  wire n860;
  wire [1:0] n862;
  wire n865;
  wire [3:0] n866;
  wire n867;
  wire n868;
  wire n869;
  wire n870;
  wire [7:0] n871;
  wire [7:0] n872;
  wire [7:0] n873;
  wire [15:0] n874;
  wire [15:0] n875;
  wire [15:0] n876;
  wire [15:0] n877;
  wire [3:0] n878;
  wire [2:0] n879;
  wire [31:0] n880;
  wire [31:0] n881;
  wire [31:0] n882;
  wire n883;
  wire n886;
  wire [3:0] n888;
  wire n890;
  wire n892;
  wire n894;
  wire n895;
  wire n896;
  wire n897;
  wire n898;
  wire [7:0] n900;
  wire [7:0] n901;
  wire [15:0] n903;
  wire [15:0] n905;
  wire [3:0] n906;
  wire [31:0] n908;
  wire [31:0] n909;
  wire [31:0] n910;
  wire n911;
  wire n913;
  wire n914;
  wire [11:0] n915;
  wire [30:0] n916;
  wire [1:0] n917;
  wire n919;
  wire n921;
  wire [31:0] n923;
  wire n925;
  wire [31:0] n927;
  wire n929;
  wire n931;
  wire [31:0] n933;
  wire n935;
  wire [31:0] n937;
  wire n939;
  wire n941;
  wire n943;
  wire [7:0] n944;
  reg [31:0] n947;
  reg [1:0] n950;
  wire [31:0] n952;
  wire [1:0] n955;
  wire n960;
  wire [1:0] n1061;
  reg [1:0] n1062;
  wire [31:0] n1063;
  reg [31:0] n1064;
  wire [1:0] n1065;
  reg [1:0] n1066;
  reg n1067;
  reg n1068;
  reg [3:0] n1069;
  reg n1070;
  reg n1071;
  reg n1072;
  reg n1073;
  reg n1074;
  reg n1075;
  reg n1076;
  reg n1077;
  wire [31:0] n1078;
  reg [31:0] n1079;
  wire [31:0] n1080;
  reg [31:0] n1081;
  wire [3:0] n1082;
  reg [3:0] n1083;
  wire [7:0] n1084;
  reg [7:0] n1085;
  reg [7:0] n1086;
  reg [7:0] n1087;
  wire [15:0] n1088;
  reg [15:0] n1089;
  reg [15:0] n1090;
  wire [15:0] n1091;
  reg [15:0] n1092;
  reg [15:0] n1093;
  reg [3:0] n1094;
  wire [2:0] n1095;
  reg [2:0] n1096;
  reg [31:0] n1097;
  reg [31:0] n1098;
  reg [31:0] n1099;
  reg n1100;
  wire n1101;
  wire n1102;
  assign awready = n21; //(module output)
  assign wready = n24; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n1062; //(module output)
  assign arready = n25; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n1064; //(module output)
  assign rresp = n1066; //(module output)
  assign scl_o = n26; //(module output)
  assign scl_oe = scl_enable; //(module output)
  assign sda_o = n28; //(module output)
  assign sda_oe = sda_enable; //(module output)
  assign device_reset_n = n1067; //(module output)
  assign sample_observed = n1068; //(module output)
  assign high_observed = n34; //(module output)
  assign operation_observed = n37; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:21:9 */
  assign state = n1069; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:9 */
  assign have_a = n1070; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:16 */
  assign have_w = n1071; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:23 */
  assign bv = n1072; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:26 */
  assign rv = n1073; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:29 */
  assign active = n1074; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:36 */
  assign busy = n1075; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:41 */
  assign scl_enable = n1076; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:52 */
  assign sda_enable = n1077; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:9 */
  assign address = n1079; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:17 */
  assign data = n1081; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:59 */
  assign strobes = n1083; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:9 */
  assign tx = n1085; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:12 */
  assign rx = n1086; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:15 */
  assign shift_in = n1087; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:9 */
  assign divider = n1089; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:17 */
  assign ticks = n1090; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:23 */
  assign timeout = n1092; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:31 */
  assign age = n1093; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:9 */
  assign step = n1094; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:42 */
  assign operation = n1096; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:9 */
  assign terminal = n1097; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:18 */
  assign err = n1098; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:22 */
  assign completed = n1099; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:32 */
  assign status = n45; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:28:9 */
  assign nack = n1100; // (signal)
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
  assign n252 = ~n1101;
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:17 */
  assign n296 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:17 */
  assign n298 = $signed(n296) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:33 */
  assign n299 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:33 */
  assign n301 = n299 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:20 */
  assign n302 = n301 & n298;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:60 */
  assign n303 = shift_in[6:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:100:72 */
  assign n304 = {n303, sda_i};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n305 = n386 ? n304 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n306 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:16 */
  assign n308 = n306 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n309 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:32 */
  assign n311 = n309 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:102:19 */
  assign n312 = n311 & n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n313 = n392 ? sda_i : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n314 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:16 */
  assign n316 = $signed(n314) < $signed(32'b00000000000000000000000000001000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n317 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:22 */
  assign n319 = n317 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n320 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n322 = 32'b00000000000000000000000000000111 - n320;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n323 = n322[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:45 */
  assign n326 = sda_i != n1102;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:10 */
  assign n328 = n319 ? n326 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n329 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:34 */
  assign n331 = n329 == 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:46 */
  assign n333 = sda_i != 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:37 */
  assign n334 = n333 & n331;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n335 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:66 */
  assign n337 = n335 == 32'b00000000000000000000000000000101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:78 */
  assign n339 = sda_i != 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:69 */
  assign n340 = n339 & n337;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:106:53 */
  assign n341 = n334 | n340;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:104:9 */
  assign n342 = n316 ? n328 : n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n346 = n342 ? 4'b0000 : 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n349 = n382 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n351 = n342 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n354 = n342 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n357 = n385 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n359 = n342 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n361 = n390 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:29 */
  assign n362 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:29 */
  assign n364 = n362 == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:21 */
  assign n366 = n364 & 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:128 */
  assign n368 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:9 */
  assign n370 = n366 ? 4'b0000 : n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:9 */
  assign n372 = n366 ? 1'b0 : n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:110:9 */
  assign n374 = n366 ? 32'b00000000000000000000000000000010 : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n375 = n391 ? n368 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:111:25 */
  assign n377 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n380 = n295 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n381 = n295 ? n370 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n382 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n383 = n295 ? n372 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n384 = n295 ? n354 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n385 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n386 = n302 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n388 = n295 ? 16'b0000000000000000 : n377;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n389 = n295 ? n374 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n390 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n391 = n366 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n392 = n312 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n395 = n292 ? 1'b0 : n380;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n397 = n292 ? 4'b1011 : n381;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n398 = n292 ? active : n349;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n399 = n292 ? busy : n383;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n400 = n292 ? scl_enable : n384;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n401 = n292 ? sda_enable : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n402 = n292 ? shift_in : n305;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n404 = n292 ? 16'b0000000000000000 : n388;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n405 = n292 ? terminal : n389;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n406 = n292 ? err : n361;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n407 = n292 ? completed : n375;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n408 = n292 ? nack : n313;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:94:7 */
  assign n411 = state == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:16 */
  assign n412 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n413 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n415 = n413 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n416 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n418 = n416 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:25 */
  assign n419 = nack & n418;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:84 */
  assign n421 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n422 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n424 = n422 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:88 */
  assign n425 = n424 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n427 = n459 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n429 = n461 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n431 = n462 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n432 = n419 ? rx : n425;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n435 = n419 ? 32'b00000000000000000000000000000100 : 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n437 = n467 ? 32'b00000000000000000000000000000001 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n438 = n419 ? completed : n421;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n439 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n441 = n439 + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:20 */
  assign n442 = n441[3:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n445 = n415 ? 4'b0000 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n446 = n419 & n415;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n448 = n460 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n449 = n419 & n415;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n450 = n419 & n415;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n451 = n463 ? n432 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n453 = n415 ? ticks : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n454 = n415 ? step : n442;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n455 = n466 ? n435 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n456 = n419 & n415;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n457 = n468 ? n438 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n458 = n412 ? n445 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n459 = n446 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n460 = n415 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n461 = n449 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n462 = n450 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n463 = n415 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n464 = n412 ? n453 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n465 = n412 ? n454 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n466 = n415 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n467 = n456 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n468 = n415 & n412;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:112:7 */
  assign n470 = state == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  assign n471 = {n470, n411, n289, n281, n237, n213, n194, n188, n168, n157, n144, n123, n116, n96};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n474 = 1'b0;
      14'b01000000000000: n474 = n395;
      14'b00100000000000: n474 = 1'b0;
      14'b00010000000000: n474 = 1'b0;
      14'b00001000000000: n474 = 1'b0;
      14'b00000100000000: n474 = 1'b0;
      14'b00000010000000: n474 = 1'b0;
      14'b00000001000000: n474 = 1'b0;
      14'b00000000100000: n474 = 1'b0;
      14'b00000000010000: n474 = 1'b0;
      14'b00000000001000: n474 = 1'b0;
      14'b00000000000100: n474 = 1'b0;
      14'b00000000000010: n474 = 1'b0;
      14'b00000000000001: n474 = 1'b0;
      default: n474 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n476 = n458;
      14'b01000000000000: n476 = n397;
      14'b00100000000000: n476 = n285;
      14'b00010000000000: n476 = n270;
      14'b00001000000000: n476 = n221;
      14'b00000100000000: n476 = n208;
      14'b00000010000000: n476 = n190;
      14'b00000001000000: n476 = n176;
      14'b00000000100000: n476 = n160;
      14'b00000000010000: n476 = n151;
      14'b00000000001000: n476 = n139;
      14'b00000000000100: n476 = n119;
      14'b00000000000010: n476 = n104;
      14'b00000000000001: n476 = state;
      default: n476 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n478 = n427;
      14'b01000000000000: n478 = n398;
      14'b00100000000000: n478 = active;
      14'b00010000000000: n478 = active;
      14'b00001000000000: n478 = n223;
      14'b00000100000000: n478 = active;
      14'b00000010000000: n478 = active;
      14'b00000001000000: n478 = active;
      14'b00000000100000: n478 = n162;
      14'b00000000010000: n478 = active;
      14'b00000000001000: n478 = active;
      14'b00000000000100: n478 = active;
      14'b00000000000010: n478 = active;
      14'b00000000000001: n478 = active;
      default: n478 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n480 = n448;
      14'b01000000000000: n480 = n399;
      14'b00100000000000: n480 = busy;
      14'b00010000000000: n480 = busy;
      14'b00001000000000: n480 = n225;
      14'b00000100000000: n480 = busy;
      14'b00000010000000: n480 = busy;
      14'b00000001000000: n480 = busy;
      14'b00000000100000: n480 = n164;
      14'b00000000010000: n480 = busy;
      14'b00000000001000: n480 = busy;
      14'b00000000000100: n480 = busy;
      14'b00000000000010: n480 = busy;
      14'b00000000000001: n480 = busy;
      default: n480 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n482 = n429;
      14'b01000000000000: n482 = n400;
      14'b00100000000000: n482 = scl_enable;
      14'b00010000000000: n482 = n272;
      14'b00001000000000: n482 = scl_enable;
      14'b00000100000000: n482 = scl_enable;
      14'b00000010000000: n482 = scl_enable;
      14'b00000001000000: n482 = n178;
      14'b00000000100000: n482 = scl_enable;
      14'b00000000010000: n482 = n153;
      14'b00000000001000: n482 = scl_enable;
      14'b00000000000100: n482 = scl_enable;
      14'b00000000000010: n482 = n106;
      14'b00000000000001: n482 = scl_enable;
      default: n482 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n484 = n431;
      14'b01000000000000: n484 = n401;
      14'b00100000000000: n484 = sda_enable;
      14'b00010000000000: n484 = n277;
      14'b00001000000000: n484 = sda_enable;
      14'b00000100000000: n484 = n209;
      14'b00000010000000: n484 = sda_enable;
      14'b00000001000000: n484 = n184;
      14'b00000000100000: n484 = sda_enable;
      14'b00000000010000: n484 = sda_enable;
      14'b00000000001000: n484 = n140;
      14'b00000000000100: n484 = sda_enable;
      14'b00000000000010: n484 = n112;
      14'b00000000000001: n484 = sda_enable;
      default: n484 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n486 = n451;
      14'b01000000000000: n486 = rx;
      14'b00100000000000: n486 = rx;
      14'b00010000000000: n486 = rx;
      14'b00001000000000: n486 = rx;
      14'b00000100000000: n486 = rx;
      14'b00000010000000: n486 = rx;
      14'b00000001000000: n486 = rx;
      14'b00000000100000: n486 = rx;
      14'b00000000010000: n486 = rx;
      14'b00000000001000: n486 = rx;
      14'b00000000000100: n486 = rx;
      14'b00000000000010: n486 = rx;
      14'b00000000000001: n486 = rx;
      default: n486 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n488 = shift_in;
      14'b01000000000000: n488 = n402;
      14'b00100000000000: n488 = shift_in;
      14'b00010000000000: n488 = shift_in;
      14'b00001000000000: n488 = shift_in;
      14'b00000100000000: n488 = shift_in;
      14'b00000010000000: n488 = shift_in;
      14'b00000001000000: n488 = shift_in;
      14'b00000000100000: n488 = shift_in;
      14'b00000000010000: n488 = shift_in;
      14'b00000000001000: n488 = shift_in;
      14'b00000000000100: n488 = shift_in;
      14'b00000000000010: n488 = shift_in;
      14'b00000000000001: n488 = shift_in;
      default: n488 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n490 = n464;
      14'b01000000000000: n490 = n404;
      14'b00100000000000: n490 = n287;
      14'b00010000000000: n490 = n279;
      14'b00001000000000: n490 = n234;
      14'b00000100000000: n490 = n211;
      14'b00000010000000: n490 = n192;
      14'b00000001000000: n490 = n186;
      14'b00000000100000: n490 = ticks;
      14'b00000000010000: n490 = n155;
      14'b00000000001000: n490 = n142;
      14'b00000000000100: n490 = n121;
      14'b00000000000010: n490 = n114;
      14'b00000000000001: n490 = ticks;
      default: n490 = 16'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n492 = n465;
      14'b01000000000000: n492 = step;
      14'b00100000000000: n492 = step;
      14'b00010000000000: n492 = step;
      14'b00001000000000: n492 = step;
      14'b00000100000000: n492 = step;
      14'b00000010000000: n492 = step;
      14'b00000001000000: n492 = step;
      14'b00000000100000: n492 = step;
      14'b00000000010000: n492 = step;
      14'b00000000001000: n492 = step;
      14'b00000000000100: n492 = step;
      14'b00000000000010: n492 = step;
      14'b00000000000001: n492 = step;
      default: n492 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n494 = n455;
      14'b01000000000000: n494 = n405;
      14'b00100000000000: n494 = terminal;
      14'b00010000000000: n494 = terminal;
      14'b00001000000000: n494 = n229;
      14'b00000100000000: n494 = terminal;
      14'b00000010000000: n494 = terminal;
      14'b00000001000000: n494 = terminal;
      14'b00000000100000: n494 = n166;
      14'b00000000010000: n494 = terminal;
      14'b00000000001000: n494 = terminal;
      14'b00000000000100: n494 = terminal;
      14'b00000000000010: n494 = terminal;
      14'b00000000000001: n494 = terminal;
      default: n494 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n496 = n437;
      14'b01000000000000: n496 = n406;
      14'b00100000000000: n496 = err;
      14'b00010000000000: n496 = err;
      14'b00001000000000: n496 = err;
      14'b00000100000000: n496 = err;
      14'b00000010000000: n496 = err;
      14'b00000001000000: n496 = err;
      14'b00000000100000: n496 = err;
      14'b00000000010000: n496 = err;
      14'b00000000001000: n496 = err;
      14'b00000000000100: n496 = err;
      14'b00000000000010: n496 = err;
      14'b00000000000001: n496 = err;
      default: n496 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n498 = n457;
      14'b01000000000000: n498 = n407;
      14'b00100000000000: n498 = completed;
      14'b00010000000000: n498 = completed;
      14'b00001000000000: n498 = completed;
      14'b00000100000000: n498 = completed;
      14'b00000010000000: n498 = completed;
      14'b00000001000000: n498 = completed;
      14'b00000000100000: n498 = completed;
      14'b00000000010000: n498 = completed;
      14'b00000000001000: n498 = completed;
      14'b00000000000100: n498 = completed;
      14'b00000000000010: n498 = completed;
      14'b00000000000001: n498 = completed;
      default: n498 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n471)
      14'b10000000000000: n500 = nack;
      14'b01000000000000: n500 = n408;
      14'b00100000000000: n500 = nack;
      14'b00010000000000: n500 = nack;
      14'b00001000000000: n500 = nack;
      14'b00000100000000: n500 = nack;
      14'b00000010000000: n500 = nack;
      14'b00000001000000: n500 = nack;
      14'b00000000100000: n500 = nack;
      14'b00000000010000: n500 = nack;
      14'b00000000001000: n500 = nack;
      14'b00000000000100: n500 = nack;
      14'b00000000000010: n500 = nack;
      14'b00000000000001: n500 = nack;
      default: n500 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n504 = n92 ? 1'b0 : n474;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n506 = n92 ? 4'b0000 : n476;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n508 = n92 ? 1'b0 : n478;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n510 = n92 ? 1'b0 : n480;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n512 = n92 ? 1'b0 : n482;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n514 = n92 ? 1'b0 : n484;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n515 = n92 ? rx : n486;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n516 = n92 ? shift_in : n488;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n517 = n92 ? ticks : n490;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n518 = n92 ? age : n94;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n519 = n92 ? step : n492;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n521 = n92 ? 32'b00000000000000000000000000000100 : n494;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n523 = n92 ? 32'b00000000000000000000000000000011 : n496;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n524 = n92 ? completed : n498;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n525 = n92 ? nack : n500;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n528 = n89 ? 1'b0 : n504;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n530 = n89 ? 4'b0000 : n506;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n532 = n89 ? 1'b0 : n508;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n534 = n89 ? 1'b0 : n510;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n536 = n89 ? 1'b0 : n512;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n538 = n89 ? 1'b0 : n514;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n539 = n89 ? rx : n515;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n540 = n89 ? shift_in : n516;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n541 = n89 ? ticks : n517;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n542 = n89 ? age : n518;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n543 = n89 ? step : n519;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n545 = n89 ? 32'b00000000000000000000000000000100 : n521;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n547 = n89 ? 32'b00000000000000000000000000000010 : n523;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n548 = n89 ? completed : n524;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n549 = n89 ? nack : n525;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n552 = n84 ? n528 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n554 = n84 ? n530 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n555 = n84 ? n532 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n556 = n84 ? n534 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n557 = n84 ? n536 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n558 = n84 ? n538 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n559 = n84 ? n539 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n560 = n84 ? n540 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n561 = n84 ? n541 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n562 = n84 ? n542 : age;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n563 = n84 ? n543 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n564 = n84 ? n545 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n565 = n84 ? n547 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n566 = n84 ? n548 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n567 = n84 ? n549 : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:14 */
  assign n569 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:4 */
  assign n571 = n569 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:14 */
  assign n572 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:4 */
  assign n574 = n572 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:29 */
  assign n575 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:19 */
  assign n576 = n575 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:40 */
  assign n577 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:34 */
  assign n578 = n577 & n576;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:4 */
  assign n580 = n578 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:28 */
  assign n582 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:18 */
  assign n583 = n582 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:39 */
  assign n584 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:33 */
  assign n585 = n584 & n583;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:4 */
  assign n587 = n585 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:18 */
  assign n590 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:39 */
  assign n591 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:33 */
  assign n592 = n591 & n590;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:84 */
  assign n593 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:57 */
  assign n594 = {19'b0, n593};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:15 */
  assign n595 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:27 */
  assign n597 = n595 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:18 */
  assign n599 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:14 */
  assign n601 = data == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:17 */
  assign n603 = data == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:17 */
  assign n605 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n608 = active ? 4'b0001 : 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n611 = active ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n613 = active ? n558 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:42 */
  assign n615 = $unsigned(data) >= $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:24 */
  assign n616 = n615 & active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:64 */
  assign n618 = $unsigned(data) <= $unsigned(32'b00000000000000000000000000000101);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:46 */
  assign n619 = n618 & n616;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:136 */
  assign n620 = data[3:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:112 */
  assign n622 = n620[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:15 */
  assign n624 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n627 = n624 ? 4'b0110 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n629 = n624 ? n560 : 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n631 = n624 ? n563 : 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n633 = n624 ? n567 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n636 = n619 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n637 = n619 ? n627 : n554;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n639 = n619 ? 1'b1 : n556;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n641 = n619 ? 1'b1 : n557;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n642 = n619 ? n629 : n560;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n644 = n619 ? 16'b0000000000000000 : n561;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n646 = n619 ? 16'b0000000000000000 : n562;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n647 = n619 ? n631 : n563;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n648 = n619 ? n622 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n650 = n619 ? 32'b00000000000000000000000000000000 : n564;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n653 = n619 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n654 = n619 ? n633 : n567;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n656 = n605 ? 2'b00 : n636;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n657 = n605 ? n608 : n637;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n659 = n605 ? 1'b1 : n639;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n660 = n605 ? n611 : n641;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n661 = n605 ? n613 : n558;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n662 = n605 ? n560 : n642;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n664 = n605 ? 16'b0000000000000000 : n644;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n666 = n605 ? 16'b0000000000000000 : n646;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n667 = n605 ? n563 : n647;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n669 = n605 ? 3'b001 : n648;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n671 = n605 ? 32'b00000000000000000000000000000000 : n650;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n673 = n605 ? 32'b00000000000000000000000000000000 : n653;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n674 = n605 ? n567 : n654;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n676 = n603 ? 2'b00 : n656;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n677 = n603 ? n554 : n657;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n678 = n603 ? n556 : n659;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n679 = n603 ? n557 : n660;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n680 = n603 ? n558 : n661;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n681 = n603 ? n560 : n662;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n682 = n603 ? n561 : n664;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n683 = n603 ? n562 : n666;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n684 = n603 ? n563 : n667;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n685 = n603 ? operation : n669;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n687 = n603 ? 32'b00000000000000000000000000000000 : n671;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n689 = n603 ? 32'b00000000000000000000000000000000 : n673;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n690 = n603 ? n567 : n674;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n692 = busy ? 2'b10 : n676;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n693 = busy ? n554 : n677;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n694 = busy ? n556 : n678;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n695 = busy ? n557 : n679;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n696 = busy ? n558 : n680;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n697 = busy ? n560 : n681;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n698 = busy ? n561 : n682;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n699 = busy ? n562 : n683;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n700 = busy ? n563 : n684;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n701 = busy ? operation : n685;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n702 = busy ? n564 : n687;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n704 = busy ? 32'b00000000000000000000000000000100 : n689;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n705 = busy ? n567 : n690;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n707 = n80 ? 2'b00 : n692;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n710 = n80 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n712 = n80 ? 4'b0000 : n693;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n714 = n80 ? 1'b0 : n555;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n716 = n80 ? 1'b0 : n694;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n718 = n80 ? 1'b0 : n695;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n720 = n80 ? 1'b0 : n696;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n721 = n80 ? n560 : n697;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n722 = n80 ? n561 : n698;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n723 = n80 ? n562 : n699;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n724 = n80 ? n563 : n700;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n725 = n80 ? operation : n701;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n727 = n80 ? 32'b00000000000000000000000000001000 : n702;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n729 = n80 ? 32'b00000000000000000000000000000000 : n704;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n730 = n80 ? n567 : n705;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n732 = n601 ? 2'b00 : n707;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n734 = n601 ? 1'b0 : n710;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n736 = n601 ? 4'b0000 : n712;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n738 = n601 ? 1'b0 : n714;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n740 = n601 ? 1'b0 : n716;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n742 = n601 ? 1'b0 : n718;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n744 = n601 ? 1'b0 : n720;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n746 = n601 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n748 = n601 ? 8'b00000000 : n559;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n750 = n601 ? 8'b00000000 : n721;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n752 = n601 ? 16'b0000000000000100 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n754 = n601 ? 16'b0000000000000000 : n722;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n756 = n601 ? 16'b0001000000000000 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n758 = n601 ? 16'b0000000000000000 : n723;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n760 = n601 ? 4'b0000 : n724;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n762 = n601 ? 3'b000 : n725;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n764 = n601 ? 32'b00000000000000000000000000000000 : n727;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n766 = n601 ? 32'b00000000000000000000000000000000 : n729;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n768 = n601 ? 32'b00000000000000000000000000000000 : n566;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n770 = n601 ? 1'b0 : n730;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:133:6 */
  assign n772 = n594 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:48 */
  assign n774 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:31 */
  assign n775 = busy | n774;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:100 */
  assign n776 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n779 = n775 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n780 = n775 ? tx : n776;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n782 = n775 ? 32'b00000000000000000000000000000100 : n565;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:6 */
  assign n784 = n594 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:53 */
  assign n786 = $unsigned(data) < $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:36 */
  assign n787 = busy | n786;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:73 */
  assign n789 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:56 */
  assign n790 = n787 | n789;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:141 */
  assign n791 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n794 = n790 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n795 = n790 ? divider : n791;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n797 = n790 ? 32'b00000000000000000000000000000100 : n565;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:6 */
  assign n799 = n594 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:53 */
  assign n801 = $unsigned(data) < $unsigned(32'b00000000000000000000000000010000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:36 */
  assign n802 = busy | n801;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:74 */
  assign n804 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:57 */
  assign n805 = n802 | n804;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:142 */
  assign n806 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n809 = n805 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n810 = n805 ? timeout : n806;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n812 = n805 ? 32'b00000000000000000000000000000100 : n565;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:6 */
  assign n814 = n594 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  assign n815 = {n814, n799, n784, n772};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n817 = n809;
      4'b0100: n817 = n794;
      4'b0010: n817 = n779;
      4'b0001: n817 = n732;
      default: n817 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n819 = 1'b1;
      4'b0100: n819 = 1'b1;
      4'b0010: n819 = 1'b1;
      4'b0001: n819 = n734;
      default: n819 = 1'b1;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n820 = n554;
      4'b0100: n820 = n554;
      4'b0010: n820 = n554;
      4'b0001: n820 = n736;
      default: n820 = n554;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n821 = n555;
      4'b0100: n821 = n555;
      4'b0010: n821 = n555;
      4'b0001: n821 = n738;
      default: n821 = n555;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n822 = n556;
      4'b0100: n822 = n556;
      4'b0010: n822 = n556;
      4'b0001: n822 = n740;
      default: n822 = n556;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n823 = n557;
      4'b0100: n823 = n557;
      4'b0010: n823 = n557;
      4'b0001: n823 = n742;
      default: n823 = n557;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n824 = n558;
      4'b0100: n824 = n558;
      4'b0010: n824 = n558;
      4'b0001: n824 = n744;
      default: n824 = n558;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n825 = tx;
      4'b0100: n825 = tx;
      4'b0010: n825 = n780;
      4'b0001: n825 = n746;
      default: n825 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n826 = n559;
      4'b0100: n826 = n559;
      4'b0010: n826 = n559;
      4'b0001: n826 = n748;
      default: n826 = n559;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n827 = n560;
      4'b0100: n827 = n560;
      4'b0010: n827 = n560;
      4'b0001: n827 = n750;
      default: n827 = n560;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n828 = divider;
      4'b0100: n828 = n795;
      4'b0010: n828 = divider;
      4'b0001: n828 = n752;
      default: n828 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n829 = n561;
      4'b0100: n829 = n561;
      4'b0010: n829 = n561;
      4'b0001: n829 = n754;
      default: n829 = n561;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n830 = n810;
      4'b0100: n830 = timeout;
      4'b0010: n830 = timeout;
      4'b0001: n830 = n756;
      default: n830 = timeout;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n831 = n562;
      4'b0100: n831 = n562;
      4'b0010: n831 = n562;
      4'b0001: n831 = n758;
      default: n831 = n562;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n832 = n563;
      4'b0100: n832 = n563;
      4'b0010: n832 = n563;
      4'b0001: n832 = n760;
      default: n832 = n563;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n833 = operation;
      4'b0100: n833 = operation;
      4'b0010: n833 = operation;
      4'b0001: n833 = n762;
      default: n833 = operation;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n834 = n564;
      4'b0100: n834 = n564;
      4'b0010: n834 = n564;
      4'b0001: n834 = n764;
      default: n834 = n564;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n835 = n812;
      4'b0100: n835 = n797;
      4'b0010: n835 = n782;
      4'b0001: n835 = n766;
      default: n835 = n565;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n836 = n566;
      4'b0100: n836 = n566;
      4'b0010: n836 = n566;
      4'b0001: n836 = n768;
      default: n836 = n566;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n815)
      4'b1000: n837 = n567;
      4'b0100: n837 = n567;
      4'b0010: n837 = n567;
      4'b0001: n837 = n770;
      default: n837 = n567;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n839 = n599 ? 2'b10 : n817;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n841 = n599 ? 1'b1 : n819;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n842 = n599 ? n554 : n820;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n843 = n599 ? n555 : n821;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n844 = n599 ? n556 : n822;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n845 = n599 ? n557 : n823;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n846 = n599 ? n558 : n824;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n847 = n599 ? tx : n825;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n848 = n599 ? n559 : n826;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n849 = n599 ? n560 : n827;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n850 = n599 ? divider : n828;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n851 = n599 ? n561 : n829;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n852 = n599 ? timeout : n830;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n853 = n599 ? n562 : n831;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n854 = n599 ? n563 : n832;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n855 = n599 ? operation : n833;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n856 = n599 ? n564 : n834;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n858 = n599 ? 32'b00000000000000000000000000000100 : n835;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n859 = n599 ? n566 : n836;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n860 = n599 ? n567 : n837;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n862 = n597 ? 2'b11 : n839;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n865 = n597 ? 1'b1 : n841;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n866 = n597 ? n554 : n842;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n867 = n597 ? n555 : n843;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n868 = n597 ? n556 : n844;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n869 = n597 ? n557 : n845;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n870 = n597 ? n558 : n846;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n871 = n597 ? tx : n847;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n872 = n597 ? n559 : n848;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n873 = n597 ? n560 : n849;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n874 = n597 ? divider : n850;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n875 = n597 ? n561 : n851;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n876 = n597 ? timeout : n852;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n877 = n597 ? n562 : n853;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n878 = n597 ? n563 : n854;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n879 = n597 ? operation : n855;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n880 = n597 ? n564 : n856;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n881 = n597 ? n565 : n858;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n882 = n597 ? n566 : n859;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n883 = n597 ? n567 : n860;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n886 = n592 ? n865 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n888 = n592 ? n866 : n554;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n890 = n592 ? 1'b0 : n580;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n892 = n592 ? 1'b0 : n587;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n894 = n592 ? 1'b1 : n571;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n895 = n592 ? n867 : n555;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n896 = n592 ? n868 : n556;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n897 = n592 ? n869 : n557;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n898 = n592 ? n870 : n558;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n900 = n592 ? n872 : n559;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n901 = n592 ? n873 : n560;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n903 = n592 ? n875 : n561;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n905 = n592 ? n877 : n562;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n906 = n592 ? n878 : n563;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n908 = n592 ? n880 : n564;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n909 = n592 ? n881 : n565;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n910 = n592 ? n882 : n566;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n911 = n592 ? n883 : n567;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:25 */
  assign n913 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:19 */
  assign n914 = n913 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:80 */
  assign n915 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:54 */
  assign n916 = {19'b0, n915};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:14 */
  assign n917 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:26 */
  assign n919 = n917 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:6 */
  assign n921 = n916 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:68 */
  assign n923 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:39 */
  assign n925 = n916 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:101 */
  assign n927 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:72 */
  assign n929 = n916 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:6 */
  assign n931 = n916 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:69 */
  assign n933 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:37 */
  assign n935 = n916 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:38 */
  assign n937 = {16'b0000000000000000, timeout};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:6 */
  assign n939 = n916 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:65 */
  assign n941 = n916 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:98 */
  assign n943 = n916 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  assign n944 = {n943, n941, n939, n935, n931, n929, n925, n921};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n944)
      8'b10000000: n947 = err;
      8'b01000000: n947 = completed;
      8'b00100000: n947 = n937;
      8'b00010000: n947 = n933;
      8'b00001000: n947 = status;
      8'b00000100: n947 = n927;
      8'b00000010: n947 = n923;
      8'b00000001: n947 = 32'b01010110010010010011001000110001;
      default: n947 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n944)
      8'b10000000: n950 = 2'b00;
      8'b01000000: n950 = 2'b00;
      8'b00100000: n950 = 2'b00;
      8'b00010000: n950 = 2'b00;
      8'b00001000: n950 = 2'b00;
      8'b00000100: n950 = 2'b00;
      8'b00000010: n950 = 2'b00;
      8'b00000001: n950 = 2'b00;
      default: n950 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n952 = n919 ? 32'b00000000000000000000000000000000 : n947;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n955 = n919 ? 2'b11 : n950;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:4 */
  assign n960 = n914 ? 1'b1 : n574;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1061 = n592 ? n862 : n1062;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1062 <= 2'b00;
    else
      n1062 <= n1061;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1063 = n914 ? n952 : n1064;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1064 <= 32'b00000000000000000000000000000000;
    else
      n1064 <= n1063;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1065 = n914 ? n955 : n1066;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1066 <= 2'b00;
    else
      n1066 <= n1065;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1067 <= 1'b0;
    else
      n1067 <= n886;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1068 <= 1'b0;
    else
      n1068 <= n552;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1069 <= 4'b0000;
    else
      n1069 <= n888;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1070 <= 1'b0;
    else
      n1070 <= n890;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1071 <= 1'b0;
    else
      n1071 <= n892;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1072 <= 1'b0;
    else
      n1072 <= n894;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1073 <= 1'b0;
    else
      n1073 <= n960;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1074 <= 1'b0;
    else
      n1074 <= n895;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1075 <= 1'b0;
    else
      n1075 <= n896;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1076 <= 1'b0;
    else
      n1076 <= n897;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1077 <= 1'b0;
    else
      n1077 <= n898;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1078 = n578 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1079 <= 32'b00000000000000000000000000000000;
    else
      n1079 <= n1078;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1080 = n585 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1081 <= 32'b00000000000000000000000000000000;
    else
      n1081 <= n1080;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1082 = n585 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1083 <= 4'b0000;
    else
      n1083 <= n1082;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1084 = n592 ? n871 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1085 <= 8'b00000000;
    else
      n1085 <= n1084;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1086 <= 8'b00000000;
    else
      n1086 <= n900;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1087 <= 8'b00000000;
    else
      n1087 <= n901;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1088 = n592 ? n874 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1089 <= 16'b0000000000000100;
    else
      n1089 <= n1088;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1090 <= 16'b0000000000000000;
    else
      n1090 <= n903;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1091 = n592 ? n876 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1092 <= 16'b0001000000000000;
    else
      n1092 <= n1091;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1093 <= 16'b0000000000000000;
    else
      n1093 <= n905;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1094 <= 4'b0000;
    else
      n1094 <= n906;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1095 = n592 ? n879 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1096 <= 3'b000;
    else
      n1096 <= n1095;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1097 <= 32'b00000000000000000000000000000000;
    else
      n1097 <= n908;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1098 <= 32'b00000000000000000000000000000000;
    else
      n1098 <= n909;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1099 <= 32'b00000000000000000000000000000000;
    else
      n1099 <= n910;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1100 <= 1'b0;
    else
      n1100 <= n911;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n1101 = tx[n249 * 1 +: 1]; //(Bmux)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n1102 = tx[n323 * 1 +: 1]; //(Bmux)
endmodule

