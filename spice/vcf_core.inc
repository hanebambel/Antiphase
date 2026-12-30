* The low-pass filter as the model sees it: the same equations, solved by ngspice.
* Topology from the service notes p.9 (module block figure); values borrowed from the Juno-6/60.
* The two chips are behavioural: bare differential pairs, I = Ibias * tanh(v / 2Vt), ideal buffers.
* Included by vcf_driven.cir and vcf_selfosc.cir, which set fc (Hz) and ir (A).

.param vt2 = 0.051385
.param rf = 68k
.param rsh = 560
.param rp = {1/(2/rf + 1/rsh)}
.param ib = {2*3.14159265358979*fc*240p*vt2*rf/rp}

Ccpl src in  10u
* stage 1: 10 k in, 68 k feedback, 560 ohm to ground, resonance current into the same pin
Rin  in  p1  10k
Rf1  v1  p1  {rf}
Rs1  p1  0   {rsh}
Bres 0   p1  I = {ir}*tanh((v(ip)-v(im))/{vt2})
B1   c1  0   I = {ib}*tanh(v(p1)/{vt2})
C1   c1  0   240p
E1   v1  0   c1 0 1
* stage 2
R12  v1  p2  {rf}
Rf2  v2  p2  {rf}
Rs2  p2  0   {rsh}
B2   c2  0   I = {ib}*tanh(v(p2)/{vt2})
C2   c2  0   240p
E2   v2  0   c2 0 1
* stage 3
R23  v2  p3  {rf}
Rf3  v3  p3  {rf}
Rs3  p3  0   {rsh}
B3   c3  0   I = {ib}*tanh(v(p3)/{vt2})
C3   c3  0   240p
E3   v3  0   c3 0 1
* stage 4
R34  v3  p4  {rf}
Rf4  v4  p4  {rf}
Rs4  p4  0   {rsh}
B4   c4  0   I = {ib}*tanh(v(p4)/{vt2})
C4   c4  0   240p
E4   v4  0   c4 0 1
* resonance amplifier inputs: filter input to +, filter output to -
Rdi1 in  ip  100k
Rdi2 ip  0   1.5k
Rdo1 v4  im  100k
Rdo2 im  0   1.5k
