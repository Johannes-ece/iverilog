#!/usr/bin/env python3
"""Make a random gate level netlist with an SDF file, as a benchmark.

usage: gen.py GATES CYCLES [flat|deep] [PREFIX]

The cells and all delays are made up. With "deep" the gates are in a tree of
modules with two instances each, otherwise they are all in one module. Run it
with +nosdf to leave out the annotation.
"""
import random
import sys

gates, cycles = int(sys.argv[1]), int(sys.argv[2])
shape = sys.argv[3] if len(sys.argv) > 3 else "flat"
prefix = sys.argv[4] if len(sys.argv) > 4 else "bench"
rng = random.Random(1)

CELLS = """`timescale 1ns/1ps
primitive p_dff(q, c, d, r, n);
  output q; reg q; input c, d, r, n;
  table
    ? ? 0 ? : ? : 0;
    r 0 1 ? : ? : 0;
    r 1 1 ? : ? : 1;
    f ? 1 ? : ? : -;
    ? * 1 ? : ? : -;
    ? ? r ? : ? : -;
    ? ? ? * : ? : x;
  endtable
endprimitive
primitive p_mux(y, a, b, s);
  output y; input a, b, s;
  table
    0 ? 0 : 0; 1 ? 0 : 1; ? 0 1 : 0; ? 1 1 : 1; 0 0 x : 0; 1 1 x : 1;
  endtable
endprimitive
module NAND2(output Y, input A, B);
  nand (Y, A, B);
  specify (A => Y) = 0; (B => Y) = 0; endspecify
endmodule
module XOR2(output Y, input A, B);
  xor (Y, A, B);
  specify
    if (B == 1'b0) (A => Y) = 0;
    if (B == 1'b1) (A => Y) = 0;
    ifnone (A => Y) = 0;
    if (A == 1'b0) (B => Y) = 0;
    if (A == 1'b1) (B => Y) = 0;
    ifnone (B => Y) = 0;
  endspecify
endmodule
module MUX2(output Y, input A, B, S);
  p_mux (Y, A, B, S);
  specify
    (A => Y) = 0; (B => Y) = 0;
    if (A == 1'b0 && B == 1'b1) (S => Y) = 0;
    if (A == 1'b1 && B == 1'b0) (S => Y) = 0;
    ifnone (S => Y) = 0;
  endspecify
endmodule
module DFF(output Q, input C, D, R);
  reg n; wire dC, dD;
  p_dff (Q, dC, dD, R, n);
  specify
    (posedge C => (Q +: D)) = 0;
    (negedge R => (Q +: 1'b0)) = 0;
    $setuphold(posedge C, posedge D, 0.001, 0.001, n, , , dC, dD);
    $setuphold(posedge C, negedge D, 0.001, 0.001, n, , , dC, dD);
    $width(posedge C, 0, 0, n);
  endspecify
endmodule
"""
PORTS = {"NAND2": "AB", "XOR2": "AB", "MUX2": "ABS", "DFF": "CDR"}


def ns(low, high):
    return "%.3f" % (rng.randint(low, high) / 1000)


def delay(low, high):
    return "(%s) (%s)" % (ns(low, high), ns(low, high))


def cell_sdf(kind, name):
    out = ['(CELL (CELLTYPE "%s") (INSTANCE %s)' % (kind, name), "(DELAY (ABSOLUTE"]
    if kind == "NAND2":
        for pin in "AB":
            out.append("(IOPATH %s Y %s)" % (pin, delay(20, 60)))
    elif kind == "XOR2":
        for pin, other in ("AB", "BA"):
            for val in "01":
                out.append("(COND %s==1'b%s (IOPATH %s Y %s))"
                           % (other, val, pin, delay(40, 90)))
            out.append("(CONDELSE (IOPATH %s Y %s))" % (pin, delay(40, 90)))
    elif kind == "MUX2":
        for pin in "ABS":
            out.append("(IOPATH %s Y %s)" % (pin, delay(50, 110)))
    else:
        out.append("(IOPATH (posedge C) Q %s)" % delay(90, 150))
    out.append("))")
    if kind == "DFF":
        out.append("(TIMINGCHECK (SETUPHOLD (posedge D) (posedge C) (%s) (0.005))"
                   % ns(20, 60))
        out.append("(SETUPHOLD (negedge D) (posedge C) (%s) (0.005))" % ns(20, 60))
        out.append("(WIDTH (posedge C) (0.050)))")
    return "\n".join(out) + ")\n"


leaf = 16 if shape == "deep" else gates
leaves = max(1, gates // leaf)
while leaves & (leaves - 1):
    leaves &= leaves - 1

width = 32
names = ["in[%d]" % i for i in range(width)]
body, flops = [], []
kinds = []
for idx in range(leaf):
    kind = rng.choice(["NAND2", "NAND2", "XOR2", "XOR2", "MUX2", "DFF"])
    kinds.append(kind)
    # Short logic between flops, so that everything settles in a cycle.
    recent = names[-200:]
    pins = {pin: rng.choice(recent if rng.random() < 0.5 else names)
            for pin in PORTS[kind]}
    if kind == "DFF":
        pins["C"], pins["R"] = "clk", "rst_n"
    body.append("  wire n%d;\n  %s u%d(n%d, %s);" % (
        idx, kind, idx, idx, ", ".join(pins[p] for p in PORTS[kind])))
    if kind == "DFF" or rng.random() < 0.02:
        names.append("n%d" % idx)
    elif len(names) < width + 64 or rng.random() < 0.6:
        names.append("n%d" % idx)

with open(prefix + ".v", "w") as out:
    out.write(CELLS)
    out.write("module level0(input clk, rst_n, input [31:0] in, output [31:0] out);\n")
    out.write("\n".join(body))
    last = ["n%d" % i for i in range(leaf)]
    tail = (last * 32)[-32:]
    out.write("\n  assign out = {%s};\nendmodule\n" % ", ".join(tail))
    level = 0
    while (1 << level) < leaves:
        out.write("module level%d(input clk, rst_n, input [31:0] in, output [31:0] out);\n"
                  "  wire [31:0] mid;\n"
                  "  level%d a(clk, rst_n, in, mid);\n"
                  "  level%d b(clk, rst_n, mid, out);\nendmodule\n"
                  % (level + 1, level, level))
        level += 1
    out.write("""module bench;
  reg clk = 0, rst_n = 0;
  reg [31:0] in = 1;
  wire [31:0] out;
  reg [31:0] sum = 0;
  level%d top(clk, rst_n, in, out);
  initial if (!$test$plusargs("nosdf")) $sdf_annotate("%s.sdf", top);
  always #10 clk = !clk;
  always @(negedge clk) begin
    sum <= {sum[30:0], sum[31]} ^ out;
    in <= {in[30:0], in[31] ^ in[21] ^ in[1] ^ in[0]};
  end
  initial begin
    #25 rst_n = 1;
    #(20*%d) $display("checksum %%h", sum);
    $finish(0);
  end
endmodule
""" % (level, prefix, cycles))

with open(prefix + ".sdf", "w") as out:
    out.write('(DELAYFILE (SDFVERSION "3.0") (DIVIDER .) (TIMESCALE 1ns)\n')
    for pos in range(leaves):
        path = "".join("ab"[(pos >> bit) & 1] + "." for bit in range(level - 1, -1, -1))
        for idx, kind in enumerate(kinds):
            out.write(cell_sdf(kind, "%su%d" % (path, idx)))
    out.write(")\n")
