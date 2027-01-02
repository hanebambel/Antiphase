* The folding oscillator: what can't be worked out on paper. Values from the maker's drawings B2590-2A and -3A (11/78).
* Three parts side by side: the sine shaper, the timbre stage with its two transistors, the limiter round the last amplifier.
* Op-amps: gain 1e5, stopping at 13.5 V. Transistors: within their type's limits; the factory selected or trimmed each, so these are
* chosen for what it trimmed for: the cleanest sine, and a folder driven just past its last corner. The Zener diode's knee (NBV) is
* chosen so that the limiter stops at the 2.2 V written at its output: peak, as the 2.5 V at the other path's must be.
.param vp9=-1.8 idss9=0.75m vp10=-2.0 idss10=1.75m trim=0.1 timbre=1 sym=1 drive=2.04 f=100 amps=3u
.model J9 NJF(VTO={vp9} BETA={idss9/(vp9*vp9)} LAMBDA=0.005 IS=10f)
.model J10 NJF(VTO={vp10} BETA={idss10/(vp10*vp10)} LAMBDA=0.005 IS=10f)
.model D457 D(IS=6n N=1.9 RS=2)
.model DZ D(IS=1e-15 N=1 BV=3.9 IBV=20m NBV=11.5 RS=5)
.subckt op p n o
B1 o 0 V=13.5*tanh(1e5*(V(p)-V(n))/13.5)
.ends
Vp vp 0 15
Vn vn 0 -15
* triangle, rising in the first half
Vt tri 0 PULSE(-2.5 2.5 0 {0.5/f} {0.5/f} 1n {1/f})

* --- sine shaper
R146 tri g9 33k
R145 g9 0 33k
DA g9 tri D457
DB g9 0 D457
R148 tri d9 680
J9 d9 g9 s9 J9
R147 s9 0 680
R149 tri a 22k
R150 a 0 3.3k
R151a a w {20k*trim+1}
R152 w 0 6.8k
R158 w sin 15k
C21 w sin 100p
X20 s9 w sin op

* --- timbre: a clean sine of `drive` volts in, the folder's input out
Vs s 0 SIN(0 {drive} {f} 0 0 -90)
Vg gk 0 {vp10*(1-timbre)}
R213 gk g10 10k
R211 s g10 470k
R212 s p29 68k
R216 p29 0 3.3k
R215 n29 fold 33k
C22 n29 fold 470p
R214 n29 0 15k
J11 n29 g10 0 J10
V27 v27 0 {-13*sym}
R204 v27 q 130k
R203 vp q 150k
R204A q s10 300k
J10 n29 g10 s10 J10
X29 p29 n29 fold op

* --- limiter: a current that swings to +-3 uA
Ilim 0 n31 SIN(0 {amps} {f})
R245 n31 o31 1.2meg
C24 n31 o31 100p
DL1 k1 n31 D457
DL2 k1 o31 D457
DL3 n31 k2 D457
DL4 o31 k2 D457
DZ1 k1 k2 DZ
C24A k1 k2 0.05u
R245A vp k2 1meg
R245B vn k1 1meg
X31 0 n31 o31 op
