// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
// Every component value the model uses, declared once.
//
// Tier tags say how far each number can be trusted:
//   PRINTED    printed on Roland's Juno-106 service notes (first edition, 31 Jul 1984); page given.
//              In the ladder section: printed in Moog's service manual for the Minimoog Model D
//              In the delay section: printed in Roland's DC-30 service notes (15 Feb 1979)
//   DATASHEET  from a manufacturer's datasheet (original part or a clone of it)
//   BORROWED   from a sibling instrument's schematic, or measured on one
//   ASSUMED    no source; a stated guess
//   DERIVED    worked out from the above by simulation (ngspice, or the model itself run through a factory trim)
//
// A value changes only because a source or a simulation says so, never by ear.

namespace antiphase
{
// The piece of a table that x falls in, 0 to last. A sample that is not a number reaches the tables before the engine
// notices it; converted as it is, it would be 0 on one processor and far outside the table on another.
inline int piece (double x, int last) { return x > 0.0 ? (x < last ? (int) x : last) : 0; }
}

namespace antiphase::circuit
{
// ---- Low-pass filter: one IR3109 and one BA662 inside the potted module ------------------------------
// The module's layout is printed (p.9) but its values are not. These are the Juno-6/60's, which every
// secondary source assumes the module shares.
inline constexpr double twoVt = 2.0 * 8.617333e-5 * 298.15;   // differential-pair scale at 25 C, volts
inline constexpr double vcfCin = 10.0e-6;    // PRINTED  module board, coupling into the filter input (p.13)
inline constexpr double vcfRin = 10.0e3;     // BORROWED filter input to the first stage's pin
inline constexpr double vcfRf  = 68.0e3;     // BORROWED between stages, and each stage's feedback
inline constexpr double vcfRs  = 560.0;      // BORROWED each stage's pin to ground
inline constexpr double vcfC   = 240.0e-12;  // BORROWED each stage's capacitor
inline constexpr double vcfRdivTop    = 100.0e3;   // BORROWED resonance amplifier input dividers, both inputs
inline constexpr double vcfRdivBottom = 1.5e3;     // BORROWED
inline constexpr double vcfZeroCvHz = 250.0;       // DATASHEET AS3109: stage -3 dB point at zero control voltage with these parts
inline constexpr double vcfMaxBias  = 700.0e-6;    // BORROWED the converter's ceiling, probed on one original IR3109
inline constexpr double vcfSwing    = 10.0;        // DATASHEET AS3109: buffer output swing, volts either way
// Control voltage smoothing ahead of the module: R113 10 k and half of the 5 k WIDTH trimmer into C61 0.1 uF,
// loaded by R110 8.2 k + R111 560 ohm (p.13).
inline constexpr double vcfCvSeconds = 0.1e-6 * (12.5e3 * 8.76e3 / (12.5e3 + 8.76e3));   // PRINTED parts; trimmer position ASSUMED
// What the factory's resonance trim arrives at: 4.8 V peak-to-peak self-oscillation at the filter output
// with C4 held (adjustment step 5, p.18). Found by running that trim on the model (./build/Tests --trim):
// 230.7 uA, a small-signal loop gain of 4.51, third harmonic at -44.8 dB, pitch 11.6 % below the stage corner.
inline constexpr double vcfResonanceMaxAmps = 230.712e-6;   // DERIVED  from the PRINTED target and BORROWED values

// The factory's frequency trim: with C4 held the oscillation is tuned to 248 Hz (adjustment step 7). The model's
// oscillation sits 11.6 % below its stage corner (the stages slew), so the corner goes this much above the dial.
inline constexpr double vcfFrequencyTrim = 248.0 / 219.143;   // DERIVED  the same way: ./build/Tests --trim

// Where digital full scale sits in the circuit: a full-scale sine through the open filter comes out at the
// level the filter itself oscillates at (4.8 V peak-to-peak). The HPF switch and the chorus see the same volts.
inline constexpr double supplyVolts = 15.0;      // PRINTED  both supply rails (p.13)
inline constexpr double fullScaleVolts = 2.4;   // ASSUMED  the instrument's gain staging around the filter is not documented

// ---- HPF switch (jack board, p.15) -------------------------------------------------------------------
inline constexpr double hpfC14 = 10.0e-6;    // PRINTED  input coupling, non-polar
inline constexpr double hpfR39 = 33.0e3;     // PRINTED  to ground at the multiplexer's common pin
inline constexpr double hpfRon = 125.0;      // ASSUMED  4052 on-resistance (CD4052B typical at 15 V)
inline constexpr double hpfR1M = 1.0e6;      // PRINTED  R21, R23: to ground on the two capacitor channels
inline constexpr double hpfRin = 47.0e3;     // PRINTED  R25..R28, one per channel into the summing amp
inline constexpr double hpfR29 = 47.0e3;     // PRINTED  summing amp feedback
inline constexpr double hpfC10 = 15.0e-9;    // PRINTED  position 2
inline constexpr double hpfC11 = 4.7e-9;     // PRINTED  position 3
// Bass boost side chain, position 0
inline constexpr double hpfR22 = 47.0e3;     // PRINTED  in parallel with C9
inline constexpr double hpfC9  = 47.0e-9;    // PRINTED
inline constexpr double hpfC8  = 10.0e-9;    // PRINTED  to ground after R22 || C9
inline constexpr double hpfR18 = 100.0e3;    // PRINTED  gain stage feedback, in parallel with C6
inline constexpr double hpfC6  = 22.0e-9;    // PRINTED
inline constexpr double hpfR19 = 10.0e3;     // PRINTED  gain stage inverting input to ground
inline constexpr double hpfR24 = 220.0e3;    // PRINTED  gain stage output into the summing amp

// ---- Chorus (jack board, p.15) -----------------------------------------------------------------------
// LFO: Schmitt trigger IC1a, integrator IC1b. Chorus I has Tr1 conducting (R4 to ground), Chorus II has it off.
inline constexpr double chorusLfoR6 = 47.0e3;    // PRINTED  Schmitt trigger positive feedback
inline constexpr double chorusLfoR7 = 33.0e3;    // PRINTED  integrator output into the Schmitt trigger
inline constexpr double chorusLfoC3 = 0.1e-6;    // PRINTED  integrator capacitor
inline constexpr double chorusLfoR5 = 1.0e6;     // PRINTED  Schmitt output to the divider node
inline constexpr double chorusLfoR8 = 2.2e6;     // PRINTED  divider node into the integrator
inline constexpr double chorusLfoR4 = 680.0e3;   // PRINTED  divider node to Tr1
inline constexpr double chorusLfoR3 = 2.2e6;     // PRINTED  across Tr1

// Filters: two Sallen-Key sections on emitter followers ahead of the delay lines (Tr13, Tr14) and the same
// two again after each line (Tr15, Tr16 and Tr17, Tr18).
inline constexpr double chorusR    = 22.0e3;      // PRINTED  all the series resistors (R88, R89, R92, R93; R95..R98; R101, R104, R106, R107)
inline constexpr double chorusC1a  = 820.0e-12;   // PRINTED  first section, junction to emitter (C33; C37, C42)
inline constexpr double chorusC2a  = 680.0e-12;   // PRINTED  first section, base to ground (C31; C35, C40)
inline constexpr double chorusC1b  = 1800.0e-12;  // PRINTED  second section, junction to emitter (C34; C38, C43)
inline constexpr double chorusC2b  = 270.0e-12;   // PRINTED  second section, base to ground (C32; C36, C41)
inline constexpr double chorusRe22 = 22.0e3;      // PRINTED  R90: emitter resistor of Tr13
inline constexpr double chorusRe10 = 10.0e3;      // PRINTED  R91, R94, R100, R102, R105: emitter resistor of every other follower
inline constexpr double chorusBeta = 280.0;       // ASSUMED  follower current gain: middle of the 2SA1015-GR rank (200 to 400) in the parts list; -Y (120 to 240) is the listed alternative
// Standing emitter currents of the four followers in signal order (two ahead of the lines, two after each).
// From the operating point of spice/chorus_filter.cir, which puts the delay chip's output at -7 V (ASSUMED;
// the bias trimmer moves it). They matter little: 30 % either way moves the response by under 0.05 dB.
inline constexpr double chorusAmps[4] = { 0.65e-3, 1.33e-3, 0.60e-3, 0.52e-3 };
inline constexpr double chorusCin    = 0.1e-6;    // PRINTED  C44, C47: coupling into each line
inline constexpr double chorusRbias  = 100.0e3;   // PRINTED  R120, R114: to the bias trimmer
inline constexpr double chorusRin    = 10.0e3;    // PRINTED  R122, R115: into the chip's input
inline constexpr double chorusCshunt = 2.2e-9;    // PRINTED  C52, C56 at the chip's input; C45, C48 at its outputs
inline constexpr double chorusRout   = 3.3e3;     // PRINTED  R118, R119 (R111, R112): one per chip output, joined
inline constexpr double chorusRload  = 47.0e3;    // PRINTED  R117, R110: that junction to ground
inline constexpr double chorusCmix   = 1.0e-6;    // PRINTED  C28, C25: coupling towards the mixer
inline constexpr double chorusRgate  = 22.0e3;    // PRINTED  R103, R81: to ground ahead of the switching FET
inline constexpr double chorusMixWet = 39.0e3;    // PRINTED  R72, R74: delayed signal into the mixer
inline constexpr double chorusMixDry = 47.0e3;    // PRINTED  R71, R73: dry signal into the mixer (feedback R70, R67 100 k)

// Delay lines: MN3009, each clocked through an MN3101 by its own discrete oscillator. The oscillator turns
// the LFO voltage into a ramp time, which makes the delay a straight line in the LFO triangle. Its two ends
// come from simulating the oscillator (spice/chorus_clock.cir: printed part values, assumed device speeds
// and strays; those assumptions move each end by up to 0.3 ms). Published measurements, which include about
// 0.1 ms of filter delay: 1.54 to 5.15 and 1.66 to 5.35 ms on Juno-60s, 1.17 to 5.43 ms on one unit.
inline constexpr int    chorusStages   = 256;        // DATASHEET delay = stages / (2 x clock frequency)
inline constexpr double chorusDelayMin = 1.229e-3;   // DERIVED  LFO at its lowest
inline constexpr double chorusDelayMax = 4.884e-3;   // DERIVED  LFO at its highest
// Channels apart: left and right as two units instead of one twice. The service manual accepts a filter whose
// pitch is within 10 cents of its target after trimming (PRINTED, the note after adjustment 8). That the two
// sides sit at opposite ends of that is ASSUMED. Nothing is printed for what no trimmer corrects; 5 % is an
// ordinary capacitor tolerance, ASSUMED here for the capacitors of the switch after the filter and for the
// timing capacitors of the two chorus clocks. Left gets the small capacitors, right the large ones.
inline constexpr double apartPitchCents = 10.0;   // PRINTED tolerance, ASSUMED use of it
inline constexpr double apartCapacitors = 0.05;   // ASSUMED

// Chorus I+II has no constants of its own. The Juno-106 does not have the mode (its panel offers Off, I and
// II); on the Juno-6 and Juno-60 it is one fast shallow sweep, the same on both lines (8 Hz in the Juno-6
// service notes; 9.75 Hz over 3.2 to 3.6 ms in fits to Juno-60 recordings), which this model played until the
// author heard it beside another plugin and asked for that one's I+II: Chorus I and Chorus II at once, on a
// second pair of lines (Engine.h). No instrument is built that way: ASSUMED, by request.
inline constexpr double chorusLineGainDb = 2.3;     // BORROWED  measured in circuit on a Juno-60 (datasheet: 0 dB typical, -4 to +4)
inline constexpr double chorusLineSwing  = 3.727;   // DATASHEET volts; sets a tanh curve that gives the rated 2.5 % distortion at 1.5 V rms (curve shape ASSUMED)
inline constexpr double chorusLineNoise  = 60.0e-6; // DATASHEET volts rms: 88 dB below the 1.5 V rms maximum
// The delayed signal is switched by a FET whose gate moves through R48 150 k and R49 560 k with C13 1 uF.
inline constexpr double chorusFadeSeconds = 1.0e-6 * (150.0e3 * 560.0e3 / (150.0e3 + 560.0e3));   // PRINTED parts; the switching itself is not simulated

// ---- The second filter: a transistor ladder ---------------------------------------------------------------
// The Minimoog Model D's filter board (Board 4, "Circuit No. 6", late revision): schematic Fig 9-11 and parts
// list Table 7-8 of the service manual. Designators are that board's. spice/ladder_core.inc is the same board
// transistor by transistor; the model in Ladder.h is checked against it.
inline constexpr double ladderSupply = 10.0;       // PRINTED  both rails
inline constexpr double ladderC      = 68.0e-9;    // PRINTED  C16, C11, C7, C3: one across each rung
inline constexpr double ladderRmix   = 33.0e3;     // PRINTED  front panel: an oscillator's level control into the filter input
inline constexpr double ladderCin    = 10.0e-6;    // PRINTED  C27: coupling into the left base of the bottom pair
inline constexpr double ladderRin    = 470.0;      // PRINTED  R54: that base to its bias
inline constexpr double ladderCamp   = 0.22e-6;    // PRINTED  C5, C1: the top rung into the output amplifier
inline constexpr double ladderRamp   = 47.0e3;     // PRINTED  R31, R38: the amplifier's base resistors
inline constexpr double ladderR24    = 220.0e3;    // PRINTED  emitter resistor of the amplifier's left input transistor
inline constexpr double ladderR20    = 100.0e3;    // PRINTED  and of its right one
inline constexpr double ladderR26    = 1.0e3;      // PRINTED  the amplifier pair's emitters to -10 V
inline constexpr double ladderR3     = 1.0e3;      // PRINTED  collector load: output node to the emphasis tap
inline constexpr double ladderR7     = 180.0;      // PRINTED  tap to the filtered supply
inline constexpr double ladderR6     = 47.0;       // PRINTED  filtered supply to +10 V
inline constexpr double ladderC9     = 100.0e-6;   // PRINTED  across the filtered supply
inline constexpr double ladderC10    = 10.0e-6;    // PRINTED  tap to the EMPHASIS pot
inline constexpr double ladderRpot   = 50.0e3;     // PRINTED  EMPHASIS: reverse audio, wired as a variable resistor
inline constexpr double ladderRtrim  = 1.0e3;      // PRINTED  R73 REGEN CAL; its wiper feeds the right base of the bottom pair
inline constexpr double ladderR76    = 330.0;      // PRINTED  from the trimmer to the bias
inline constexpr double ladderRnext  = 82.0e3 + 820.0;   // PRINTED  R2, R34: what the following amplifier hangs on the output node
// Every transistor is a TIS97. Saturation current from VBE 0.52 V at 100 uA; the gain's three numbers fitted
// to the typical curve (140 at 1 uA, 220 at 10 uA, 340 at 100 uA, 480 at 1 mA); Early voltage from the
// output curves (about 50 V; the sheet's small-signal figure would give far less).
inline constexpr double ladderIs  = 1.5e-13;    // DATASHEET
inline constexpr double ladderBf  = 1200.0;     // DATASHEET fit
inline constexpr double ladderIse = 3.92e-14;   // DATASHEET fit
inline constexpr double ladderNe  = 1.31;       // DATASHEET fit
inline constexpr double ladderVaf = 52.0;       // DATASHEET read off a graph
// The EMPHASIS pot's taper is not printed. A reverse-audio track with 10 % of its resistance left at half
// rotation; 15 % would put the factory's target out of the trimmer's reach on this netlist.
inline constexpr double ladderTaper = 81.0;     // ASSUMED  resistance = 50 k * (81^(1 - turn) - 1) / 80
// Digital full scale is one of the instrument's oscillators with its level control at 10: 1.75 V peak (PRINTED
// oscillator level) ahead of the 33 k. No drive level at the filter is published.
inline constexpr double ladderSourceVolts = 1.75;   // ASSUMED use of a PRINTED level
// What the factory's three trims arrive at when they are run on the ngspice board (spice/ladder_loop.cir,
// spice/ladder_selfosc.cir): oscillation starting at EMPHASIS 7.5 with the filter at 440 Hz; singing at
// 440 Hz with EMPHASIS at 10; and at 1760 Hz two octaves up. The last makes the current rise a little faster
// than the dial, as the SCALE trimmer does for the keyboard.
inline constexpr double ladderRegenCal  = 670.4;       // DERIVED  ohms between the trimmer's wiper and R76
inline constexpr double ladderAmpsAt440 = 20.1328e-6;  // DERIVED  tail current, RANGE
inline constexpr double ladderScale     = 1.02207;     // DERIVED  exponent, SCALE
// The exponential converter is not modelled, only its ceiling: where Q28 runs out of voltage under R60 680 ohm
// (spice/ladder_range.cir). The dial stops raising the cutoff there, at about 37 kHz.
inline constexpr double ladderMaxAmps = 1.88685e-3;   // DERIVED

// ---- The overload loop: the ladder's instrument patched back into itself ----------------------------------
// The Minimoog's LOW output plugged into its EXTERNAL INPUT. Behind the filter, on the same board and the same
// sheet (Fig 9-11): the voltage-controlled amplifier ("Circuit No. 7") and the external input's pre-amplifier
// ("Circuit No. 12"). The jacks' resistors are on Fig 9-16, the pots in the front panel's parts list.
// spice/overload_core.inc is the same path transistor by transistor; the model in Overload.h is checked against it.
// The loudness contour is held (a key down, SUSTAIN LEVEL at 10) and MAIN OUTPUT VOLUME is full: ASSUMED settings.
inline constexpr double overloadR2      = 82.0e3;    // PRINTED  from the filter's output node
inline constexpr double overloadC6      = 0.33e-6;   // PRINTED
inline constexpr double overloadR34     = 820.0;     // PRINTED  the first pair's driven base to its bias
inline constexpr double overloadR19     = 100.0;     // PRINTED  R19, R23: the first pair's collector loads
inline constexpr double overloadR14     = 25.0;      // PRINTED  1ST VCA BAL, a trimmer between their tops
inline constexpr double overloadR18     = 330.0;     // PRINTED  R18, R21: the second pair's
inline constexpr double overloadR12     = 100.0;     // PRINTED  2ND VCA BAL
inline constexpr double overloadR8      = 8.2;       // PRINTED  R8, R28: an emitter resistor each in the output pair
inline constexpr double overloadR29     = 680.0;     // PRINTED  the output transistor's collector to ground
inline constexpr double overloadC2      = 10.0e-6;   // PRINTED  out of the board
inline constexpr double overloadR75     = 1.0e3;     // PRINTED  R75 to MAIN OUTPUT VOLUME, R77 to the phones' volume
inline constexpr double overloadRvolume = 5.0e3;     // PRINTED  both volume pots, linear
inline constexpr double overloadRjack   = 33.0e3;    // PRINTED  panel: from the HIGH jack to the LOW jack
inline constexpr double overloadRshunt  = 1.0e3;     // PRINTED  panel: LOW jack to ground
inline constexpr double overloadRpot    = 1.0e6;     // PRINTED  EXTERNAL INPUT VOLUME, "Audio"
inline constexpr double overloadR78     = 1.0e3;     // PRINTED  from its wiper
inline constexpr double overloadC23     = 0.1e-6;    // PRINTED
inline constexpr double overloadR66     = 100.0e3;   // PRINTED  the pre-amplifier's input to ground
inline constexpr double overloadR65     = 27.0e3;    // PRINTED  load of its pair's driven side; the PNP's base hangs on it
inline constexpr double overloadR57     = 10.0e3;    // PRINTED  the PNP's collector, the output, to -10 V
inline constexpr double overloadR61     = 200.0e3;   // PRINTED  feedback
inline constexpr double overloadR62     = 1.0e3;     // PRINTED  its foot: gain 201 on paper
inline constexpr double overloadC26     = 220.0e-6;  // PRINTED  under that foot
inline constexpr double overloadC20     = 1.0e-6;    // PRINTED  out of the pre-amplifier, into another 33 k on the mixer (R46, as ladderRmix)
// The pot's taper is printed as "Audio" and no more. 10 % of the track under the wiper at half rotation, as
// for EMPHASIS. This decides where on the knob everything happens.
inline constexpr double overloadTaper = 81.0;        // ASSUMED  share of the track = (81^turn - 1) / 80
// The four PNP transistors are 2N4058. The maker's sheet (TI bulletin DL-S 688216, 1968) prints limits and no
// curves: current gain 100 to 400 at 100 uA, base-emitter voltage 0.5 to 1 V at 1 mA.
inline constexpr double overloadPnpBf = 200.0;       // DATASHEET the middle of that window on a log scale
inline constexpr double overloadPnpIs = 1.0e-14;     // ASSUMED   0.65 V at 1 mA, inside the printed window
// The factory's two balance trims run on the ngspice board (spice/overload_trim.cir): turned until a step of
// the loudness control no longer shows at the output. Each as the share of its track on the driven side.
inline constexpr double overloadBalance1 = 0.55876;  // DERIVED  1ST VCA BAL
inline constexpr double overloadBalance2 = 0.72492;  // DERIVED  2ND VCA BAL
// The trimmed board at rest (spice/overload_stages.cir): the current each of the amplifier's three stages
// shares between its two transistors, and the pre-amplifier pair's. Both loudness controls hold their
// current sources saturated, so these do not move with the signal.
inline constexpr double overloadTail1   = 0.55334e-3;   // DERIVED
inline constexpr double overloadTail2   = 1.38356e-3;   // DERIVED
inline constexpr double overloadTail3   = 9.95148e-3;   // DERIVED
inline constexpr double overloadTailPre = 63.3637e-6;   // DERIVED
// How far under +10 V the pre-amplifier's output stops when its PNP is driven as hard as the pair can.
inline constexpr double overloadSaturation = 0.12;      // DERIVED  from the same netlist, driven against its limits

// ---- Delay: a bucket-brigade echo --------------------------------------------------------------------------
// Roland DC-30 "Analog Chorus-Echo", Service Notes of 15 Feb 1979: specifications and block diagram (p.1),
// adjustments (p.2), schematic of board ET-38A (p.3). Designators are that board's. Only its echo is built:
// second mixer and limiter, five filter sections, compressor, two 4096-stage delay chips, five filter sections,
// expander, and the repeats fed back into the second mixer. Its own chorus mode, tone control and microphone
// preamplifiers are left out. spice/dc30_*.cir hold the same parts; Delay.h is checked against them.
inline constexpr double echoSupply = 14.0;      // PRINTED  one rail; every stage idles near +7 V
// Digital full scale is the unit's nominal level: -20 dB (100 mV rms) at its output (PRINTED), which is
// 0.313 V rms at the first mixer's output ahead of the output amplifier (R101 47 k in, R103 15 k across).
// Cross-check: the red PEAK lamp (IC10 x10 into a voltage doubler, R84 330 k, R85 22 k, Q16) lights at 0.54 V
// peak there, 1.7 dB above this, and the limiter's lower knee sits at 0.57 V peak.
inline constexpr double echoFullScaleVolts = 0.1 * 1.4142135623730951 * 47.0 / 15.0;   // PRINTED level, ASSUMED use of it
// Second mixer and limiter: half of IC3, inverting, idling at +7 V (R150, R151 33 k from +14 V, C96 10 uF).
inline constexpr double echoR19 = 68.0e3;       // PRINTED  dry signal in. The designator is smudged on the scan, the value legible
inline constexpr double echoR20 = 33.0e3;       // PRINTED  repeats in (47 k up to serial no. 710899)
inline constexpr double echoC17 = 1.0e-6;       // PRINTED  both of those into the inverting input
inline constexpr double echoR25 = 100.0e3;      // PRINTED  feedback
inline constexpr double echoR23 = 1.5e3;        // PRINTED  D1's cathode to the output (3.9 k up to serial no. 710899)
inline constexpr double echoR22 = 33.0e3;       // PRINTED  D1's cathode to +14 V
// R24's value is damaged on the scan: "3.9K" or "39K". 39 k would leave D2 unable to conduct inside the supply,
// so 3.9 k. A second scan could not be had (an OCR layer of another copy has "3.9k" beside it). The note for early
// serial numbers lists R24 3.9 k as well; if the later value were 1.5 k like R23, the upper knee would sit at
// +0.9 V instead of +1.4 V.
inline constexpr double echoR24 = 3.9e3;        // ASSUMED  D2's anode to the output; read from a damaged spot
inline constexpr double echoR21 = 33.0e3;       // PRINTED  D2's anode to ground
inline constexpr double echoDiodeIs = 4.0e-9;   // ASSUMED  1S1588 / 1S2473: an ordinary small silicon diode, 0.6 V at 1 mA
inline constexpr double echoDiodeN  = 1.9;      // ASSUMED
inline constexpr double echoAmpSwing = 5.5;     // ASSUMED  volts either side of +7 V that an op-amp output reaches on this rail
// Filters: emitter followers Q1..Q5 ahead of the compressor, Q9..Q13 after the delay chips, each a low-pass
// section with its first capacitor from the resistors' junction to the emitter and its second from base to
// ground. Fixed sections have 10 k resistors. Tracked ones have 3.9 k with a 4016 gate in series with each,
// closed for 1.2 us once per period of the clock oscillator.
inline constexpr double echoRfixed   = 10.0e3;  // PRINTED  R26, R27, R38, R39; R65, R66, R68, R69
inline constexpr double echoRtracked = 3.9e3;   // PRINTED  R29, R30, R32, R33, R35, R36; R56, R57, R59, R60, R62, R63
inline constexpr double echoRgate    = 250.0;   // ASSUMED  a 4016 gate's resistance on 14 V
inline constexpr double echoRe       = 10.0e3;  // PRINTED  every follower's emitter resistor (R28, R31, R34, R37, R40; R55, R58, R61, R64, R67, R70)
inline constexpr bool   echoTracked[2][5] = { { false, true, true, true, false }, { true, true, true, false, false } };
inline constexpr double echoC1[2][5] = {        // PRINTED  junction to emitter
    { 1.2e-9, 3.3e-9, 10.0e-9, 2.2e-9, 6.8e-9 },             // C18, C20, C22, C24, C26
    { 3.3e-9, 10.0e-9, 2.2e-9, 1.0e-9 + 5.6e-9, 2.2e-9 } };  // C45, C47, C49, C51 with C52, C54
inline constexpr double echoC2[2][5] = {        // PRINTED  base to ground
    { 470.0e-12, 220.0e-12, 47.0e-12, 1.2e-9, 150.0e-12 },   // C19, C21, C23, C25, C27
    { 220.0e-12, 47.0e-12, 1.2e-9, 150.0e-12, 1.2e-9 } };    // C46, C48, C50, C53, C55
inline constexpr double echoCbase = 7.0e-12;    // ASSUMED  at each base besides: gate, wiring and the transistor's own
inline constexpr double echoBeta  = 300.0;      // ASSUMED  2SC732TM-GR: middle of the rank (200 to 400)
// Standing emitter currents in signal order, from spice/dc30_filters.cir at mid clock (they fall by a sixth
// from the fast end to the slow end as the tracked sections' base currents drop more across their resistors).
inline constexpr double echoAmps[2][5] = { { 0.632e-3, 0.562e-3, 0.494e-3, 0.426e-3, 0.361e-3 },
                                           { 0.514e-3, 0.446e-3, 0.380e-3, 0.315e-3, 0.252e-3 } };   // DERIVED
inline constexpr double echoAmpsQ8 = 0.583e-3;  // DERIVED  the follower ahead of the second chain; ASSUMED 6.5 V at its base
inline constexpr double echoRq8    = 18.0e3;    // ASSUMED  what drives it: clock balance VR9 10 k and level VR10 47 k at some setting
// Clock. The oscillator (a three-inverter ring, IC15, discharged by Q25's current) is not simulated: its period
// at the two ends of REPEAT RATE is what adjustment 1 sets at J14, after the dividers. Delay = stages / 2 x that
// period: 41 to 606 ms (specification: 40 to 600 ms).
inline constexpr int    echoStages    = 8192;     // DATASHEET two MN3005 of 4096
inline constexpr double echoPeriodMin = 10.0e-6;  // PRINTED  adjustment 1, VR12
inline constexpr double echoPeriodMax = 148.0e-6; // PRINTED  adjustment 1, VR13
inline constexpr double echoGateSeconds = 1.2e-6; // PRINTED  adjustment 3, VR14: how long the gates close
// The gates close once per oscillator period and three flip-flops stand between the oscillator and the delay
// chips ("F-F 1/8 DIV", block diagram), so eight times per clock period. With that, the echo's simulated
// bandwidth at the slow end comes out near the specification's 1.5 kHz; with one closing per clock period it
// would be an eighth of that.
inline constexpr int    echoGatesPerPeriod = 8;   // PRINTED  block diagram
// Compander: the two halves of IC7, NE570. Compressor: C28 into the chip's 20 k, the gain cell and rectifier fed
// from the output through C30, C31 4.7 uF, R41, R42 43 k with C29 10 uF for DC, C32 0.1 uF and R43 1 k on to
// the first delay chip (R44 100 k to its bias). Expander: C35, C36 4.7 uF in, R71 8.2 k for its output's DC
// level, C34 0.47 uF out. Both rectifier capacitors (C33, C37) are 0.22 uF tantalum.
inline constexpr double echoCompVolts   = 10.0e3 * 20.0e3 * 140.0e-6 / (2.0 * 20.0e3);   // DATASHEET R1 R2 Ib / 2 R3 = 0.7 V: unity gain at this mean rectified level
inline constexpr double echoRectSeconds = 10.0e3 * 0.22e-6;   // DATASHEET resistor, PRINTED capacitor
inline constexpr double echoRectFloor   = 50.0e-9 * 10.0e3;   // DATASHEET rectifier bias current, typical, through R1: what the level reads in silence
inline constexpr double echoC28 = 0.47e-6, echoR28 = 20.0e3;        // PRINTED / DATASHEET  into the compressor
inline constexpr double echoC32 = 0.1e-6,  echoR32 = 1.0e3 + 100.0e3;   // PRINTED  out of it (R43 + R44)
// Out of the expander into ECHO VOLUME VR6 50 k, INTENSITY VR5 50 k and R72 + R73 110 k side by side.
inline constexpr double echoC34 = 0.47e-6, echoR34 = 1.0 / (1.0 / 50.0e3 + 1.0 / 50.0e3 + 1.0 / 110.0e3);   // PRINTED
// Delay chips, from the MN3005 datasheet's graphs (chip supply 15 V there, 14 V here).
inline constexpr double echoLineLoss    = 0.075;     // DATASHEET per chip: stages x transfer loss, from -5.2 dB at half the clock of which -3.9 dB is the output's hold
inline constexpr double echoLineSecond  = 0.0057;    // DATASHEET per volt: the square-law term that gives 0.3 % distortion at 0.75 V rms
// The chip's curve around its bias point: v + second * v^2, then v / (1 + (v / swing)^16)^(1/16). The power is
// ASSUMED: the DC transfer graph shows a straight line between two corners, and anything much softer would put
// the distortion at 1.4 V rms well above the 0.65 % of the graph. The swing is where that curve gives the
// 2.5 % the graphs show at +6 dBm (1.55 V rms) on 14 V.
inline constexpr double echoLineSwing   = 2.10333;   // DERIVED  volts
inline constexpr double echoLineNoise   = 178.0e-6;  // DATASHEET volts rms per chip: 75 dB below 1 V rms, typical
inline constexpr double echoRexpand = 20.0e3 * 10.0e3 / 30.0e3;   // DATASHEET the expander's two inputs side by side, on Q13's emitter
// What the factory's adjustments arrive at when they are run on the model (./build/Tests --trim).
// 6 and 7: the compressor's output (J9) and the expander's input (J28) at the same level, 1 kHz, REPEAT RATE at
// its centre, which is ASSUMED to be the geometric middle of the two ends (38.5 us).
inline constexpr double echoLineGain   = 1.11798;    // DERIVED  what VR8 and VR10 make up for
// 8: INTENSITY at maximum is the onset of oscillation with REPEAT RATE at minimum (the longest delay).
inline constexpr double echoRepeatsMax = 0.453376;   // DERIVED  the share of the expander's output that VR11 lets back into R20
// Output: the echo through R102 22 k (47 k up to serial no. 710899), the dry signal through R101 47 k.
inline constexpr double echoR101 = 47.0e3, echoR102 = 22.0e3;   // PRINTED
// Channels apart: adjustment 1 sets both ends of a unit's clock, so two units differ by what their pots and
// the day's temperature leave. 2 % either way.
inline constexpr double apartEchoClock = 0.02;   // ASSUMED

// ---- Delay, the second model: a digital one ----------------------------------------------------------------
// Boss "DD-2/3 Service Notes", Sep. 1986: specifications (p.1), waveforms at five check points (p.2), circuit diagram (p.3), clock
// adjustment (p.4). Designators are that diagram's. Left out: the second output, the foot switch and its muting.
// spice/dd2_*.cir hold the same parts; Digital.h is checked against them.
inline constexpr double digitalFullScaleVolts = echoFullScaleVolts;   // ASSUMED  digital full scale at the input buffer's output, peak: as the other delay's. A steady tone that tall stays inside the converter's ends up to 3 kHz and just touches one at 6 kHz
// Pre-emphasis: half of IC1, M5218, inverting, idling at 4.5 V.
inline constexpr double digitalC2 = 1.0e-6, digitalR7 = 47.0e3, digitalR8 = 10.0e3, digitalC4 = 4.7e-9;   // PRINTED  into it
inline constexpr double digitalR12 = 33.0e3, digitalC5 = 33.0e-12;                                        // PRINTED  round it
inline constexpr double digitalAmpSwing = 3.5;     // ASSUMED  volts either side of 4.5 V: 1 V short of the rails
// Filters: Q3, Q4, Q6 ahead of the compressor and Q10, Q9 after the converter, followers with 10 k everywhere.
inline constexpr double digitalR = 10.0e3;         // PRINTED
inline constexpr double digitalC1[2][3] = { { 4.7e-9, 6.8e-9, 18.0e-9 }, { 2.7e-9, 6.8e-9, 0.0 } };         // PRINTED  junction to emitter: C9, C15, C17; C38, C35
inline constexpr double digitalCground[2][3] = { { 2.7e-9, 470.0e-12, 220.0e-12 }, { 1.2e-9, 150.0e-12, 0.0 } };   // PRINTED  base to ground: C8, C14, C16; C37, C36
inline constexpr double digitalCbase = 2.0e-12;    // ASSUMED  the transistor's own at each base
inline constexpr double digitalAmps[2][3] = { { 0.384e-3, 0.320e-3, 0.256e-3 }, { 0.348e-3, 0.284e-3, 0.0 } };   // DERIVED  standing currents, spice/dd2_small.cir
inline constexpr double digitalC39 = 1.0e-6, digitalR50 = 330.0e3;   // PRINTED  converter into the second row
// Compander: the two halves of IC2, NE570, with the amplifiers' own 20 k (pins 6 and 11) left open. Gain cell and rectifier are tied
// together and fed through one resistor, so they see that share of the signal; the cell's current is their volts times
// the mean rectified volts over R1 R2 Ib / 2.
inline constexpr double digitalCell = 10.0e3 * 20.0e3 * 140.0e-6 / 2.0;   // DATASHEET volts squared per amp
inline constexpr double digitalCellOhms = 10.0e3 * 20.0e3 / 30.0e3;       // DATASHEET R1 and R2 side by side
inline constexpr double digitalPressShare = digitalCellOhms / (digitalCellOhms + 3.3e3);   // PRINTED  R40, first of that name
inline constexpr double digitalWidenShare = digitalCellOhms / (digitalCellOhms + 2.7e3);   // PRINTED  R40, second of that name
inline constexpr double digitalRectSeconds = 10.0e3 * 0.68e-6;            // DATASHEET resistor, PRINTED C32, C33
inline constexpr double digitalR28 = 47.0e3, digitalR29 = 22.0e3, digitalC19 = 2.7e-9;   // PRINTED  into the compressor; the same three for the repeats (R33, R31, C25) and round the expander (R42, R41, C20)
inline constexpr double digitalRest = 1.8 * (1.0 + 20.0e3 / 30.0e3);      // DERIVED  3 V: the compressor's output at rest, R32 and R39 against the chip's 30 k and its 1.8 V
inline constexpr double digitalWideRest = 1.8 * (1.0 + 47.0e3 / 30.0e3);  // DERIVED  4.62 V: the expander's
inline constexpr double digitalChipLow = 0.7, digitalChipHigh = 8.0;      // ASSUMED  what the NE570's outputs reach on 9 V
// Converter: a 10 k ladder on the gate array's 5 V outputs, pulled up by R52 to 9 V. Up and down share it.
inline constexpr double digitalR52 = 82.0e3;       // PRINTED
inline constexpr double digitalLow  = (9.0 / digitalR52) / (1.0 / digitalR + 1.0 / digitalR52);            // DERIVED  0.98 V at code 0
inline constexpr double digitalStep = (5.0 / 4096.0 / digitalR) / (1.0 / digitalR + 1.0 / digitalR52);     // DERIVED  1.09 mV
// Memory and clock. The gate array's inside is not published. Its maker describes the job in the notes of two larger units with
// the same chip ("SDE-1000/3000 Service Notes", 1984: successive approximation into three 64 K memories, an address counter and
// a second one preset by the delay, writing inhibited on hold). The lengths follow from the printed times and clocks.
inline constexpr int    digitalWords = 16384;             // DERIVED  12 bits each, all three memories
inline constexpr int    digitalLengths[3] = { 1024, 4096, 16384 };   // DERIVED  MODE at S, M, L
inline constexpr double digitalPeriodMin = 12.12e-6;      // PRINTED  clock adjustment 1
inline constexpr double digitalPeriodMax = 50.0e-6;       // PRINTED  clock adjustment 2
// Out: the expander through C29 and C28 into F.BACK and E.LEVEL, 50 k each, and R14 into the mixer.
inline constexpr double digitalCout = 1.0e-6, digitalRbias = 500.0e3, digitalPot = 50.0e3, digitalR14 = 33.0e3, digitalC13 = 1.0e-6;   // PRINTED  C29 and C28; R37 beside R38; VR2, VR3
inline constexpr double digitalR16 = 47.0e3, digitalR15 = 10.0e3, digitalC10 = 4.7e-9;   // PRINTED  round the mixer
inline constexpr double digitalC26 = 1.0e-6;       // PRINTED  F.BACK's wiper on to R33 and R31
inline constexpr double digitalTop = 0.9845;           // DERIVED  the first echo of 500 Hz against the dry signal with E.LEVEL at its top, on the model: 1.13 by the resistors, less what the followers lose
inline constexpr double digitalNoiseVolts = 1.514e-4;   // DERIVED  rms, white, per sample at 384 kHz ahead of the compressor: what brings the output to the printed -95 dBm (./build/Tests --trim-digital)

// ---- The overdrive: Boss OD-2 Turbo OverDrive (service notes, first edition, Sep. 1985) ---------------
// PRINTED here: on that circuit diagram, read twice. Designators are the
// diagram's. Three amplifiers of one kind, each a pair of FETs and a PNP transistor with feedback: stage C with
// three diodes across its feedback (TURBO off), stages A and B in a row with none (TURBO on).
inline constexpr double odSupply   = 8.2;       // PRINTED  the board's supply, and stage C's
inline constexpr double odSupplyAB = 5.6;       // PRINTED  stages A and B
inline constexpr double odHalf     = 4.1;       // PRINTED  half the supply (R11, R9): the bias of everything on it
inline constexpr double odR29 = 10.0e3, odRT1 = 10.0e3, odR28 = 10.0e3;   // PRINTED  from 5.6 V to ground: RT1's wiper is the bias of stages A and B
// Input: R1 and C1 to Q5's gate, R10 to the bias; Q5's source on R14, C9 and R13 towards the bypass switch (open),
// C10, R15, the switch Q7, R18; from there C33 into R41 (stage A) and C31 into R46 (stage C).
inline constexpr double odR1 = 10.0e3, odC1 = 22.0e-9, odR10 = 1.0e6, odR14 = 10.0e3;    // PRINTED
inline constexpr double odC9 = 47.0e-9, odR13 = 1.0e6, odC10 = 1.0e-6, odR15 = 1.0e6, odR18 = 1.0e6;   // PRINTED
inline constexpr double odC33 = 18.0e-9, odR41 = 100.0e3, odC31 = 18.0e-9, odR46 = 100.0e3;   // PRINTED
// An amplifier: the pair's sources on 4.7 k (R40, R31, R50), the first FET's drain on 2.2 k (R44, R34, R57).
inline constexpr double odRtail = 4.7e3, odRdrain = 2.2e3;   // PRINTED
inline constexpr double odDrivePot = 250.0e3;   // PRINTED  VR3, two gangs, "A": from a stage's output to its feedback input
// Stage A, and the way from it to stage B.
inline constexpr double odR38 = 4.7e3, odC25 = 0.1e-6, odC28 = 100.0e-12, odR45 = 2.2e3;   // PRINTED
inline constexpr double odC29 = 22.0e-9, odR37 = 100.0e3, odR36 = 10.0e3, odC24 = 6.8e-9, odC23 = 12.0e-9, odR33 = 100.0e3;   // PRINTED
// Stage B, and from it to the switch Q16.
inline constexpr double odR30 = 4.7e3, odC21 = 0.15e-6, odR35 = 270.0e3, odC22 = 100.0e-12;   // PRINTED
inline constexpr double odR39 = 1.8e3, odR32 = 560.0, odR43 = 10.0e3, odC26 = 10.0e-9, odR42 = 4.7e3, odC27 = 1.0e-6, odR51 = 1.0e6;   // PRINTED
// Stage C, and from it to the switch Q17.
inline constexpr double odR47 = 1.0e3, odC20 = 0.22e-6, odC37 = 47.0e-12, odR49 = 2.2e3;   // PRINTED
inline constexpr double odR48 = 10.0e3, odC32 = 15.0e-9, odC34 = 1.0e-6, odR52 = 1.0e6;   // PRINTED
// Behind the two switches: TONE, LEVEL, the switch Q3, the output follower Q2.
inline constexpr double odR54 = 1.0e6, odC35 = 18.0e-9, odTonePot = 10.0e3, odC39 = 22.0e-9, odLevelPot = 100.0e3;   // PRINTED  both pots "B"
inline constexpr double odR62 = 47.0e3, odC4 = 47.0e-9, odR16 = 1.0e6, odR12 = 1.0e6, odC5 = 47.0e-9, odR7 = 470.0e3;   // PRINTED
inline constexpr double odR6 = 10.0e3, odC3 = 1.0e-6, odR5 = 100.0e3, odR4 = 1.0e3;   // PRINTED
// The switches' gates follow the TURBO switch through 1 M and 47 nF (R56, C36; R60, C38).
inline constexpr double odSwitchSeconds = 1.0e6 * 47.0e-9;   // PRINTED parts; that the two ways cross over in this time is ASSUMED
// The semiconductors, each from its maker's sheet (spice/od2_parts.inc says how; rank windows taken at their middle).
inline constexpr double odFetBeta  = 21.5e-3;   // DATASHEET 2SK117: amps per volt squared, from |Yfs| against ID
inline constexpr double odFetPinch = 0.437;     // DATASHEET 2SK117-GR: volts below the source at which it stops, for IDSS 4.1 mA
inline constexpr double odPnpIs = 1.3e-13, odPnpBf = 254.0, odPnpVaf = 47.0;   // DATASHEET 2SA970-GR: 2 mA at 0.60 V, gain 283 at 6 V, Early voltage
inline constexpr double odGateIs = 1.0e-14;     // ASSUMED  a gate junction's own current, the simulator's default; the sheet only limits the leakage to 1 nA
inline constexpr double odGateEnds = 3.7;       // DERIVED  a gate conducts to both ends of its channel: the drain's, and the source's 25 mV lower (od2 netlist)
inline constexpr double odPnpBr = 0.44;         // DATASHEET the same sheet's VCE(sat) curve: 0.085 V at 2.9 mA with a tenth of that into the base
inline constexpr double odDiodeIs = 22.0e-12, odDiodeN = 1.3;   // DATASHEET 1SS133: 0.2 mA at 0.535 V, 1 mA at 0.59 V
// What the sheets and the diagram do not say.
inline constexpr double odDriveTaper = 32.11;   // ASSUMED  the "A" pot: 15 % of its track at half rotation
inline constexpr double odPotEnd = 1.0e-3;      // ASSUMED  ohms left at a pot's end stop, as in the netlist
inline constexpr double odLoad = 1.0e6;         // ASSUMED  what OUTPUT feeds: an amplifier's input (the notes ask for 10 k or more)
// From the netlist (spice/od2_small.cir, od2_trim.cir).
inline constexpr double odTrim = 0.4769;        // DERIVED  RT1's wiper as a part of its track: where the factory's adjustment falls (bias 2.757 V; the diagram prints 2.6 V)
inline constexpr double odSwitchOhms = 243.8;   // DERIVED  a conducting 2SK30A-Y with its gate floating a diode's leakage above the channel
inline constexpr double odFollowerGm = 0.0117597, odFollowerGpi = 4.15536e-5;   // DERIVED  Q2 (2SC2240-GR) at its 0.3 mA
// Where the pedal sits in the plugin: a full-scale sample is the peak of a hot pickup at its INPUT, and its
// OUTPUT is taken back by the same figure. The input follower leaves its range about 3.5 V either side of rest.
inline constexpr double odFullScaleVolts = 1.0;   // ASSUMED
inline constexpr double odInputLimit = 3.0;       // ASSUMED  volts either way that are let in
// Not in the circuit: what the plugin adds behind the pedal. Tones and saws that peak 6 dB under full scale come
// out 5.6 dB quieter than they went in, on average over both modes with Gain at half and full.
inline constexpr double odMakeupDb = 6.0;
}
