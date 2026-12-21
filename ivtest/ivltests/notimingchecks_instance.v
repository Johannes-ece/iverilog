// Timing checks turned off for one instance with +notimingchecks=<pattern>.
// D changes 10 ps before the clock at the first synchronizer stage and at
// an ordinary register. Only the register may report it and become x.
`timescale 1ns/1ps
module ff(output Q, input D, input C);
  reg n, q;
  wire dD, dC;
  assign Q = q;
  always @(posedge dC) q <= dD;
  always @(n) q <= 1'bx;
  specify
    (posedge C => (Q+:D)) = 0.1;
    $setuphold(posedge C, D, 0.1, 0.05, n,,, dC, dD);
    $width(posedge C, 0.2, 0, n);
  endspecify
endmodule

module sync(output Q, input D, input C);
  wire m;
  ff ff1(m, D, C);
  ff ff2(Q, m, C);
endmodule

module t;
  reg D = 0, C = 0;
  wire q1, q2;
  sync u_sync(q1, D, C);
  ff u_reg(q2, D, C);
  initial begin
    #1 C = 1; #1 C = 0;
    #1 D = 1; #0.01 C = 1;
    #0.5 $display("setup: ff1=%b ff2=%b reg=%b", u_sync.m, q1, q2);
    #0.5 C = 0; #1 C = 1; #0.1 C = 0;
    #0.5 $display("width: ff1=%b ff2=%b reg=%b", u_sync.m, q1, q2);
    $finish(0);
  end
endmodule
