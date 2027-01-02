* The phaser's chips. The transconductance amplifier is drawn transistor by transistor from the schematic its data sheet prints;
* what its transistors are is not printed: gains and capacitances are assumed, the matching perfect.
* The op-amps are a macromodel with their data sheet's figures: 0.5 MHz, 0.5 V/us, 80 dB; they stop at 1.0 and 8.0 V,
* which is where the phaser's drawing shows one of them stop.
.model NI NPN(IS=1e-15 BF=250 VAF=150 CJE=1p CJC=1p TF=0.5n)
.model PI PNP(IS=1e-15 BF=40 VAF=80 CJE=1p CJC=1p TF=20n)
.model ND NPN(IS=1e-14 BF=200 VAF=100 CJE=3p CJC=3p TF=0.5n)
.model DN D(IS=1e-15)
.model N3904 NPN(IS=1e-14 BF=300 VAF=100 CJE=8p CJC=4p TF=0.4n)
.model P3906 PNP(IS=1e-14 BF=180 VAF=50 CJE=8p CJC=5p TF=0.5n)
.model E101 NJF(VTO=-0.9 BETA=0.6m LAMBDA=0.01 IS=1e-14 CGS=3p CGD=2p)
.model DL D(IS=1e-12 N=0.05)

* pins: 1 output and compensation, 2 inverting, 3 not, 4 minus, 5 bias, 6 source output, 7 plus, 8 sink output
.subckt ota 1 2 3 4 5 6 7 8
QD1 5 5 4 NI
Q3  t 5 4 NI
Q1  a 2 t NI
Q2  b 3 t NI
Q4  a d3 7 PI
QD3 d3 d3 7 PI
QD2 a a m PI
Q5  y a m PI
Q6  y m d3 PI
Q7  b d5 7 PI
QD5 d5 d5 7 PI
QD4 b b n PI
Q9  1 b n PI
Q8  1 n d5 PI
Q10 1 y s NI
Q11 y s 4 NI
QD6 s s 4 NI
R1  7 c 2k
Q12 c 1 e ND
Q13 8 e 6 ND
R2  e 6 47k
.ends

.subckt amp p n o
Bg  0 x I = 0.5*tanh((v(p) - v(n))*6.2832)
Cx  x 4.5v 1u
Rx  x 4.5v {10k/3.14159265}
V45 4.5v 0 4.5
Vh  h 0 8.0
Vl  l 0 1.0
Dh  x h DL
Dl  l x DL
Eo  oo 0 x 0 1
Ro  oo o 100
Is  vq 0 0
Rq  vq 0 1
.ends
