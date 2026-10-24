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
  wire n39;
  wire n40;
  wire [31:0] n42;
  wire n44;
  wire [31:0] n45;
  wire [31:0] n46;
  wire [31:0] n47;
  wire [31:0] n49;
  wire n52;
  wire n54;
  wire n55;
  wire n56;
  wire [31:0] n59;
  wire n61;
  wire [31:0] n62;
  wire n64;
  wire n65;
  wire n70;
  wire n73;
  wire [2:0] n75;
  wire n77;
  wire n79;
  wire [2:0] n82;
  wire [31:0] n83;
  wire [31:0] n85;
  wire [2:0] n87;
  wire [31:0] n88;
  wire [31:0] n90;
  wire [31:0] n91;
  wire [2:0] n92;
  wire [31:0] n93;
  wire [31:0] n94;
  wire n95;
  wire n97;
  wire [2:0] n99;
  wire [31:0] n101;
  wire n103;
  wire n105;
  wire [31:0] n107;
  wire [31:0] n109;
  wire n110;
  wire [2:0] n113;
  wire [31:0] n115;
  wire [2:0] n117;
  wire [31:0] n119;
  wire [2:0] n121;
  wire [31:0] n122;
  wire [31:0] n124;
  wire [31:0] n125;
  wire [2:0] n126;
  wire [31:0] n127;
  wire [31:0] n128;
  wire n129;
  wire n131;
  wire [4:0] n132;
  reg [2:0] n134;
  reg [31:0] n136;
  reg [31:0] n138;
  reg [31:0] n140;
  reg [31:0] n142;
  wire n143;
  wire n145;
  wire n146;
  wire n148;
  wire n149;
  wire n150;
  wire n151;
  wire n152;
  wire n154;
  wire n156;
  wire n157;
  wire n158;
  wire n159;
  wire n161;
  wire n164;
  wire n165;
  wire n166;
  wire [11:0] n167;
  wire [30:0] n168;
  wire [1:0] n169;
  wire n171;
  wire n173;
  wire n175;
  wire n177;
  wire n179;
  wire n180;
  wire n181;
  wire n182;
  wire [1:0] n185;
  wire [2:0] n187;
  wire [31:0] n189;
  wire [31:0] n191;
  wire n193;
  wire n195;
  wire n197;
  wire n199;
  wire [1:0] n202;
  wire n203;
  wire [1:0] n204;
  wire n205;
  wire n206;
  wire n207;
  wire n208;
  wire n210;
  wire n212;
  wire n213;
  wire n214;
  wire n216;
  wire n217;
  wire [1:0] n220;
  wire [31:0] n222;
  wire n224;
  wire n225;
  wire n227;
  wire n229;
  wire n231;
  wire n232;
  wire n233;
  wire n235;
  wire n237;
  wire n239;
  wire [2:0] n240;
  reg [31:0] n241;
  reg [31:0] n242;
  reg [31:0] n243;
  reg [31:0] n244;
  wire [1:0] n247;
  wire [31:0] n248;
  wire [31:0] n249;
  wire [31:0] n250;
  wire [31:0] n251;
  wire n253;
  wire n255;
  wire n256;
  wire n258;
  wire n259;
  wire n261;
  wire n262;
  wire [3:0] n263;
  reg [1:0] n266;
  reg [2:0] n267;
  reg [31:0] n268;
  reg [31:0] n269;
  reg [31:0] n270;
  reg [31:0] n271;
  reg [31:0] n272;
  reg [31:0] n273;
  reg [31:0] n274;
  reg n275;
  reg n276;
  wire [1:0] n278;
  wire [2:0] n279;
  wire [31:0] n280;
  wire [31:0] n281;
  wire [31:0] n282;
  wire [31:0] n283;
  wire [31:0] n284;
  wire [31:0] n285;
  wire [31:0] n286;
  wire n287;
  wire n288;
  wire [1:0] n290;
  wire [2:0] n292;
  wire [31:0] n293;
  wire [31:0] n294;
  wire [31:0] n295;
  wire [31:0] n296;
  wire [31:0] n297;
  wire [31:0] n298;
  wire [31:0] n299;
  wire n300;
  wire n301;
  wire [2:0] n303;
  wire [31:0] n308;
  wire [31:0] n309;
  wire [31:0] n310;
  wire n314;
  wire n316;
  wire n318;
  wire n320;
  wire n321;
  wire [11:0] n322;
  wire [30:0] n323;
  wire [1:0] n324;
  wire n326;
  wire n328;
  wire n330;
  wire n332;
  wire n334;
  wire [27:0] n336;
  wire [31:0] n338;
  wire [31:0] n339;
  wire n341;
  wire n343;
  wire n345;
  wire [31:0] n347;
  wire n349;
  wire n351;
  wire [8:0] n352;
  reg [31:0] n355;
  reg [1:0] n358;
  wire [31:0] n360;
  wire [1:0] n363;
  wire n368;
  wire [1:0] n436;
  reg [1:0] n437;
  wire [31:0] n438;
  reg [31:0] n439;
  wire [1:0] n440;
  reg [1:0] n441;
  reg [2:0] n442;
  wire [31:0] n443;
  reg [31:0] n444;
  wire [31:0] n445;
  reg [31:0] n446;
  wire [31:0] n447;
  reg [31:0] n448;
  wire [31:0] n449;
  reg [31:0] n450;
  reg [31:0] n451;
  reg [31:0] n452;
  reg [31:0] n453;
  reg [31:0] n454;
  wire n455;
  reg n456;
  wire n457;
  reg n458;
  reg n459;
  reg n460;
  reg n461;
  reg n462;
  wire [31:0] n463;
  reg [31:0] n464;
  wire [31:0] n465;
  reg [31:0] n466;
  wire [3:0] n467;
  reg [3:0] n468;
  assign awready = n24; //(module output)
  assign wready = n27; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n437; //(module output)
  assign arready = n28; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n439; //(module output)
  assign rresp = n441; //(module output)
  assign req_valid = n35; //(module output)
  assign req_write = n40; //(module output)
  assign req_address = n45; //(module output)
  assign req_data = n49; //(module output)
  assign desc_src = src; //(module output)
  assign desc_dst = dst; //(module output)
  assign desc_length = len; //(module output)
  assign desc_offset = progress; //(module output)
  assign desc_tag = tag; //(module output)
  assign rsp_ready = n56; //(module output)
  assign status_observed = status; //(module output)
  assign bytes_observed = progress; //(module output)
  assign error_observed = err; //(module output)
  assign irq = n65; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:21:10 */
  assign state = n442; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:10 */
  assign src = n444; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:14 */
  assign dst = n446; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:18 */
  assign len = n448; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:22 */
  assign tag = n450; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:26 */
  assign progress = n451; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:35 */
  assign word_latch = n452; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:46 */
  assign terminal = n453; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:55 */
  assign err = n454; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:10 */
  assign enabled = n456; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:18 */
  assign cancel_pending = n458; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:33 */
  assign have_a = n459; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:40 */
  assign have_w = n460; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:47 */
  assign bv = n461; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:50 */
  assign rv = n462; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:10 */
  assign address = n464; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:18 */
  assign data = n466; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:25:10 */
  assign strobes = n468; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:26:10 */
  assign status = n62; // (signal)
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:31:28 */
  assign n31 = state == 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:31:50 */
  assign n33 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:31:42 */
  assign n34 = n31 | n33;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:31:18 */
  assign n35 = n34 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:32:28 */
  assign n39 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:32:18 */
  assign n40 = n39 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:46 */
  assign n42 = dst + progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:77 */
  assign n44 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:67 */
  assign n45 = n44 ? n42 : n46;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:33:127 */
  assign n46 = src + progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:34:13 */
  assign n47 = ~word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:34:28 */
  assign n49 = 1'b0 ? n47 : word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:28 */
  assign n52 = state == 3'b010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:51 */
  assign n54 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:43 */
  assign n55 = n52 | n54;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:35:18 */
  assign n56 = n55 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:36:20 */
  assign n59 = terminal | 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:36:45 */
  assign n61 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:36:35 */
  assign n62 = n61 ? n59 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:38:29 */
  assign n64 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:38:16 */
  assign n65 = n64 ? enabled : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:42:15 */
  assign n70 = ~reset_n;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:49:9 */
  assign n73 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:51:11 */
  assign n75 = req_ready ? 3'b010 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:9 */
  assign n77 = state == 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:25 */
  assign n79 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:13 */
  assign n82 = cancel_pending ? 3'b000 : 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:13 */
  assign n83 = cancel_pending ? word_latch : rsp_data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:55:13 */
  assign n85 = cancel_pending ? 32'b00000000000000000000000000001000 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:13 */
  assign n87 = n79 ? 3'b000 : n82;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:13 */
  assign n88 = n79 ? word_latch : n83;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:54:13 */
  assign n90 = n79 ? 32'b00000000000000000000000000000100 : n85;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:11 */
  assign n91 = n95 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:11 */
  assign n92 = rsp_valid ? n87 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:11 */
  assign n93 = rsp_valid ? n88 : word_latch;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:11 */
  assign n94 = rsp_valid ? n90 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:53:11 */
  assign n95 = n79 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:52:9 */
  assign n97 = state == 3'b010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:59:11 */
  assign n99 = req_ready ? 3'b100 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:59:11 */
  assign n101 = req_ready ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:58:9 */
  assign n103 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:25 */
  assign n105 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:67:60 */
  assign n107 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:39 */
  assign n109 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:41 */
  assign n110 = n109 == len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:15 */
  assign n113 = n110 ? 3'b000 : 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:15 */
  assign n115 = n110 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:68:15 */
  assign n117 = cancel_pending ? 3'b000 : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:68:15 */
  assign n119 = cancel_pending ? 32'b00000000000000000000000000001000 : n115;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n121 = n105 ? 3'b000 : n117;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n122 = n105 ? progress : n107;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n124 = n105 ? 32'b00000000000000000000000000000100 : n119;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n125 = n129 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n126 = rsp_valid ? n121 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n127 = rsp_valid ? n122 : progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n128 = rsp_valid ? n124 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n129 = n105 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:63:9 */
  assign n131 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  assign n132 = {n131, n103, n97, n77, n73};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n132)
      5'b10000: n134 = n126;
      5'b01000: n134 = n99;
      5'b00100: n134 = n92;
      5'b00010: n134 = n75;
      5'b00001: n134 = state;
      default: n134 = 3'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n132)
      5'b10000: n136 = n127;
      5'b01000: n136 = progress;
      5'b00100: n136 = progress;
      5'b00010: n136 = progress;
      5'b00001: n136 = progress;
      default: n136 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n132)
      5'b10000: n138 = word_latch;
      5'b01000: n138 = word_latch;
      5'b00100: n138 = n93;
      5'b00010: n138 = word_latch;
      5'b00001: n138 = word_latch;
      default: n138 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n132)
      5'b10000: n140 = n128;
      5'b01000: n140 = n101;
      5'b00100: n140 = n94;
      5'b00010: n140 = terminal;
      5'b00001: n140 = terminal;
      default: n140 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n132)
      5'b10000: n142 = n125;
      5'b01000: n142 = err;
      5'b00100: n142 = n91;
      5'b00010: n142 = err;
      5'b00001: n142 = err;
      default: n142 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:17 */
  assign n143 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:7 */
  assign n145 = n143 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:17 */
  assign n146 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:7 */
  assign n148 = n146 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:32 */
  assign n149 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:22 */
  assign n150 = n149 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:43 */
  assign n151 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:37 */
  assign n152 = n151 & n150;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:7 */
  assign n154 = n152 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:31 */
  assign n156 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:21 */
  assign n157 = n156 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:42 */
  assign n158 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:36 */
  assign n159 = n158 & n157;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:7 */
  assign n161 = n159 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:21 */
  assign n164 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:42 */
  assign n165 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:36 */
  assign n166 = n165 & n164;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:44 */
  assign n167 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:17 */
  assign n168 = {19'b0, n167};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:19 */
  assign n169 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:31 */
  assign n171 = n169 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:22 */
  assign n173 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:22 */
  assign n175 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:25 */
  assign n177 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:43 */
  assign n179 = terminal == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:31 */
  assign n180 = n179 & n177;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:74 */
  assign n181 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:56 */
  assign n182 = n181 & n180;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n185 = n182 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n187 = n205 ? 3'b001 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n189 = n206 ? 32'b00000000000000000000000000000000 : n136;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n191 = n207 ? 32'b00000000000000000000000000000000 : n142;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n193 = n182 ? 1'b0 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:25 */
  assign n195 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:91:25 */
  assign n197 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n199 = n203 ? 1'b1 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n202 = n195 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n203 = n197 & n195;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n204 = n175 ? n185 : n202;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n205 = n182 & n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n206 = n182 & n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n207 = n182 & n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n208 = n175 ? n193 : n199;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:85:13 */
  assign n210 = n168 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:23 */
  assign n212 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:47 */
  assign n213 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:29 */
  assign n214 = n213 & n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:60 */
  assign n216 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:52 */
  assign n217 = n216 & n214;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:15 */
  assign n220 = n217 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:15 */
  assign n222 = n217 ? 32'b00000000000000000000000000000000 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:13 */
  assign n224 = n168 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:49 */
  assign n225 = data[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:13 */
  assign n227 = n168 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:23 */
  assign n229 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:41 */
  assign n231 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:30 */
  assign n232 = n229 | n231;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:55 */
  assign n233 = n232 | adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:19 */
  assign n235 = n168 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:43 */
  assign n237 = n168 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:67 */
  assign n239 = n168 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  assign n240 = {n239, n237, n235};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n240)
      3'b100: n241 = src;
      3'b010: n241 = src;
      3'b001: n241 = data;
      default: n241 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n240)
      3'b100: n242 = dst;
      3'b010: n242 = data;
      3'b001: n242 = dst;
      default: n242 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n240)
      3'b100: n243 = data;
      3'b010: n243 = len;
      3'b001: n243 = len;
      default: n243 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n240)
      3'b100: n244 = tag;
      3'b010: n244 = tag;
      3'b001: n244 = tag;
      default: n244 = data;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n247 = n233 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n248 = n233 ? src : n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n249 = n233 ? dst : n242;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n250 = n233 ? len : n243;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n251 = n233 ? tag : n244;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:13 */
  assign n253 = n168 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:26 */
  assign n255 = n168 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:26 */
  assign n256 = n253 | n255;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:36 */
  assign n258 = n168 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:36 */
  assign n259 = n256 | n258;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:49 */
  assign n261 = n168 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:49 */
  assign n262 = n259 | n261;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  assign n263 = {n262, n227, n224, n210};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n266 = n247;
      4'b0100: n266 = 2'b00;
      4'b0010: n266 = n220;
      4'b0001: n266 = n204;
      default: n266 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n267 = n134;
      4'b0100: n267 = n134;
      4'b0010: n267 = n134;
      4'b0001: n267 = n187;
      default: n267 = n134;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n268 = n248;
      4'b0100: n268 = src;
      4'b0010: n268 = src;
      4'b0001: n268 = src;
      default: n268 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n269 = n249;
      4'b0100: n269 = dst;
      4'b0010: n269 = dst;
      4'b0001: n269 = dst;
      default: n269 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n270 = n250;
      4'b0100: n270 = len;
      4'b0010: n270 = len;
      4'b0001: n270 = len;
      default: n270 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n271 = n251;
      4'b0100: n271 = tag;
      4'b0010: n271 = tag;
      4'b0001: n271 = tag;
      default: n271 = tag;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n272 = n136;
      4'b0100: n272 = n136;
      4'b0010: n272 = n136;
      4'b0001: n272 = n189;
      default: n272 = n136;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n273 = n140;
      4'b0100: n273 = n140;
      4'b0010: n273 = n222;
      4'b0001: n273 = n140;
      default: n273 = n140;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n274 = n142;
      4'b0100: n274 = n142;
      4'b0010: n274 = n142;
      4'b0001: n274 = n191;
      default: n274 = n142;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n275 = enabled;
      4'b0100: n275 = n225;
      4'b0010: n275 = enabled;
      4'b0001: n275 = enabled;
      default: n275 = enabled;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n263)
      4'b1000: n276 = cancel_pending;
      4'b0100: n276 = cancel_pending;
      4'b0010: n276 = cancel_pending;
      4'b0001: n276 = n208;
      default: n276 = cancel_pending;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n278 = n173 ? 2'b10 : n266;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n279 = n173 ? n134 : n267;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n280 = n173 ? src : n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n281 = n173 ? dst : n269;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n282 = n173 ? len : n270;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n283 = n173 ? tag : n271;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n284 = n173 ? n136 : n272;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n285 = n173 ? n140 : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n286 = n173 ? n142 : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n287 = n173 ? enabled : n275;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n288 = n173 ? cancel_pending : n276;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n290 = n171 ? 2'b11 : n278;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n292 = n171 ? n134 : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n293 = n171 ? src : n280;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n294 = n171 ? dst : n281;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n295 = n171 ? len : n282;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n296 = n171 ? tag : n283;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n297 = n171 ? n136 : n284;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n298 = n171 ? n140 : n285;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n299 = n171 ? n142 : n286;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n300 = n171 ? enabled : n287;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n301 = n171 ? cancel_pending : n288;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n303 = n166 ? n292 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n308 = n166 ? n297 : n136;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n309 = n166 ? n298 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n310 = n166 ? n299 : n142;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n314 = n166 ? 1'b0 : n154;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n316 = n166 ? 1'b0 : n161;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n318 = n166 ? 1'b1 : n145;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:28 */
  assign n320 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:22 */
  assign n321 = n320 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:43 */
  assign n322 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:17 */
  assign n323 = {19'b0, n322};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:18 */
  assign n324 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:30 */
  assign n326 = n324 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:114:13 */
  assign n328 = n323 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:13 */
  assign n330 = n323 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:38 */
  assign n332 = n323 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:63 */
  assign n334 = n323 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:66 */
  assign n336 = {27'b000000000000000000000000000, adapter_active};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:83 */
  assign n338 = {n336, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:44 */
  assign n339 = status | n338;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:13 */
  assign n341 = n323 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:117:13 */
  assign n343 = n323 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:117:45 */
  assign n345 = n323 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:118:60 */
  assign n347 = {31'b0000000000000000000000000000000, enabled};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:118:13 */
  assign n349 = n323 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:119:13 */
  assign n351 = n323 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  assign n352 = {n351, n349, n345, n343, n341, n334, n332, n330, n328};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  always @*
    case (n352)
      9'b100000000: n355 = err;
      9'b010000000: n355 = n347;
      9'b001000000: n355 = tag;
      9'b000100000: n355 = progress;
      9'b000010000: n355 = n339;
      9'b000001000: n355 = len;
      9'b000000100: n355 = dst;
      9'b000000010: n355 = src;
      9'b000000001: n355 = 32'b01010110010001000100110100110001;
      default: n355 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  always @*
    case (n352)
      9'b100000000: n358 = 2'b00;
      9'b010000000: n358 = 2'b00;
      9'b001000000: n358 = 2'b00;
      9'b000100000: n358 = 2'b00;
      9'b000010000: n358 = 2'b00;
      9'b000001000: n358 = 2'b00;
      9'b000000100: n358 = 2'b00;
      9'b000000010: n358 = 2'b00;
      9'b000000001: n358 = 2'b00;
      default: n358 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:9 */
  assign n360 = n326 ? 32'b00000000000000000000000000000000 : n355;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:9 */
  assign n363 = n326 ? 2'b11 : n358;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:7 */
  assign n368 = n321 ? 1'b1 : n148;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n436 = n166 ? n290 : n437;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n437 <= 2'b00;
    else
      n437 <= n436;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n438 = n321 ? n360 : n439;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n439 <= 32'b00000000000000000000000000000000;
    else
      n439 <= n438;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n440 = n321 ? n363 : n441;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n441 <= 2'b00;
    else
      n441 <= n440;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n442 <= 3'b000;
    else
      n442 <= n303;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n443 = n166 ? n293 : src;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n444 <= 32'b00000000000000000000000000000000;
    else
      n444 <= n443;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n445 = n166 ? n294 : dst;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n446 <= 32'b00000000000000000000000000000000;
    else
      n446 <= n445;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n447 = n166 ? n295 : len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n448 <= 32'b00000000000000000000000000000000;
    else
      n448 <= n447;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n449 = n166 ? n296 : tag;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n450 <= 32'b00000000000000000000000000000000;
    else
      n450 <= n449;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n451 <= 32'b00000000000000000000000000000000;
    else
      n451 <= n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n452 <= 32'b00000000000000000000000000000000;
    else
      n452 <= n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n453 <= 32'b00000000000000000000000000000000;
    else
      n453 <= n309;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n454 <= 32'b00000000000000000000000000000000;
    else
      n454 <= n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n455 = n166 ? n300 : enabled;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n456 <= 1'b0;
    else
      n456 <= n455;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n457 = n166 ? n301 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n458 <= 1'b0;
    else
      n458 <= n457;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n459 <= 1'b0;
    else
      n459 <= n314;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n460 <= 1'b0;
    else
      n460 <= n316;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n461 <= 1'b0;
    else
      n461 <= n318;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n462 <= 1'b0;
    else
      n462 <= n368;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n463 = n152 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n464 <= 32'b00000000000000000000000000000000;
    else
      n464 <= n463;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n465 = n159 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n466 <= 32'b00000000000000000000000000000000;
    else
      n466 <= n465;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n467 = n159 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n468 <= 4'b0000;
    else
      n468 <= n467;
endmodule

