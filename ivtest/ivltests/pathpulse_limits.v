// Pulse limits of module paths: the default, PATHPULSE$ specparams in all
// their forms, limits above the delay, and unequal rise and fall delays. The
// expected output was checked against an independent model. The devices are
//  0 default        1 (reject,error)  2 one limit       3 zero
//  4 for one path   5 above the delay 6,7 slow rise/fall with limits
//  8,9 slow rise/fall by default     10 all short pulses are x
`timescale 1ns/1ps
module d0(output Y, input A); buf(Y,A); specify  (A=>Y)=(1.0,1.0); endspecify endmodule
module d1(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (0.3,0.7); (A=>Y)=(1.0,1.0); endspecify endmodule
module d2(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = 0.5; (A=>Y)=(1.0,1.0); endspecify endmodule
module d3(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = 0; (A=>Y)=(1.0,1.0); endspecify endmodule
module d4(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (0.9,0.9), PATHPULSE$A$Y=(0.2,0.6); (A=>Y)=(1.0,1.0); endspecify endmodule
module d5(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (5,6); (A=>Y)=(1.0,1.0); endspecify endmodule
module d6(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (0.3,0.7); (A=>Y)=(1.7,0.9); endspecify endmodule
module d7(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (0.3,1.2); (A=>Y)=(0.9,1.7); endspecify endmodule
module d8(output Y, input A); buf(Y,A); specify  (A=>Y)=(1.7,0.9); endspecify endmodule
module d9(output Y, input A); buf(Y,A); specify  (A=>Y)=(0.9,1.7); endspecify endmodule
module d10(output Y, input A); buf(Y,A); specify specparam PATHPULSE$ = (0,1.0); (A=>Y)=(1.0,1.0); endspecify endmodule
module t; integer i;
reg a0=0; wire y0; d0 u0(y0,a0); always @(y0) $display("0 %0t %b",$realtime,y0);
reg a1=0; wire y1; d1 u1(y1,a1); always @(y1) $display("1 %0t %b",$realtime,y1);
reg a2=0; wire y2; d2 u2(y2,a2); always @(y2) $display("2 %0t %b",$realtime,y2);
reg a3=0; wire y3; d3 u3(y3,a3); always @(y3) $display("3 %0t %b",$realtime,y3);
reg a4=0; wire y4; d4 u4(y4,a4); always @(y4) $display("4 %0t %b",$realtime,y4);
reg a5=0; wire y5; d5 u5(y5,a5); always @(y5) $display("5 %0t %b",$realtime,y5);
reg a6=0; wire y6; d6 u6(y6,a6); always @(y6) $display("6 %0t %b",$realtime,y6);
reg a7=0; wire y7; d7 u7(y7,a7); always @(y7) $display("7 %0t %b",$realtime,y7);
reg a8=0; wire y8; d8 u8(y8,a8); always @(y8) $display("8 %0t %b",$realtime,y8);
reg a9=0; wire y9; d9 u9(y9,a9); always @(y9) $display("9 %0t %b",$realtime,y9);
reg a10=0; wire y10; d10 u10(y10,a10); always @(y10) $display("10 %0t %b",$realtime,y10);
initial begin
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #0.2 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #0.2 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #0.3 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #0.3 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #0.5 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #0.5 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #0.7 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #0.7 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #0.9 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #0.9 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #1.0 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #1.0 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #1.7 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
 #20 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0; #1.7 a0=1; a1=1; a2=1; a3=1; a4=1; a5=1; a6=1; a7=1; a8=1; a9=1; a10=1; #20 a0=0; a1=0; a2=0; a3=0; a4=0; a5=0; a6=0; a7=0; a8=0; a9=0; a10=0;
#20 $finish(0); end endmodule
