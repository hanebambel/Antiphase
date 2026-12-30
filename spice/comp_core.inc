* The compressor's control path, channel A, from the level detector's output to what the gain cell gets. Resistors and
* capacitors as in the factory's parts list; the wiring is from a transcription of its drawing, not from the drawing.
* The files that include it set
*   vtw    volts at the THRESHOLD pot's wiper      x      RATIO, 0 to 1 of its rotation
*   ratt rrel   the ATTACK and RELEASE pots, ohms  rsoft  1k in SOFT, 1e12 in HARD
*   peak   1 in PEAK, 0 in RMS
* and drive the node det. Op-amps are gains of a million; a comparator tied to its own input is a transistor that can pull
* its output down to the other input and not push it up, 16 mA at most.
.model D4148 D(IS=2.52n N=1.752 RS=0.57)
.subckt pull out in
B1 out 0 I = 16m*tanh(max(v(out) - v(in), 0)/50u)
.ends
Vp vp 0 15
Rt    tw   tg  0.01
Vt    tg   0   {vtw}
R18   tw   s6  100k
R17   det  s6  3k
R16   o7   s6  20k
Eu2b  o7   0   0 s6 1e6
D8    a    o7  D4148
R83   a    o7  {rsoft}
R120a a    rw  {1k*(1 - x) + 0.01}
R120b rw   0   {1k*x + 0.01}
R213  a    rw  470
Eu2a  o1x  0   rw n21 1e6
R20   o1x  n21 2.2k
R21   n21  0   1k
R19   o1x  a1  470
R121  a1   c39 {ratt + 0.01}
C39   c39  0   0.047u
Xa    c40  c39 pull
C40   c40  0   0.47u
R78   c40  r1  30k
R122  r1   0   {rrel + 0.01}
Ep5   p5   0   vol = 'peak*v(c40) + (1 - peak)*v(o1x)'
R82   c40  p5  1meg
Xb    p2   p5  pull
C71   p2   0   0.047u
R76   p2   tap 1.5k
R75   tap  bias 3k
R214  vp   bias 10k
R215  bias 0   150
R77   p2   n   100k
C37   n    0   0.22u
Xd    n    tap pull
Xc    p14  n   pull
C38   p14  0   0.047u
R80   p14  ecn 620
R79   ecn  0   33
Rrest ecn  0   2.607k
