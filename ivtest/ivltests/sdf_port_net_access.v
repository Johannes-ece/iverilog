// With -ginterconnect the ports of the cells are nets that only hand a value
// on. Look at them, force them and release them while the simulation runs, and
// annotate their delays again.
`timescale 1ns/1ps
module cell_buf(output Y, input A);
  buf (Y, A);
  specify (A => Y) = 0.1; endspecify
endmodule
module inv(output Y, input A);
  not (Y, A);
  specify (A => Y) = 0.1; endspecify
endmodule
module chain(input i, output o);
  wire a, b, c;
  cell_buf u1(a, i);
  inv u2(b, a);
  inv u3(c, a);
  cell_buf u4(o, b);
endmodule
module top;
  reg clk = 0;
  wire o, o2;
  chain c(clk, o);
  chain d(o, o2);
  always #5 clk = !clk;
  integer n = 0, n4, f4[0:0];
  always @(c.u2.A or c.u4.Y or d.u1.A) n = n + 1;
  always @(o) $display("%0t o=%b u4.Y=%b d.i=%b d.u1.A=%b", $time, o, c.u4.Y, d.i, d.u1.A);
  task show(input [8*8-1:0] w);
    $display("%0t %0s u1.Y=%b a=%b u2.A=%b u3.A=%b u2.Y=%b b=%b u4.A=%b u4.Y=%b o=%b d.i=%b d.u1.A=%b o2=%b %0d",
             $time, w, c.u1.Y, c.a, c.u2.A, c.u3.A, c.u2.Y, c.b, c.u4.A, c.u4.Y, o, d.i, d.u1.A, o2, n);
  endtask
  integer k;
  initial begin
    $sdf_annotate("ivltests/sdf_port_net_access.sdf", top);
    #103 show("s");
    for (k = 0; k < 40; k = k + 1) begin
      #($urandom%13+1);
      case ($urandom%14)
        0: force c.u2.Y = 1'b0;
        1: release c.u2.Y;
        2: force c.u4.A = 1'b1;
        3: release c.u4.A;
        4: force c.u4.Y = 1'bz;
        5: release c.u4.Y;
        6: force o = 1'b1;
        7: release o;
        8: force d.i = 1'bx;
        9: release d.i;
        10: force c.a = c.b;
        11: release c.a;
        default: ;
      endcase
      show("r");
    end
    #1000 show("late");
    for (k = 0; k < 40; k = k + 1) begin
      #($urandom%13+1);
      case ($urandom%8)
        0: force c.u3.A = 1'b0;
        1: release c.u3.A;
        2: force d.u1.A = 1'b1;
        3: release d.u1.A;
        4: force c.u1.Y = 1'b1;
        5: release c.u1.Y;
        default: ;
      endcase
      show("q");
    end
    #5 k = $countdrivers(c.u2.A); show("cd");
    #20000 show("z");
    $sdf_annotate("ivltests/sdf_port_net_access2.sdf", top);
    repeat (20) #3 show("again");
    #7 $monitor("%0t mon %b %b %b", $time, c.u2.A, o, d.u1.A);
    #100 $finish(0);
  end
endmodule
