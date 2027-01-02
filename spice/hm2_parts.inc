* The third pedal's semiconductors, fitted like the first pedal's (od2_parts.inc) to their makers' sheets.

* 2SK30A-Y: input follower and the effect's switches, as in od2_parts.inc.
.model hk30 njf (vto=-1.1 beta=1.6m cgs=5.6p cgd=2.6p)

* 2SC2240-GR (Toshiba), the first gain stage. hFE 283, the middle of 200 to 400 on a log scale. Its IC-VBE curve is
* readable from 5 mA up only (0.629 V), its table says 0.65 V at 2 mA: taken between them, 0.61 V at 2 mA. Early
* voltage 200 V from the output curves. VCE(sat) at IC/IB = 10: 0.067 V at 3 mA, which br sets. Cob 3 pF, fT 100 MHz.
.model hc2240 npn (is=1.13e-13 bf=274 br=0.8 vaf=200 cje=15p cjc=5p tf=1.6n)

* 2SA970-GR (Toshiba), the second gain stage: od2_parts.inc's fit.
.model ha970 pnp (is=1.3e-13 bf=254 br=0.44 vaf=47 cje=15p cjc=4p tf=1.6n)

* 2SC732-GR (Toshiba), the output follower. hFE 200 to 400.
.model hc732 npn (is=5e-14 bf=283 cje=10p cjc=3p tf=1n)

* 1S2473 (Rohm), small silicon switching diodes. No curve found: BORROWED, the same maker's 1SS133.
.model d1s2473 d (is=22p n=1.3 rs=1.6 cjo=2p tt=4n)

* 1S188FM, the pair in series with the signal. No sheet found; by its number and use a germanium point-contact diode
* for FM detectors. BORROWED: a 1N34A measured by B. H. Tongue ("Diode saturation current and ideality factor
* measurement", table 2): 160 to 166 nA, n 1.13 to 1.15, from 37 nA to 3 uA, which is what flows here in a quiet
* signal. Another 1N34A in his table 1 has 700 nA. The factory's check of the gain with DIST full speaks for the
* first: -25 dBm +-1 printed, -24.4 with 160 nA, -22.5 with 700. 60 ohms in series and 0.8 pF (1N60's sheet): ASSUMED.
.model d1s188 d (is=160n n=1.15 rs=60 cjo=0.8p)

* M5218L (Mitsubishi, 1984 data book): gain 110 dB, 7 MHz, 2.2 V/us, into 100 pF. The sheet's output swing against
* supply, 2 k load: at 4.5 V either side it stops 0.6 V under the supply and 1.25 V over the other end. What its input
* does within 1 V of either supply is not on the sheet and not modelled.
.subckt hopamp plus minus out
B1 0 x I = 220u * tanh(20 * (v(plus) - v(minus)))
R1 x 0 72Meg
C1 x 0 100p
D1 x hi dstop
D2 lo x dstop
Vhi hi 0 8.3
Vlo lo 0 1.35
E1 y 0 x 0 1
R2 y out 50
.ends
.model dstop d (is=1e-12 n=0.2)
