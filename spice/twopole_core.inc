* One of the two-pole filters as it stands on its board (KLM-307), in absolute volts: every resistor and capacitor as printed.
* Low-pass and high-pass are the same circuit; the files that include it say which parts differ:
*   rin   the resistor from the input to the first cell (the high-pass has none)
*   foot  1: the input drives the foot of the second capacitor (high-pass), 0: ground
*   ra rb what pulls the two followers down; rl what hangs on the output besides the PEAK control
* and set fc (Hz), x (PEAK, 0 to 1) and vr (the trimmer, ohms). The two transconductors are behavioural, a tanh that ends
* where the data sheet says their outputs do. Their followers are transistors, so that they let go where they really do, and
* the clipping diodes are diodes.
.param vt2 = 0.0517
.param c1 = 2.2n
.param twopi = 6.28318530717959
.param ka = {(1/10k)/(1/10k + 1/220 + 1/rin)}
.param kb = {220/10220}
.param iabc = {twopi*fc*c1*vt2/sqrt(ka*kb)}
.model QN NPN(IS=1e-14 BF=200)
.model DC D(IS=1e-12 N=0.05)
.model DS D(IS=2.52n N=1.752)
Vp vp 0 15
Vm vm 0 -15
Vup up 0 14.17
Vdn dn 0 -14.37
Rin  sig an  {rin}
R21  an  0   220
R22  an  ba  10k
Ba   0   ca  I = {-iabc}*tanh(v(an)/{vt2})
Du1  ca  up  DC
Dl1  dn  ca  DC
C4   ca  fb  {c1}
Qa1  vp  ca  ma QN
Qa2  vp  ma  ba QN
Rma  ma  ba  100k
R23  ba  vm  {ra}
R24  ba  bp  10k
R25  bp  0   220
R26  bn  0   220
R27  bn  bb  10k
Bb   0   cb  I = {iabc}*tanh((v(bp) - v(bn))/{vt2})
Eft  ft  0   sig 0 {foot}
Du2  cb  up  DC
Dl2  dn  cb  DC
C5   cb  ft  {c1}
Qb1  vp  cb  mb QN
Qb2  vp  mb  bb QN
Rmb  mb  bb  100k
R28  bb  vm  {rb}
C7   bb  out 33u
Rl   out 0   {rl}
R29  out n7  8.2k
Rpk  n7  w   2.2k
Rpu  n7  w   {10k*(1 - x) + 0.01}
Rpl  w   0   {10k*x + 0.01}
Eop  fb  0   w ng 1e6
R30  ng  fb  10k
D8   ng  d1  DS
D9   d1  d2  DS
D10  d2  fb  DS
D11  fb  d3  DS
D12  d3  d4  DS
D13  d4  ng  DS
R31  ng  0   {2.2k + vr}
