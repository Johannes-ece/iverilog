// Most clock edges change nothing in a flip-flop. Let the clock run for a
// while, and then look at, force, or change something in the cell. The timing
// checks, the path delays and the delayed signals must know the last edges.
`timescale 1ns/1ps

primitive p_dff(q, c, d, r, n);
  output q; reg q;
  input c, d, r, n;
  table
  // c d r n : q : q+
     ? ? 0 ? : ? : 0;
     r 0 1 ? : ? : 0;
     r 1 1 ? : ? : 1;
     f ? 1 ? : ? : -;
     ? * 1 ? : ? : -;
     ? ? r ? : ? : -;
     ? ? ? * : ? : x;
  endtable
endprimitive

module dff(output Q, QN, input C, D, R);
  reg n = 0;
  wire dC, dD, dR, q;
  p_dff(q, dC, dD, dR, n);
  buf (Q, q);
  not (QN, q);
  specify
    (posedge C => (Q +: D)) = (0.10, 0.12);
    (posedge C => (QN -: D)) = (0.15, 0.17);
    (negedge R => (Q +: 1'b0)) = 0.2;
    (negedge R => (QN -: 1'b0)) = 0.2;
    $setuphold (posedge C, posedge D, 0.7, 0.09, n,,, dC, dD);
    $setuphold (posedge C, negedge D, 0.05, 0.06, n,,, dC, dD);
    $recrem (posedge R, posedge C, 0.6, 0.05, n,,, dR, dC);
    $width (posedge C, 0.3, 0, n);
    $width (negedge C, 0.3, 0, n);
  endspecify
endmodule

module top;
  reg clk = 0, d = 0, r = 0, run = 1;
  wire q, qn;
  integer k, seed = 1;

  wire c;
  buf (c, clk);
  dff dut(q, qn, c, d, r);

  always #0.5 if (run) clk = !clk;
  always @(q or qn or dut.n) $display("%0t q=%b qn=%b n=%b", $realtime, q, qn, dut.n);

  // Get a known state after a violation.
  task reset;
    begin
      #0.2 r = 0; d = 0;
      #2.25 @(negedge clk) #0.1 r = 1;
      #(300 + $random(seed) % 3);
    end
  endtask

  initial begin
    #0.3 r = 1;
    #400.2 $display("%0t C=%b dC=%b dD=%b dR=%b", $realtime, dut.C, dut.dC, dut.dD, dut.dR);
    // Good data, and then each kind of violation after many quiet edges.
    @(negedge clk) #0.05 d = 1; reset;
    @(posedge clk) #0.1 d = 1; reset;
    @(posedge clk) #0.02 d = 1; reset;
    @(posedge clk) d = 1; reset;
    @(negedge clk) #0.4 d = 1; reset;
    @(posedge clk) #0.03 r = 0; reset;
    // Pulses of the data that are over before the next edge
    repeat (4) begin
      @(posedge clk) #0.35 d = 1; #0.05 d = 0;
      reset;
    end
    // Short pulses of the clock
    @(posedge clk) run = 0; #0.1 clk = 0; #1 run = 1; reset;
    @(negedge clk) run = 0; #0.2 clk = 1; #1 run = 1; reset;
    // Unknown clock
    @(negedge clk) run = 0; #1 clk = 1'bx; #1 clk = 0; #0.5 run = 1; reset;
    // Read the delayed clock, force it, and wait for it.
    for (k = 0; k < 6; k = k + 1)
      #(0.3 + 1.1*k) $display("%0t C=%b dC=%b", $realtime, dut.C, dut.dC);
    @(negedge clk) #0.1 force dut.dC = 1; #0.1 $display("%0t forced %b", $realtime, dut.dC);
    #20.2 d = 1; #3 $display("%0t q=%b", $realtime, q);
    release dut.dC; #20.3 $display("%0t q=%b dC=%b", $realtime, q, dut.dC);
    reset;
    @(posedge dut.dC) $display("%0t edge", $time);
    #300 @(negedge dut.dC) $display("%0t edge", $time);
    #300 dut.n = !dut.n; reset;
    @(posedge clk) #0.04 dut.n = !dut.n; #300
    @(posedge clk) #0.04 dut.n = !dut.n;
    #5 $finish(0);
  end
endmodule
