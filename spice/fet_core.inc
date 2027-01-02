* A limiting amplifier with a field-effect transistor for a gain cell: from the foot of its input transformer to the output
* control, and the whole of the side chain. Values from the factory's drawing (revision E). The bipolar transistors and the
* diodes are somebody else's fits to measured parts; the field-effect transistor, which the factory picked by hand, was chosen
* so that the factory's four ratio tests pass. Set by the netlist that includes this, as parameters:
*   k4 k8 k12 k20   0.05 for a button that is in, 1g for one that is out
*   side            0.05 with the side chain connected, 1g without;   nofet 1 to take the gain cell out
*   att rel         0 to 1 of the two time controls, 1 the fastest
* Trims, found with the factory's procedures (fet_trim.cir): the bias by 1 dB, the linearity near the least distortion (31 ohms).
.param qbias = 557.8
.param linear = 34
.param vto = -1.35
.param idss = 2.4m

.model QA NPN(IS=3.55e-14 BF=300 VAF=100 CJC=5p CJE=8p TF=0.5n)
.model QB NPN(IS=3.35e-14 BF=313 VAF=90 CJC=5p CJE=8p TF=0.5n)
.model DR D(IS=2.78e-10 N=1.71 RS=1 CJO=4p TT=5n)
.model JF NJF(VTO={vto} BETA={idss/(vto*vto)} LAMBDA=0.01 IS=10f CGS=3p CGD=1.5p)
VP vp 0 30
VN vn 0 -10

* The gain cell: 27 k above, the transistor below. Its gate gets half of what the amplifier feeds back, its source the other half
R5 in d 27k
J1 d g s JF {1-nofet+1e-6}
R10 s 0 10k
C28 m2 s 50u
R7 g cv 2.2meg
C6 g cv 200p
R6 x g 2.2meg
C3 x g 200p
C9 fb x 0.22u

* The amplifier
C1 d n1 1u
R8 n1 b2 1k
C2 b2 0 27p
R9 b2 ee3 560k
R13 vb c2 1meg
Q2 c2 b2 e2 QA
R18 e2 m2 180
R84 m2 0 180
R85 e2 f1 150
R86 f1 fb {linear}
Q3 c3 c2 e3 QA
R14 vb c3 22k
R11 e3 ee3 82
R12 ee3 0 910
C5 ee3 0 80u
R17 vp vb 6.8k
C4 vb 0 80u
Q14 vp c3 po QA
R15 po fb 6.8k
C7 po po2 1u
R23 po2 0 250k

* The buttons: how much of it the side chain gets, and how far the diodes are held off
R78 po2 t20 56k
R19 t20 t12 68k
R20 t12 t8 56k
R21 t8 t4 56k
R22 t4 0 47k
RA4 t4 tap {k4}
RA8 t8 tap {k8}
RA12 t12 tap {k12}
RA20 t20 tap {k20}
R58 brn b4 150
R61 b4 b8 470
R62 b8 b12 560
R63 b12 b20 1.5k
R64 b20 vn 1.5k
R45 v21 b20 10meg
RB4 b4 v21 {k4}
RB8 b8 v21 {k8}
RB12 b12 v21 {k12}
RB20 b20 v21 {k20}

* The side chain's amplifier: the same signal twice, once turned over
RS1 tap ci {side}
RS2 ci 0 {side > 1 ? 0.05 : 1g}
C17 ci b7 1u
R36 c7 b7 1meg
R37 b7 0 470k
R38 vg c7 47k
Q7 c7 b7 e7 QB
R39 e7 m8 4.7k
Q8 vp c7 e8 QB
R40 e8 m8 2.4k
R41 m8 0 270
R42 e8 b9 180k
R43 b9 m10 38.3k
R47 vg c9 44.2k
Q9 c9 b9 e9 QB
R48 e9 m10 7.68k
Q10 vp c9 e10 QB
R49 e10 m10 2.4k
R50 m10 0 180
R46 e7 e10 47k
R51 vp vg 4.7k
C18 vg 0 50u

* Two diodes, the timing capacitor, and the bias it goes back to
C19 e10 a2 6.8u
C20 e8 a3 6.8u
R52 a2 v21 47k
R53 a3 v21 47k
C21 v21 0 80u
D2 a2 y DR
D3 a3 y DR
R54 y w55 470
C27 y w55 0.022u
R55A y w55 {25000*att+1m}
R55B w55 cv {25000*(1-att)+0.5}
C22 cv 0 0.22u
R56A cv w56 {5meg*(1-rel)+1}
R56B w56 brn {5meg*rel+1}
R57 w56 brn 270k
R59A 0 brn {qbias}
R59B brn qx {2000-qbias}
R35 qx vn 10k
R60 qx 0 3.9k
.options reltol=1e-4 abstol=1e-13 vntol=1e-7 method=gear
