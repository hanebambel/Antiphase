* The pedal's semiconductors, each fitted to its maker's sheet: printed limits and points read off the printed
* curves. No vendor model was used. A rank is a window; each
* part is put in the middle of its window on a log scale.

* bare = 1 takes every junction's and gate's capacitance out, and od2_core.inc then holds its two bias lines
* still: the pedal as the real-time model has it. od2_small.cir runs both, to tell what leaving those out costs.
.param bare = 0

* 2SK117-GR (Toshiba), the seven FETs of the signal path. The sheet's |Yfs| against ID is one curve whatever
* the IDSS: 9.3 mS at 1 mA, 12.8 mS at 2 mA, which a square law with 21.5 mA/V^2 follows up to there. Rank GR is
* IDSS 2.6 to 6.5 mA; 4.1 mA puts the pinch-off at -0.437 V, between the sheet's ID-VGS curves for 3.5 mA
* (-0.4 V) and 5.3 mA (-0.5 V). Its output curves are flat (3.0 mA at 10 V, 3.25 mA at 50 V): no lambda.
* Ciss 13 pF, Crss 3 pF. The gate junction's own current is not on the sheet beyond a 1 nA leakage limit:
* ASSUMED the simulator's default, 1e-14 A.
.model jk117 njf (vto=-0.437 beta=21.5m cgs={10p * (1 - bare)} cgd={3p * (1 - bare)})

* 2SK30A-Y (Toshiba), the five switches. Rank Y is IDSS 1.2 to 3.0 mA; the sheet's ID-VGS curve for 1.95 mA
* ends near -1.1 V. They only ever conduct as a few hundred ohms or not at all. Ciss 8.2 pF, Crss 2.6 pF.
.model jk30 njf (vto=-1.1 beta=1.6m cgs={5.6p * (1 - bare)} cgd={2.6p * (1 - bare)})

* 2SA970-GR (Toshiba), the three amplifiers' PNP. hFE 200 to 400 at 6 V, 2 mA: 283. IC-VBE: 2 mA at 0.60 V.
* IC-VCE at a base current of 10 uA: 3.75 mA at 2 V, 4.37 mA at 10 V, an Early voltage of 47 V. With that,
* bf and is are what gives 283 and 2 mA at 6 V. Cob 4 pF, fT 100 MHz. VCE(sat) at IC/IB = 10: 0.073 V at 1 mA,
* 0.085 V at 2.9 mA, 0.108 V at 10 mA. The pedal's three saturate at 2.4 to 3.9 mA, so br is what gives 0.085 V
* there (the simulator's default of 1 gives 0.065 V); no collector resistance, so it gives 0.085 V at 1 mA too.
* How long it takes to come out of saturation is not on the sheet and not modelled: no tr.
.model qa970 pnp (is=1.3e-13 bf=254 br=0.44 vaf=47 cje={15p * (1 - bare)} cjc={4p * (1 - bare)} tf={1.6n * (1 - bare)})

* 2SC2240-GR (Toshiba), the output follower, and 2SC945-P (NEC), the TURBO switch's inverter: neither's
* figures reach the sound. hFE 200 to 400 both.
.model qc2240 npn (is=1e-13 bf=283 cje={15p * (1 - bare)} cjc={3p * (1 - bare)} tf={1.6n * (1 - bare)})
.model qc945 npn (is=2e-14 bf=283 cje={10p * (1 - bare)} cjc={3p * (1 - bare)} tf={0.6n * (1 - bare)})

* 1SS133 (Rohm), stage C's three diodes and the switches' gate diodes. Forward curve at 25 C: 0.2 mA at
* 0.535 V, 1 mA at 0.59 V, 2 mA at 0.61 V, 10 mA at 0.70 V: n 1.3, 22 pA, and 1.6 ohms above a few mA.
* 2 pF, 4 ns.
.model d1ss133 d (is=22p n=1.3 rs=1.6 cjo={2p * (1 - bare)} tt={4n * (1 - bare)})

* One of the three amplifiers: a pair of FETs on a common 4.7 k, the first one's drain on 2.2 k and on the base
* of a PNP transistor whose collector is the output. Stage A is Q13, Q14, Q15 with R40 and R44; stage B is Q11,
* Q10, Q12 with R31 and R34; stage C is Q18, Q19, Q20 with R50 and R57.
.subckt od2amp plus minus out rail
J1 drain plus tail jk117
J2 rail minus tail jk117
Rtail tail 0 4.7k
Rdrain rail drain 2.2k
Q1 out drain rail qa970
.ends
