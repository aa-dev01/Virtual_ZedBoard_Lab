module meta_fixture
  (input  [1:0] sel,
   output result_q);
  wire n3;
  wire n4;
  assign result_q = n4; //(module output)
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_meta.vhd:8:28 */
  assign n3 = sel == 2'b1X;
  /*# /home/abdullah/projects/Virtual_ZedBoard_Lab/designs/vhdl/negative/unsupported_meta.vhd:8:19 */
  assign n4 = n3 ? 1'b1 : 1'b0;
endmodule

