// The +pulse_int_r and +pulse_int_e limits of SDF INTERCONNECT delays.
`timescale 1ns/1ps
module c(output Y, input A);
  buf (Y, A);
endmodule
module t;
  reg a = 0;
  wire m, y;
  c u1(m, a);
  c u2(y, m);
  initial begin
    $sdf_annotate("ivltests/pathpulse_interconnect.sdf");
    #10 $monitor("%0.1f y=%b", $realtime, y);
    #10 a = 1; #0.2 a = 0;
    #10 $display("0.5"); a = 1; #0.5 a = 0;
    #10 $display("0.8"); a = 1; #0.8 a = 0;
    #5 $finish(0);
  end
endmodule
