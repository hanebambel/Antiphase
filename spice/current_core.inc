* The third low-pass as it stands on its board (SD431, voice 1), in absolute volts: every resistor and capacitor as printed.
* The chip is behavioural, from its data sheet's equations: a stage takes current into a 0.65 V node and drives
* A * (Iref - Iin) into its capacitor, where Iin cannot go below nothing; 1 megohm of output resistance, seen as if it lay
* beside the feedback resistor; a unity buffer. The resonance amplifier is a transconductor with a tanh for its limit.
* The files that include it set fc (Hz, one stage's corner) and gm (A/V, the resonance amplifier's).

.param vt2 = 0.0517
.param iref = 62.5u
.param req = {1/(1/100k + 1/1meg)}
.param a = {2*3.14159265358979*fc*req*150p}

.subckt cell in out
Vin  in  0   0.65
B1   0   c   I = {a}*({iref} - max(i(Vin), 0) - (v(c) - 6.9)/1meg)
C1   c   0   150p
E1   out 0   c 0 1
.ends

Bmix 0   ia  I = v(sig)
Bres ia  0   I = 2*{gm}*{vt2}/2*tanh(v(p8)/{vt2})
Xa   ia  oa  cell
R4410 oa ia  100k
R4413 oa ib  91k
R4411 ob ib  100k
R4412 ib nn  240k
Xb   ib  ob  cell
R4409 ob ic  91k
R4456 oc ic  100k
R4408 ic nn  240k
Xc   ic  oc  cell
R4453 oc id  91k
R4455 od id  100k
R4454 id nn  240k
Xd   id  od  cell
Vnn  nn  0   -15
C4164 od nb  2.2u
R4460 nb 0   68k
Ebuf out 0   nb 0 3.4
R4416 out p8 51k
Rpin p8  0   3.6k
R4415 p8 m   3k
C4145 m  0   10u
