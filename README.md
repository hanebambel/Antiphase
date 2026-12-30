# Antiphase

An audio effect for macOS (Audio Unit and VST®3) that models the low-pass filter, the high-pass switch and the chorus of the Roland Juno-106 synthesiser, as a second filter to switch to the transistor-ladder low-pass of the Minimoog Model D (with, on a knob, that instrument's output patched back into its own input), a third to that of the Sequential Prophet-5 and a fourth to that of the Korg MS-20, the bucket-brigade echo of the Roland DC-30, the Boss OD-2 overdrive pedal, and the Alesis 3630 compressor. All but the last were built from service-manual schematics, the last from a transcription of one, and none with access to a unit. A further effect, a saturation, has no circuit behind it: its rule was measured at the output of an existing plugin.

It is the result of a feasibility study. The question was whether an analog circuit can be turned into a real-time plugin with a circuit simulator (SPICE) as the reference, when there is no hardware to measure.

![The plugin's panel](docs/panel.png)

## Status

- The parts that are circuits on the schematic (the filter, the high-pass switch, and the chorus's sweep oscillator, clock and filters) agree with ngspice simulations of those circuits. The delay chips and their hiss follow the datasheet. The figures, block by block, are in the [scorecard](docs/scorecard.md).
- The second filter (LADDER) went through the same method on a different circuit: the Minimoog's filter board, transistor by transistor in ngspice, trimmed there the way its service manual trims it, and a real-time model held to that simulation.
- The ladder's **Overload** knob is an old trick on that instrument: a cable from its low-level output into its external input. The path the cable closes (the instrument's output amplifier, its jacks and the input's preamplifier, twelve more transistors on the filter's own sheet) went into ngspice with the ladder, was balanced there the way the service manual balances it, and became a real-time model held to that. What comes out is still taken at the filter, not behind the output amplifier, so the amplifier's own distortion of the finished sound is left out.
- The third filter (CURRENT) is the Prophet-5's (third revision), whose stages take currents instead of voltages. The board is in ngspice with every printed part; the chip on it is its data sheet's equations, because we found no drawing of its inside. So the agreement (0.02 %) says that the board was reduced correctly, not that the chip is right. One number was fitted: with the parts as printed it would start to sing at 6.0 on the knob, and the factory's test page says between 7 and 9½. It was set to the middle, 8.25. The [scorecard](docs/scorecard.md#the-third-filter-stages-that-take-currents) has the rest.
- The fourth filter (2-POLE) is the MS-20's low-pass, from the service manual's drawing of the later board (the one with an LM13600; the earlier one has a sealed part whose inside was never printed). Driven, sample by sample, it is within 0.4 % of ngspice; its singing is within 2 % in level and under 1 cent in pitch. The setting of its one trimmer and the type of its diodes are assumed.
- The compressor is the 3630's. The factory's drawing itself was not to be had: the values come from its printed parts lists, but **how the parts are wired was taken from somebody else's written transcription of it**. The model follows ngspice's run of that circuit within 0.06 dB through bursts 24 dB high. If the transcription is wrong somewhere, so are both.
- The delay went through the method a third time: the DC-30's echo path from its service notes, with ngspice running its clock-tracking filters gate by gate, the factory's level and feedback adjustments run on the model, and the unit's printed specification as the acceptance test. It passes on delay (41 to 607 ms against a printed 40 to 600) and on the response at the long end (to 1.4 kHz against a printed 1.5 kHz). At the short end it disagrees: the printed response is to 10 kHz, and the model's echo runs to 15.7 kHz with a 5 dB lift at 12.4 kHz. Which of the two is right, only a unit can say. Its compander and delay chips follow their datasheets.
- The overdrive is the fifth run of the method, and the first on a circuit whose whole purpose is to distort: the OD-2 pedal from its service notes of 1985, read twice independently, with its transistors fitted from their makers' datasheets. Its one trimmer was turned on the ngspice netlist the way the factory turns it, and the six output levels the notes then check all come out inside their printed ±3 dB, with nothing set from them. The real-time model follows the netlist sample by sample within 0.1 to 1.1 % of the swing in eight driven runs. One printed figure is not reproduced (a bias voltage of 2.6 V, where the adjustment lands at 2.76 V), and two things the netlist does are left out of the model: a trace of the dry signal that leaks past the bypass switch above 6 kHz, and a coupling between the stages below 30 Hz. The scorecard has both.
- Chorus I+II is not a Juno-106 mode and has no circuit behind it. It plays Chorus I and Chorus II at once, on a second pair of delay lines that no instrument has: the author asked for that after hearing a commercial emulation do it. (On the Juno-6 and Juno-60, which have the mode, it is one fast shallow sweep. This model played that until then, and beside the other plugin it sounded like a tremolo.)
- It has **not** been compared with a real instrument. Some component values are not published: the first filter's are borrowed from the Juno-6/60, and the ladder's signal level, the taper of its resonance pot and the taper of the pot behind the Overload knob are assumed, as are the level at the overdrive's input and the taper of its gain pot. One resistor in the delay's limiter is read from a damaged spot on the scan. Every number in `Source/Circuit.h` carries a label saying where it comes from.
- Version 0.3.0. It passes its own test suite and Apple's `auval`. The VST3 has not been through a validator.

## What it does

Six blocks, in an order you choose by dragging their boxes in the strip at the top of the panel (overdrive, filter, chorus, delay, saturation, compressor unless you change it). A click on a box switches its block off or on, and the box of a block that is off is dimmed. The filter block off is a wire: Drive, the low-pass and the high-pass switch are all out of the path. The chorus comes back in the mode it was in.

1. **Overdrive**, off until you switch it on: a guitar pedal with two circuits behind one set of knobs. **Soft** is one amplifier stage with diodes round it, which round the peaks off. **Hard** is two stages in a row without diodes, which stop flat against their supply, and it cuts bass. **Gain** is the pedal's drive knob, **Tone** turns the top up or down (16 dB from end to end at 5 kHz), **Volume** is its output level.
   A full-scale signal is taken as one volt at the pedal's input, and a pedal gives back less than that: a full-scale tone comes out at about a quarter of a volt in Hard and half a volt in Soft, 12 and 7 dB below full scale. The plugin therefore adds 6 dB behind the pedal, which the pedal does not have, and Volume starts at its top: a sound that peaks at -6 dB then comes out about as loud as it went in. Quieter sounds come out louder, as they do from a pedal, and a full-scale saw in Soft now peaks 2 dB over full scale: turn Volume or Output down there. The SHAPE display shows what the present settings make of one cycle of a test tone, not what is playing.
2. **Filter block.** **Drive** into the filter, then the **low-pass filter**, one of four behind the same Cutoff and Resonance controls. **OTA**: the Juno-106's four transconductance stages. **Ladder**: the Minimoog's transistor ladder with its output amplifier and feedback network. **Current**: the Prophet-5's four stages on one chip, with that instrument's mixer amplifier in front, which is what Drive runs into. **2-Pole**: the MS-20's, half as steep as the others (12 dB an octave), with a chain of diodes in its feedback that lets it growl and scream when it is driven, instead of getting cleaner. All four oscillate on their own at high resonance, as the circuits do. The pass band drops as resonance rises, most of all with Current (11 dB at half way), as the circuits' do.
   **Overload** belongs to the ladder and is dimmed with the other three: it turns up how much of the ladder instrument's output comes back into its input. The return is in phase, so low notes grow (a full-level note by 3.7 dB at 70 %) and flatten against the output amplifier's limits. From about 86 % the loop sings a low note of its own with nothing played, and all the way up that note takes over from whatever is played. At zero the cable is unplugged.
   Then the **high-pass switch**: bass boost, flat, 225 Hz or 720 Hz.
3. **Chorus**: Off, I, II or I+II, on two bucket-brigade delay lines. I and II are a slow and a faster sweep; I+II runs both at once, on four lines.
4. **Delay**: an echo of 41 to 606 ms through 8192 bucket-brigade stages, with a limiter ahead of them and a compressor and expander around them. **Time** moves the delay chips' clock, so the echoes bend in pitch while it turns and get duller as they get longer. **Repeats** feeds the echo back; turned far enough it sings on its own, the sooner the shorter the delay (from 41 % at 41 ms, from 80 % at 300 ms). **Echo Level** sets the first echo against the dry sound. Off is a wire.
   **Sync** takes the time from the host's tempo instead of the Time knob, which then chooses a note: 1/32 to 1/2, with triplets and dotted notes. The unit only reaches 41 to 606 ms, so a note that is too long for it at the tempo is halved until it fits (a quarter note at 90 beats a minute is 667 ms and plays as 333), and one that is too short is doubled; the display says so when it happens. A host that gives no tempo counts as 120.
5. **Saturation**, off until you switch it on: one curve applied to every sample, no circuit. It brings quiet and middling levels up and leaves the peaks about where they are, so things get louder and denser; that is what it is for, and a tone at half of full scale comes out 3 dB louder. **Amount** mixes the curved sound with the plain one. **Curve** goes from gentle (-50) to full (+50). **Input** drives it, **Output** takes level off behind it. **Clip** on cuts what is over full scale before the curve; off, the curve folds it back down instead, all the way to silence at 6 dB over, which is an effect of its own. **Bands** at 3 sends lows, middle and highs (split at 240 Hz and 2.4 kHz) through the curve apart from each other, so that a bass note does not squash what is above it; the three together can then peak over full scale (2.5 dB in one test).
   Clip is not a limiter for what leaves the plugin: a high tone driven 12 dB into it peaks 2 dB over full scale at the output, a low square wave 0.9 dB, because cutting a signal to the host's sample rate rounds its corners upward. The Limiter in the last row is there for that.
6. **Compressor**, off until you switch it on: the cheap one behind a good deal of French house, where a whole mix with a loud kick in it went through it until everything ducked and came back up with the beat. **Threshold** says from what level it works, **Ratio** how hard, up to flat, **Attack** and **Release** how fast; put the release a little under the time between two kicks for the pumping. **Output** makes up for what is lost. **Knee** SOFT begins earlier and more gently. **Detect** at RMS goes by the average level instead of the peaks and has times of its own, so Attack and Release are dimmed. The display shows the gain it takes away over the last seconds. Both sides are always turned down together. A full-scale tone is taken as +18 dBu, the most the unit is said to handle. Its gate and its side-chain input are not built.

The last row of the panel is what comes out of it all: output level, Auto Gain, the limiter, a level meter and an oscilloscope. The oscilloscope shows the last 30 ms, left over right, holds a steady tone still, and fits its height to the sound in steps of 6 dB (it says how loud its edge is).

**Hiss** sets the noise of the delay chips in both the chorus and the delay, and can switch it off. **Auto Gain**, off until you switch it on, keeps the whole plugin's output as loud as its input, whatever Drive, the filter, the overdrive or the saturation do to the level: up to 12 dB louder or 24 dB quieter, found within about a second, and held still while nothing is played, so that an echo dies away as it should. It compares plain power, not loudness as the ear weighs it. It also evens out level changes that you make on purpose, a slow filter sweep for one. **Output** level comes behind it and is not touched by it.

**Limiter**, off until you switch it on, is the last thing in the plugin, always behind the six blocks: no sample leaves over **Ceiling** (0 to -24 dB, -1 unless you change it). It is no circuit either. Turn **Output** up to push into it; the figure under the switch says how much it is taking.

- **LIMIT** turns both sides down together, holds that for 40 ms and lets go over about a tenth of a second. A steady sound only gets quieter, without distortion. It does not look ahead, which would delay the whole plugin: the first peak of something loud is cut flat.
- **CLIP** cuts every peak off flat, for more loudness and more bite. The cut is made at the circuits' high rate, so little of it folds back into the sound. What the way down to the host's rate adds on top is turned down, not cut again: nothing to speak of for low sounds, 1 dB for a 4 kHz tone cut hard, 2 dB for a tone above 8 kHz, of which only a clean sine is left.

The ceiling holds for the samples. Between two of them a converter can still draw a slightly higher peak, which is what the 1 dB is for.

**Channels** (Matched or Apart) makes left and right two units instead of one twice: filter pitch 10 cents either way, 5 % either way on the capacitors of the high-pass switch, of the two chorus clocks and of the overdrive, and 2 % either way on the delay's clock, so that its echoes drift apart from side to side. One of those figures is a printed tolerance; the rest is assumed.

## The synth

**Antiphase Synth** is a second plugin in this repository, an instrument, or six of them on one switch. Three are related: six voices built on the same filter, high-pass switch and chorus as the effect, with the oscillators, mixers, envelopes and control circuits of each in front. The fourth plays one key at a time and is built on the effect's second filter, the transistor ladder. The fifth has five voices and the effect's third filter. The sixth plays one key at a time through the fourth filter twice over, as a high-pass and then as a low-pass.

![The synth's panel](docs/panel-synth.png)

| Switch | Modelled on | What is different about it |
|---|---|---|
| **MK 1** | Roland Juno-6 (1982) | sliding high-pass, no VCA level; pulse width can follow the envelope |
| **MK 2** | Roland Juno-60 (1982) | high-pass in four steps; pulse width can follow the envelope |
| **MK 3** | Roland Juno-106 (1984) | high-pass in four steps, one of them a bass boost; a processor moves envelopes, LFO and cutoff in steps of 4.2 ms; wider bend and vibrato |
| **MK 4** | Minimoog Model D (1970; the later boards, from serial number 10175) | one voice of three oscillators, a ladder filter, two contours, glide; a panel of its own |
| **MK 5** | Sequential Prophet-5 (1978; the third revision, from 1980) | five voices of two oscillators, sync, two envelopes, and modulation inside each voice; a panel of its own |
| **MK 6** | Korg MS-20 (1978; the later board, with the LM13600) | one voice of two oscillators, a ring modulator, a high-pass and a low-pass that both sing, an envelope for the pitch; a panel of its own |

The mixers' waves run the other way up on MK 1 and MK 2, and their resonance takes less of the low end away. Their chorus has a third position, I+II, which is a fast shallow vibrato, nearly the same on both sides; MK 3 has no such position and plays II. Their seventh key takes the voice of the key held longest, where MK 3 ignores it. What an instrument does not have is dimmed on the panel.

![MK 4's panel](docs/panel-synth-mono.png)

MK 4 behaves as the instrument does, which is not always what a player of newer synths expects:

- The **lowest** key wins, and the contours start again only when no key was down before.
- **RELEASE** off, a note ends within 40 ms; on, both contours fall as slowly as their DECAY knobs say.
- **GLIDE** runs at a constant rate, about twice as fast up as down, and stops where it is when the keys are let go.
- Oscillator 3 is also the only slow oscillator. **KEYS** off takes it off the keyboard and gives its TUNE knob over five octaves; at LO it goes down to one cycle in 2.6 seconds. MODULATION sends it, or noise, or some of both, to the pitch and the filter. How much is the modulation wheel or DEPTH, whichever is further up.
- The oscillators run free and wander by about a cent, so two of them never quite stand still against each other.
- **FEEDBACK** is the cable players put from the output into the external input. A mixer knob right down is that channel's switch off.

![MK 5's panel](docs/panel-synth-five.png)

What to know about MK 5:

- **FREQUENCY** goes in semitones. **FINE** only goes up, by a semitone at most.
- **SYNC TO 2** starts oscillator 1 again whenever oscillator 2 does. Its FREQUENCY then changes the timbre and not the pitch.
- **MODULATION IN EACH VOICE** sends the filter's envelope and oscillator 2, at audio rate if need be, to oscillator 1's pitch, its pulse width and the filter. With sync and the envelope it makes the tearing lead sounds, with oscillator 2 the chimes. It *narrows* the pulse where the wheel widens it: that is how the circuit is wired.
- **LFO AND WHEEL** is one LFO and one noise source for all voices. The triangle moves things both ways, the saw and the square only up. How much is the modulation wheel or DEPTH, whichever is further up (the instrument has only the wheel).
- **KEYS** in the filter is a knob, where the instrument has a switch: 10 is its on.
- **LOW** makes oscillator 2 a slow one, down to one cycle in 1.8 seconds. **KEYS** off takes it off the keyboard.
- **UNISON** puts all five voices on the **lowest** key, and the envelopes start again only when no key was down. **GLIDE** works only there.
- The five voices differ a little, always in the same way: tuning by up to 0.7 cents, the filter by up to 13, the envelopes' times by up to 13 %. How far they may differ is printed; these particular numbers are made up.
- Every level knob does nothing below 0.6, as on the instrument, and a sustain below about 1.2 is silent.

![MK 6's panel](docs/panel-synth-six.png)

- **The two filters** stand in a row. With both RESONANCE knobs up each sings its own note, whatever key is down, and what is between them comes out like a voice. OSC 1 and OSC 2 at 0 leave the filters alone, which is how it makes drums.
- **ENV** on either filter works round the sustain level: a key held down ends at the FREQUENCY knob, and before and after a note the filter is *below* it by as much as SUSTAIN is up.
- **RING** makes oscillator 2 a gate between its own square and oscillator 1's pulse. That pulse is there whatever WAVE oscillator 1 is set to, so WIDTH still counts.
- **WIDTH** is a square at 0. Near 10 the pulse vanishes and the sound stops, as on the instrument.
- **PITCH ENVELOPE** starts a note below its key and lets it up, after DELAY; it goes down again when the key is let go.
- **HOLD** keeps the sound going after the key: 2.4 seconds at 5, 17 at 10.
- A SUSTAIN below about 1 is as good as silent, as the amplifier needs that much to open.
- The **highest** key sounds, and the envelopes start again only when no key was down.
- **What takes a patch cord on the instrument is not here**: the patch panel, the second noise, sample and hold, and the processor for sounds from outside. The modulation wheel, which does nothing there without a cord, gives vibrato here.

The menu at the top holds almost 70 presets, many of them after sounds from well-known records; [docs/presets.md](docs/presets.md) says which, and how well sourced each is. They are also offered to the host as its presets for this plugin. A star behind the name means the panel was changed since. SAVE keeps the panel as a preset of your own: a file in `~/Library/Audio/Presets/Antiphase/Antiphase Synth`, listed at the end of the menu under YOURS (only there; the host's list has the built-in ones). Rename, sort into folders or throw away the files in the Finder.

Pitch bend, the modulation wheel and the hold pedal work. Velocity does nothing: the instruments' keys are switches. Not built: on MK 1 to 3 the arpeggiator, portamento, unison, and any drift or difference between the six voices; on MK 4 the tuning tone and an input for other sounds; on MK 5 the sequencer, the tuning tone, the release switch and the steps in which its computer reads the knobs; on MK 6 everything that needs a cord.

No instrument was measured for it. Recordings of a real Juno-60 exist, and MK 2 was held against them: [what they set and what they check](docs/juno-60-recordings.md). They also set the envelopes and the chorus's delay lines of MK 1 and MK 2. A commercial emulation was measured beside both: [the comparison](docs/scorecard.md#against-a-commercial-emulation). MK 4 is held to its service manual's own checks, and [compared](docs/scorecard.md#mk-4-one-key-at-a-time) with published measurements and with another emulation. MK 5 is held to its service manual's checks and to the figures worked out from its schematics; no recording of a real one with known settings was found, so [nothing outside the documents](docs/scorecard.md#mk-5-five-voices) speaks for it. MK 6 is held to its service manual in the same way, and [nothing outside it](docs/scorecard.md#mk-6-two-filters-in-a-row) speaks for that one either.

## Installing

The [releases page](https://github.com/hanebambel/Antiphase/releases) has both plugins ready built, for macOS 12 or later on Apple silicon and Intel. `INSTALL.txt` in the download says where they go.

## Building

You need macOS 12 or later, CMake 3.22 or later, a C++20 compiler (Xcode's command-line tools) and git. CMake downloads JUCE 9.0.7 on the first run.

```sh
cmake -B build && cmake --build build -j     # builds, and installs the plugins into ~/Library/Audio/Plug-Ins
./build/Tests                                 # the effect's self-check: every block against its reference figures (about 40 seconds)
./build/SynthTests && ./build/SynthPluginTests   # the synth's: its engine, then the plugin as a host sees it
```

Add `-DCOPY_PLUGINS=OFF` to the first command to build without installing. `spice/run.sh` regenerates the reference tables in `spice/ref/` and needs ngspice; a normal build does not.

## Documents

- [Feasibility study](docs/feasibility-study.md): the method, what it showed and what it did not.
- [Scorecard](docs/scorecard.md): what backs each block and how well it agrees.
- [A real Juno-60, from published recordings](docs/juno-60-recordings.md): what they set in the synth and what they check.

## Licence

Copyright (C) 2026 hanebambel. Everything in this repository, the source code, the netlists and the documents, is under the [GNU Affero General Public License, version 3](LICENSE) and comes without any warranty. You may use, change, share and sell it; whoever distributes a program made with this code, or lets others use a changed version over a network, has to give its users the complete source under the same licence.

A built plugin contains the JUCE framework, used under the same licence, and code from other projects: see the [third-party notices](THIRD-PARTY-NOTICES.md).

## Names

Antiphase is an independent project, not affiliated with, sponsored or endorsed by Roland Corporation, by Moog Music, by inMusic, by Sequential, by Korg or by Alesis. Roland, BOSS, JUNO-6, JUNO-60 and JUNO-106 are trademarks of Roland Corporation; Moog, Minimoog and Minimoog Model D are trademarks of their owner (on the registers: inMusic MMI Acquisition LLC); Sequential and Prophet are trademarks of their owner; KORG is a trademark of KORG Inc.; Alesis is a trademark of its owner (inMusic). The DC-30 was a Roland product and the OD-2 a Boss one. The names are used only to identify the hardware whose circuits were studied; none appears in the plugin. VST is a registered trademark of Steinberg Media Technologies GmbH. Mac and macOS are trademarks of Apple Inc., registered in the U.S. and other countries and regions. All other product and company names are trademarks of their respective owners.
