module lab_dma
  (input  clk,
   input  reset_n,
   input  adapter_active,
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
   output req_valid,
   input  req_ready,
   output req_write,
   output [31:0] req_address,
   output [31:0] req_data,
   output [31:0] desc_src,
   output [31:0] desc_dst,
   output [31:0] desc_length,
   output [31:0] desc_offset,
   output [31:0] desc_tag,
   input  rsp_valid,
   output rsp_ready,
   input  [31:0] rsp_error,
   input  [31:0] rsp_data,
   output [31:0] status_observed,
   output [31:0] bytes_observed,
   output [31:0] error_observed,
   output irq);
  wire [2:0] state;
  wire [31:0] src;
  wire [31:0] dst;
  wire [31:0] len;
  wire [31:0] tag;
  wire [31:0] progress;
  wire [31:0] word_latch;
  wire [31:0] terminal;
  wire [31:0] err;
  wire enabled;
  wire cancel_pending;
  wire have_a;
  wire have_w;
  wire bv;
  wire rv;
  wire [31:0] address;
  wire [31:0] data;
  wire [3:0] strobes;
  wire [31:0] status;
  wire n22;
  wire n23;
  wire n24;
  wire n25;
  wire n26;
  wire n27;
  wire n28;
  wire n31;
  wire n33;
  wire n34;
  wire n35;
  wire n36;
  wire n37;
  wire n41;
  wire n42;
  wire [31:0] n44;
  wire n46;
  wire [31:0] n47;
  wire [31:0] n48;
  wire [31:0] n49;
  wire [31:0] n51;
  wire n54;
  wire n56;
  wire n57;
  wire n58;
  wire [31:0] n61;
  wire n63;
  wire [31:0] n64;
  wire n66;
  wire n67;
  wire n74;
  wire n76;
  wire n77;
  wire n78;
  wire [11:0] n79;
  wire n81;
  wire n82;
  wire n84;
  wire n85;
  wire n87;
  wire n88;
  wire n90;
  wire n91;
  wire n92;
  wire n94;
  wire [2:0] n96;
  wire [31:0] n98;
  wire [2:0] n100;
  wire [31:0] n101;
  wire [2:0] n103;
  wire [31:0] n105;
  wire n107;
  wire n109;
  wire [2:0] n112;
  wire [31:0] n113;
  wire [31:0] n115;
  wire [2:0] n117;
  wire [31:0] n118;
  wire [31:0] n120;
  wire [31:0] n121;
  wire [2:0] n122;
  wire [31:0] n123;
  wire [31:0] n124;
  wire n125;
  wire n127;
  wire [2:0] n129;
  wire [31:0] n131;
  wire [2:0] n133;
  wire [31:0] n134;
  wire [2:0] n136;
  wire [31:0] n138;
  wire n140;
  wire n142;
  wire [31:0] n144;
  wire [31:0] n146;
  wire n147;
  wire [2:0] n150;
  wire [31:0] n152;
  wire [2:0] n154;
  wire [31:0] n156;
  wire [2:0] n158;
  wire [31:0] n159;
  wire [31:0] n161;
  wire [31:0] n162;
  wire [2:0] n163;
  wire [31:0] n164;
  wire [31:0] n165;
  wire n166;
  wire n168;
  wire [4:0] n169;
  reg [2:0] n171;
  reg [31:0] n173;
  reg [31:0] n175;
  reg [31:0] n177;
  reg [31:0] n179;
  wire n180;
  wire n182;
  wire n183;
  wire n185;
  wire n186;
  wire n187;
  wire n188;
  wire n189;
  wire n191;
  wire n193;
  wire n194;
  wire n195;
  wire n196;
  wire n198;
  wire n201;
  wire n202;
  wire n203;
  wire [11:0] n204;
  wire [30:0] n205;
  wire [1:0] n206;
  wire n208;
  wire n210;
  wire n212;
  wire n214;
  wire n216;
  wire n217;
  wire n218;
  wire n219;
  wire [1:0] n222;
  wire [2:0] n224;
  wire [31:0] n226;
  wire [31:0] n228;
  wire n230;
  wire n232;
  wire n234;
  wire n236;
  wire [1:0] n239;
  wire n240;
  wire [1:0] n241;
  wire n242;
  wire n243;
  wire n244;
  wire n245;
  wire n247;
  wire n249;
  wire n250;
  wire n251;
  wire n253;
  wire n254;
  wire [1:0] n257;
  wire [31:0] n259;
  wire n261;
  wire n262;
  wire n264;
  wire n266;
  wire n268;
  wire n269;
  wire n270;
  wire n272;
  wire n274;
  wire n276;
  wire [2:0] n277;
  reg [31:0] n278;
  reg [31:0] n279;
  reg [31:0] n280;
  reg [31:0] n281;
  wire [1:0] n284;
  wire [31:0] n285;
  wire [31:0] n286;
  wire [31:0] n287;
  wire [31:0] n288;
  wire n290;
  wire n292;
  wire n293;
  wire n295;
  wire n296;
  wire n298;
  wire n299;
  wire [3:0] n300;
  reg [1:0] n303;
  reg [2:0] n304;
  reg [31:0] n305;
  reg [31:0] n306;
  reg [31:0] n307;
  reg [31:0] n308;
  reg [31:0] n309;
  reg [31:0] n310;
  reg [31:0] n311;
  reg n312;
  reg n313;
  wire [1:0] n315;
  wire [2:0] n316;
  wire [31:0] n317;
  wire [31:0] n318;
  wire [31:0] n319;
  wire [31:0] n320;
  wire [31:0] n321;
  wire [31:0] n322;
  wire [31:0] n323;
  wire n324;
  wire n325;
  wire [1:0] n327;
  wire [2:0] n329;
  wire [31:0] n330;
  wire [31:0] n331;
  wire [31:0] n332;
  wire [31:0] n333;
  wire [31:0] n334;
  wire [31:0] n335;
  wire [31:0] n336;
  wire n337;
  wire n338;
  wire [2:0] n340;
  wire [31:0] n345;
  wire [31:0] n346;
  wire [31:0] n347;
  wire n351;
  wire n353;
  wire n355;
  wire n357;
  wire n358;
  wire [11:0] n359;
  wire [30:0] n360;
  wire [1:0] n361;
  wire n363;
  wire n365;
  wire n367;
  wire n369;
  wire n371;
  wire [27:0] n373;
  wire [31:0] n375;
  wire [31:0] n376;
  wire n378;
  wire n380;
  wire n382;
  wire [31:0] n384;
  wire n386;
  wire n388;
  wire [8:0] n389;
  reg [31:0] n392;
  reg [1:0] n395;
  wire [31:0] n397;
  wire [1:0] n400;
  wire n405;
  wire [1:0] n477;
  reg [1:0] n478;
  wire [31:0] n479;
  reg [31:0] n480;
  wire [1:0] n481;
  reg [1:0] n482;
  reg [2:0] n483;
  wire [31:0] n484;
  reg [31:0] n485;
  wire [31:0] n486;
  reg [31:0] n487;
  wire [31:0] n488;
  reg [31:0] n489;
  wire [31:0] n490;
  reg [31:0] n491;
  reg [31:0] n492;
  reg [31:0] n493;
  reg [31:0] n494;
  reg [31:0] n495;
  wire n496;
  reg n497;
  wire n498;
  reg n499;
  reg n500;
  reg n501;
  reg n502;
  reg n503;
  wire [31:0] n504;
  reg [31:0] n505;
  wire [31:0] n506;
  reg [31:0] n507;
  wire [3:0] n508;
  reg [3:0] n509;
  assign awready = n24; //(module output)
  assign wready = n27; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n478; //(module output)
  assign arready = n28; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n480; //(module output)
  assign rresp = n482; //(module output)
  assign req_valid = n37; //(module output)
  assign req_write = n42; //(module output)
  assign req_address = n47; //(module output)
  assign req_data = n51; //(module output)
  assign desc_src = src; //(module output)
  assign desc_dst = dst; //(module output)
  assign desc_length = len; //(module output)
  assign desc_offset = progress; //(module output)
  assign desc_tag = tag; //(module output)
  assign rsp_ready = n58; //(module output)
  assign status_observed = status; //(module output)
  assign bytes_observed = progress; //(module output)
  assign error_observed = err; //(module output)
  assign irq = n67; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:21:10 */
  assign state = n483; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:10 */
  assign src = n485; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:14 */
  assign dst = n487; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:18 */
  assign len = n489; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:22 */
  assign tag = n491; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:26 */
  assign progress = n492; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:35 */
  assign word_latch = n493; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:46 */
  assign terminal = n494; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:55 */
  assign err = n495; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:10 */
  assign enabled = n497; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:18 */
  assign cancel_pending = n499; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:33 */
  assign have_a = n500; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:40 */
  assign have_w = n501; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:47 */
  assign bv = n502; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:50 */
  assign rv = n503; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:10 */
  assign address = n505; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:18 */
  assign data = n507; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:25:10 */
  assign strobes = n509; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:26:10 */
  assign status = n64; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:12 */
  assign n22 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:27 */
  assign n23 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:23 */
  assign n24 = n22 & n23;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:43 */
  assign n25 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:58 */
  assign n26 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:28:54 */
  assign n27 = n25 & n26;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:29:12 */
  assign n28 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:29 */
  assign n31 = state == 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:51 */
  assign n33 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:43 */
  assign n34 = n31 | n33;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:85 */
  assign n35 = ~cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:67 */
  assign n36 = n35 & n34;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:18 */
  assign n37 = n36 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:34:28 */
  assign n41 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:34:18 */
  assign n42 = n41 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:46 */
  assign n44 = dst + progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:77 */
  assign n46 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:67 */
  assign n47 = n46 ? n44 : n48;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:127 */
  assign n48 = src + progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:36:13 */
  assign n49 = ~word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:36:28 */
  assign n51 = 1'b0 ? n49 : word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:37:28 */
  assign n54 = state == 3'b010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:37:51 */
  assign n56 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:37:43 */
  assign n57 = n54 | n56;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:37:18 */
  assign n58 = n57 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:38:20 */
  assign n61 = terminal | 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:38:45 */
  assign n63 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:38:35 */
  assign n64 = n63 ? n61 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:40:29 */
  assign n66 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:40:16 */
  assign n67 = n66 ? enabled : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:45:15 */
  assign n74 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:32 */
  assign n76 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:53 */
  assign n77 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:47 */
  assign n78 = n77 & n76;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:16 */
  assign n79 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:29 */
  assign n81 = n79 == 12'b000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:58 */
  assign n82 = n81 & n78;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:16 */
  assign n84 = strobes == 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:76 */
  assign n85 = n84 & n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:32 */
  assign n87 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:24 */
  assign n88 = n87 & n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:54 */
  assign n90 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:45 */
  assign n91 = n90 & n88;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:56:40 */
  assign n92 = cancel_pending | n91;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:58:9 */
  assign n94 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:62:11 */
  assign n96 = n91 ? 3'b000 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:62:11 */
  assign n98 = n91 ? 32'b00000000000000000000000000001000 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:61:11 */
  assign n100 = req_ready ? 3'b010 : n96;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:61:11 */
  assign n101 = req_ready ? terminal : n98;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:60:11 */
  assign n103 = cancel_pending ? 3'b000 : n100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:60:11 */
  assign n105 = cancel_pending ? 32'b00000000000000000000000000001000 : n101;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:59:9 */
  assign n107 = state == 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:25 */
  assign n109 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:66:13 */
  assign n112 = n92 ? 3'b000 : 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:66:13 */
  assign n113 = n92 ? word_latch : rsp_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:66:13 */
  assign n115 = n92 ? 32'b00000000000000000000000000001000 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n117 = n109 ? 3'b000 : n112;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n118 = n109 ? word_latch : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n120 = n109 ? 32'b00000000000000000000000000000100 : n115;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n121 = n125 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n122 = rsp_valid ? n117 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n123 = rsp_valid ? n118 : word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n124 = rsp_valid ? n120 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n125 = n109 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:63:9 */
  assign n127 = state == 3'b010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:11 */
  assign n129 = n91 ? 3'b000 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:11 */
  assign n131 = n91 ? 32'b00000000000000000000000000001000 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:71:11 */
  assign n133 = req_ready ? 3'b100 : n129;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:71:11 */
  assign n134 = req_ready ? terminal : n131;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:70:11 */
  assign n136 = cancel_pending ? 3'b000 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:70:11 */
  assign n138 = cancel_pending ? 32'b00000000000000000000000000001000 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:9 */
  assign n140 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:25 */
  assign n142 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:79:60 */
  assign n144 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:39 */
  assign n146 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:41 */
  assign n147 = n146 == len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:15 */
  assign n150 = n147 ? 3'b000 : 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:15 */
  assign n152 = n147 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:15 */
  assign n154 = n92 ? 3'b000 : n150;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:15 */
  assign n156 = n92 ? 32'b00000000000000000000000000001000 : n152;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n158 = n142 ? 3'b000 : n154;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n159 = n142 ? progress : n144;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n161 = n142 ? 32'b00000000000000000000000000000100 : n156;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n162 = n166 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n163 = rsp_valid ? n158 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n164 = rsp_valid ? n159 : progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n165 = rsp_valid ? n161 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n166 = n142 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:9 */
  assign n168 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  assign n169 = {n168, n140, n127, n107, n94};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n169)
      5'b10000: n171 = n163;
      5'b01000: n171 = n136;
      5'b00100: n171 = n122;
      5'b00010: n171 = n103;
      5'b00001: n171 = state;
      default: n171 = 3'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n169)
      5'b10000: n173 = n164;
      5'b01000: n173 = progress;
      5'b00100: n173 = progress;
      5'b00010: n173 = progress;
      5'b00001: n173 = progress;
      default: n173 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n169)
      5'b10000: n175 = word_latch;
      5'b01000: n175 = word_latch;
      5'b00100: n175 = n123;
      5'b00010: n175 = word_latch;
      5'b00001: n175 = word_latch;
      default: n175 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n169)
      5'b10000: n177 = n165;
      5'b01000: n177 = n138;
      5'b00100: n177 = n124;
      5'b00010: n177 = n105;
      5'b00001: n177 = terminal;
      default: n177 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n169)
      5'b10000: n179 = n162;
      5'b01000: n179 = err;
      5'b00100: n179 = n121;
      5'b00010: n179 = err;
      5'b00001: n179 = err;
      default: n179 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:17 */
  assign n180 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:7 */
  assign n182 = n180 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n183 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:7 */
  assign n185 = n183 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:32 */
  assign n186 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:22 */
  assign n187 = n186 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:43 */
  assign n188 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:37 */
  assign n189 = n188 & n187;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:7 */
  assign n191 = n189 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:31 */
  assign n193 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:21 */
  assign n194 = n193 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:42 */
  assign n195 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:36 */
  assign n196 = n195 & n194;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:7 */
  assign n198 = n196 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:21 */
  assign n201 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:42 */
  assign n202 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:36 */
  assign n203 = n202 & n201;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:92:44 */
  assign n204 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:92:17 */
  assign n205 = {19'b0, n204};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:19 */
  assign n206 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:31 */
  assign n208 = n206 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:22 */
  assign n210 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:22 */
  assign n212 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:25 */
  assign n214 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:43 */
  assign n216 = terminal == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:31 */
  assign n217 = n216 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:74 */
  assign n218 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:56 */
  assign n219 = n218 & n217;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:17 */
  assign n222 = n219 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n224 = n242 ? 3'b001 : n171;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n226 = n243 ? 32'b00000000000000000000000000000000 : n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n228 = n244 ? 32'b00000000000000000000000000000000 : n179;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:17 */
  assign n230 = n219 ? 1'b0 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:25 */
  assign n232 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:103:25 */
  assign n234 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n236 = n240 ? 1'b1 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n239 = n232 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n240 = n234 & n232;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n241 = n212 ? n222 : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n242 = n219 & n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n243 = n219 & n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n244 = n219 & n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n245 = n212 ? n230 : n236;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:13 */
  assign n247 = n205 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:23 */
  assign n249 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:47 */
  assign n250 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:29 */
  assign n251 = n250 & n249;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:60 */
  assign n253 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:52 */
  assign n254 = n253 & n251;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:15 */
  assign n257 = n254 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:15 */
  assign n259 = n254 ? 32'b00000000000000000000000000000000 : n177;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:105:13 */
  assign n261 = n205 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:49 */
  assign n262 = data[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:13 */
  assign n264 = n205 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:23 */
  assign n266 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:41 */
  assign n268 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:30 */
  assign n269 = n266 | n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:55 */
  assign n270 = n269 | adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:19 */
  assign n272 = n205 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:43 */
  assign n274 = n205 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:67 */
  assign n276 = n205 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  assign n277 = {n276, n274, n272};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n277)
      3'b100: n278 = src;
      3'b010: n278 = src;
      3'b001: n278 = data;
      default: n278 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n277)
      3'b100: n279 = dst;
      3'b010: n279 = data;
      3'b001: n279 = dst;
      default: n279 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n277)
      3'b100: n280 = data;
      3'b010: n280 = len;
      3'b001: n280 = len;
      default: n280 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n277)
      3'b100: n281 = tag;
      3'b010: n281 = tag;
      3'b001: n281 = tag;
      default: n281 = data;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n284 = n270 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n285 = n270 ? src : n278;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n286 = n270 ? dst : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n287 = n270 ? len : n280;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n288 = n270 ? tag : n281;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:13 */
  assign n290 = n205 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:26 */
  assign n292 = n205 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:26 */
  assign n293 = n290 | n292;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:36 */
  assign n295 = n205 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:36 */
  assign n296 = n293 | n295;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:49 */
  assign n298 = n205 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:49 */
  assign n299 = n296 | n298;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  assign n300 = {n299, n264, n261, n247};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n303 = n284;
      4'b0100: n303 = 2'b00;
      4'b0010: n303 = n257;
      4'b0001: n303 = n241;
      default: n303 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n304 = n171;
      4'b0100: n304 = n171;
      4'b0010: n304 = n171;
      4'b0001: n304 = n224;
      default: n304 = n171;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n305 = n285;
      4'b0100: n305 = src;
      4'b0010: n305 = src;
      4'b0001: n305 = src;
      default: n305 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n306 = n286;
      4'b0100: n306 = dst;
      4'b0010: n306 = dst;
      4'b0001: n306 = dst;
      default: n306 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n307 = n287;
      4'b0100: n307 = len;
      4'b0010: n307 = len;
      4'b0001: n307 = len;
      default: n307 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n308 = n288;
      4'b0100: n308 = tag;
      4'b0010: n308 = tag;
      4'b0001: n308 = tag;
      default: n308 = tag;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n309 = n173;
      4'b0100: n309 = n173;
      4'b0010: n309 = n173;
      4'b0001: n309 = n226;
      default: n309 = n173;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n310 = n177;
      4'b0100: n310 = n177;
      4'b0010: n310 = n259;
      4'b0001: n310 = n177;
      default: n310 = n177;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n311 = n179;
      4'b0100: n311 = n179;
      4'b0010: n311 = n179;
      4'b0001: n311 = n228;
      default: n311 = n179;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n312 = enabled;
      4'b0100: n312 = n262;
      4'b0010: n312 = enabled;
      4'b0001: n312 = enabled;
      default: n312 = enabled;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n300)
      4'b1000: n313 = cancel_pending;
      4'b0100: n313 = cancel_pending;
      4'b0010: n313 = cancel_pending;
      4'b0001: n313 = n245;
      default: n313 = cancel_pending;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n315 = n210 ? 2'b10 : n303;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n316 = n210 ? n171 : n304;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n317 = n210 ? src : n305;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n318 = n210 ? dst : n306;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n319 = n210 ? len : n307;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n320 = n210 ? tag : n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n321 = n210 ? n173 : n309;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n322 = n210 ? n177 : n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n323 = n210 ? n179 : n311;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n324 = n210 ? enabled : n312;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n325 = n210 ? cancel_pending : n313;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n327 = n208 ? 2'b11 : n315;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n329 = n208 ? n171 : n316;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n330 = n208 ? src : n317;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n331 = n208 ? dst : n318;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n332 = n208 ? len : n319;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n333 = n208 ? tag : n320;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n334 = n208 ? n173 : n321;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n335 = n208 ? n177 : n322;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n336 = n208 ? n179 : n323;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n337 = n208 ? enabled : n324;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n338 = n208 ? cancel_pending : n325;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n340 = n203 ? n329 : n171;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n345 = n203 ? n334 : n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n346 = n203 ? n335 : n177;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n347 = n203 ? n336 : n179;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n351 = n203 ? 1'b0 : n191;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n353 = n203 ? 1'b0 : n198;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n355 = n203 ? 1'b1 : n182;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:28 */
  assign n357 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:22 */
  assign n358 = n357 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:122:43 */
  assign n359 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:122:17 */
  assign n360 = {19'b0, n359};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:18 */
  assign n361 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:30 */
  assign n363 = n361 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:126:13 */
  assign n365 = n360 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:13 */
  assign n367 = n360 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:38 */
  assign n369 = n360 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:63 */
  assign n371 = n360 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:66 */
  assign n373 = {27'b000000000000000000000000000, adapter_active};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:83 */
  assign n375 = {n373, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:44 */
  assign n376 = status | n375;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:13 */
  assign n378 = n360 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:129:13 */
  assign n380 = n360 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:129:45 */
  assign n382 = n360 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:130:60 */
  assign n384 = {31'b0000000000000000000000000000000, enabled};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:130:13 */
  assign n386 = n360 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:131:13 */
  assign n388 = n360 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  assign n389 = {n388, n386, n382, n380, n378, n371, n369, n367, n365};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  always @*
    case (n389)
      9'b100000000: n392 = err;
      9'b010000000: n392 = n384;
      9'b001000000: n392 = tag;
      9'b000100000: n392 = progress;
      9'b000010000: n392 = n376;
      9'b000001000: n392 = len;
      9'b000000100: n392 = dst;
      9'b000000010: n392 = src;
      9'b000000001: n392 = 32'b01010110010001000100110100110001;
      default: n392 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  always @*
    case (n389)
      9'b100000000: n395 = 2'b00;
      9'b010000000: n395 = 2'b00;
      9'b001000000: n395 = 2'b00;
      9'b000100000: n395 = 2'b00;
      9'b000010000: n395 = 2'b00;
      9'b000001000: n395 = 2'b00;
      9'b000000100: n395 = 2'b00;
      9'b000000010: n395 = 2'b00;
      9'b000000001: n395 = 2'b00;
      default: n395 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:9 */
  assign n397 = n363 ? 32'b00000000000000000000000000000000 : n392;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:9 */
  assign n400 = n363 ? 2'b11 : n395;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:7 */
  assign n405 = n358 ? 1'b1 : n185;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n477 = n203 ? n327 : n478;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n478 <= 2'b00;
    else
      n478 <= n477;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n479 = n358 ? n397 : n480;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n480 <= 32'b00000000000000000000000000000000;
    else
      n480 <= n479;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n481 = n358 ? n400 : n482;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n482 <= 2'b00;
    else
      n482 <= n481;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n483 <= 3'b000;
    else
      n483 <= n340;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n484 = n203 ? n330 : src;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n485 <= 32'b00000000000000000000000000000000;
    else
      n485 <= n484;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n486 = n203 ? n331 : dst;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n487 <= 32'b00000000000000000000000000000000;
    else
      n487 <= n486;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n488 = n203 ? n332 : len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n489 <= 32'b00000000000000000000000000000000;
    else
      n489 <= n488;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n490 = n203 ? n333 : tag;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n491 <= 32'b00000000000000000000000000000000;
    else
      n491 <= n490;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n492 <= 32'b00000000000000000000000000000000;
    else
      n492 <= n345;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n493 <= 32'b00000000000000000000000000000000;
    else
      n493 <= n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n494 <= 32'b00000000000000000000000000000000;
    else
      n494 <= n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n495 <= 32'b00000000000000000000000000000000;
    else
      n495 <= n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n496 = n203 ? n337 : enabled;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n497 <= 1'b0;
    else
      n497 <= n496;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n498 = n203 ? n338 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n499 <= 1'b0;
    else
      n499 <= n498;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n500 <= 1'b0;
    else
      n500 <= n351;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n501 <= 1'b0;
    else
      n501 <= n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n502 <= 1'b0;
    else
      n502 <= n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n503 <= 1'b0;
    else
      n503 <= n405;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n504 = n189 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n505 <= 32'b00000000000000000000000000000000;
    else
      n505 <= n504;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n506 = n196 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n507 <= 32'b00000000000000000000000000000000;
    else
      n507 <= n506;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n508 = n196 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n509 <= 4'b0000;
    else
      n509 <= n508;
endmodule

