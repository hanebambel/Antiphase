* The Boss HM-2 with the effect on, transcribed from the maker's service notes (first edition, Dec. 15 1983): the
* circuit diagram at full resolution. Part values and numbers are PRINTED there.
* The including file sets
*   dist    DIST, 0 to 1 of its rotation (250 k "D")
*   low     COLOR MIX L (10 k "G"), high COLOR MIX H (10 k "G"): 0.5 is flat
*   level   LEVEL (10 k "A")
*   rload   what the OUTPUT jack feeds, ohms
* and drives node in, the INPUT jack's tip. The output is node out.
* Left out: the flip-flop (two levels stand in for it), the indicator, battery and adaptor wiring, and the bypass
* with its follower (Q2, Q5), which is shut off here.
.options temp=25 tnom=25
.include hm2_parts.inc

V9 v9 0 9
R6 v9 v45 10k
R5 v45 0 10k
C25 v45 0 47u

* The flip-flop with the effect on holds the gates' diodes shut on Q4 and Q10 and pulls Q5's: two levels stand for it
Vfx fx 0 9
Vby by 0 0.1
R33 fx ctlfx 1Meg
C24 ctlfx 0 47n
R36 by ctlby 1Meg
C23 ctlby 0 47n

* Input follower, the effect's input switch
R1 in nin 10k
C1 nin q1g 47n
R8 q1g v45 1Meg
J1 v9 q1g a hk30
R7 a 0 10k
C4 a q4a 1u
R11 q4a v45 1Meg
J4 q4a q4g b hk30
D11 q4g ctlfx d1s2473
R15 b v45 1Meg

* Two transistors with feedback from collector to base, on a supply of their own behind R10
R10 v9 s 1k
C5 s 0 47u
C6 b n6 47n
R19 n6 b6 22k
R21 b6 0 100k
R16 b6 c6 470k
C10 b6 c6 100p
R17 s c6 10k
Q6 c6 b6 e6 hc2240
R18 e6 0 22
C11 c6 n11 47n
R22 n11 b7 22k
R26 s b7 100k
R29 b7 c7 470k
C14 b7 c7 100p
R28 s e7 120
Q7 c7 b7 e7 ha970
R27 c7 0 10k
R25 v9 c7 68k

* DIST: the wiper is grounded. One end loads the first transistor, the other holds the op-amp's leg off ground.
* "D" is printed without its law: ASSUMED 10 % of the track at half rotation. That the wiper stops 100 ohms short of
* either end is ASSUMED too: with DIST at zero the factory reads -57 dBm +-2; the netlist gives -62.4 with no
* resistance left, -60.1 with 50 ohms, -58.3 with 100, -56.9 with 150.
.param disttrack = {(81 ** dist - 1) / 80}
R49 c6 n49 150
C31 n49 d1 10u
RVR4a d1 0 {250k * disttrack + 100}
RVR4b d3 0 {250k * (1 - disttrack) + 100}
R42 d3 n42 47k
C22 n42 m1 47n

* Op-amp with diodes across its feedback, one way one and the other way two
X1b c7 m1 o1 hopamp
C9 m1 o1 100p
R20 m1 o1 220k
D3 m1 o1 d1s2473
D5 o1 d45 d1s2473
D4 d45 m1 d1s2473
* The pair in series, the pair to ground
C12 o1 n12 1u
R23 n12 g1 10k
D6 g2 g1 d1s188
D7 g1 g2 d1s188
R30 g2 k 10k
D9 k 0 d1s2473
D8 0 k d1s2473
C16 k 0 1n
C15 k p1a 1u
R24 p1a v45 68k
X1a p1a o1a o1a hopamp

* COLOR MIX: three resonances, hung between an op-amp's two inputs. Terminal 3, clockwise, is the inverting one
R54 o1a p3 3.3k
X3a p3 m3 o3 hopamp
R52 m3 o3 3.3k
C33 m3 o3 470p
* "G" is printed without its law. ASSUMED: a taper for graphic equalisers, slow towards both ends, each half an "A"
.func gtaper(x) {x < 0.5 ? 0.5 * (32.11 ** (2 * x) - 1) / 31.11 : 1 - 0.5 * (32.11 ** (2 - 2 * x) - 1) / 31.11}
RVR2a m3 wl {10k * (1 - gtaper(low)) + 1m}
RVR2b wl p3 {10k * gtaper(low) + 1m}
RVR3a m3 wh {10k * (1 - gtaper(high)) + 1m}
RVR3b wh p3 {10k * gtaper(high) + 1m}
.subckt tuned w v45 cs=1u cp=1n rp=100k
C1 w x {cs}
C2 x y {cp}
R1 y v45 {rp}
X1 y z z hopamp
R2 x z 330
.ends
XL wl v45 tuned cs=1.5u cp=68n rp=100k
XH1 wh v45 tuned cs=0.15u cp=6.8n rp=82k
XH2 wh v45 tuned cs=0.1u cp=4.7n rp=100k

* LEVEL, the effect's output switch, the output follower. "A": ASSUMED 15 % of the track at half rotation
C34 o3 n34 10u
R53 n34 l3 10k
.param leveltrack = {(32.11 ** level - 1) / 31.11}
RVR1a l3 lw {10k * (1 - leveltrack) + 1m}
RVR1b lw 0 {10k * leveltrack + 1m}
C32 lw q10a 1u
R50 q10a v45 1Meg
J10 q10a q10g buf hk30
D12 q10g ctlfx d1s2473
R48 buf v45 1Meg
C7 buf b3 47n
R12 b3 v45 470k
Q3 v9 b3 e3 hc732
R13 e3 0 10k
R4 e3 n3 1k
C3 n3 out 1u
R3 out 0 100k
Rload out 0 {rload}
