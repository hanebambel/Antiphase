* The Boss OD-2 with the effect on, transcribed from the maker's service notes (first edition, Sep. 1985): the
* circuit diagram, read twice independently. Part values and numbers are
* PRINTED there. Three amplifiers of the same kind, each a pair of FETs and a PNP transistor with feedback:
* with TURBO off, stage C on the 8.2 V rail with three diodes across its feedback; with TURBO on, stages A and B
* in a row on the 5.6 V rail, with no diodes, limiting against the rail and ground. All three are driven all
* the time; two FET switches choose whose output goes on to TONE and LEVEL.
* The including file sets
*   drive   DRIVE, 0 to 1 of its rotation (250 k "A", two gangs)
*   tone    TONE, 0 to 1 (10 k "B")
*   level   LEVEL, 0 to 1 (100 k "B")
*   turbo   1 with TURBO on, 0 with it off
*   rload   what the OUTPUT jack feeds, ohms
* and drives node in, the INPUT jack's tip. The output is node out.
* Left out: the pedal's flip-flop (its two levels stand in for it), the indicator, battery and adaptor wiring,
* the two regulators (the rails are the printed 8.2 and 5.6 V, taken as stiff).

.options temp=25 tnom=25
.include od2_parts.inc

V82 v82 0 8.2
V56 v56 0 5.6
* Half of 8.2 V, held by 47 uF: the bias of everything on that rail
R11 v82 v41 10k
R9  v41 0 10k
C8  v41 0 {47u * (1 + 1e6 * bare)}
* RT1 between two 10 k from 5.6 V to ground: the bias of stages A and B, and with it where between the supply
* and ground their outputs rest. sym is its wiper, 0 to 1 of the track. DERIVED: where the factory's adjustment
* falls on this netlist (od2_trim.cir), 2.757 V. The diagram prints "2.6V" at the wiper; that would be the
* middle if stage B's output stopped 0.35 V short of the 5.6 V, and here it stops 0.07 V short.
.param sym = 0.4769
R29 v56 rta 10k
RT1a rta v26 {10k * (1 - sym) + 1m}
RT1b v26 rtb {10k * sym + 1m}
R28 rtb 0 10k
C30 v26 0 {47u * (1 + 1e6 * bare)}

* The pedal's flip-flop with the effect on: 5.5 V on the lines that hold Q7 and Q3 open (56 k from 8.2 V
* against 100 k into the other transistor's base), near 0 V on the bypass switch Q4's
Vfx fx 0 5.5
R22 fx ctlfx 1Meg
C12 ctlfx 0 47n
Vby by 0 0.1
R21 by ctlby 1Meg
C11 ctlby 0 47n
* TURBO: pin 13 is at 8.2 V through R3 with the switch off and grounded with it on. Q17 takes it as it is,
* Q16 through the inverter Q21.
Vsw sw 0 {8.2 * (1 - turbo)}
R3  sw p13 1k
R59 p13 0 100k
R61 p13 q21b 10k
Q21 q21c q21b 0 qc945
R58 v82 q21c 47k
R56 q21c ctl16 1Meg
C36 ctl16 0 47n
R60 p13 ctl17 1Meg
C38 ctl17 0 47n

* Input follower and the effect's input switch
R1  in nin 10k
C1  nin q5g 22n
R10 q5g v41 1Meg
J5  v82 q5g a jk117
R14 a 0 10k
C10 a q7a 1u
R15 q7a v41 1Meg
J7  q7a q7g c jk30
D5  q7g ctlfx d1ss133
R18 c v41 1Meg
* The bypass switch, shut
C9  a q4a 47n
R13 q4a v41 1Meg
J4  q4a q4g buf jk30
D4  q4g ctlby d1ss133

* DRIVE: each gang a variable resistor from a stage's output (terminal 1) to its inverting input (wiper and
* terminal 3). The "A" taper is not printed further: ASSUMED 15 % of the track at half rotation.
.param drivetrack = {(32.11 ** drive - 1) / 31.11}

* Stage A
C33 c q13g 18n
R41 q13g v26 100k
XA q13g ainv aout v56 od2amp
R45 aout 0 2.2k
C28 aout ainv 100p
R38 ainv afb 4.7k
C25 afb 0 0.1u
RVR3a aout ainv {250k * drivetrack + 1m}
* Between the two stages
C29 aout n1 22n
R37 n1 0 100k
R36 n1 n2 10k
C24 n2 0 6.8n
C23 n2 q11g 12n

* Stage B
R33 q11g v26 100k
XB q11g binv bout v56 od2amp
R35 bout binv 270k
C22 bout binv 100p
R30 binv bfb 4.7k
C21 bfb 0 0.15u
R39 bout btap 1.8k
R32 btap 0 560
R43 btap n3 10k
C26 n3 n3z 10n
R42 n3z 0 4.7k
C27 n3 q16a 1u
R51 q16a v41 1Meg
J16 q16a q16g mix jk30
D7  q16g ctl16 d1ss133

* Stage C
C31 c q18g 18n
R46 q18g v41 100k
XC q18g cinv cout v82 od2amp
R49 cout 0 2.2k
R47 cinv cfb 1k
C20 cfb 0 0.22u
D11 cinv cout d1ss133
D10 cout dmid d1ss133
D9  dmid cinv d1ss133
C37 cinv cout 47p
RVR3b cout cinv {250k * drivetrack + 1m}
R48 cout n4 10k
C32 n4 0 15n
C34 n4 q17a 1u
R52 q17a v41 1Meg
J17 q17a q17g mix jk30
D12 q17g ctl17 d1ss133

* TONE and LEVEL (terminal 3 of each is its clockwise end), the effect's output switch, the output follower
R54 mix v41 1Meg
C35 mix t16 18n
RVR2a t16 tw {10k * (1 - tone) + 1m}
RVR2b tw t1 {10k * tone + 1m}
C39 t1 0 22n
RVR1a tw lw {100k * (1 - level) + 1m}
RVR1b lw 0 {100k * level + 1m}
R62 lw t10 47k
C4  t10 q3a 47n
R16 q3a v41 1Meg
J3  q3a q3g buf jk30
D3  q3g ctlfx d1ss133
R12 buf v41 1Meg
C5  buf q2b 47n
R7  q2b v41 470k
Q2  v82 q2b q2e qc2240
R6  q2e 0 10k
C3  q2e n5 1u
R5  n5 0 100k
R4  n5 out 1k
Rload out 0 {rload}
