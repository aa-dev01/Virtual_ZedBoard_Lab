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
  wire [31:0] n135;
  wire [2:0] n137;
  wire [31:0] n139;
  wire n141;
  wire n143;
  wire [31:0] n145;
  wire [31:0] n147;
  wire n148;
  wire [2:0] n151;
  wire [31:0] n153;
  wire [2:0] n155;
  wire [31:0] n157;
  wire [2:0] n159;
  wire [31:0] n160;
  wire [31:0] n162;
  wire [31:0] n163;
  wire [2:0] n164;
  wire [31:0] n165;
  wire [31:0] n166;
  wire n167;
  wire n169;
  wire [4:0] n170;
  reg [2:0] n172;
  reg [31:0] n174;
  reg [31:0] n176;
  reg [31:0] n178;
  reg [31:0] n180;
  wire n181;
  wire n183;
  wire n184;
  wire n186;
  wire n187;
  wire n188;
  wire n189;
  wire n190;
  wire n192;
  wire n194;
  wire n195;
  wire n196;
  wire n197;
  wire n199;
  wire n202;
  wire n203;
  wire n204;
  wire [11:0] n205;
  wire [30:0] n206;
  wire [1:0] n207;
  wire n209;
  wire n211;
  wire n213;
  wire n215;
  wire n217;
  wire n218;
  wire n219;
  wire n220;
  wire [1:0] n223;
  wire [2:0] n225;
  wire [31:0] n227;
  wire [31:0] n229;
  wire n231;
  wire n233;
  wire n235;
  wire n237;
  wire [1:0] n240;
  wire n241;
  wire [1:0] n242;
  wire n243;
  wire n244;
  wire n245;
  wire n246;
  wire n248;
  wire n250;
  wire n251;
  wire n252;
  wire n254;
  wire n255;
  wire [1:0] n258;
  wire [31:0] n260;
  wire n262;
  wire n263;
  wire n265;
  wire n267;
  wire n269;
  wire n270;
  wire n271;
  wire n273;
  wire n275;
  wire n277;
  wire [2:0] n278;
  reg [31:0] n279;
  reg [31:0] n280;
  reg [31:0] n281;
  reg [31:0] n282;
  wire [1:0] n285;
  wire [31:0] n286;
  wire [31:0] n287;
  wire [31:0] n288;
  wire [31:0] n289;
  wire n291;
  wire n293;
  wire n294;
  wire n296;
  wire n297;
  wire n299;
  wire n300;
  wire [3:0] n301;
  reg [1:0] n304;
  reg [2:0] n305;
  reg [31:0] n306;
  reg [31:0] n307;
  reg [31:0] n308;
  reg [31:0] n309;
  reg [31:0] n310;
  reg [31:0] n311;
  reg [31:0] n312;
  reg n313;
  reg n314;
  wire [1:0] n316;
  wire [2:0] n317;
  wire [31:0] n318;
  wire [31:0] n319;
  wire [31:0] n320;
  wire [31:0] n321;
  wire [31:0] n322;
  wire [31:0] n323;
  wire [31:0] n324;
  wire n325;
  wire n326;
  wire [1:0] n328;
  wire [2:0] n330;
  wire [31:0] n331;
  wire [31:0] n332;
  wire [31:0] n333;
  wire [31:0] n334;
  wire [31:0] n335;
  wire [31:0] n336;
  wire [31:0] n337;
  wire n338;
  wire n339;
  wire [2:0] n341;
  wire [31:0] n346;
  wire [31:0] n347;
  wire [31:0] n348;
  wire n352;
  wire n354;
  wire n356;
  wire n358;
  wire n359;
  wire [11:0] n360;
  wire [30:0] n361;
  wire [1:0] n362;
  wire n364;
  wire n366;
  wire n368;
  wire n370;
  wire n372;
  wire [27:0] n374;
  wire [31:0] n376;
  wire [31:0] n377;
  wire n379;
  wire n381;
  wire n383;
  wire [31:0] n385;
  wire n387;
  wire n389;
  wire [8:0] n390;
  reg [31:0] n393;
  reg [1:0] n396;
  wire [31:0] n398;
  wire [1:0] n401;
  wire n406;
  wire [1:0] n478;
  reg [1:0] n479;
  wire [31:0] n480;
  reg [31:0] n481;
  wire [1:0] n482;
  reg [1:0] n483;
  reg [2:0] n484;
  wire [31:0] n485;
  reg [31:0] n486;
  wire [31:0] n487;
  reg [31:0] n488;
  wire [31:0] n489;
  reg [31:0] n490;
  wire [31:0] n491;
  reg [31:0] n492;
  reg [31:0] n493;
  reg [31:0] n494;
  reg [31:0] n495;
  reg [31:0] n496;
  wire n497;
  reg n498;
  wire n499;
  reg n500;
  reg n501;
  reg n502;
  reg n503;
  reg n504;
  wire [31:0] n505;
  reg [31:0] n506;
  wire [31:0] n507;
  reg [31:0] n508;
  wire [3:0] n509;
  reg [3:0] n510;
  assign awready = n24; //(module output)
  assign wready = n27; //(module output)
  assign bvalid = bv; //(module output)
  assign bresp = n479; //(module output)
  assign arready = n28; //(module output)
  assign rvalid = rv; //(module output)
  assign rdata = n481; //(module output)
  assign rresp = n483; //(module output)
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
  assign state = n484; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:10 */
  assign src = n486; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:14 */
  assign dst = n488; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:18 */
  assign len = n490; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:22 */
  assign tag = n492; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:26 */
  assign progress = n493; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:35 */
  assign word_latch = n494; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:46 */
  assign terminal = n495; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:22:55 */
  assign err = n496; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:10 */
  assign enabled = n498; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:18 */
  assign cancel_pending = n500; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:33 */
  assign have_a = n501; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:40 */
  assign have_w = n502; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:47 */
  assign bv = n503; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:23:50 */
  assign rv = n504; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:10 */
  assign address = n506; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:24:18 */
  assign data = n508; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:25:10 */
  assign strobes = n510; // (signal)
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
  assign n135 = req_ready ? 32'b00000000000000000000000000000010 : n131;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:70:11 */
  assign n137 = cancel_pending ? 3'b000 : n133;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:70:11 */
  assign n139 = cancel_pending ? 32'b00000000000000000000000000001000 : n135;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:69:9 */
  assign n141 = state == 3'b011;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:25 */
  assign n143 = rsp_error != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:79:60 */
  assign n145 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:39 */
  assign n147 = progress + 32'b00000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:41 */
  assign n148 = n147 == len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:15 */
  assign n151 = n148 ? 3'b000 : 3'b001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:81:15 */
  assign n153 = n148 ? 32'b00000000000000000000000000000010 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:15 */
  assign n155 = n92 ? 3'b000 : n151;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:80:15 */
  assign n157 = n92 ? 32'b00000000000000000000000000001000 : n153;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n159 = n143 ? 3'b000 : n155;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n160 = n143 ? progress : n145;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:77:13 */
  assign n162 = n143 ? 32'b00000000000000000000000000000100 : n157;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n163 = n167 ? rsp_error : err;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n164 = rsp_valid ? n159 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n165 = rsp_valid ? n160 : progress;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n166 = rsp_valid ? n162 : terminal;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:76:11 */
  assign n167 = n143 & rsp_valid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:75:9 */
  assign n169 = state == 3'b100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  assign n170 = {n169, n141, n127, n107, n94};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n170)
      5'b10000: n172 = n164;
      5'b01000: n172 = n137;
      5'b00100: n172 = n122;
      5'b00010: n172 = n103;
      5'b00001: n172 = state;
      default: n172 = 3'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n170)
      5'b10000: n174 = n165;
      5'b01000: n174 = progress;
      5'b00100: n174 = progress;
      5'b00010: n174 = progress;
      5'b00001: n174 = progress;
      default: n174 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n170)
      5'b10000: n176 = word_latch;
      5'b01000: n176 = word_latch;
      5'b00100: n176 = n123;
      5'b00010: n176 = word_latch;
      5'b00001: n176 = word_latch;
      default: n176 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n170)
      5'b10000: n178 = n166;
      5'b01000: n178 = n139;
      5'b00100: n178 = n124;
      5'b00010: n178 = n105;
      5'b00001: n178 = terminal;
      default: n178 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:57:7 */
  always @*
    case (n170)
      5'b10000: n180 = n163;
      5'b01000: n180 = err;
      5'b00100: n180 = n121;
      5'b00010: n180 = err;
      5'b00001: n180 = err;
      default: n180 = 32'bX;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:17 */
  assign n181 = bready & bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:86:7 */
  assign n183 = n181 ? 1'b0 : bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:17 */
  assign n184 = rready & rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:87:7 */
  assign n186 = n184 ? 1'b0 : rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:32 */
  assign n187 = ~have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:22 */
  assign n188 = n187 & awvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:43 */
  assign n189 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:37 */
  assign n190 = n189 & n188;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:88:7 */
  assign n192 = n190 ? 1'b1 : have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:31 */
  assign n194 = ~have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:21 */
  assign n195 = n194 & wvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:42 */
  assign n196 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:36 */
  assign n197 = n196 & n195;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:89:7 */
  assign n199 = n197 ? 1'b1 : have_w;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:21 */
  assign n202 = have_w & have_a;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:42 */
  assign n203 = ~bv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:36 */
  assign n204 = n203 & n202;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:92:44 */
  assign n205 = address[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:92:17 */
  assign n206 = {19'b0, n205};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:19 */
  assign n207 = address[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:31 */
  assign n209 = n207 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:22 */
  assign n211 = strobes != 4'b1111;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:22 */
  assign n213 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:25 */
  assign n215 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:43 */
  assign n217 = terminal == 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:31 */
  assign n218 = n217 & n215;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:74 */
  assign n219 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:56 */
  assign n220 = n219 & n218;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:17 */
  assign n223 = n220 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n225 = n243 ? 3'b001 : n172;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n227 = n244 ? 32'b00000000000000000000000000000000 : n174;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n229 = n245 ? 32'b00000000000000000000000000000000 : n180;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:99:17 */
  assign n231 = n220 ? 1'b0 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:25 */
  assign n233 = data == 32'b00000000000000000000000000000010;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:103:25 */
  assign n235 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n237 = n241 ? 1'b1 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n240 = n233 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:102:15 */
  assign n241 = n235 & n233;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n242 = n213 ? n223 : n240;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n243 = n220 & n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n244 = n220 & n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n245 = n220 & n213;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:98:15 */
  assign n246 = n213 ? n231 : n237;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:97:13 */
  assign n248 = n206 == 31'b0000000000000000000000000010000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:23 */
  assign n250 = state == 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:47 */
  assign n251 = ~adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:29 */
  assign n252 = n251 & n250;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:60 */
  assign n254 = data == 32'b00000000000000000000000000000001;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:52 */
  assign n255 = n254 & n252;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:15 */
  assign n258 = n255 ? 2'b00 : 2'b10;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:106:15 */
  assign n260 = n255 ? 32'b00000000000000000000000000000000 : n178;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:105:13 */
  assign n262 = n206 == 31'b0000000000000000000000000100100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:49 */
  assign n263 = data[0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:108:13 */
  assign n265 = n206 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:23 */
  assign n267 = state != 3'b000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:41 */
  assign n269 = terminal != 32'b00000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:30 */
  assign n270 = n267 | n269;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:55 */
  assign n271 = n270 | adapter_active;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:19 */
  assign n273 = n206 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:43 */
  assign n275 = n206 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:113:67 */
  assign n277 = n206 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  assign n278 = {n277, n275, n273};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n278)
      3'b100: n279 = src;
      3'b010: n279 = src;
      3'b001: n279 = data;
      default: n279 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n278)
      3'b100: n280 = dst;
      3'b010: n280 = data;
      3'b001: n280 = dst;
      default: n280 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n278)
      3'b100: n281 = data;
      3'b010: n281 = len;
      3'b001: n281 = len;
      default: n281 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:112:17 */
  always @*
    case (n278)
      3'b100: n282 = tag;
      3'b010: n282 = tag;
      3'b001: n282 = tag;
      default: n282 = data;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n285 = n271 ? 2'b10 : 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n286 = n271 ? src : n279;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n287 = n271 ? dst : n280;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n288 = n271 ? len : n281;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:110:15 */
  assign n289 = n271 ? tag : n282;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:13 */
  assign n291 = n206 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:26 */
  assign n293 = n206 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:26 */
  assign n294 = n291 | n293;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:36 */
  assign n296 = n206 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:36 */
  assign n297 = n294 | n296;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:49 */
  assign n299 = n206 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:109:49 */
  assign n300 = n297 | n299;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  assign n301 = {n300, n265, n262, n248};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n304 = n285;
      4'b0100: n304 = 2'b00;
      4'b0010: n304 = n258;
      4'b0001: n304 = n242;
      default: n304 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n305 = n172;
      4'b0100: n305 = n172;
      4'b0010: n305 = n172;
      4'b0001: n305 = n225;
      default: n305 = n172;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n306 = n286;
      4'b0100: n306 = src;
      4'b0010: n306 = src;
      4'b0001: n306 = src;
      default: n306 = src;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n307 = n287;
      4'b0100: n307 = dst;
      4'b0010: n307 = dst;
      4'b0001: n307 = dst;
      default: n307 = dst;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n308 = n288;
      4'b0100: n308 = len;
      4'b0010: n308 = len;
      4'b0001: n308 = len;
      default: n308 = len;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n309 = n289;
      4'b0100: n309 = tag;
      4'b0010: n309 = tag;
      4'b0001: n309 = tag;
      default: n309 = tag;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n310 = n174;
      4'b0100: n310 = n174;
      4'b0010: n310 = n174;
      4'b0001: n310 = n227;
      default: n310 = n174;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n311 = n178;
      4'b0100: n311 = n178;
      4'b0010: n311 = n260;
      4'b0001: n311 = n178;
      default: n311 = n178;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n312 = n180;
      4'b0100: n312 = n180;
      4'b0010: n312 = n180;
      4'b0001: n312 = n229;
      default: n312 = n180;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n313 = enabled;
      4'b0100: n313 = n263;
      4'b0010: n313 = enabled;
      4'b0001: n313 = enabled;
      default: n313 = enabled;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:96:11 */
  always @*
    case (n301)
      4'b1000: n314 = cancel_pending;
      4'b0100: n314 = cancel_pending;
      4'b0010: n314 = cancel_pending;
      4'b0001: n314 = n246;
      default: n314 = cancel_pending;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n316 = n211 ? 2'b10 : n304;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n317 = n211 ? n172 : n305;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n318 = n211 ? src : n306;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n319 = n211 ? dst : n307;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n320 = n211 ? len : n308;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n321 = n211 ? tag : n309;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n322 = n211 ? n174 : n310;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n323 = n211 ? n178 : n311;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n324 = n211 ? n180 : n312;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n325 = n211 ? enabled : n313;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:94:9 */
  assign n326 = n211 ? cancel_pending : n314;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n328 = n209 ? 2'b11 : n316;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n330 = n209 ? n172 : n317;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n331 = n209 ? src : n318;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n332 = n209 ? dst : n319;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n333 = n209 ? len : n320;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n334 = n209 ? tag : n321;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n335 = n209 ? n174 : n322;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n336 = n209 ? n178 : n323;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n337 = n209 ? n180 : n324;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n338 = n209 ? enabled : n325;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:93:9 */
  assign n339 = n209 ? cancel_pending : n326;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n341 = n204 ? n330 : n172;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n346 = n204 ? n335 : n174;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n347 = n204 ? n336 : n178;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n348 = n204 ? n337 : n180;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n352 = n204 ? 1'b0 : n192;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n354 = n204 ? 1'b0 : n199;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:90:7 */
  assign n356 = n204 ? 1'b1 : n183;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:28 */
  assign n358 = ~rv;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:22 */
  assign n359 = n358 & arvalid;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:122:43 */
  assign n360 = araddr[11:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:122:17 */
  assign n361 = {19'b0, n360};  // uext
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:18 */
  assign n362 = araddr[1:0]; // extract
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:30 */
  assign n364 = n362 != 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:126:13 */
  assign n366 = n361 == 31'b0000000000000000000000000000000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:13 */
  assign n368 = n361 == 31'b0000000000000000000000000000100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:38 */
  assign n370 = n361 == 31'b0000000000000000000000000001000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:127:63 */
  assign n372 = n361 == 31'b0000000000000000000000000001100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:66 */
  assign n374 = {27'b000000000000000000000000000, adapter_active};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:83 */
  assign n376 = {n374, 4'b0000};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:44 */
  assign n377 = status | n376;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:128:13 */
  assign n379 = n361 == 31'b0000000000000000000000000010100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:129:13 */
  assign n381 = n361 == 31'b0000000000000000000000000011000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:129:45 */
  assign n383 = n361 == 31'b0000000000000000000000000011100;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:130:60 */
  assign n385 = {31'b0000000000000000000000000000000, enabled};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:130:13 */
  assign n387 = n361 == 31'b0000000000000000000000000100000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:131:13 */
  assign n389 = n361 == 31'b0000000000000000000000000101000;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  assign n390 = {n389, n387, n383, n381, n379, n372, n370, n368, n366};
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  always @*
    case (n390)
      9'b100000000: n393 = err;
      9'b010000000: n393 = n385;
      9'b001000000: n393 = tag;
      9'b000100000: n393 = progress;
      9'b000010000: n393 = n377;
      9'b000001000: n393 = len;
      9'b000000100: n393 = dst;
      9'b000000010: n393 = src;
      9'b000000001: n393 = 32'b01010110010001000100110100110001;
      default: n393 = 32'b00000000000000000000000000000000;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:125:11 */
  always @*
    case (n390)
      9'b100000000: n396 = 2'b00;
      9'b010000000: n396 = 2'b00;
      9'b001000000: n396 = 2'b00;
      9'b000100000: n396 = 2'b00;
      9'b000010000: n396 = 2'b00;
      9'b000001000: n396 = 2'b00;
      9'b000000100: n396 = 2'b00;
      9'b000000010: n396 = 2'b00;
      9'b000000001: n396 = 2'b00;
      default: n396 = 2'b11;
    endcase
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:9 */
  assign n398 = n364 ? 32'b00000000000000000000000000000000 : n393;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:123:9 */
  assign n401 = n364 ? 2'b11 : n396;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:120:7 */
  assign n406 = n359 ? 1'b1 : n186;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n478 = n204 ? n328 : n479;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n479 <= 2'b00;
    else
      n479 <= n478;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n480 = n359 ? n398 : n481;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n481 <= 32'b00000000000000000000000000000000;
    else
      n481 <= n480;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n482 = n359 ? n401 : n483;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n483 <= 2'b00;
    else
      n483 <= n482;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n484 <= 3'b000;
    else
      n484 <= n341;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n485 = n204 ? n331 : src;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n486 <= 32'b00000000000000000000000000000000;
    else
      n486 <= n485;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n487 = n204 ? n332 : dst;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n488 <= 32'b00000000000000000000000000000000;
    else
      n488 <= n487;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n489 = n204 ? n333 : len;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n490 <= 32'b00000000000000000000000000000000;
    else
      n490 <= n489;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n491 = n204 ? n334 : tag;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n492 <= 32'b00000000000000000000000000000000;
    else
      n492 <= n491;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n493 <= 32'b00000000000000000000000000000000;
    else
      n493 <= n346;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n494 <= 32'b00000000000000000000000000000000;
    else
      n494 <= n176;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n495 <= 32'b00000000000000000000000000000000;
    else
      n495 <= n347;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n496 <= 32'b00000000000000000000000000000000;
    else
      n496 <= n348;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n497 = n204 ? n338 : enabled;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n498 <= 1'b0;
    else
      n498 <= n497;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n499 = n204 ? n339 : cancel_pending;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n500 <= 1'b0;
    else
      n500 <= n499;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n501 <= 1'b0;
    else
      n501 <= n352;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n502 <= 1'b0;
    else
      n502 <= n354;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n503 <= 1'b0;
    else
      n503 <= n356;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n504 <= 1'b0;
    else
      n504 <= n406;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n505 = n190 ? awaddr : address;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n506 <= 32'b00000000000000000000000000000000;
    else
      n506 <= n505;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n507 = n197 ? wdata : data;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n508 <= 32'b00000000000000000000000000000000;
    else
      n508 <= n507;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  assign n509 = n197 ? wstrb : strobes;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/dma/lab_dma.vhd:50:5 */
  always @(posedge clk or posedge n74)
    if (n74)
      n510 <= 4'b0000;
    else
      n510 <= n509;
endmodule

