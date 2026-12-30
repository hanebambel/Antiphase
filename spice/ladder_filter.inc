* The transistor-ladder low-pass: the Minimoog Model D's filter board (Board 4, "Circuit No. 6"), late revision,
* transistor by transistor. Part values and numbers are PRINTED in the service manual (Fig 9-11, Table 7-8).
* Included through ladder_core.inc (the filter by itself) or overload_core.inc (with the amplifier behind it).
* The including file sets:  dial      what the cutoff control asks for, Hz
*                           emphasis  the EMPHASIS knob, 0 to 10
* Not on the board and replaced here:
*   - the exponential converter (Q26, Q28, R60): an ideal tail current. Its ceiling is in ladder_range.cir.
*   - the mixer: one source through one 33 k (an oscillator's level control at 10).
.options temp=25 tnom=25

* TIS97, every transistor here. DATASHEET: IS from VBE 0.52 V at 100 uA; BF, ISE, NE fitted to the typical
* current gain (140 at 1 uA, 220 at 10 uA, 340 at 100 uA, 480 at 1 mA); VAF from the output curves; the
* capacitances and transit time from the datasheet's limits. Beside 68 nF they do not matter in the ladder; in
* the output amplifier they add a small lag, which lowers the pitch the board sings at high up (16 cents at
* 16 kHz). The real-time model leaves them out; caps = 0 takes them out here too, to tell the two apart.
.param caps = 1
.model tis97 npn (is=1.5e-13 bf=1200 ise=3.92e-14 ne=1.31 vaf=52 cje={caps*10p} cjc={caps*3p} tf={caps*0.8n})

* What the factory's three trims arrive at on this netlist (DERIVED, see docs/feasibility-study.md):
.param regencal = 670.4      ; REGEN CAL: ohms between the wiper and R76; oscillation starts at EMPHASIS 7.5
.param amps440  = 20.1328u  ; RANGE: the tail current at which it sings at 440 Hz with EMPHASIS at 10
.param scale    = 1.02207  ; SCALE: so that it also sings at 1760 Hz when asked to
.param itail = {amps440 * (dial / 440) ** scale}
* EMPHASIS is a 50 k reverse-audio pot used as a variable resistor. Its taper is not printed: ASSUMED 10 %
* of the track at half rotation.
.param remph = {50k * (81 ** (1 - emphasis / 10) - 1) / 80 + 1m}

Vp  vp 0 10
Vn  vn 0 -10

* Bias string: one tap per rung
R4  vp b4 220
R16 b4 b3 150
R32 b3 b2 150
R41 b2 b1 150
R52 b1 b0 150
R67 b0 0  200
C24 b0 0  220u

* Input: mixer resistor, coupling capacitor, the left base of the bottom pair
Rmix src p4  33k
C27  p4  bin 10u
R54  bin b0  470

* The ladder. Left leg carries the signal, right leg the feedback.
Q29 l1 bin  m tis97
Q30 r1 q30b m tis97
Itail m 0 {itail}
Q23 l2 b1 l1 tis97
Q24 r2 b1 r1 tis97
C16 l1 r1 68n
Q19 l3 b2 l2 tis97
Q20 r3 b2 r2 tis97
C11 l2 r2 68n
Q10 l4 b3 l3 tis97
Q11 r4 b3 r3 tis97
C7  l3 r3 68n
Q2  vp b4 l4 tis97
Q3  vp b4 r4 tis97
C3  l4 r4 68n

* Output amplifier: a differential pair of Darlingtons across the top capacitor
C5  l4 q8b 0.22u
R31 q8b 0 47k
C1  r4 q6b 0.22u
R38 q6b 0 47k
Q8  out q8b q7b tis97
R24 q7b vn 220k
Q7  out q7b ee tis97
Q6  vp q6b q5b tis97
R20 q5b vn 100k
Q5  vp q5b ee tis97
R26 ee vn 1k
R3  out t 1k
R7  t d 180
R6  d vp 47
C9  d 0 100u

* Emphasis: from the tap in the collector load back to the right base of the bottom pair
C10  t  p7 10u
Remph p7 p6 {remph}
R73a p6  bfb {1k - regencal}
R73b bfb n76 {regencal}
R76  n76 b0  330
Vloop q30b bfb dc 0 ac {loopac}   ; 0 V; ladder_loop.cir measures the gain once round the loop across it
