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
  wire n101;
  wire n103;
  wire [31:0] n105;
  wire [31:0] n107;
  wire n108;
  wire [2:0] n111;
  wire [31:0] n113;
  wire [2:0] n115;
  wire [31:0] n117;
  wire [2:0] n119;
  wire [31:0] n120;
  wire [31:0] n122;
  wire [31:0] n123;
  wire [2:0] n124;
  wire [31:0] n125;
  wire [31:0] n126;
  wire n127;
  wire n129;
  wire [4:0] n130;
  reg [2:0] n132;
  reg [31:0] n134;
  reg [31:0] n136;
  reg [31:0] n138;
  reg [31:0] n140;
  wire n141;
  wire n143;
  wire n144;
  wire n146;
  wire n147;
  wire n148;
  wire n149;
  wire n150;
  wire n152;
  wire n154;
  wire n155;
  wire n156;
  wire n157;
  wire n159;
  wire n162;
  wire n163;
  wire n164;
  wire [11:0] n165;
  wire [30:0] n166;
  wire [1:0] n167;
  wire n169;
  wire n171;
  wire n173;
  wire n175;
  wire n177;
  wire n178;
  wire n179;
  wire n180;
  wire [1:0] n183;
  wire [2:0] n185;
  wire [31:0] n187;
  wire [31:0] n189;
  wire n191;
  wire n193;
  wire n195;
  wire n197;
  wire [1:0] n200;
  wire n201;
  wire [1:0] n202;
  wire n203;
  wire n204;
  wire n205;
  wire n206;
  wire n208;
  wire n210;
  wire n211;
  wire n212;
  wire n214;
  wire n215;
  wire [1:0] n218;
  wire [31:0] n220;
  wire n222;
  wire n223;
  wire n225;
  wire n227;
  wire n229;
  wire n230;
  wire n231;
  wire n233;
  wire n235;
  wire n237;
  wire [2:0] n238;
  reg [31:0] n239;
  reg [31:0] n240;
  reg [31:0] n241;
  reg [31:0] n242;
  wire [1:0] n245;
  wire [31:0] n246;
  wire [31:0] n247;
  wire [31:0] n248;
  wire [31:0] n249;
  wire n251;
  wire n253;
  wire n254;
  wire n256;
  wire n257;
  wire n259;
  wire n260;
  wire [3:0] n261;
  reg [1:0] n264;
  reg [2:0] n265;
  reg [31:0] n266;
  reg [31:0] n267;
  reg [31:0] n268;
  reg [31:0] n269;
  reg [31:0] n270;
  reg [31:0] n271;
  reg [31:0] n272;
  reg n273;
  reg n274;
  wire [1:0] n276;
  wire [2:0] n277;
  wire [31:0] n278;
  wire [31:0] n279;
  wire [31:0] n280;
  wire [31:0] n281;
  wire [31:0] n282;
  wire [31:0] n283;
  wire [31:0] n284;
  wire n285;
  wire n286;
  wire [1:0] n288;
  wire [2:0] n290;
  wire [31:0] n291;
  wire [31:0] n292;
  wire [31:0] n293;
  wire [31:0] n294;
  wire [31:0] n295;
  wire [31:0] n296;
  wire [31:0] n297;
  wire n298;
  wire n299;
  wire [2:0] n301;
  wire [31:0] n306;
  wire [31:0] n307;
  wire [31:0] n308;
  wire n312;
  wire n314;
  wire n316;
  wire n318;
  wire n319;
  wire [11:0] n320;
  wire [30:0] n321;
  wire [1:0] n322;
  wire n324;
  wire n326;
  wire n328;
  wire n330;
  wire n332;
  wire [27:0] n334;
  wire [31:0] n336;
  wire [31:0] n337;
  wire n339;
  wire n341;
  wire n343;
  wire [31:0] n345;
  wire n347;
  wire n349;
  wire [8:0] n350;
  reg [31:0] n353;
  reg [1:0] n356;
  wire [31:0] n358;
  wire [1:0] n361;
  wire n366;
  wire [1:0] n434;
  reg [1:0] n435;
  wire [31:0] n436;
  reg [31:0] n437;
  wire [1:0] n438;
  reg [1:0] n439;
  reg [2:0] n440;
  wire [31:0] n441;
  reg [31:0] n442;
  wire [31:0] n443;
  reg [31:0] n444;
  wire [31:0] n445;
  reg [31:0] n446;
  wire [31:0] n447;
  reg [31:0] n448;
  reg [31:0] n449;
  reg [31:0] n450;
  reg [31:0] n451;
  reg [31:0] n452;
  wire n453;
  reg n454;
  wire n455;
  reg n456;
  reg n457;
  reg n458;
  reg n459;
  reg n460;
  wire [31:0] n461;
  reg [31:0] n462;
  wire [31:0] n463;
  reg [31:0] n464;
  wire [3:0] n465;
  reg [3:0] n466;
  assign awready = n24; //(module output)
  assign wready = n27; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n435; //(module output)
  assign arready = n28; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n437; //(module output)
  assign rresp = n439; //(module output)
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
  assign state = n440; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:10 */
  assign src = n442; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:14 */
  assign dst = n444; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:18 */
  assign len = n446; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:22 */
  assign tag = n448; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:26 */
  assign progress = n449; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:35 */
  assign word_latch = n450; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:46 */
  assign terminal = n451; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:55 */
  assign err = n452; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:10 */
  assign enabled = n454; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:18 */
  assign cancel_pending = n456; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:33 */
  assign have_a = n457; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:40 */
  assign have_w = n458; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:47 */
  assign bv = n459; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:50 */
  assign rv = n460; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:10 */
  assign address = n462; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:18 */
  assign data = n464; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:25:10 */
  assign strobes = n466; // (signal)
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
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:58:9 */
  assign n101 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:25 */
  assign n103 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:67:60 */
  assign n105 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:39 */
  assign n107 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:41 */
  assign n108 = n107 == len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:15 */
  assign n111 = n108 ? 3'b000 : 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:15 */
  assign n113 = n108 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:68:15 */
  assign n115 = cancel_pending ? 3'b000 : n111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:68:15 */
  assign n117 = cancel_pending ? 32'b00000000000000000000000000001000 : n113;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n119 = n103 ? 3'b000 : n115;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n120 = n103 ? progress : n105;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:65:13 */
  assign n122 = n103 ? 32'b00000000000000000000000000000100 : n117;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n123 = n127 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n124 = rsp_valid ? n119 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n125 = rsp_valid ? n120 : progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n126 = rsp_valid ? n122 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:64:11 */
  assign n127 = n103 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:63:9 */
  assign n129 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  assign n130 = {n129, n101, n97, n77, n73};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n130)
      5'b10000: n132 = n124;
      5'b01000: n132 = n99;
      5'b00100: n132 = n92;
      5'b00010: n132 = n75;
      5'b00001: n132 = state;
      default: n132 = 3'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n130)
      5'b10000: n134 = n125;
      5'b01000: n134 = progress;
      5'b00100: n134 = progress;
      5'b00010: n134 = progress;
      5'b00001: n134 = progress;
      default: n134 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n130)
      5'b10000: n136 = word_latch;
      5'b01000: n136 = word_latch;
      5'b00100: n136 = n93;
      5'b00010: n136 = word_latch;
      5'b00001: n136 = word_latch;
      default: n136 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n130)
      5'b10000: n138 = n126;
      5'b01000: n138 = terminal;
      5'b00100: n138 = n94;
      5'b00010: n138 = terminal;
      5'b00001: n138 = terminal;
      default: n138 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:48:7 */
  always @*
    case (n130)
      5'b10000: n140 = n123;
      5'b01000: n140 = err;
      5'b00100: n140 = n91;
      5'b00010: n140 = err;
      5'b00001: n140 = err;
      default: n140 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:17 */
  assign n141 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:74:7 */
  assign n143 = n141 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:17 */
  assign n144 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:7 */
  assign n146 = n144 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:32 */
  assign n147 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:22 */
  assign n148 = n147 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:43 */
  assign n149 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:37 */
  assign n150 = n149 & n148;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:7 */
  assign n152 = n150 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:31 */
  assign n154 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:21 */
  assign n155 = n154 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:42 */
  assign n156 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:36 */
  assign n157 = n156 & n155;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:7 */
  assign n159 = n157 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:21 */
  assign n162 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:42 */
  assign n163 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:36 */
  assign n164 = n163 & n162;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:44 */
  assign n165 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:17 */
  assign n166 = {19'b0, n165};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:19 */
  assign n167 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:31 */
  assign n169 = n167 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:22 */
  assign n171 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:22 */
  assign n173 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:25 */
  assign n175 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:43 */
  assign n177 = terminal == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:31 */
  assign n178 = n177 & n175;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:74 */
  assign n179 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:56 */
  assign n180 = n179 & n178;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n183 = n180 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n185 = n203 ? 3'b001 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n187 = n204 ? 32'b00000000000000000000000000000000 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n189 = n205 ? 32'b00000000000000000000000000000000 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n191 = n180 ? 1'b0 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:25 */
  assign n193 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:91:25 */
  assign n195 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n197 = n201 ? 1'b1 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n200 = n193 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:15 */
  assign n201 = n195 & n193;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n202 = n173 ? n183 : n200;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n203 = n180 & n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n204 = n180 & n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n205 = n180 & n173;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:15 */
  assign n206 = n173 ? n191 : n197;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:85:13 */
  assign n208 = n166 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:23 */
  assign n210 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:47 */
  assign n211 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:29 */
  assign n212 = n211 & n210;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:60 */
  assign n214 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:52 */
  assign n215 = n214 & n212;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:15 */
  assign n218 = n215 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:15 */
  assign n220 = n215 ? 32'b00000000000000000000000000000000 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:13 */
  assign n222 = n166 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:49 */
  assign n223 = data[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:13 */
  assign n225 = n166 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:23 */
  assign n227 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:41 */
  assign n229 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:30 */
  assign n230 = n227 | n229;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:55 */
  assign n231 = n230 | adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:19 */
  assign n233 = n166 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:43 */
  assign n235 = n166 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:101:67 */
  assign n237 = n166 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  assign n238 = {n237, n235, n233};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n238)
      3'b100: n239 = src;
      3'b010: n239 = src;
      3'b001: n239 = data;
      default: n239 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n238)
      3'b100: n240 = dst;
      3'b010: n240 = data;
      3'b001: n240 = dst;
      default: n240 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n238)
      3'b100: n241 = data;
      3'b010: n241 = len;
      3'b001: n241 = len;
      default: n241 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:100:17 */
  always @*
    case (n238)
      3'b100: n242 = tag;
      3'b010: n242 = tag;
      3'b001: n242 = tag;
      default: n242 = data;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n245 = n231 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n246 = n231 ? src : n239;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n247 = n231 ? dst : n240;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n248 = n231 ? len : n241;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n249 = n231 ? tag : n242;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:13 */
  assign n251 = n166 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:26 */
  assign n253 = n166 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:26 */
  assign n254 = n251 | n253;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:36 */
  assign n256 = n166 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:36 */
  assign n257 = n254 | n256;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:49 */
  assign n259 = n166 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:49 */
  assign n260 = n257 | n259;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  assign n261 = {n260, n225, n222, n208};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n264 = n245;
      4'b0100: n264 = 2'b00;
      4'b0010: n264 = n218;
      4'b0001: n264 = n202;
      default: n264 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n265 = n132;
      4'b0100: n265 = n132;
      4'b0010: n265 = n132;
      4'b0001: n265 = n185;
      default: n265 = n132;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n266 = n246;
      4'b0100: n266 = src;
      4'b0010: n266 = src;
      4'b0001: n266 = src;
      default: n266 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n267 = n247;
      4'b0100: n267 = dst;
      4'b0010: n267 = dst;
      4'b0001: n267 = dst;
      default: n267 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n268 = n248;
      4'b0100: n268 = len;
      4'b0010: n268 = len;
      4'b0001: n268 = len;
      default: n268 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n269 = n249;
      4'b0100: n269 = tag;
      4'b0010: n269 = tag;
      4'b0001: n269 = tag;
      default: n269 = tag;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n270 = n134;
      4'b0100: n270 = n134;
      4'b0010: n270 = n134;
      4'b0001: n270 = n187;
      default: n270 = n134;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n271 = n138;
      4'b0100: n271 = n138;
      4'b0010: n271 = n220;
      4'b0001: n271 = n138;
      default: n271 = n138;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n272 = n140;
      4'b0100: n272 = n140;
      4'b0010: n272 = n140;
      4'b0001: n272 = n189;
      default: n272 = n140;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n273 = enabled;
      4'b0100: n273 = n223;
      4'b0010: n273 = enabled;
      4'b0001: n273 = enabled;
      default: n273 = enabled;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:84:11 */
  always @*
    case (n261)
      4'b1000: n274 = cancel_pending;
      4'b0100: n274 = cancel_pending;
      4'b0010: n274 = cancel_pending;
      4'b0001: n274 = n206;
      default: n274 = cancel_pending;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n276 = n171 ? 2'b10 : n264;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n277 = n171 ? n132 : n265;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n278 = n171 ? src : n266;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n279 = n171 ? dst : n267;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n280 = n171 ? len : n268;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n281 = n171 ? tag : n269;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n282 = n171 ? n134 : n270;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n283 = n171 ? n138 : n271;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n284 = n171 ? n140 : n272;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n285 = n171 ? enabled : n273;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:82:9 */
  assign n286 = n171 ? cancel_pending : n274;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n288 = n169 ? 2'b11 : n276;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n290 = n169 ? n132 : n277;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n291 = n169 ? src : n278;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n292 = n169 ? dst : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n293 = n169 ? len : n280;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n294 = n169 ? tag : n281;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n295 = n169 ? n134 : n282;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n296 = n169 ? n138 : n283;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n297 = n169 ? n140 : n284;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n298 = n169 ? enabled : n285;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:9 */
  assign n299 = n169 ? cancel_pending : n286;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n301 = n164 ? n290 : n132;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n306 = n164 ? n295 : n134;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n307 = n164 ? n296 : n138;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n308 = n164 ? n297 : n140;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n312 = n164 ? 1'b0 : n152;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n314 = n164 ? 1'b0 : n159;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:78:7 */
  assign n316 = n164 ? 1'b1 : n143;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:28 */
  assign n318 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:22 */
  assign n319 = n318 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:43 */
  assign n320 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:17 */
  assign n321 = {19'b0, n320};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:18 */
  assign n322 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:30 */
  assign n324 = n322 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:114:13 */
  assign n326 = n321 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:13 */
  assign n328 = n321 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:38 */
  assign n330 = n321 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:115:63 */
  assign n332 = n321 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:66 */
  assign n334 = {27'b000000000000000000000000000, adapter_active};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:83 */
  assign n336 = {n334, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:44 */
  assign n337 = status | n336;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:116:13 */
  assign n339 = n321 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:117:13 */
  assign n341 = n321 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:117:45 */
  assign n343 = n321 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:118:60 */
  assign n345 = {31'b0000000000000000000000000000000, enabled};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:118:13 */
  assign n347 = n321 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:119:13 */
  assign n349 = n321 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  assign n350 = {n349, n347, n343, n341, n339, n332, n330, n328, n326};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  always @*
    case (n350)
      9'b100000000: n353 = err;
      9'b010000000: n353 = n345;
      9'b001000000: n353 = tag;
      9'b000100000: n353 = progress;
      9'b000010000: n353 = n337;
      9'b000001000: n353 = len;
      9'b000000100: n353 = dst;
      9'b000000010: n353 = src;
      9'b000000001: n353 = 32'b01010110010001000100110100110001;
      default: n353 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:11 */
  always @*
    case (n350)
      9'b100000000: n356 = 2'b00;
      9'b010000000: n356 = 2'b00;
      9'b001000000: n356 = 2'b00;
      9'b000100000: n356 = 2'b00;
      9'b000010000: n356 = 2'b00;
      9'b000001000: n356 = 2'b00;
      9'b000000100: n356 = 2'b00;
      9'b000000010: n356 = 2'b00;
      9'b000000001: n356 = 2'b00;
      default: n356 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:9 */
  assign n358 = n324 ? 32'b00000000000000000000000000000000 : n353;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:111:9 */
  assign n361 = n324 ? 2'b11 : n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:7 */
  assign n366 = n319 ? 1'b1 : n146;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n434 = n164 ? n288 : n435;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n435 <= 2'b00;
    else
      n435 <= n434;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n436 = n319 ? n358 : n437;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n437 <= 32'b00000000000000000000000000000000;
    else
      n437 <= n436;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n438 = n319 ? n361 : n439;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n439 <= 2'b00;
    else
      n439 <= n438;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n440 <= 3'b000;
    else
      n440 <= n301;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n441 = n164 ? n291 : src;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n442 <= 32'b00000000000000000000000000000000;
    else
      n442 <= n441;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n443 = n164 ? n292 : dst;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n444 <= 32'b00000000000000000000000000000000;
    else
      n444 <= n443;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n445 = n164 ? n293 : len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n446 <= 32'b00000000000000000000000000000000;
    else
      n446 <= n445;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n447 = n164 ? n294 : tag;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n448 <= 32'b00000000000000000000000000000000;
    else
      n448 <= n447;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n449 <= 32'b00000000000000000000000000000000;
    else
      n449 <= n306;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n450 <= 32'b00000000000000000000000000000000;
    else
      n450 <= n136;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n451 <= 32'b00000000000000000000000000000000;
    else
      n451 <= n307;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n452 <= 32'b00000000000000000000000000000000;
    else
      n452 <= n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n453 = n164 ? n298 : enabled;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n454 <= 1'b0;
    else
      n454 <= n453;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n455 = n164 ? n299 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n456 <= 1'b0;
    else
      n456 <= n455;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n457 <= 1'b0;
    else
      n457 <= n312;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n458 <= 1'b0;
    else
      n458 <= n314;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n459 <= 1'b0;
    else
      n459 <= n316;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n460 <= 1'b0;
    else
      n460 <= n366;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n461 = n150 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n462 <= 32'b00000000000000000000000000000000;
    else
      n462 <= n461;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n463 = n157 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n464 <= 32'b00000000000000000000000000000000;
    else
      n464 <= n463;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  assign n465 = n157 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:47:5 */
  always @(posedge clk or posedge n70)
    if (n70)
      n466 <= 4'b0000;
    else
      n466 <= n465;
endmodule

