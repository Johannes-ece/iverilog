// -sdf-exact cannot solve a check with a condition. Such a cell keeps the
// usual approximation, in which a negative limit that cannot be applied is
// zero. All the other limits must still work.
`timescale 1ns/1ps
module lat(output reg q, input D, G, E);
  reg n;
  wire dD, dG;
  always @* if (dG) q = dD;
  specify
    $setuphold(negedge G &&& E, posedge D, 1, 1, n,,, dG, dD);
    $setuphold(negedge G &&& E, negedge D, 1, 1, n,,, dG, dD);
  endspecify
endmodule

module t;
  reg D, G, E;
  wire q;
  lat u(q, D, G, E);
  initial begin
    D = 0; G = 0; E = 1;
    $sdf_annotate("ivltests/sdf_exact_fallback.sdf");
    #10 G = 1; D = 1;
    #10 G = 0;
    #0.010 D = 0;	// Inside HOLD (20 ps)
    #10 G = 1;
    #9.850 D = 1;
    #0.150 G = 0;	// Inside SETUP (200 ps)
    #10 $finish(0);
  end
endmodule
