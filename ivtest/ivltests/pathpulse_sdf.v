// Pulse limits from SDF PATHPULSE and PATHPULSEPERCENT entries. They replace
// the limits of the specparam. The last entry names a port that does not exist.
`timescale 1ns/1ps
module c(output Y, Z, input A, B); buf (Y,A); and (Z,A,B); specify specparam PATHPULSE$A$Z=(0.1,0.2); (A=>Y)=1; (A=>Z)=1; (B=>Z)=1; endspecify endmodule
module t; reg A=0,B=1; wire Y1,Z1,Y2,Z2,Y3,Z3; c u1(Y1,Z1,A,B); c u2(Y2,Z2,A,B); c u3(Y3,Z3,A,B);
 initial begin $sdf_annotate("ivltests/pathpulse_sdf.sdf"); #10 $monitor("%0.2f u1=%b%b u2=%b%b u3=%b%b",$realtime,Y1,Z1,Y2,Z2,Y3,Z3); #1 A=1; #0.5 A=0; #10 $display("0.9:"); A=1; #0.9 A=0; #5 $finish(0); end endmodule
