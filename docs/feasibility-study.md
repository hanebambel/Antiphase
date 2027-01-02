# Feasibility study: an analog circuit emulated from its schematic alone

This project is an experiment, and the plugin is its result. The question was whether the filter and chorus of a 1984 analog polysynth, the Roland Juno-106, can be reproduced in software from public documents only, by simulating the circuit, without ever owning or measuring the instrument. A second filter, the transistor ladder of the Minimoog Model D, was added afterwards as a second trial of the same method; it has [its own section](#a-second-circuit-does-the-method-carry-over). Everything before that section is about the first circuit.

This page describes the method and what it did and did not show. The numbers behind it are in the [scorecard](scorecard.md).

![The plugin's panel: response curve, delay-line view and controls](panel.png)

## Verdict

**The approach works as a way to build the model. It cannot, by itself, prove the model matches a real unit.**

Shown:

- A circuit read off a service-manual schematic can be turned into a real-time model that agrees with a SPICE simulation of the same circuit to a small fraction of a decibel.
- The factory's own calibration procedure can be run on the model. That yields values the documents do not print, and one independent cross-check.
- The whole path runs in real time: with everything on, the overdrive's two stages and the later saturation included, 0.30 to 0.33 seconds of one CPU core (an M3 Max) per second of stereo audio, with the circuit solved at 352.8 kHz or more; 0.16 without the overdrive.
- Most of the work can be done by an AI coding agent, provided every number carries a label saying where it came from and an independent simulator acts as referee.

Not shown:

- Agreement with a real Juno-106. No unit was measured, and no recording was compared. The author's first impression on loading the plugin was that it sounds great; that is an impression, not a comparison.
- The values inside the instrument's potted filter module. They are not published anywhere we could find, so the model borrows them from the sibling Juno-6/60. This is the largest single uncertainty.
- Unit-to-unit variation and drift. The research found the parts responsible, and no public data on how large the effects are. The Channels switch added later sets the two sides apart by assumed amounts; it is an effect, not a finding.

## The idea

A schematic with component values is a complete description of a linear circuit, and a nearly complete one of a nonlinear circuit once the chips' behaviour is known. SPICE turns such a description into waveforms. The original plan was therefore simple: put a SPICE engine in a plugin.

Research ruled that out early. A general-purpose SPICE engine is far too slow for audio (published figures put ngspice at several seconds per second of audio for a single op-amp circuit), and nobody ships one inside a plugin. What commercial circuit-modelled plugins do is use SPICE's mathematics, specialised by hand for one circuit and one fixed time step.

So SPICE moved from the product to the workbench:

```mermaid
flowchart LR
    A[Service-manual schematic<br>and datasheets] --> B[Component values<br>with a trust label each]
    B --> C[ngspice netlist]
    B --> D[C++ model<br>same equations, real time]
    C --> E[Reference tables<br>spice/ref]
    D --> F[Automated comparison<br>build/Tests]
    E --> F
    F -->|disagreement| D
```

ngspice never runs in the plugin. It runs offline, on netlists transcribed from the schematic, and its output is committed as reference tables. The test program runs the plugin's own code on the same stimulus and fails if the two disagree. The C++ model and the netlist are written separately from the same values, so an error has to be made twice, the same way, to go unnoticed.

## Method

### 1. Research before design

Six research threads ran in parallel: what the public documents actually contain, what is known about the custom chips, simulation methods and their real-time cost, the modelling literature per circuit block, variation and drift, and prior art. The findings that shaped everything after:

- The service notes give the complete board-level schematic with values, the parts list and the calibration procedure.
- They stop at the potted filter module: its internal layout is drawn, its values are not.
- The chips inside it are documented only through clone datasheets and one published reverse-engineering effort.
- The instrument's oscillators are digitally clocked and cannot drift apart; what varies between voices sits behind the filter and amplifier trimmers.

### 2. A trust label on every number

Every component value in the model is declared once, in `Source/Circuit.h`, with one of five labels:

| Label | Meaning |
|---|---|
| PRINTED | Printed in the service notes; page given. Re-read against the scan before release. |
| DATASHEET | From a manufacturer's datasheet. |
| BORROWED | From a sibling instrument's schematic, or measured on one by someone else. |
| ASSUMED | No source. A stated guess. |
| DERIVED | Worked out from the others by simulation. |

The rule that goes with them: a value changes only because a source or a simulation says so, never because it sounds better. Without hardware there is nothing to tune against, and a model tuned by ear stops being evidence of anything.

### 3. One block at a time, netlist first

Each block went through the same loop: transcribe it into a netlist, run ngspice, write the real-time model, compare.

- **HPF switch.** A passive network with a four-way selector. The model is the network's exact transfer function. The formula agrees with ngspice to 0.0001 dB, and the running filter with the formula to 0.012 dB.
- **Low-pass filter.** Four transconductance stages with a resonance amplifier around them. The chips are bare differential pairs, so each stage's current follows a tanh curve. The model solves the four stage voltages together at every sample with the trapezoidal rule and Newton's method, exploiting the fact that each stage depends only on itself and its neighbour. Driven hard with two tones, it stays within 0.08 % of ngspice, sample by sample, in three iterations or fewer; the reviewer's stress runs never needed more than eight.
- **Chorus.** Two bucket-brigade delay chips swept in opposite directions by one LFO. The delay chips are modelled as what they are: a clocked line that samples its input once per clock period and holds its output for one. The filters around them are two-transistor stages, solved from the transistor's small-signal circuit. The LFO rate follows from its resistor and capacitor values. A third setting, I+II, was added later at the author's request. The Juno-106 does not have it (the Juno-6 and Juno-60 do), so it is the one part that did not go through this method. It began as those instruments' third mode, one fast shallow sweep taken from published measurements. The author then heard it beside a commercial emulation whose I+II runs both slow sweeps at once, found ours a tremolo by comparison, and asked for the other: it is now Chorus I and Chorus II together on a second pair of delay lines, which no instrument has. Either way there is no netlist and no simulation behind it; the second version is a choice made by ear, the only one in the plugin.

### 4. A virtual technician

The documents do not give the resonance amplifier's maximum current. They do give the factory adjustment: trim until the filter's self-oscillation measures 4.8 V peak to peak. So the model was trimmed the way a technician trims the instrument, by running it and adjusting the current until it produced 4.8 V.

The result (0.231 mA, a loop gain of 4.51, third harmonic 44.8 dB down) could then be compared with three figures published by other people working from real hardware: 0 to 0.26 mA, 4.19, and −48 dB. All three are close. That is the only point where the borrowed filter values meet outside evidence, and they hold up.

A second factory step tunes the filter by the pitch of its oscillation. Applying it revealed that the model oscillates 11.6 % below its nominal corner frequency, and the Cutoff dial was calibrated accordingly.

### 5. Simulating what could not be looked up

The chorus's delay range depends on a small discrete clock oscillator, and the published figures for it were all measurements of other people's instruments. The oscillator was transcribed from the schematic and simulated at transistor level. It showed that the delay is a straight line in the LFO voltage, and gave a range of 1.23 to 4.88 ms.

This is also where the method shows its limit. The sweep width agrees with measurements of the sibling instrument to about 1 %, but the centre comes out a few tenths of a millisecond short of every published measurement, and varying the assumed transistor speeds and stray capacitance moves it by about that much. A simulation is only as good as its inputs, and the inputs here include guesses.

### 6. Verification beyond SPICE

- The plugin itself is rendered offline in the tests: at four sample rates, with awkward block sizes, mono and stereo, with non-finite input, with every control jumping.
- Apple's validator (`auval`) passes.
- A second AI agent, given the code, the specification and the list of decisions taken, reviewed the whole branch. It found no fault in the circuit models and four problems around them: host bypass was not delay-compensated, slider movements stepped once per audio buffer, the installed binaries were older than the code, and the filter can sing at full level above the range of hearing. The first three were fixed with a failing test first; the last is the circuit's behaviour and is documented.

## A second circuit: does the method carry over?

After the first build the author asked for a second filter to switch to: the transistor ladder of the Minimoog Model D. That made a second trial of the method, on a circuit from another maker and another decade, again without hardware. It went through the same steps, and three things were different.

**The documents were better.** The filter board is discrete: every part is on the schematic and in the parts list, and nothing is potted. Two research threads (the board, read part by part from the service manual and cross-read against an earlier factory drawing; published analyses, measurements and the legal position) left no value to borrow from a sibling. What the documents do not give is the signal level at the filter's input and the taper of the resonance pot.

**The referee was a full transistor-level netlist.** The first filter's chips had to be idealised in ngspice too, so model and referee shared their simplifications. Here the netlist has all 14 transistors, the bias string, the coupling capacitors, the output amplifier and the feedback network, and the real-time model is a much smaller set of equations: the ladder's four rung voltages solved together, the output amplifier's curve solved once from its transistor equations and kept as a table, three slow capacitors stepped beside them. So the comparison tests more than arithmetic. It tests whether the right things were kept. Twice it said no: a first version was 3 dB off near the point where the filter starts to sing, because two loads were missing (the next stage's input on the output node, and the base current of the transistor the feedback returns to). And the pitch at the top of the dial was 16 cents off until a netlist run with the transistors' capacitances switched off showed that they were the whole difference. The first was fixed. The second was left and written down: the model describes the board without those capacitances, and the tests hold it to both versions of the netlist, 3 cents to the one and 20 to the other.

**The virtual technician had three trims, and did them on the netlist.** The service manual sets the resonance trimmer so that oscillation starts with the EMPHASIS knob between 7 and 8, tunes the oscillation to 440 Hz, and adjusts the scale until the octaves above are true. All three were run on the ngspice board, like a technician with a counter and a scope: 670 Ω of the 1 k trimmer, 20.13 µA of tail current at 440 Hz, and a current that rises as the dial to the power 1.022. The model takes these as constants and was then checked against the netlist at settings the trims never touched.

The trims also gave this circuit its consistency checks. The trimmer has to land inside its range, and it does with a 10 % taper for the pot and would not with 15 %. The manual's own acceptance test after tuning (oscillation up to at least 16 kHz with no more than 2 dB change in level, and still oscillating below 300 Hz) passes: +1.1 dB at 16 kHz, and oscillation down to 68 Hz. Another project's ngspice run of the same board, found during the research and not used as a source, reports the same gain through the board within about 1 dB, and an oscillation level in the same range if its table is in volts rms.

What the second trial adds to the verdict:

- The method is not tied to one circuit. The same loop (transcribe, simulate, model, compare, trim like the factory) produced a second filter at the same CPU cost, 0.18 seconds per second of audio.
- It confirms where the limits are. Everything that agrees, agrees with a simulation. The one measurement of a real unit that could be compared says a vintage instrument stopped oscillating at about 150 Hz, where this model goes on down to 68 Hz. The loop's gain at low frequencies hangs on three coupling capacitors, two of them electrolytics with wide tolerance, so the netlist's nominal values may simply be kinder than an old board. The simulation cannot settle that.
- It shows how much of a filter's character is outside its core. The textbook ladder is four equal stages and a feedback gain. On the simulated board the output amplifier is lopsided and adds a second harmonic 30 dB down at the level of one oscillator, the feedback never quite goes to zero, the coupling capacitors pull the oscillation sharp at the low end and stop it altogether below a point, and the pass band has dropped by 12 dB by the time resonance is high enough to sing. None of that is in the textbook formula, and all of it came from transcribing the whole board instead of the famous part of it.

## A third circuit: an echo with a clock in it

Next the author asked whether an iconic delay could be added the same way. A survey of delay units by how well their documents fit the method (not by fame) put Roland's DC-30 first: complete service notes with a schematic, eight adjustment steps and a printed specification. Its echo path became the third trial. Again there was no hardware, and this time three things were new.

**Parts of the circuit switch.** Six of the unit's ten filter sections have analog gates in series with their resistors, closed for 1.2 µs at a time and open the rest of each period; that is how the filters follow the delay chips' clock down as the delay gets longer. ngspice was given the gates as real switches and run at three clock settings. The first real-time model treated a gated section as the same section with larger resistors, and was 6 dB off at the slow end. The second, with larger capacitors instead, still did not agree. A run of the netlist with the transistors' current gain raised a hundredfold separated the causes: each follower also drives the next section's resistor, which at 3.9 k is a real load once all the charging is squeezed into a fifteenth of the time; and the base current flows all the time while everything else flows only through closed gates. With each row of five sections solved as one network and the base current counted for its true share, the model is within 0.3 to 0.7 dB of the switching simulation in the pass band at all three clock settings. Without a referee that shows the gates switching, the first model would have shipped: it looked right and ran.

**The documents carried their own cross-checks.** How often the gates close per clock period is not stated in words; the block diagram shows a divide-by-eight between oscillator and delay chips. With eight, the echo's simulated bandwidth at the longest delay is 1.44 kHz, against a printed 1.5 kHz; with one, the gated sections would cut off eight times lower. The level calibration closed the same way: taking the printed nominal level as digital full scale, the red PEAK lamp's threshold works out 1.7 dB above it and the limiter's knee 2.2 dB above it, from three unrelated groups of parts. And one resistor in the limiter is damaged on the scan and reads "3.9K" or "39K"; with 39 k its diode could never conduct inside the supply, so the circuit itself settles the reading. A search for a second scan found none.

**Two chips had to come from datasheets.** The compander and the delay chips have no published insides to simulate, so they are their datasheets' equations and graphs, as the chorus's delay chips were. The compander therefore has no referee at all; the scorecard says so.

The virtual technician ran three of the eight adjustments (the two level trims and the feedback trim); the others were taken at their targets. The acceptance test was the printed specification. Delay passes (41 and 607 ms against 40 and 600), and so does the response at the long end (1.44 kHz against 1.5). The short end does not: the sheet says 10 kHz, and the model's echo runs to 15.7 kHz with a 5 dB lift at 12.4 kHz on the way. The model agrees with the netlist there, so the disagreement is between the transcribed circuit and the sheet, and nothing in reach decides it. Noise is far below the printed limit only because amplifier noise is not modelled.

What the third trial adds to the verdict:

- The method also carries to a circuit that is not time-invariant, at a price: the referee run takes half a minute instead of an instant, and the real-time model needed a different idea (slowed capacitors, a joint solve), not just more care.
- A simulation makes predictions that the documents do not: here, a 5 dB treble lift in the echo at the shortest delay, and an echo that gets 2.7 dB quieter from the short end to the long. Both follow from printed parts. Neither can be checked without a unit, and either could be wrong if a part was misread. The first already has the printed specification against it, and it matters in use: it is where the echo starts to sing when Repeats is turned up at short delays.
- The chain can now be reordered (filter, chorus and delay in any of six orders). The panel shows them as a row of boxes that are dragged into order. That needed nothing from the method; it is plumbing, and a bit-for-bit test that the old order with the delay off still gives the old output.

## A fourth piece: an instrument patched into itself

A survey of distortion circuits by the same yardstick (documents first, fame second) put two things at the top, and the author asked for both. The first needs no new unit. Players of the Minimoog ran a cable from its low-level output into its external input and turned that input up: an overdrive made of the instrument's own stages. The stages are on the sheet the ladder came from, so the fourth trial is the second circuit grown by twelve transistors, and the first with a loop that leaves the board and comes back.

**The netlist was read twice.** One reading by the agent that built it, one by a second agent given only the scans; the two were compared part by part before anything was simulated. They agreed on every part in the loop. They disagreed on one resistor outside it, which the parts list settled.

**The factory's trims were not where a reader would put them.** The amplifier has two balance trimmers, and a model would naturally leave both in the middle. Run on the netlist the way the manual runs them (turn until a step of the loudness control stops showing at the output), they land at 56 % and 72 %. The reason is in the drawing once one looks: the output pair's current source hangs on the same resistor chain as the first two pairs' loads, so its current moves with theirs. With the trimmers in the middle the amplifier rests somewhere else and limits differently.

**The simulation corrected the manual's prose, and a guess.** The manual calls the preamplifier "a 200 gain amplifier", and its feedback resistors say 201. The netlist gives 158: there is one transistor's worth of gain ahead of the feedback, and no transistor in the datasheet's window gets it to 200. And the working guess before the simulation was that the preamplifier, with its big gain, would do the clipping. It does not. The output amplifier ahead of it runs out of current within ±25 mV at its input, and the preamplifier never sees more than about 80 mV; the loop's sound is the amplifier limiting, lopsidedly.

**The model is two tables and five capacitors.** The amplifier has no memory, so its three pairs are solved once at start-up into a curve. The preamplifier's open-loop curve is a second table, with the feedback closed by a one-dimensional solve per sample. The five coupling capacitors on the way round are slow and stepped as they are. Closed around the ladder model, it follows the netlist sample by sample within about 1 % of the swing at four settings, sings by itself where the netlist does (from 86 % of the knob) within 15 cents of its pitch, and costs nothing that shows: 0.28 seconds per second of audio with everything else on.

What the fourth trial adds to the verdict:

- A loop makes its own predictions. Nothing in the documents says that the patched instrument sings a low note from a certain point on the knob, that the note falls as the knob rises (147 Hz down to 59 Hz with the filter at 2 kHz), or that at the top it takes over from what is played. All of that fell out of the netlist. The maker's manual for its later reissue, which has such a loop built in, describes the last of these in words; that is the only outside evidence, and it is about a different circuit.
- The printed levels do not all meet. The netlist puts 1.5 V rms on the high-level output for one oscillator at full level, where the specification says "0.5 volts typical", and it cannot reproduce the printed output impedance. Neither decides anything in the loop, but they are a reminder that the level going in is an assumption.
- One decision was left open on purpose: the plugin still takes its output at the filter, not behind the amplifier, so that the knob at zero changes nothing in existing sessions. The amplifier's own distortion of the finished sound, which on the netlist is about as large as what the loop adds, is therefore not heard.

## A fifth piece: a pedal made to distort

The second thing at the top of the distortion survey was Boss's OD-2 pedal of 1985: complete service notes, discrete transistors throughout, one trimmer with a printed procedure, and a table of output levels to check afterwards. It is the first circuit here whose purpose is to distort, where the others distort at their edges. It has two ways through it: one amplifier stage with diodes in its feedback, or two stages in a row that limit against their supply.

**The printed table was the acceptance test, and nothing was fitted to it.** The netlist was read twice, the transistors were fitted from their makers' sheets (three of the fitted figures were checked against a second reading of the curves), and the bias trimmer was turned on the netlist the way the notes say. The notes then check six output levels, each with a tolerance of ±3 dB. All six came out inside, the worst 1.5 dB from the printed figure and the other five within 1 dB, and the tone control's printed range of 9 dB came out as 8.98. For once there was something printed to be right or wrong against.

**One printed figure did not come out, and it points at a part.** The diagram prints 2.6 V on the bias line the trimmer sets. Run on the netlist, the adjustment lands at 2.76 V. The difference is in how near its supply a saturated PNP gets: 2.6 V would be the centre if the stage stopped a third of a volt short, and with the transistor as its datasheet draws it, it stops 0.07 V short. Either real ones stop sooner than the sheet's curve, or the printed figure is nominal. The model follows the adjustment, not the label.

**The referee caught two things a simpler model does not have.** The first model stopped each stage flat, 50 mV under its supply. It was 19 % off in the hottest cases, and comparing node by node with ngspice showed why: a saturated transistor does not let go at once, and how late depends on how hard it was driven. That needed a figure no default supplies, and it was on the datasheet (a saturation curve, from which a reverse gain of 0.44). The second: the two-stage way drifts while it is played, because the first stage drives the second one's gate into conduction on every swing and that slowly takes charge off a capacitor. With both in, the model is within 0.1 to 1.1 % of the netlist's swing in ten driven runs.

**The simulation also says where the model is wrong.** Run with and without its transistors' capacitances, the netlist shows that they leak the dry signal past the open bypass switch, 39 dB down at 20 kHz, which changes the top by up to 2.4 dB at settings where the pedal's own output is low. And its two bias lines are not stiff below 30 Hz. Both were left out of the model, on purpose, and both are measured and listed. Before this piece the scorecard could only list what was not attempted; here it lists what is known to differ, and by how much.

**It was too slow, and the fix was in the solver.** Three amplifiers with feedback closed sample by sample, at 384 kHz, first cost a whole core for two channels. The largest part of that was a mistake in the solver's last step: once Newton's method had arrived, the safeguard round it took the answer for out of bounds and fell back to halving. With that put right, a better starting guess, and the networks between the stages stepped as one small matrix each, it costs under a fifth of a core, and the output moved by less than a tenth of a microvolt.

**A second pedal, later, had pictures to be held against.** Boss's HM-2 of 1983 became the overdrive's third mode. Its service notes print two gains, three frequencies and a boost with tolerances, and five photographs of an oscilloscope. The frequencies and the boost came out inside, with nothing set from them. The photographs were the better test: drawn beside them, the netlist's five curves have the same shapes, down to a small step in the middle of a flat top that nobody would have thought to look for. A misread part would hardly have left all five alone. What could not be found is a sheet for its germanium diodes, and there one of the two printed gains was spent on choosing between two diodes somebody had measured, as the other was on a resistance at the end of a pot.

**A second delay, later still, was half a computer.** Boss's DD-2 pedal became the delay's second model. Its two analog halves went through the method as before, and the voltages at the five check points in its service notes came out within 8.5 % with nothing set from them. The digital part in between is a gate array whose inside nobody has published. It did not need a simulation: what matters is how many bits, how many words and how fast, and those follow from the converter's resistors and the printed times. What it does on hold had to be taken from the maker's notes for two larger units with the same chip, and partly assumed. One thing was left out at first and had to come back: the small transistors behind the converter run on so little current that a loud echo cuts them off.

What the fifth trial adds to the verdict:

- Where a document prints something to check afterwards, the method can be tested and not only followed. Six of six level checks passed without tuning; one bias label did not, and the reason found is specific.
- A referee with every part in it is also a way to price a simplification: leave something out of the netlist, run it again, and the difference is the cost.
- A level still has to be chosen. How many volts a full-scale sample is at the pedal's input decides how much it distorts, and no document can say; it is assumed to be one.

## An effect without a circuit

The last block added, a saturation, is outside the study: there is no schematic, and the reference was an existing plugin's output. It is the opposite case and shows what the others lack. With the original at hand to be fed any signal, the rule could be found exactly and checked to the last bits of the format ([scorecard](scorecard.md#the-saturation-a-rule-measured-not-a-circuit)). None of the four circuits can be checked that way without a unit.

## Two channels that differ

The author also asked whether the two stereo channels could behave slightly differently. They can: the Channels switch sets the left and right copies of the circuit apart by fixed amounts (filter pitch 10 cents either way; 5 % either way on the capacitors of the high-pass switch and the chorus clocks). This is the one feature where the method had nothing to offer. A netlist says what a circuit does with given parts, not how far two builds of it differ, and the research found no published measurement of two units side by side. One figure is printed (the Juno-106 service notes accept 10 cents of filter pitch error after trimming); the rest is assumed, and the scorecard says so.

## What went wrong along the way

Corrections are part of the result, because each shows the referee doing its job:

- The first chorus filter model treated its transistor stages as ideal. ngspice disagreed by 0.5 to 0.7 dB. A partial fix still left 0.5 dB. Only the full small-signal transistor circuit brought it to 0.27 dB.
- The planned saturation constant for the delay chips gave 2.33 % distortion where the datasheet says 2.5 %. The constant was recomputed.
- The planned resonance current gave 5.56 V of oscillation instead of 4.8 V. This is what led to trimming the model like the hardware.
- A planned "make-up gain" after the Drive control would have put the filter's oscillation 24 dB over full scale at low Drive settings. It was dropped.
- The delay's gated filters were modelled wrongly twice before a third model matched the switching simulation (the section above).
- The overdrive's first model stopped its stages flat under the supply and was 19 % off when driven hard; its second lacked a gate that conducts. Its solver then wasted most of its time after it had already finished (the fifth piece, above).
- The ladder's solver had one derivative with the wrong sign from the day it was written. It still arrived at the right answer, in more steps, so no comparison with ngspice could show it. It came out only when the solver was made to stop sooner and quiet signals moved by a thousandth.
- With DRIVE at zero the overdrive could fall silent for good on a signal with steep edges, or play several decibels wrong. The pot is then its last milliohm, the solver's unknown was the voltage across it, and a stopping rule of a microvolt there allowed volts at the output. Ten reference signals had passed, all of them sines. It showed in a table of levels made for another purpose; a square wave at that setting is now among the comparisons (`spice/od2_driven.cir`).
- Several of the plan's expected figures assumed ideal parts. The circuit's own loading effects shifted them by a few percent, and the tests were written against the circuit instead.

## What a real unit would add

With one instrument on the bench, in order of value:

1. The filter module's actual response and resonance behaviour, to replace the borrowed values.
2. The chorus delay range and its noise level.
3. The signal levels between blocks, which set how much distortion and hiss there is relative to the signal.
4. The distortion curves of the original chips.

With several instruments: how much units differ, and how they move as they warm up.

For the ladder, one instrument would settle: the level at the filter's input, the taper of the resonance pot, where oscillation stops at the low end, and how the output amplifier really clips. For its overload loop: the taper of the input's volume pot, where on it the loop starts to sing, and what the result sounds like at all, since no measurement of the trick was found.

For the overdrive, one pedal: where its trimmer sits and what the bias line reads, how its stages come out of their limit, the taper of its gain pot, and whether the dry signal can be heard leaking at the top.

## The synth, and the first real instrument

The whole instrument was built later on the same circuits, in three versions at first. For one of them, the Juno-60, somebody has published recordings of a real one with each part on its own. That made the study's first comparison with hardware: the low-pass, solved from the schematic, filters a sawtooth like the real one within 0.1 dB rms over 52 harmonics once it is set to the same cutoff, and key follow agrees. (That an unfiltered sawtooth agrees too, says little: any would.) Where a slider puts things agrees less well, by 40 % in one decay time and by more than an octave at one mark of the cutoff slider; one old instrument with its sliders set by hand cannot say which side is off.

One finding reaches back to the effect. Both older manuals print 47 kilohms where the effect's OTA filter borrows 100 for the resonance amplifier's direct input; with 47, resonance would take less bass away. The 106's own value is inside a sealed module and still unknown, so the effect was left as it is.

A fourth version, the Minimoog, came next. Its filter, its amplifier and its external input were already there from the effect. The new parts took their values from the same service manual, and the manual's own factory checks served as tests, written before the code. All but one passed as soon as the code did what the drawings say (noise came out a quarter of a decibel too loud until the meter was given an upper limit). The best evidence came from outside: a sawtooth at the model's output has the harmonics that somebody else measured on a hardware unit, within a quarter of a decibel up to the tenth, and nothing had been set from that measurement. The same comparison shows the model's even harmonics to be too strong, and most of the difference goes when the amplifier's two trims are put in the middle instead of where the factory's procedure leaves them on perfectly matched transistors.

A fifth, the Prophet-5, brought the effect its third filter, and with it the same trouble as the first filter, the other way round. There the chips are known and the parts around them are potted; here the board is drawn part by part, but the filter, the oscillators and the envelopes are integrated circuits whose insides we did not find published. What went into ngspice for them is their data sheets' equations. Model and simulation therefore share their idea of the chip, and only the factory's printed checks can contradict it. One did: the filter should start to sing at 6.0 on its knob by the printed parts, and the factory's test page says between 7 and 9½. Mismatched stages, the control pin's own voltage and the spread the data sheet allows were each tried, and none closes the gap alone. The loop gain was therefore fitted to the middle of the printed window, and says so where it stands. The level at which it then sings, 3.0 V, is what a photograph in the manual shows (3.1), and that had not been asked for.

Two more units followed, each with a gap of its own in the documents. The Korg MS-20 exists with two filters. The famous earlier one is a sealed part whose maker never printed what is in it, so the later board was built, which is drawn part by part. It is the first of the four filters whose resonance is held by diodes and not by the stages themselves, and the first to go into the synth twice in one voice. The Alesis 3630 has its parts lists published, but not its drawing. The wiring came from somebody's transcription, and that makes it the weakest case here: the simulation agrees with the model to 0.06 dB and says nothing about whether the transcription is right. One figure from outside speaks for it: the factory's own test of the soft knee comes out in the middle of its printed range, with nothing set from it.

The last so far, the reverb of the Ursa Major Space Station, is a digital machine, and most of the method had nothing to do there: a memory needs no circuit simulator. What it needed was a document for the numbers, and its designer's patent prints them. Round the memory there is a good deal of circuit all the same, and it decides how the thing sounds: what a tap loses on every way round is a matter of six resistors. Those alone gave a loop that dies away in about 5 seconds at the end of its control and never runs away; the manual says 3.5. The converter's four ranges, worked out from its reference resistors, end within half a decibel of where the manual's level lamps light. Neither had been put in.

The compressor then got a second model, the UREI 1176LN, and it is the opposite of the first: the factory's drawing is there, legible to the last resistor, and so are its adjustment procedure and its test limits. The one part that matters and is not on paper is the field-effect transistor that does the work, because the factory selected each by hand. Its limits for the four ratios narrow it down: pinch-off voltages from 1.1 to 1.35 V pass all four. That uses the ratios up as evidence. Two things were not used. One is the release: the simulation let go quickly after a short peak and slowly after a long passage, which contradicts the one figure the maker prints and looked like a mistake until a thesis turned up with the same course measured on two real units. The other is distortion: the simulated loop puts 0.14 % on 1 kHz and 2.0 % on 50 Hz, where somebody measured 0.16 and 2.49 % on an old unit. The loop is also the fastest thing in the project. It closes within a few samples even at 384 kHz, so it is solved without a delay; the transistor's square law with half the feedback on its gate turns into a quadratic, which leaves one unknown and makes that cheap.

The phaser that followed, the Maestro MP-1, is where the method had the least to assume. The law of the part that sweeps is in a data sheet, transistor by transistor, and the maker prints where the holes and the peaks have to be. One trimmer was turned on the simulation, as the factory turns it, for the middle hole; the outer two, the frequency of the main peak and its height then came out inside the printed tolerances by themselves. The same manual also shows what a printed figure is worth. Its text promises six octaves of sweep, and the parts on its own drawing give four; its text says 6.5 sweeps a second, and its drawing ten. A simulation cannot say which was on sale, only that the two do not go together.

The ninth block, the sixteen bands of the Buchla 296, is the first whose drawings say nothing about what should come out. There is no service manual, no test limit and no printed level, only a frequency beside each of its 45 filter stages. Those frequencies are a check all the same: each stage has a trimmer, and every one reaches its frequency inside the trimmer's travel, which a misread resistor or capacitor in the feedback would mostly prevent. It says nothing about the input resistors, which set the gain. For these there was somebody else's work, a module built after the same drawings and measured band by band. It agrees within about a decibel, once the simulation is given the faster op-amps of that module; with those on the drawing the top bands are up to 4 dB quieter. What no check covers is how much the sum of all bands ripples. Between 50 Hz and 14 kHz the calculation says eleven decibels from the lowest point to the highest, and the published photograph shows less.

The fifth kind of filter, the gate of the Buchla 292C, and the synth's seventh model, built on the 259 oscillator of the same maker, have the same gap and one more: the part that gives them their character is not a circuit. A vactrol is a lamp beside a light-sensitive resistor. Its data sheet shows typical curves, and the four halves that somebody measured on two of them lie up to three quarters of an octave apart at the same current. So the circuit round it is within hundredths of a decibel of its own formula, and how long a pluck rings is known no better than that. The oscillator is better off. Its five folding stages, worked out from the drawn resistors, come out evenly spaced, and a knob which the manual says goes from even harmonics to odd ones does just that, with nothing set for it. Simulating how the second oscillator turns the first one's level turned up something the drawing does not say in words: a trimmer, somewhere in its travel, makes the modulation swing evenly through nought, and that is a ring modulator.

## How the work was done

The project was directed by one person and carried out by an AI coding agent (Claude Code) in one continuous working session. The person asked the question, approved the design, and listened to the result. The agent did the research (with parallel sub-agents), wrote the design and plan, transcribed the schematic, wrote the netlists, the model and the tests, and commissioned the independent review. The commits from first scaffold to validated plugin span about an hour and a half. The panel, the licence check, this document, the fourth chorus mode, the second filter and the Channels switch were added later the same day, in the same way.

Two working rules mattered more than any tool:

- Tests were written before the code they test, and watched to fail first.
- Every decision that departed from the plan was written down with what it would cost if wrong, and handed to the person at the end.

## Reproducing the results

```sh
cmake -B build && cmake --build build -j     # builds the plugins and the test program
./build/Tests                                 # every comparison, in a few seconds
./build/Tests --trim                          # the factory resonance trim, run on the model
./build/Tests --trim-delay                    # the delay's level and feedback adjustments, run on the model
spice/run.sh                                  # regenerates the reference tables (needs ngspice)
```

Further reading in this repository: the [scorecard](scorecard.md) with every figure and its source, and `Source/Circuit.h` for the values themselves.
