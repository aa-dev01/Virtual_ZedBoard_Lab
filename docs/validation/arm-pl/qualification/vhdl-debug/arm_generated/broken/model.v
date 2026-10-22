module lab_axil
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
   input  [7:0] switches,
   input  [4:0] buttons,
   output [31:0] gpio_observed,
   output [31:0] count_observed,
   output [31:0] ticks_observed,
   output irq);
  wire [31:0] gpio;
  wire [31:0] count;
  wire [31:0] control;
  wire [31:0] cmp;
  wire [31:0] ien;
  wire [31:0] ticks;
  wire pending;
  wire have_a;
  wire have_w;
  wire bv;
  wire rv;
  wire [31:0] address;
  wire [31:0] data;
  wire [3:0] strobes;
  wire n12;
  wire n13;
  wire n14;
  wire n15;
  wire n16;
  wire n17;
  wire n18;
  wire n19;
  wire n20;
  wire [31:0] n21;
  wire [31:0] n23;
  wire n27;
  wire [31:0] n30;
  wire n31;
  wire [31:0] n33;
  wire [31:0] n35;
  wire n36;
  wire n38;
  wire [31:0] n39;
  wire n40;
  wire n41;
  wire n43;
  wire n44;
  wire n46;
  wire n47;
  wire n48;
  wire n49;
  wire n50;
  wire n52;
  wire n54;
  wire n55;
  wire n56;
  wire n57;
  wire n59;
  wire n62;
  wire n63;
  wire n64;
  wire [11:0] n65;
  wire [30:0] n66;
  wire [1:0] n67;
  wire n69;
  wire n75;
  wire [7:0] n76;
  wire [7:0] n77;
  wire [7:0] n78;
  wire n80;
  wire [7:0] n81;
  wire [7:0] n82;
  wire [7:0] n83;
  wire n85;
  wire [7:0] n86;
  wire [7:0] n87;
  wire [7:0] n88;
  wire [7:0] n89;
  wire n90;
  wire [7:0] n91;
  wire [7:0] n92;
  wire [31:0] n93;
  wire n95;
  wire n101;
  wire [7:0] n102;
  wire [7:0] n103;
  wire [7:0] n104;
  wire n106;
  wire [7:0] n107;
  wire [7:0] n108;
  wire [7:0] n109;
  wire n111;
  wire [7:0] n112;
  wire [7:0] n113;
  wire [7:0] n114;
  wire [7:0] n115;
  wire n116;
  wire [7:0] n117;
  wire [7:0] n118;
  wire [31:0] n119;
  wire n121;
  wire n127;
  wire [7:0] n128;
  wire [7:0] n129;
  wire [7:0] n130;
  wire n132;
  wire [7:0] n133;
  wire [7:0] n134;
  wire [7:0] n135;
  wire n137;
  wire [7:0] n138;
  wire [7:0] n139;
  wire [7:0] n140;
  wire [7:0] n141;
  wire n142;
  wire [7:0] n143;
  wire [7:0] n144;
  wire [31:0] n145;
  wire [31:0] n147;
  wire n149;
  wire n155;
  wire [7:0] n156;
  wire [7:0] n157;
  wire [7:0] n158;
  wire n160;
  wire [7:0] n161;
  wire [7:0] n162;
  wire [7:0] n163;
  wire n165;
  wire [7:0] n166;
  wire [7:0] n167;
  wire [7:0] n168;
  wire [7:0] n169;
  wire n170;
  wire [7:0] n171;
  wire [7:0] n172;
  wire [31:0] n173;
  wire n175;
  wire n181;
  wire [7:0] n182;
  wire [7:0] n183;
  wire [7:0] n184;
  wire n186;
  wire [7:0] n187;
  wire [7:0] n188;
  wire [7:0] n189;
  wire n191;
  wire [7:0] n192;
  wire [7:0] n193;
  wire [7:0] n194;
  wire [7:0] n195;
  wire n196;
  wire [7:0] n197;
  wire [7:0] n198;
  wire [31:0] n199;
  wire [31:0] n201;
  wire n203;
  wire n204;
  wire n205;
  wire n206;
  wire n208;
  wire n210;
  wire n212;
  wire n214;
  wire n215;
  wire n217;
  wire n218;
  wire n220;
  wire n221;
  wire n223;
  wire n224;
  wire [6:0] n225;
  reg [1:0] n229;
  reg [31:0] n230;
  reg [31:0] n231;
  reg [31:0] n232;
  reg [31:0] n233;
  reg [31:0] n234;
  reg n235;
  wire [1:0] n237;
  wire [31:0] n239;
  wire [31:0] n240;
  wire [31:0] n241;
  wire [31:0] n242;
  wire [31:0] n243;
  wire n244;
  wire [31:0] n247;
  wire n251;
  wire n253;
  wire n255;
  wire n257;
  wire n259;
  wire n260;
  wire [11:0] n261;
  wire [30:0] n262;
  wire [1:0] n263;
  wire n265;
  wire n267;
  wire n269;
  wire n271;
  wire n273;
  wire n275;
  wire n277;
  wire n279;
  wire [31:0] n281;
  wire n283;
  wire n285;
  wire [23:0] n287;
  wire [31:0] n288;
  wire n290;
  wire [9:0] n291;
  reg [31:0] n295;
  reg [1:0] n298;
  wire [31:0] n300;
  wire [1:0] n303;
  wire n308;
  wire [1:0] n364;
  reg [1:0] n365;
  wire [31:0] n366;
  reg [31:0] n367;
  wire [1:0] n368;
  reg [1:0] n369;
  wire [31:0] n370;
  reg [31:0] n371;
  reg [31:0] n372;
  wire [31:0] n373;
  reg [31:0] n374;
  wire [31:0] n375;
  reg [31:0] n376;
  wire [31:0] n377;
  reg [31:0] n378;
  reg [31:0] n379;
  reg n380;
  reg n381;
  reg n382;
  reg n383;
  reg n384;
  wire [31:0] n385;
  reg [31:0] n386;
  wire [31:0] n387;
  reg [31:0] n388;
  wire [3:0] n389;
  reg [3:0] n390;
  assign awready = n14; //(module output)
  assign wready = n17; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n365; //(module output)
  assign arready = n18; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n367; //(module output)
  assign rresp = n369; //(module output)
  assign gpio_observed = n23; //(module output)
  assign count_observed = count; //(module output)
  assign ticks_observed = ticks; //(module output)
  assign irq = n20; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:10 */
  assign gpio = n371; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:16 */
  assign count = n372; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:23 */
  assign control = n374; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:32 */
  assign cmp = n376; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:37 */
  assign ien = n378; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:20:42 */
  assign ticks = n379; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:21:10 */
  assign pending = n380; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:22:10 */
  assign have_a = n381; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:22:18 */
  assign have_w = n382; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:22:26 */
  assign bv = n383; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:22:30 */
  assign rv = n384; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:23:10 */
  assign address = n386; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:23:19 */
  assign data = n388; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:24:10 */
  assign strobes = n390; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:34:14 */
  assign n12 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:34:29 */
  assign n13 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:34:25 */
  assign n14 = n12 & n13;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:35:13 */
  assign n15 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:35:28 */
  assign n16 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:35:24 */
  assign n17 = n15 & n16;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:36:14 */
  assign n18 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:38:25 */
  assign n19 = ien[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:38:18 */
  assign n20 = pending & n19;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:39:20 */
  assign n21 = ~gpio;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:39:29 */
  assign n23 = 1'b1 ? n21 : gpio;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:44:15 */
  assign n27 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:50:46 */
  assign n30 = ticks + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:51:17 */
  assign n31 = control[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:52:48 */
  assign n33 = count + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:53:27 */
  assign n35 = count + 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:53:29 */
  assign n36 = n35 == cmp;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:51:7 */
  assign n38 = n40 ? 1'b1 : pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:51:7 */
  assign n39 = n31 ? n33 : count;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:51:7 */
  assign n40 = n36 & n31;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:55:17 */
  assign n41 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:55:7 */
  assign n43 = n41 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:56:17 */
  assign n44 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:56:7 */
  assign n46 = n44 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:57:32 */
  assign n47 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:57:22 */
  assign n48 = n47 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:57:43 */
  assign n49 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:57:37 */
  assign n50 = n49 & n48;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:57:7 */
  assign n52 = n50 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:58:31 */
  assign n54 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:58:21 */
  assign n55 = n54 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:58:42 */
  assign n56 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:58:36 */
  assign n57 = n56 & n55;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:58:7 */
  assign n59 = n57 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:21 */
  assign n62 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:42 */
  assign n63 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:36 */
  assign n64 = n63 & n62;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:61:44 */
  assign n65 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:61:17 */
  assign n66 = {19'b0, n65};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:19 */
  assign n67 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:31 */
  assign n69 = n67 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n75 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n76 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n77 = gpio[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n78 = n75 ? n76 : n77;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n80 = strobes[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n81 = data[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n82 = gpio[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n83 = n80 ? n81 : n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n85 = strobes[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n86 = data[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n87 = gpio[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n88 = n85 ? n86 : n87;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n89 = gpio[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n90 = strobes[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n91 = data[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n92 = n90 ? n91 : n89;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n93 = {n92, n88, n83, n78};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:65:13 */
  assign n95 = n66 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n101 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n102 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n103 = count[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n104 = n101 ? n102 : n103;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n106 = strobes[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n107 = data[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n108 = count[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n109 = n106 ? n107 : n108;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n111 = strobes[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n112 = data[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n113 = count[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n114 = n111 ? n112 : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n115 = count[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n116 = strobes[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n117 = data[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n118 = n116 ? n117 : n115;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n119 = {n118, n114, n109, n104};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:66:13 */
  assign n121 = n66 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n127 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n128 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n129 = control[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n130 = n127 ? n128 : n129;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n132 = strobes[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n133 = data[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n134 = control[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n135 = n132 ? n133 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n137 = strobes[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n138 = data[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n139 = control[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n140 = n137 ? n138 : n139;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n141 = control[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n142 = strobes[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n143 = data[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n144 = n142 ? n143 : n141;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n145 = {n144, n140, n135, n130};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:67:70 */
  assign n147 = n145 & 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:67:13 */
  assign n149 = n66 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n155 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n156 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n157 = cmp[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n158 = n155 ? n156 : n157;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n160 = strobes[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n161 = data[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n162 = cmp[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n163 = n160 ? n161 : n162;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n165 = strobes[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n166 = data[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n167 = cmp[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n168 = n165 ? n166 : n167;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n169 = cmp[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n170 = strobes[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n171 = data[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n172 = n170 ? n171 : n169;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n173 = {n172, n168, n163, n158};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:68:13 */
  assign n175 = n66 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n181 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n182 = data[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n183 = ien[7:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n184 = n181 ? n182 : n183;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n186 = strobes[1]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n187 = data[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n188 = ien[15:8]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n189 = n186 ? n187 : n188;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n191 = strobes[2]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n192 = data[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n193 = ien[23:16]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n194 = n191 ? n192 : n193;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n195 = ien[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:14 */
  assign n196 = strobes[3]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:54 */
  assign n197 = data[31:24]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:29:7 */
  assign n198 = n196 ? n197 : n195;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:26:14 */
  assign n199 = {n198, n194, n189, n184};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:69:65 */
  assign n201 = n199 & 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:69:13 */
  assign n203 = n66 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:70:43 */
  assign n204 = strobes[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:70:59 */
  assign n205 = data[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:70:51 */
  assign n206 = n205 & n204;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:70:33 */
  assign n208 = n206 ? 1'b0 : n38;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:70:13 */
  assign n210 = n66 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:13 */
  assign n212 = n66 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:25 */
  assign n214 = n66 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:25 */
  assign n215 = n212 | n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:39 */
  assign n217 = n66 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:39 */
  assign n218 = n215 | n217;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:56 */
  assign n220 = n66 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:56 */
  assign n221 = n218 | n220;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:70 */
  assign n223 = n66 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:71:70 */
  assign n224 = n221 | n223;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  assign n225 = {n224, n210, n203, n175, n149, n121, n95};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n229 = 2'b10;
      7'b0100000: n229 = 2'b00;
      7'b0010000: n229 = 2'b00;
      7'b0001000: n229 = 2'b00;
      7'b0000100: n229 = 2'b00;
      7'b0000010: n229 = 2'b00;
      7'b0000001: n229 = 2'b00;
      default: n229 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n230 = gpio;
      7'b0100000: n230 = gpio;
      7'b0010000: n230 = gpio;
      7'b0001000: n230 = gpio;
      7'b0000100: n230 = gpio;
      7'b0000010: n230 = gpio;
      7'b0000001: n230 = n93;
      default: n230 = gpio;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n231 = n39;
      7'b0100000: n231 = n39;
      7'b0010000: n231 = n39;
      7'b0001000: n231 = n39;
      7'b0000100: n231 = n39;
      7'b0000010: n231 = n119;
      7'b0000001: n231 = n39;
      default: n231 = n39;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n232 = control;
      7'b0100000: n232 = control;
      7'b0010000: n232 = control;
      7'b0001000: n232 = control;
      7'b0000100: n232 = n147;
      7'b0000010: n232 = control;
      7'b0000001: n232 = control;
      default: n232 = control;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n233 = cmp;
      7'b0100000: n233 = cmp;
      7'b0010000: n233 = cmp;
      7'b0001000: n233 = n173;
      7'b0000100: n233 = cmp;
      7'b0000010: n233 = cmp;
      7'b0000001: n233 = cmp;
      default: n233 = cmp;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n234 = ien;
      7'b0100000: n234 = ien;
      7'b0010000: n234 = n201;
      7'b0001000: n234 = ien;
      7'b0000100: n234 = ien;
      7'b0000010: n234 = ien;
      7'b0000001: n234 = ien;
      default: n234 = ien;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:64:11 */
  always @*
    case (n225)
      7'b1000000: n235 = n38;
      7'b0100000: n235 = n208;
      7'b0010000: n235 = n38;
      7'b0001000: n235 = n38;
      7'b0000100: n235 = n38;
      7'b0000010: n235 = n38;
      7'b0000001: n235 = n38;
      default: n235 = n38;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n237 = n69 ? 2'b11 : n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n239 = n69 ? gpio : n230;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n240 = n69 ? n39 : n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n241 = n69 ? control : n232;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n242 = n69 ? cmp : n233;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n243 = n69 ? ien : n234;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:62:9 */
  assign n244 = n69 ? n38 : n235;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:7 */
  assign n247 = n64 ? n240 : n39;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:7 */
  assign n251 = n64 ? n244 : n38;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:7 */
  assign n253 = n64 ? 1'b0 : n52;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:7 */
  assign n255 = n64 ? 1'b0 : n59;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:59:7 */
  assign n257 = n64 ? 1'b1 : n43;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:76:28 */
  assign n259 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:76:22 */
  assign n260 = n259 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:78:43 */
  assign n261 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:78:17 */
  assign n262 = {19'b0, n261};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:79:18 */
  assign n263 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:79:30 */
  assign n265 = n263 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:82:13 */
  assign n267 = n262 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:83:13 */
  assign n269 = n262 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:84:13 */
  assign n271 = n262 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:85:13 */
  assign n273 = n262 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:86:13 */
  assign n275 = n262 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:87:13 */
  assign n277 = n262 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:88:13 */
  assign n279 = n262 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:89:62 */
  assign n281 = {31'b0000000000000000000000000000000, pending};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:89:13 */
  assign n283 = n262 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:90:13 */
  assign n285 = n262 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:91:55 */
  assign n287 = {19'b0000000000000000000, buttons};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:91:65 */
  assign n288 = {n287, switches};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:91:13 */
  assign n290 = n262 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:81:11 */
  assign n291 = {n290, n285, n283, n279, n277, n275, n273, n271, n269, n267};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:81:11 */
  always @*
    case (n291)
      10'b1000000000: n295 = n288;
      10'b0100000000: n295 = ticks;
      10'b0010000000: n295 = n281;
      10'b0001000000: n295 = ien;
      10'b0000100000: n295 = cmp;
      10'b0000010000: n295 = control;
      10'b0000001000: n295 = count;
      10'b0000000100: n295 = gpio;
      10'b0000000010: n295 = 32'b00000000000000100000000000000001;
      10'b0000000001: n295 = 32'b01010110010110100100110000110010;
      default: n295 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:81:11 */
  always @*
    case (n291)
      10'b1000000000: n298 = 2'b00;
      10'b0100000000: n298 = 2'b00;
      10'b0010000000: n298 = 2'b00;
      10'b0001000000: n298 = 2'b00;
      10'b0000100000: n298 = 2'b00;
      10'b0000010000: n298 = 2'b00;
      10'b0000001000: n298 = 2'b00;
      10'b0000000100: n298 = 2'b00;
      10'b0000000010: n298 = 2'b00;
      10'b0000000001: n298 = 2'b00;
      default: n298 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:79:9 */
  assign n300 = n265 ? 32'b00000000000000000000000000000000 : n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:79:9 */
  assign n303 = n265 ? 2'b11 : n298;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:76:7 */
  assign n308 = n260 ? 1'b1 : n46;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n364 = n64 ? n237 : n365;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n365 <= 2'b00;
    else
      n365 <= n364;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n366 = n260 ? n300 : n367;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n367 <= 32'b00000000000000000000000000000000;
    else
      n367 <= n366;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n368 = n260 ? n303 : n369;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n369 <= 2'b00;
    else
      n369 <= n368;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n370 = n64 ? n239 : gpio;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n371 <= 32'b00000000000000000000000000000000;
    else
      n371 <= n370;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n372 <= 32'b00000000000000000000000000000000;
    else
      n372 <= n247;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n373 = n64 ? n241 : control;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n374 <= 32'b00000000000000000000000000000000;
    else
      n374 <= n373;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n375 = n64 ? n242 : cmp;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n376 <= 32'b00000000000000000000000000000000;
    else
      n376 <= n375;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n377 = n64 ? n243 : ien;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n378 <= 32'b00000000000000000000000000000000;
    else
      n378 <= n377;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n379 <= 32'b00000000000000000000000000000000;
    else
      n379 <= n30;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n380 <= 1'b0;
    else
      n380 <= n251;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n381 <= 1'b0;
    else
      n381 <= n253;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n382 <= 1'b0;
    else
      n382 <= n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n383 <= 1'b0;
    else
      n383 <= n257;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n384 <= 1'b0;
    else
      n384 <= n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n385 = n50 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n386 <= 32'b00000000000000000000000000000000;
    else
      n386 <= n385;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n387 = n57 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n388 <= 32'b00000000000000000000000000000000;
    else
      n388 <= n387;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  assign n389 = n57 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/arm/lab_axil.vhd:49:5 */
  always @(posedge clk or posedge n27)
    if (n27)
      n390 <= 4'b0000;
    else
      n390 <= n389;
endmodule

