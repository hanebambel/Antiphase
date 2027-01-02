* Digital delay pedal (Boss "DD-2/3 Service Notes", Sep. 1986, circuit diagram p.3): what its netlists share.
* Printed: every resistor and capacitor, the 9 V and 5 V rails, the sampling clock's two ends.
* Datasheet: the NE570's internal resistors (printed in the notes too), its 1.8 V reference, the 140 uA that sets its gain,
*   the rectifier's 50 nA.
* Assumed: the transistors (2SC732TM-GR gain 300, as in dc30_filters.cir; 2SK30A-O from the middle of its rank), op-amps with
*   one pole that stop 1 V short of either rail (the NE570's 0.7 V above ground), and the gate array and converter as ideal: sampled once per clock, twelve bits, no error of the ladder's own.
.model npnf NPN (IS=1e-14 BF=300 VAF=100 CJC=3p CJE=8p TF=0.6n RB=50)
.model jfo  NJF (VTO=-1.3 BETA=0.6m LAMBDA=0.01 CGS=4p CGD=2.6p)

.subckt amp p m o low=1 high=8
G1 0 x p m 1m
R1 x 0 100Meg
C1 x 0 22.7p
Bl x 0 I = 1*(max(v(x) - {high}, 0) + min(v(x) - {low}, 0))
E1 o 0 x 0 1
.ends

* One half of the NE570. rg: rectifier and gain cell inputs, tied outside as drawn; inv: the amplifier's input; cap: rectifier capacitor
.subckt ne570 rg inv out cap
Vref ref 0 1.8
V1   r1  ref 0
V2   r2  ref 0
R1   rg  r1  10k
R2   rg  r2  20k
Brec 0   cap I = abs(i(V1)) + 50n
Rcap cap 0   10k
Bcel 0   inv I = 2*i(V2)*(v(cap)/10k)/140u
R4   inv 0   30k
Xa   ref inv out amp low=0.7
.ends

* Input to the compressor's input: s the jack, e2 the input buffer's output, cp1 and cp2 the notes' check points 1 and 2
.subckt front s e2 cp1 cp2 half vcc
R1  s   a   10k
C1  a   g   0.027u
R2  g   half 1Meg
J1  vcc g   d1 jfo
R3  d1  0   33k
Q2  vcc d1  e2 npnf
R4  e2  0   10k
C2  e2  b   1u
R7  b   m   47k
C4  b   c   4.7n
R8  c   m   10k
R12 m   cp1 33k
C5  m   cp1 33p
X1b half m cp1 amp
R11 cp1 n1 10k
R10 n1  b3 10k
C9  n1  e3 4.7n
C8  b3  0  2.7n
Q3  vcc b3 e3 npnf
R9  e3  0  10k
R22 e3  n2 10k
R21 n2  b4 10k
C15 n2  e4 6.8n
C14 b4  0  470p
Q4  vcc b4 e4 npnf
R20 e4  0  10k
R25 e4  n3 10k
R24 n3  b6 10k
C17 n3  cp2 18n
C16 b6  0  220p
Q6  vcc b6 cp2 npnf
R23 cp2 0  10k
.ends

* The compressor from check point 2 to its output (3 V at rest); the repeats would arrive on inv as well
.subckt comp cp2 out
C18 cp2 d  10u
R28 d   inv 47k
C19 d   f  2.7n
R29 f   inv 22k
X2a rg inv out cap ne570
C32 cap 0  0.68u
R40 rg  h  3.3k
C31 h   out 10u
R32 inv k  10k
R39 k   out 10k
C30 k   0  47u
.ends

* The converter's output to check points 4 and 5: reconstruction filter, expander, E.LEVEL at its top, mixer without the dry signal
.subckt back dac cp4 ex cp5 half vcc
C39 dac p  1u
R50 p   half 330k
R48 p   n1 10k
R49 n1  b1 10k
C38 n1  e1 2.7n
C37 b1  0  1.2n
Q10 vcc b1 e1 npnf
R47 e1  0  10k
R46 e1  n2 10k
R45 n2  b2 10k
C35 n2  cp4 6.8n
C36 b2  0  150p
Q9  vcc b2 cp4 npnf
R44 cp4 0  10k
C34 cp4 u  10u
R40 u   rg 2.7k
X2b rg inv ex cap ne570
C33 cap 0  0.68u
R42 inv ex 47k
C20 inv w  2.7n
R41 w   ex 22k
C29 ex  q1 1u
R37 q1  half 1Meg
R38 q1  half 1Meg
C28 q1  top 1u
RV2 top 0  50k
RV3 top 0  50k
C13 top y  1u
R14 y   m  33k
R16 m   o  47k
C10 m   z  4.7n
R15 z   o  10k
C12 m   o  33p
X1a half m o amp
C11 o   t  1u
R17 t   cp5 1k
R18 cp5 0  100k
.ends
