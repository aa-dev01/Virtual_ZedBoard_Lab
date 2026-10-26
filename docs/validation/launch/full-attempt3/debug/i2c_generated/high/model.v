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
  wire [15:0] n363;
  wire n366;
  wire [3:0] n367;
  wire n368;
  wire n369;
  wire n370;
  wire n371;
  wire n372;
  wire [15:0] n374;
  wire n375;
  wire n376;
  wire n377;
  wire n380;
  wire [3:0] n382;
  wire n383;
  wire n384;
  wire n385;
  wire n386;
  wire [7:0] n387;
  wire [15:0] n389;
  wire [31:0] n390;
  wire [31:0] n391;
  wire n392;
  wire n395;
  wire n396;
  wire [31:0] n397;
  wire n399;
  wire [31:0] n400;
  wire n402;
  wire n403;
  wire [31:0] n405;
  wire [31:0] n406;
  wire n408;
  wire [7:0] n409;
  wire n411;
  wire n413;
  wire n415;
  wire [7:0] n416;
  wire [31:0] n419;
  wire [31:0] n421;
  wire [31:0] n422;
  wire [31:0] n423;
  wire [31:0] n425;
  wire [3:0] n426;
  wire [3:0] n429;
  wire n430;
  wire n432;
  wire n433;
  wire n434;
  wire [7:0] n435;
  wire [15:0] n437;
  wire [3:0] n438;
  wire [31:0] n439;
  wire n440;
  wire [31:0] n441;
  wire [3:0] n442;
  wire n443;
  wire n444;
  wire n445;
  wire n446;
  wire n447;
  wire [15:0] n448;
  wire [3:0] n449;
  wire n450;
  wire n451;
  wire n452;
  wire n454;
  wire [13:0] n455;
  reg n458;
  reg [3:0] n460;
  reg n462;
  reg n464;
  reg n466;
  reg n468;
  reg [7:0] n470;
  reg [7:0] n472;
  reg [15:0] n474;
  reg [3:0] n476;
  reg [31:0] n478;
  reg [31:0] n480;
  reg [31:0] n482;
  reg n484;
  wire n488;
  wire [3:0] n490;
  wire n492;
  wire n494;
  wire n496;
  wire n498;
  wire [7:0] n499;
  wire [7:0] n500;
  wire [15:0] n501;
  wire [15:0] n502;
  wire [3:0] n503;
  wire [31:0] n505;
  wire [31:0] n507;
  wire [31:0] n508;
  wire n509;
  wire n512;
  wire [3:0] n514;
  wire n516;
  wire n518;
  wire n520;
  wire n522;
  wire [7:0] n523;
  wire [7:0] n524;
  wire [15:0] n525;
  wire [15:0] n526;
  wire [3:0] n527;
  wire [31:0] n529;
  wire [31:0] n531;
  wire [31:0] n532;
  wire n533;
  wire n536;
  wire [3:0] n538;
  wire n539;
  wire n540;
  wire n541;
  wire n542;
  wire [7:0] n543;
  wire [7:0] n544;
  wire [15:0] n545;
  wire [15:0] n546;
  wire [3:0] n547;
  wire [31:0] n548;
  wire [31:0] n549;
  wire [31:0] n550;
  wire n551;
  wire n553;
  wire n555;
  wire n556;
  wire n558;
  wire n559;
  wire n560;
  wire n561;
  wire n562;
  wire n564;
  wire n566;
  wire n567;
  wire n568;
  wire n569;
  wire n571;
  wire n574;
  wire n575;
  wire n576;
  wire [11:0] n577;
  wire [30:0] n578;
  wire [1:0] n579;
  wire n581;
  wire n583;
  wire n585;
  wire n587;
  wire n589;
  wire [3:0] n592;
  wire n595;
  wire n597;
  wire n599;
  wire n600;
  wire n602;
  wire n603;
  wire [3:0] n604;
  wire [2:0] n606;
  wire n608;
  wire [3:0] n611;
  wire [7:0] n613;
  wire [3:0] n615;
  wire n617;
  wire [1:0] n620;
  wire [3:0] n621;
  wire n623;
  wire n625;
  wire [7:0] n626;
  wire [15:0] n628;
  wire [15:0] n630;
  wire [3:0] n631;
  wire [2:0] n632;
  wire [31:0] n634;
  wire [31:0] n637;
  wire n638;
  wire [1:0] n640;
  wire [3:0] n641;
  wire n643;
  wire n644;
  wire n645;
  wire [7:0] n646;
  wire [15:0] n648;
  wire [15:0] n650;
  wire [3:0] n651;
  wire [2:0] n653;
  wire [31:0] n655;
  wire [31:0] n657;
  wire n658;
  wire [1:0] n660;
  wire [3:0] n661;
  wire n662;
  wire n663;
  wire n664;
  wire [7:0] n665;
  wire [15:0] n666;
  wire [15:0] n667;
  wire [3:0] n668;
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
  wire [31:0] n686;
  wire [31:0] n688;
  wire n689;
  wire [1:0] n691;
  wire n694;
  wire [3:0] n696;
  wire n698;
  wire n700;
  wire n702;
  wire n704;
  wire [7:0] n705;
  wire [15:0] n706;
  wire [15:0] n707;
  wire [3:0] n708;
  wire [2:0] n709;
  wire [31:0] n711;
  wire [31:0] n713;
  wire n714;
  wire [1:0] n716;
  wire n718;
  wire [3:0] n720;
  wire n722;
  wire n724;
  wire n726;
  wire n728;
  wire [7:0] n730;
  wire [7:0] n732;
  wire [7:0] n734;
  wire [15:0] n736;
  wire [15:0] n738;
  wire [15:0] n740;
  wire [15:0] n742;
  wire [3:0] n744;
  wire [2:0] n746;
  wire [31:0] n748;
  wire [31:0] n750;
  wire [31:0] n752;
  wire n754;
  wire n756;
  wire n758;
  wire n759;
  wire [7:0] n760;
  wire [1:0] n763;
  wire [7:0] n764;
  wire [31:0] n766;
  wire n768;
  wire n770;
  wire n771;
  wire n773;
  wire n774;
  wire [15:0] n775;
  wire [1:0] n778;
  wire [15:0] n779;
  wire [31:0] n781;
  wire n783;
  wire n785;
  wire n786;
  wire n788;
  wire n789;
  wire [15:0] n790;
  wire [1:0] n793;
  wire [15:0] n794;
  wire [31:0] n796;
  wire n798;
  wire [3:0] n799;
  reg [1:0] n801;
  reg n803;
  reg [3:0] n804;
  reg n805;
  reg n806;
  reg n807;
  reg n808;
  reg [7:0] n809;
  reg [7:0] n810;
  reg [7:0] n811;
  reg [15:0] n812;
  reg [15:0] n813;
  reg [15:0] n814;
  reg [15:0] n815;
  reg [3:0] n816;
  reg [2:0] n817;
  reg [31:0] n818;
  reg [31:0] n819;
  reg [31:0] n820;
  reg n821;
  wire [1:0] n823;
  wire n825;
  wire [3:0] n826;
  wire n827;
  wire n828;
  wire n829;
  wire n830;
  wire [7:0] n831;
  wire [7:0] n832;
  wire [7:0] n833;
  wire [15:0] n834;
  wire [15:0] n835;
  wire [15:0] n836;
  wire [15:0] n837;
  wire [3:0] n838;
  wire [2:0] n839;
  wire [31:0] n840;
  wire [31:0] n842;
  wire [31:0] n843;
  wire n844;
  wire [1:0] n846;
  wire n849;
  wire [3:0] n850;
  wire n851;
  wire n852;
  wire n853;
  wire n854;
  wire [7:0] n855;
  wire [7:0] n856;
  wire [7:0] n857;
  wire [15:0] n858;
  wire [15:0] n859;
  wire [15:0] n860;
  wire [15:0] n861;
  wire [3:0] n862;
  wire [2:0] n863;
  wire [31:0] n864;
  wire [31:0] n865;
  wire [31:0] n866;
  wire n867;
  wire n870;
  wire [3:0] n872;
  wire n874;
  wire n876;
  wire n878;
  wire n879;
  wire n880;
  wire n881;
  wire n882;
  wire [7:0] n884;
  wire [7:0] n885;
  wire [15:0] n887;
  wire [15:0] n889;
  wire [3:0] n890;
  wire [31:0] n892;
  wire [31:0] n893;
  wire [31:0] n894;
  wire n895;
  wire n897;
  wire n898;
  wire [11:0] n899;
  wire [30:0] n900;
  wire [1:0] n901;
  wire n903;
  wire n905;
  wire [31:0] n907;
  wire n909;
  wire [31:0] n911;
  wire n913;
  wire n915;
  wire [31:0] n917;
  wire n919;
  wire [31:0] n921;
  wire n923;
  wire n925;
  wire n927;
  wire [7:0] n928;
  reg [31:0] n931;
  reg [1:0] n934;
  wire [31:0] n936;
  wire [1:0] n939;
  wire n944;
  wire [1:0] n1045;
  reg [1:0] n1046;
  wire [31:0] n1047;
  reg [31:0] n1048;
  wire [1:0] n1049;
  reg [1:0] n1050;
  reg n1051;
  reg n1052;
  reg [3:0] n1053;
  reg n1054;
  reg n1055;
  reg n1056;
  reg n1057;
  reg n1058;
  reg n1059;
  reg n1060;
  reg n1061;
  wire [31:0] n1062;
  reg [31:0] n1063;
  wire [31:0] n1064;
  reg [31:0] n1065;
  wire [3:0] n1066;
  reg [3:0] n1067;
  wire [7:0] n1068;
  reg [7:0] n1069;
  reg [7:0] n1070;
  reg [7:0] n1071;
  wire [15:0] n1072;
  reg [15:0] n1073;
  reg [15:0] n1074;
  wire [15:0] n1075;
  reg [15:0] n1076;
  reg [15:0] n1077;
  reg [3:0] n1078;
  wire [2:0] n1079;
  reg [2:0] n1080;
  reg [31:0] n1081;
  reg [31:0] n1082;
  reg [31:0] n1083;
  reg n1084;
  wire n1085;
  wire n1086;
  assign awready = n21; //(module output)
  assign wready = n24; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n1046; //(module output)
  assign arready = n25; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n1048; //(module output)
  assign rresp = n1050; //(module output)
  assign scl_o = n26; //(module output)
  assign scl_oe = scl_enable; //(module output)
  assign sda_o = n28; //(module output)
  assign sda_oe = sda_enable; //(module output)
  assign device_reset_n = n1051; //(module output)
  assign sample_observed = n1052; //(module output)
  assign high_observed = n34; //(module output)
  assign operation_observed = n37; //(module output)
  assign status_observed = status; //(module output)
  assign count_observed = completed; //(module output)
  assign error_observed = err; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:21:9 */
  assign state = n1053; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:9 */
  assign have_a = n1054; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:16 */
  assign have_w = n1055; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:23 */
  assign bv = n1056; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:26 */
  assign rv = n1057; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:29 */
  assign active = n1058; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:36 */
  assign busy = n1059; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:41 */
  assign scl_enable = n1060; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:22:52 */
  assign sda_enable = n1061; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:9 */
  assign address = n1063; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:17 */
  assign data = n1065; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:23:59 */
  assign strobes = n1067; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:9 */
  assign tx = n1069; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:12 */
  assign rx = n1070; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:24:15 */
  assign shift_in = n1071; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:9 */
  assign divider = n1073; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:17 */
  assign ticks = n1074; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:23 */
  assign timeout = n1076; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:25:31 */
  assign age = n1077; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:9 */
  assign step = n1078; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:26:42 */
  assign operation = n1080; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:9 */
  assign terminal = n1081; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:18 */
  assign err = n1082; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:22 */
  assign completed = n1083; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:27:32 */
  assign status = n45; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:28:9 */
  assign nack = n1084; // (signal)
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
  assign n28 = 1'b1 ? sda_enable : 1'b0;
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
  assign n252 = ~n1085;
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
  assign n305 = n372 ? n304 : shift_in;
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
  assign n313 = n377 ? sda_i : nack;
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
  assign n326 = sda_i != n1086;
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
  assign n349 = n368 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n351 = n369 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:107:9 */
  assign n354 = n342 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n357 = n371 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n359 = n375 ? 32'b00000000000000000000000000000100 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n361 = n376 ? 32'b00000000000000000000000000000010 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:111:25 */
  assign n363 = ticks + 16'b0000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n366 = n295 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n367 = n295 ? n346 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n368 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n369 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n370 = n295 ? n354 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n371 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n372 = n302 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n374 = n295 ? 16'b0000000000000000 : n363;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n375 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n376 = n342 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:96:8 */
  assign n377 = n312 & n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n380 = n292 ? 1'b0 : n366;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n382 = n292 ? 4'b1011 : n367;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n383 = n292 ? active : n349;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n384 = n292 ? busy : n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n385 = n292 ? scl_enable : n370;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n386 = n292 ? sda_enable : n357;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n387 = n292 ? shift_in : n305;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n389 = n292 ? 16'b0000000000000000 : n374;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n390 = n292 ? terminal : n359;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n391 = n292 ? err : n361;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:95:8 */
  assign n392 = n292 ? nack : n313;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:94:7 */
  assign n395 = state == 4'b1100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:16 */
  assign n396 = ~scl_i;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n397 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:16 */
  assign n399 = n397 == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n400 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:22 */
  assign n402 = n400 == 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:25 */
  assign n403 = nack & n402;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:84 */
  assign n405 = completed + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n406 = {29'b0, operation};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:100 */
  assign n408 = n406 != 32'b00000000000000000000000000000011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:118:88 */
  assign n409 = n408 ? shift_in : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n411 = n443 ? 1'b0 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n413 = n445 ? 1'b0 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n415 = n446 ? 1'b0 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n416 = n403 ? rx : n409;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n419 = n403 ? 32'b00000000000000000000000000000100 : 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n421 = n451 ? 32'b00000000000000000000000000000001 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:117:10 */
  assign n422 = n403 ? completed : n405;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n423 = {28'b0, step};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:24 */
  assign n425 = n423 + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:119:20 */
  assign n426 = n425[3:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n429 = n399 ? 4'b0000 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n430 = n403 & n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n432 = n444 ? 1'b0 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n433 = n403 & n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n434 = n403 & n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n435 = n447 ? n416 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n437 = n399 ? ticks : 16'b0000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n438 = n399 ? step : n426;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n439 = n450 ? n419 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:115:9 */
  assign n440 = n403 & n399;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n441 = n452 ? n422 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n442 = n396 ? n429 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n443 = n430 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n444 = n399 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n445 = n433 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n446 = n434 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n447 = n399 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n448 = n396 ? n437 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n449 = n396 ? n438 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n450 = n399 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n451 = n440 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:113:8 */
  assign n452 = n399 & n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:112:7 */
  assign n454 = state == 4'b1101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  assign n455 = {n454, n395, n289, n281, n237, n213, n194, n188, n168, n157, n144, n123, n116, n96};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n458 = 1'b0;
      14'b01000000000000: n458 = n380;
      14'b00100000000000: n458 = 1'b0;
      14'b00010000000000: n458 = 1'b0;
      14'b00001000000000: n458 = 1'b0;
      14'b00000100000000: n458 = 1'b0;
      14'b00000010000000: n458 = 1'b0;
      14'b00000001000000: n458 = 1'b0;
      14'b00000000100000: n458 = 1'b0;
      14'b00000000010000: n458 = 1'b0;
      14'b00000000001000: n458 = 1'b0;
      14'b00000000000100: n458 = 1'b0;
      14'b00000000000010: n458 = 1'b0;
      14'b00000000000001: n458 = 1'b0;
      default: n458 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n460 = n442;
      14'b01000000000000: n460 = n382;
      14'b00100000000000: n460 = n285;
      14'b00010000000000: n460 = n270;
      14'b00001000000000: n460 = n221;
      14'b00000100000000: n460 = n208;
      14'b00000010000000: n460 = n190;
      14'b00000001000000: n460 = n176;
      14'b00000000100000: n460 = n160;
      14'b00000000010000: n460 = n151;
      14'b00000000001000: n460 = n139;
      14'b00000000000100: n460 = n119;
      14'b00000000000010: n460 = n104;
      14'b00000000000001: n460 = state;
      default: n460 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n462 = n411;
      14'b01000000000000: n462 = n383;
      14'b00100000000000: n462 = active;
      14'b00010000000000: n462 = active;
      14'b00001000000000: n462 = n223;
      14'b00000100000000: n462 = active;
      14'b00000010000000: n462 = active;
      14'b00000001000000: n462 = active;
      14'b00000000100000: n462 = n162;
      14'b00000000010000: n462 = active;
      14'b00000000001000: n462 = active;
      14'b00000000000100: n462 = active;
      14'b00000000000010: n462 = active;
      14'b00000000000001: n462 = active;
      default: n462 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n464 = n432;
      14'b01000000000000: n464 = n384;
      14'b00100000000000: n464 = busy;
      14'b00010000000000: n464 = busy;
      14'b00001000000000: n464 = n225;
      14'b00000100000000: n464 = busy;
      14'b00000010000000: n464 = busy;
      14'b00000001000000: n464 = busy;
      14'b00000000100000: n464 = n164;
      14'b00000000010000: n464 = busy;
      14'b00000000001000: n464 = busy;
      14'b00000000000100: n464 = busy;
      14'b00000000000010: n464 = busy;
      14'b00000000000001: n464 = busy;
      default: n464 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n466 = n413;
      14'b01000000000000: n466 = n385;
      14'b00100000000000: n466 = scl_enable;
      14'b00010000000000: n466 = n272;
      14'b00001000000000: n466 = scl_enable;
      14'b00000100000000: n466 = scl_enable;
      14'b00000010000000: n466 = scl_enable;
      14'b00000001000000: n466 = n178;
      14'b00000000100000: n466 = scl_enable;
      14'b00000000010000: n466 = n153;
      14'b00000000001000: n466 = scl_enable;
      14'b00000000000100: n466 = scl_enable;
      14'b00000000000010: n466 = n106;
      14'b00000000000001: n466 = scl_enable;
      default: n466 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n468 = n415;
      14'b01000000000000: n468 = n386;
      14'b00100000000000: n468 = sda_enable;
      14'b00010000000000: n468 = n277;
      14'b00001000000000: n468 = sda_enable;
      14'b00000100000000: n468 = n209;
      14'b00000010000000: n468 = sda_enable;
      14'b00000001000000: n468 = n184;
      14'b00000000100000: n468 = sda_enable;
      14'b00000000010000: n468 = sda_enable;
      14'b00000000001000: n468 = n140;
      14'b00000000000100: n468 = sda_enable;
      14'b00000000000010: n468 = n112;
      14'b00000000000001: n468 = sda_enable;
      default: n468 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n470 = n435;
      14'b01000000000000: n470 = rx;
      14'b00100000000000: n470 = rx;
      14'b00010000000000: n470 = rx;
      14'b00001000000000: n470 = rx;
      14'b00000100000000: n470 = rx;
      14'b00000010000000: n470 = rx;
      14'b00000001000000: n470 = rx;
      14'b00000000100000: n470 = rx;
      14'b00000000010000: n470 = rx;
      14'b00000000001000: n470 = rx;
      14'b00000000000100: n470 = rx;
      14'b00000000000010: n470 = rx;
      14'b00000000000001: n470 = rx;
      default: n470 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n472 = shift_in;
      14'b01000000000000: n472 = n387;
      14'b00100000000000: n472 = shift_in;
      14'b00010000000000: n472 = shift_in;
      14'b00001000000000: n472 = shift_in;
      14'b00000100000000: n472 = shift_in;
      14'b00000010000000: n472 = shift_in;
      14'b00000001000000: n472 = shift_in;
      14'b00000000100000: n472 = shift_in;
      14'b00000000010000: n472 = shift_in;
      14'b00000000001000: n472 = shift_in;
      14'b00000000000100: n472 = shift_in;
      14'b00000000000010: n472 = shift_in;
      14'b00000000000001: n472 = shift_in;
      default: n472 = 8'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n474 = n448;
      14'b01000000000000: n474 = n389;
      14'b00100000000000: n474 = n287;
      14'b00010000000000: n474 = n279;
      14'b00001000000000: n474 = n234;
      14'b00000100000000: n474 = n211;
      14'b00000010000000: n474 = n192;
      14'b00000001000000: n474 = n186;
      14'b00000000100000: n474 = ticks;
      14'b00000000010000: n474 = n155;
      14'b00000000001000: n474 = n142;
      14'b00000000000100: n474 = n121;
      14'b00000000000010: n474 = n114;
      14'b00000000000001: n474 = ticks;
      default: n474 = 16'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n476 = n449;
      14'b01000000000000: n476 = step;
      14'b00100000000000: n476 = step;
      14'b00010000000000: n476 = step;
      14'b00001000000000: n476 = step;
      14'b00000100000000: n476 = step;
      14'b00000010000000: n476 = step;
      14'b00000001000000: n476 = step;
      14'b00000000100000: n476 = step;
      14'b00000000010000: n476 = step;
      14'b00000000001000: n476 = step;
      14'b00000000000100: n476 = step;
      14'b00000000000010: n476 = step;
      14'b00000000000001: n476 = step;
      default: n476 = 4'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n478 = n439;
      14'b01000000000000: n478 = n390;
      14'b00100000000000: n478 = terminal;
      14'b00010000000000: n478 = terminal;
      14'b00001000000000: n478 = n229;
      14'b00000100000000: n478 = terminal;
      14'b00000010000000: n478 = terminal;
      14'b00000001000000: n478 = terminal;
      14'b00000000100000: n478 = n166;
      14'b00000000010000: n478 = terminal;
      14'b00000000001000: n478 = terminal;
      14'b00000000000100: n478 = terminal;
      14'b00000000000010: n478 = terminal;
      14'b00000000000001: n478 = terminal;
      default: n478 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n480 = n421;
      14'b01000000000000: n480 = n391;
      14'b00100000000000: n480 = err;
      14'b00010000000000: n480 = err;
      14'b00001000000000: n480 = err;
      14'b00000100000000: n480 = err;
      14'b00000010000000: n480 = err;
      14'b00000001000000: n480 = err;
      14'b00000000100000: n480 = err;
      14'b00000000010000: n480 = err;
      14'b00000000001000: n480 = err;
      14'b00000000000100: n480 = err;
      14'b00000000000010: n480 = err;
      14'b00000000000001: n480 = err;
      default: n480 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n482 = n441;
      14'b01000000000000: n482 = completed;
      14'b00100000000000: n482 = completed;
      14'b00010000000000: n482 = completed;
      14'b00001000000000: n482 = completed;
      14'b00000100000000: n482 = completed;
      14'b00000010000000: n482 = completed;
      14'b00000001000000: n482 = completed;
      14'b00000000100000: n482 = completed;
      14'b00000000010000: n482 = completed;
      14'b00000000001000: n482 = completed;
      14'b00000000000100: n482 = completed;
      14'b00000000000010: n482 = completed;
      14'b00000000000001: n482 = completed;
      default: n482 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:56:6 */
  always @*
    case (n455)
      14'b10000000000000: n484 = nack;
      14'b01000000000000: n484 = n392;
      14'b00100000000000: n484 = nack;
      14'b00010000000000: n484 = nack;
      14'b00001000000000: n484 = nack;
      14'b00000100000000: n484 = nack;
      14'b00000010000000: n484 = nack;
      14'b00000001000000: n484 = nack;
      14'b00000000100000: n484 = nack;
      14'b00000000010000: n484 = nack;
      14'b00000000001000: n484 = nack;
      14'b00000000000100: n484 = nack;
      14'b00000000000010: n484 = nack;
      14'b00000000000001: n484 = nack;
      default: n484 = 1'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n488 = n92 ? 1'b0 : n458;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n490 = n92 ? 4'b0000 : n460;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n492 = n92 ? 1'b0 : n462;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n494 = n92 ? 1'b0 : n464;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n496 = n92 ? 1'b0 : n466;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n498 = n92 ? 1'b0 : n468;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n499 = n92 ? rx : n470;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n500 = n92 ? shift_in : n472;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n501 = n92 ? ticks : n474;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n502 = n92 ? age : n94;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n503 = n92 ? step : n476;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n505 = n92 ? 32'b00000000000000000000000000000100 : n478;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n507 = n92 ? 32'b00000000000000000000000000000011 : n480;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n508 = n92 ? completed : n482;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:52:5 */
  assign n509 = n92 ? nack : n484;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n512 = n89 ? 1'b0 : n488;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n514 = n89 ? 4'b0000 : n490;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n516 = n89 ? 1'b0 : n492;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n518 = n89 ? 1'b0 : n494;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n520 = n89 ? 1'b0 : n496;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n522 = n89 ? 1'b0 : n498;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n523 = n89 ? rx : n499;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n524 = n89 ? shift_in : n500;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n525 = n89 ? ticks : n501;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n526 = n89 ? age : n502;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n527 = n89 ? step : n503;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n529 = n89 ? 32'b00000000000000000000000000000100 : n505;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n531 = n89 ? 32'b00000000000000000000000000000010 : n507;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n532 = n89 ? completed : n508;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:50:5 */
  assign n533 = n89 ? nack : n509;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n536 = n84 ? n512 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n538 = n84 ? n514 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n539 = n84 ? n516 : active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n540 = n84 ? n518 : busy;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n541 = n84 ? n520 : scl_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n542 = n84 ? n522 : sda_enable;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n543 = n84 ? n523 : rx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n544 = n84 ? n524 : shift_in;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n545 = n84 ? n525 : ticks;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n546 = n84 ? n526 : age;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n547 = n84 ? n527 : step;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n548 = n84 ? n529 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n549 = n84 ? n531 : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n550 = n84 ? n532 : completed;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:49:4 */
  assign n551 = n84 ? n533 : nack;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:14 */
  assign n553 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:124:4 */
  assign n555 = n553 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:14 */
  assign n556 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:125:4 */
  assign n558 = n556 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:29 */
  assign n559 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:19 */
  assign n560 = n559 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:40 */
  assign n561 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:34 */
  assign n562 = n561 & n560;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:126:4 */
  assign n564 = n562 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:28 */
  assign n566 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:18 */
  assign n567 = n566 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:39 */
  assign n568 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:33 */
  assign n569 = n568 & n567;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:127:4 */
  assign n571 = n569 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:18 */
  assign n574 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:39 */
  assign n575 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:33 */
  assign n576 = n575 & n574;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:84 */
  assign n577 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:129:57 */
  assign n578 = {19'b0, n577};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:15 */
  assign n579 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:27 */
  assign n581 = n579 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:18 */
  assign n583 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:14 */
  assign n585 = data == 32'b00000000000000000000000000000111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:17 */
  assign n587 = data == 32'b00000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:17 */
  assign n589 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n592 = active ? 4'b0001 : 4'b0010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n595 = active ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:143:8 */
  assign n597 = active ? n542 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:42 */
  assign n599 = $unsigned(data) >= $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:24 */
  assign n600 = n599 & active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:64 */
  assign n602 = $unsigned(data) <= $unsigned(32'b00000000000000000000000000000101);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:46 */
  assign n603 = n602 & n600;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:136 */
  assign n604 = data[3:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:145:112 */
  assign n606 = n604[2:0];  // trunc
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:15 */
  assign n608 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n611 = n608 ? 4'b0110 : 4'b1010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n613 = n608 ? n544 : 8'b00000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n615 = n608 ? n547 : 4'b0000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:146:8 */
  assign n617 = n608 ? n551 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n620 = n603 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n621 = n603 ? n611 : n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n623 = n603 ? 1'b1 : n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n625 = n603 ? 1'b1 : n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n626 = n603 ? n613 : n544;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n628 = n603 ? 16'b0000000000000000 : n545;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n630 = n603 ? 16'b0000000000000000 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n631 = n603 ? n615 : n547;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n632 = n603 ? n606 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n634 = n603 ? 32'b00000000000000000000000000000000 : n548;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n637 = n603 ? 32'b00000000000000000000000000000000 : 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:144:7 */
  assign n638 = n603 ? n617 : n551;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n640 = n589 ? 2'b00 : n620;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n641 = n589 ? n592 : n621;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n643 = n589 ? 1'b1 : n623;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n644 = n589 ? n595 : n625;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n645 = n589 ? n597 : n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n646 = n589 ? n544 : n626;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n648 = n589 ? 16'b0000000000000000 : n628;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n650 = n589 ? 16'b0000000000000000 : n630;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n651 = n589 ? n547 : n631;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n653 = n589 ? 3'b001 : n632;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n655 = n589 ? 32'b00000000000000000000000000000000 : n634;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n657 = n589 ? 32'b00000000000000000000000000000000 : n637;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:141:7 */
  assign n658 = n589 ? n551 : n638;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n660 = n587 ? 2'b00 : n640;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n661 = n587 ? n538 : n641;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n662 = n587 ? n540 : n643;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n663 = n587 ? n541 : n644;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n664 = n587 ? n542 : n645;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n665 = n587 ? n544 : n646;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n666 = n587 ? n545 : n648;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n667 = n587 ? n546 : n650;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n668 = n587 ? n547 : n651;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n669 = n587 ? operation : n653;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n671 = n587 ? 32'b00000000000000000000000000000000 : n655;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n673 = n587 ? 32'b00000000000000000000000000000000 : n657;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:140:7 */
  assign n674 = n587 ? n551 : n658;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n676 = busy ? 2'b10 : n660;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n677 = busy ? n538 : n661;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n678 = busy ? n540 : n662;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n679 = busy ? n541 : n663;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n680 = busy ? n542 : n664;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n681 = busy ? n544 : n665;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n682 = busy ? n545 : n666;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n683 = busy ? n546 : n667;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n684 = busy ? n547 : n668;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n685 = busy ? operation : n669;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n686 = busy ? n548 : n671;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n688 = busy ? 32'b00000000000000000000000000000100 : n673;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:139:7 */
  assign n689 = busy ? n551 : n674;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n691 = n80 ? 2'b00 : n676;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n694 = n80 ? 1'b0 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n696 = n80 ? 4'b0000 : n677;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n698 = n80 ? 1'b0 : n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n700 = n80 ? 1'b0 : n678;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n702 = n80 ? 1'b0 : n679;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n704 = n80 ? 1'b0 : n680;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n705 = n80 ? n544 : n681;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n706 = n80 ? n545 : n682;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n707 = n80 ? n546 : n683;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n708 = n80 ? n547 : n684;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n709 = n80 ? operation : n685;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n711 = n80 ? 32'b00000000000000000000000000001000 : n686;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n713 = n80 ? 32'b00000000000000000000000000000000 : n688;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:138:7 */
  assign n714 = n80 ? n551 : n689;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n716 = n585 ? 2'b00 : n691;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n718 = n585 ? 1'b0 : n694;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n720 = n585 ? 4'b0000 : n696;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n722 = n585 ? 1'b0 : n698;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n724 = n585 ? 1'b0 : n700;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n726 = n585 ? 1'b0 : n702;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n728 = n585 ? 1'b0 : n704;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n730 = n585 ? 8'b00000000 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n732 = n585 ? 8'b00000000 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n734 = n585 ? 8'b00000000 : n705;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n736 = n585 ? 16'b0000000000000100 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n738 = n585 ? 16'b0000000000000000 : n706;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n740 = n585 ? 16'b0001000000000000 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n742 = n585 ? 16'b0000000000000000 : n707;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n744 = n585 ? 4'b0000 : n708;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n746 = n585 ? 3'b000 : n709;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n748 = n585 ? 32'b00000000000000000000000000000000 : n711;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n750 = n585 ? 32'b00000000000000000000000000000000 : n713;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n752 = n585 ? 32'b00000000000000000000000000000000 : n550;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:134:7 */
  assign n754 = n585 ? 1'b0 : n714;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:133:6 */
  assign n756 = n578 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:48 */
  assign n758 = $unsigned(data) > $unsigned(32'b00000000000000000000000011111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:31 */
  assign n759 = busy | n758;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:100 */
  assign n760 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n763 = n759 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n764 = n759 ? tx : n760;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:19 */
  assign n766 = n759 ? 32'b00000000000000000000000000000100 : n549;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:149:6 */
  assign n768 = n578 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:53 */
  assign n770 = $unsigned(data) < $unsigned(32'b00000000000000000000000000000010);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:36 */
  assign n771 = busy | n770;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:73 */
  assign n773 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:56 */
  assign n774 = n771 | n773;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:141 */
  assign n775 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n778 = n774 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n779 = n774 ? divider : n775;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:24 */
  assign n781 = n774 ? 32'b00000000000000000000000000000100 : n549;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:150:6 */
  assign n783 = n578 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:53 */
  assign n785 = $unsigned(data) < $unsigned(32'b00000000000000000000000000010000);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:36 */
  assign n786 = busy | n785;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:74 */
  assign n788 = $unsigned(data) > $unsigned(32'b00000000000000001111111111111111);
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:57 */
  assign n789 = n786 | n788;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:142 */
  assign n790 = data[15:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n793 = n789 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n794 = n789 ? timeout : n790;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:24 */
  assign n796 = n789 ? 32'b00000000000000000000000000000100 : n549;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:151:6 */
  assign n798 = n578 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  assign n799 = {n798, n783, n768, n756};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n801 = n793;
      4'b0100: n801 = n778;
      4'b0010: n801 = n763;
      4'b0001: n801 = n716;
      default: n801 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n803 = 1'b1;
      4'b0100: n803 = 1'b1;
      4'b0010: n803 = 1'b1;
      4'b0001: n803 = n718;
      default: n803 = 1'b1;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n804 = n538;
      4'b0100: n804 = n538;
      4'b0010: n804 = n538;
      4'b0001: n804 = n720;
      default: n804 = n538;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n805 = n539;
      4'b0100: n805 = n539;
      4'b0010: n805 = n539;
      4'b0001: n805 = n722;
      default: n805 = n539;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n806 = n540;
      4'b0100: n806 = n540;
      4'b0010: n806 = n540;
      4'b0001: n806 = n724;
      default: n806 = n540;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n807 = n541;
      4'b0100: n807 = n541;
      4'b0010: n807 = n541;
      4'b0001: n807 = n726;
      default: n807 = n541;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n808 = n542;
      4'b0100: n808 = n542;
      4'b0010: n808 = n542;
      4'b0001: n808 = n728;
      default: n808 = n542;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n809 = tx;
      4'b0100: n809 = tx;
      4'b0010: n809 = n764;
      4'b0001: n809 = n730;
      default: n809 = tx;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n810 = n543;
      4'b0100: n810 = n543;
      4'b0010: n810 = n543;
      4'b0001: n810 = n732;
      default: n810 = n543;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n811 = n544;
      4'b0100: n811 = n544;
      4'b0010: n811 = n544;
      4'b0001: n811 = n734;
      default: n811 = n544;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n812 = divider;
      4'b0100: n812 = n779;
      4'b0010: n812 = divider;
      4'b0001: n812 = n736;
      default: n812 = divider;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n813 = n545;
      4'b0100: n813 = n545;
      4'b0010: n813 = n545;
      4'b0001: n813 = n738;
      default: n813 = n545;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n814 = n794;
      4'b0100: n814 = timeout;
      4'b0010: n814 = timeout;
      4'b0001: n814 = n740;
      default: n814 = timeout;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n815 = n546;
      4'b0100: n815 = n546;
      4'b0010: n815 = n546;
      4'b0001: n815 = n742;
      default: n815 = n546;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n816 = n547;
      4'b0100: n816 = n547;
      4'b0010: n816 = n547;
      4'b0001: n816 = n744;
      default: n816 = n547;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n817 = operation;
      4'b0100: n817 = operation;
      4'b0010: n817 = operation;
      4'b0001: n817 = n746;
      default: n817 = operation;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n818 = n548;
      4'b0100: n818 = n548;
      4'b0010: n818 = n548;
      4'b0001: n818 = n748;
      default: n818 = n548;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n819 = n796;
      4'b0100: n819 = n781;
      4'b0010: n819 = n766;
      4'b0001: n819 = n750;
      default: n819 = n549;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n820 = n550;
      4'b0100: n820 = n550;
      4'b0010: n820 = n550;
      4'b0001: n820 = n752;
      default: n820 = n550;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:132:10 */
  always @*
    case (n799)
      4'b1000: n821 = n551;
      4'b0100: n821 = n551;
      4'b0010: n821 = n551;
      4'b0001: n821 = n754;
      default: n821 = n551;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n823 = n583 ? 2'b10 : n801;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n825 = n583 ? 1'b1 : n803;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n826 = n583 ? n538 : n804;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n827 = n583 ? n539 : n805;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n828 = n583 ? n540 : n806;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n829 = n583 ? n541 : n807;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n830 = n583 ? n542 : n808;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n831 = n583 ? tx : n809;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n832 = n583 ? n543 : n810;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n833 = n583 ? n544 : n811;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n834 = n583 ? divider : n812;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n835 = n583 ? n545 : n813;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n836 = n583 ? timeout : n814;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n837 = n583 ? n546 : n815;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n838 = n583 ? n547 : n816;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n839 = n583 ? operation : n817;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n840 = n583 ? n548 : n818;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n842 = n583 ? 32'b00000000000000000000000000000100 : n819;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n843 = n583 ? n550 : n820;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:131:5 */
  assign n844 = n583 ? n551 : n821;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n846 = n581 ? 2'b11 : n823;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n849 = n581 ? 1'b1 : n825;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n850 = n581 ? n538 : n826;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n851 = n581 ? n539 : n827;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n852 = n581 ? n540 : n828;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n853 = n581 ? n541 : n829;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n854 = n581 ? n542 : n830;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n855 = n581 ? tx : n831;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n856 = n581 ? n543 : n832;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n857 = n581 ? n544 : n833;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n858 = n581 ? divider : n834;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n859 = n581 ? n545 : n835;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n860 = n581 ? timeout : n836;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n861 = n581 ? n546 : n837;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n862 = n581 ? n547 : n838;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n863 = n581 ? operation : n839;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n864 = n581 ? n548 : n840;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n865 = n581 ? n549 : n842;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n866 = n581 ? n550 : n843;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:130:5 */
  assign n867 = n581 ? n551 : n844;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n870 = n576 ? n849 : 1'b1;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n872 = n576 ? n850 : n538;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n874 = n576 ? 1'b0 : n564;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n876 = n576 ? 1'b0 : n571;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n878 = n576 ? 1'b1 : n555;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n879 = n576 ? n851 : n539;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n880 = n576 ? n852 : n540;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n881 = n576 ? n853 : n541;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n882 = n576 ? n854 : n542;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n884 = n576 ? n856 : n543;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n885 = n576 ? n857 : n544;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n887 = n576 ? n859 : n545;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n889 = n576 ? n861 : n546;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n890 = n576 ? n862 : n547;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n892 = n576 ? n864 : n548;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n893 = n576 ? n865 : n549;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n894 = n576 ? n866 : n550;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:128:4 */
  assign n895 = n576 ? n867 : n551;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:25 */
  assign n897 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:19 */
  assign n898 = n897 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:80 */
  assign n899 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:156:54 */
  assign n900 = {19'b0, n899};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:14 */
  assign n901 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:26 */
  assign n903 = n901 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:6 */
  assign n905 = n900 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:68 */
  assign n907 = {24'b000000000000000000000000, tx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:39 */
  assign n909 = n900 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:101 */
  assign n911 = {24'b000000000000000000000000, rx};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:159:72 */
  assign n913 = n900 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:6 */
  assign n915 = n900 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:69 */
  assign n917 = {16'b0000000000000000, divider};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:160:37 */
  assign n919 = n900 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:38 */
  assign n921 = {16'b0000000000000000, timeout};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:6 */
  assign n923 = n900 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:65 */
  assign n925 = n900 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:161:98 */
  assign n927 = n900 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  assign n928 = {n927, n925, n923, n919, n915, n913, n909, n905};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n928)
      8'b10000000: n931 = err;
      8'b01000000: n931 = completed;
      8'b00100000: n931 = n921;
      8'b00010000: n931 = n917;
      8'b00001000: n931 = status;
      8'b00000100: n931 = n911;
      8'b00000010: n931 = n907;
      8'b00000001: n931 = 32'b01010110010010010011001000110001;
      default: n931 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:158:10 */
  always @*
    case (n928)
      8'b10000000: n934 = 2'b00;
      8'b01000000: n934 = 2'b00;
      8'b00100000: n934 = 2'b00;
      8'b00010000: n934 = 2'b00;
      8'b00001000: n934 = 2'b00;
      8'b00000100: n934 = 2'b00;
      8'b00000010: n934 = 2'b00;
      8'b00000001: n934 = 2'b00;
      default: n934 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n936 = n903 ? 32'b00000000000000000000000000000000 : n931;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:157:5 */
  assign n939 = n903 ? 2'b11 : n934;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:155:4 */
  assign n944 = n898 ? 1'b1 : n558;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1045 = n576 ? n846 : n1046;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1046 <= 2'b00;
    else
      n1046 <= n1045;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1047 = n898 ? n936 : n1048;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1048 <= 32'b00000000000000000000000000000000;
    else
      n1048 <= n1047;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1049 = n898 ? n939 : n1050;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1050 <= 2'b00;
    else
      n1050 <= n1049;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1051 <= 1'b0;
    else
      n1051 <= n870;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1052 <= 1'b0;
    else
      n1052 <= n536;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1053 <= 4'b0000;
    else
      n1053 <= n872;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1054 <= 1'b0;
    else
      n1054 <= n874;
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
      n1056 <= n878;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1057 <= 1'b0;
    else
      n1057 <= n944;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1058 <= 1'b0;
    else
      n1058 <= n879;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1059 <= 1'b0;
    else
      n1059 <= n880;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1060 <= 1'b0;
    else
      n1060 <= n881;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1061 <= 1'b0;
    else
      n1061 <= n882;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1062 = n562 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1063 <= 32'b00000000000000000000000000000000;
    else
      n1063 <= n1062;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1064 = n569 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1065 <= 32'b00000000000000000000000000000000;
    else
      n1065 <= n1064;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1066 = n569 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1067 <= 4'b0000;
    else
      n1067 <= n1066;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1068 = n576 ? n855 : tx;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1069 <= 8'b00000000;
    else
      n1069 <= n1068;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1070 <= 8'b00000000;
    else
      n1070 <= n884;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1071 <= 8'b00000000;
    else
      n1071 <= n885;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1072 = n576 ? n858 : divider;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1073 <= 16'b0000000000000100;
    else
      n1073 <= n1072;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1074 <= 16'b0000000000000000;
    else
      n1074 <= n887;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1075 = n576 ? n860 : timeout;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1076 <= 16'b0001000000000000;
    else
      n1076 <= n1075;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1077 <= 16'b0000000000000000;
    else
      n1077 <= n889;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1078 <= 4'b0000;
    else
      n1078 <= n890;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  assign n1079 = n576 ? n863 : operation;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1080 <= 3'b000;
    else
      n1080 <= n1079;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1081 <= 32'b00000000000000000000000000000000;
    else
      n1081 <= n892;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1082 <= 32'b00000000000000000000000000000000;
    else
      n1082 <= n893;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1083 <= 32'b00000000000000000000000000000000;
    else
      n1083 <= n894;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:45:3 */
  always @(posedge clk or posedge n52)
    if (n52)
      n1084 <= 1'b0;
    else
      n1084 <= n895;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:88:60 */
  assign n1085 = tx[n249 * 1 +: 1]; //(Bmux)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/i2c/lab_i2c.vhd:105:51 */
  assign n1086 = tx[n323 * 1 +: 1]; //(Bmux)
endmodule

