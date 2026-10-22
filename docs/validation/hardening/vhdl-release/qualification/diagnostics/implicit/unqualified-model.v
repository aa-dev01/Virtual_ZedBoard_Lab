module implicit_fixture
  (input  clk,
   input  advance,
   output [3:0] integer_q,
   output idle_q,
   output [3:0] unknown_q);
  wire [1:0] state;
  wire [3:0] value;
  wire [3:0] uninitialized;
  wire n17;
  wire n18;
  wire [1:0] n20;
  reg [1:0] n21;
  wire [3:0] n22;
  reg [3:0] n23;
  wire [3:0] n24;
  reg [3:0] n25;
  assign integer_q = value; //(module output)
  assign idle_q = n18; //(module output)
  assign unknown_q = uninitialized; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:11:10 */
  assign state = n21; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:12:10 */
  assign value = n23; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:13:10 */
  assign uninitialized = n25; // (signal)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:22:28 */
  assign n17 = state == 2'b00;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:22:17 */
  assign n18 = n17 ? 1'b1 : 1'b0;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  assign n20 = advance ? 2'b01 : state;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  always @(posedge clk)
    n21 <= n20;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  assign n22 = advance ? 4'b0110 : value;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  always @(posedge clk)
    n23 <= n22;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  assign n24 = advance ? 4'b1010 : uninitialized;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_implicit.vhd:17:5 */
  always @(posedge clk)
    n25 <= n24;
endmodule

