* The phaser between its two jacks with the switch in the phasing position, and its current source: factory drawing 993-040060.
* Set by the netlist that includes this: balls and r50, 0 to 1 and ohms; the node `sweep` is the base of Q1A.
* `balls` is the share of the last stage's output that reaches the wiper.
.include phaser_parts.inc
VP vp 0 9
* R39, R40 and IC7A: half the supply
R39 vp h1 100k
R40 h1 0 100k
C13 h1 0 0.1u
Xref h1 v45 v45 amp
* Input, IC1
R1 in j1 10k
C1 j1 g1 0.01u
R2 g1 v45 1meg
X1a g1 b1 b1 amp
C2 b1 j3 0.22u
R3 j3 m1 33k
R5 m1 x0 47k
X1b p1 m1 x0 amp
C3 p1 v45 220p
R4 p1 v45 62k
C4 p1 j6 0.22u
R6 j6 wip 120k
* The five that move
.subckt stage x y vp v45 bus
Ri x n 39k
Rs n v45 1.5k
Rf n y 39k
C  x t 0.001u
Rb i bus 1k
X  t n v45 0 i y vp vp ota
Ro y 0 20k
.ends
X2 x0 x1 vp v45 bus stage
X3 x1 x2 vp v45 bus stage
X4 x2 x3 vp v45 bus stage
X5 x3 x4 vp v45 bus stage
X6 x4 x5 vp v45 bus stage
* The one that does not, IC7B
R32 x5 m7 390k
R34 m7 x6 390k
C10 x5 p7 0.001u
R33 p7 v45 200k
X7b p7 m7 x6 amp
R35A x6 wip {1meg*(1-balls)+1}
R35B wip v45 {1meg*balls+1}
* The output
R36 x6 mix 10k
R37 x0 mix 10k
C11 mix out 0.22u
R38 out 0 1meg
* The current source
Q1A vp sweep eb N3904
Q1B bus eb v45 P3906
J3 eb 0 sj E101
R50 sj 0 {r50}
.options temp=25 tnom=25 reltol=1e-4 abstol=1e-13 vntol=1e-7 method=gear
