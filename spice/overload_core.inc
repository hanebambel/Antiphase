* The overload patch of the Minimoog Model D: the instrument's own output plugged into its EXTERNAL INPUT.
* This file is the rest of the path round that loop, behind the filter of ladder_filter.inc (which it includes):
* the two-stage voltage-controlled amplifier (Board 4, "Circuit No. 7"), the output wiring on the panel, the
* external input's volume control and its pre-amplifier (Board 4, "Circuit No. 12"), and the mixer resistor that
* brings it back to the filter. Part values and numbers are PRINTED in the service manual: the board in Fig 9-11,
* the jacks' 33 k and 1 k in Fig 9-16, the pots in the front panel's parts list (both volume controls 5 k linear,
* the external input's 1 M audio). How the pots are wired is drawn in the maker's earlier sheets of the same
* circuits (Circuit #7 and #12, 1970-71) and agrees with the wire list of Fig 9-16.
* The including file sets, besides what ladder_filter.inc wants:
*   vol     MAIN OUTPUT VOLUME, 0 to 1 of its track (5 k linear)
*   extvol  EXTERNAL INPUT VOLUME, 0 to 1 of its rotation (1 M audio)
*   contour volts at the loudness contour input. The manual prints a peak of "approximately 5 volts", held at
*           SUSTAIN LEVEL 10; from about 4.3 V up Q18 is saturated and the first stage fully open
* Left out: the overload lamp driver (it only watches the pre-amplifier's output through 10 k), the A-440
* oscillator (switched off, 22 k and 0.1 uF hanging on the second stage), the headphone amplifier (its volume
* control stays as a load).
.include ladder_filter.inc

* From the filter's output into the amplifier
R2  out c6 82k
C6  c6 vca 0.33u
R34 vca vcab 820

* 2N4058, the four PNP transistors. The maker's sheet (bulletin DL-S 688216, 1968) prints limits and no curves:
* current gain 100 to 400 at 100 uA, base-emitter voltage 0.5 to 1 V at 1 mA. bf is the middle of the first
* window on a log scale (DATASHEET); is puts the second at 0.65 V (ASSUMED, inside the window). No Early
* voltage and no capacitances are printed: none is modelled, and the capacitances are ASSUMED ordinary ones for
* a small plastic transistor (they only matter above the audio band).
.model q2n4058 pnp (is=1e-14 bf=200 cje={caps*10p} cjc={caps*5p} tf={caps*1n})
* 1N458A: the two diodes only guard the output against what a cable may bring. They never conduct here.
.model d1n458a d (is=1n n=1.9)

* What the EXTERNAL LOUDNESS jack hands the second stage. The balance trims switch it.
.param loudness = 10

* The two balance trimmers, 0 to 1 of their tracks: DERIVED, where the factory's two nulls fall on this netlist
* (overload_trim.cir). Not at the middle: the output stage's current follows what the first two stages draw, and
* the trims lean the pairs until a step of the loudness control no longer shows at the output.
.param bal1 = 0.55876
.param bal2 = 0.72492

* Supply chain of the amplifier: each stage a little lower
R10 vp nb 120
C4  vp nb 220u
R11 nb n2 150
R13 n2 n1 120
R22 n1 vcab 120
R36 vcab 0 510
C15 vcab 0 220u

* First stage: a differential pair whose tail current the loudness contour sets
R14a n1 r19t {25 * bal1 + 1m}
R14b n1 r23t {25 * (1 - bal1) + 1m}
R19 r19t c16 100
R23 r23t c15 100
Q16 c16 vca  e1 tis97
Q15 c15 vcab e1 tis97
R35 e1 q18c 1k
Q18 q18c q18b q18e tis97
R37 q18e 0 6.8k
R43 q18e vn 270k
R59 q18b pin9 68k
Vcontour pin9 0 {contour}

* Second stage: the same again, its tail current set from the EXTERNAL LOUDNESS jack. With nothing plugged in
* the jack hands it +10 V through 33 k, which saturates Q21: fully open.
R12a n2 r18t {100 * bal2 + 1m}
R12b n2 r21t {100 * (1 - bal2) + 1m}
R18 r18t c14 330
R21 r21t c13 330
Q14 c14 c16 e2 tis97
Q13 c13 c15 e2 tis97
R33 e2 q21c 470
Q21 q21c q21b q21e tis97
R42 q21e 0 3.3k
R44 q21e vn 150k
R51 q21b pin10 33k
Vloud loud 0 {loudness}
Rjack loud pin10 33k

* Output stage: a PNP pair fed by a current source that follows the current the first two stages draw
R9  vp q1e 62
Q1  q1c nb q1e q2n4058
R8  q1c q12e 8.2
R28 q1c q17e 8.2
Q12 q12c c14 q12e q2n4058
Q17 q17c c13 q17e q2n4058
R30 q12c 0 680
R29 q17c 0 680
D2  0 q17c d1n458a
D1  q17c vp d1n458a
C2  q17c cx 10u
R75 cx pin21 1k
R77 cx pin22 1k

* Panel: MAIN OUTPUT VOLUME, the HIGH jack on its wiper, the LOW jack 33 k : 1 k below that. PHONES VOLUME is
* only a load here.
Rphones pin22 0 5k
Rvola pin21 hi {5k * (1 - vol) + 1m}
Rvolb hi 0 {5k * vol + 1m}
Rlo1 hi lo 33k
Rlo2 lo 0 1k

* EXTERNAL INPUT VOLUME: an audio-taper pot across the jack. Its taper is not printed: ASSUMED 10 % of the track
* at half rotation, as for the EMPHASIS pot.
.param exttrack = {(81 ** extvol - 1) / 80}
Rexta jack w {1meg * (1 - exttrack) + 1m}
Rextb w 0 {1meg * exttrack + 1m}

* Pre-amplifier: a pair and a PNP, gain 1 + R61 / R62 = 201
R78 w c23a 1k
C23 c23a q27b 0.1u
R66 q27b 0 100k
Q27 q27c q27b pe tis97
Q32 vp   q32b pe tis97
R58 pe vn 150k
R65 vp q27c 27k
R64 q27c c22a 100
C22 c22a vp 100p
Q33 pre q27c vp q2n4058
R57 pre vn 10k
R61 pre fb 200k
R63 fb q32b 1k
R62 fb c26a 1k
C26 c26a 0 220u
C21 q32b pre 10p
C20 pre pin17 1u

* Back into the mixer through its own 33 k, beside the oscillator's
R46 pin17 p4 33k
