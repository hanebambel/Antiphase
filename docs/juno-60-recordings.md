# A real Juno-60, from published recordings

Source: https://github.com/pendragon-andyh/Juno60 (MIT). Slider positions are in the file names and were set by hand.
The recordings are not in this repository. One instrument, forty years old: it is a check on the schematic, not a
definition of the model.

## What the model takes from them

| What | Value | Why not from the parts |
|---|---|---|
| Attack's shape (measured here) | heads for 2.6 times the peak: nearly a straight line | the envelope chip's inside is not printed |
| Envelope times (measured here at four marks) | exponential in the slider's voltage, 10.2 powers of e over 5 V for attack, decay and release alike; longest attack 1.98 s, longest time constant 5.27 s | the notes print only ranges (1 ms to 3 s, 2 ms to 12 s) |
| Where the voice's amplifier shuts (measured here) | 0.15 V of 7.5 | the parts with a 0.6 V junction give 0.36; at the microampere that flows there a junction has less |
| Chorus delay lines (measured here) | 1.47 to 5.09 and 1.46 to 5.31 ms | not printed; the newest model's come from a simulation good to 0.3 ms |
| Depth of the third chorus position (measured here) | 10.2 % of the full sweep | printed 8 %, the parts give 8.5 |
| LFO rate at 0 / 2.5 / 5 / 7.5 / 10 (measured here) | 0.3 / 0.86 / 3.41 / 11.93 / 22.3 Hz | the notes print only the ends (0.3 is theirs) |
| LFO delay: wait and fade (the author's published table) | tables in `Source/Synth.h` | not printed |
| Third chorus position's rate | 9.75 Hz | the parts give 9 to 10 |
| Noise level (measured here) | 4.15 between a scope's peak-to-peak and rms | the notes print only peak-to-peak; used for all three models |

The Juno-6 uses the same LFO rates, envelope law, amplifier threshold and delay lines (its slider pots and its chorus
rates are its own), which is an assumption: no recordings of one were found. The parts are the same types.

How the envelope was read: the level of the tone's fundamental over two of its periods, which is deaf to the thump that
a note begins with. One law and one threshold fit all eight recorded decays and releases (sliders at 2.5, 5, 7.5 and 10)
within 0.4 dB rms down to -45 dB. An earlier version took the attack from the repository author's table (0.24, 0.65 and
3.25 s at 5, 7.5 and 10) and the falls from the printed ranges; the recorded waveforms say half of that and less at 2.5,
and the table's times are not the time to the peak.

How the delay lines were read: a saw's harmonics on each side against the same note without chorus, fitted by a direct
copy plus one delayed by a triangle. The same fit on this model reads its known delays 0.13 ms too long (the filters
around the lines) and is corrected by that. Chorus I and II give the same lines within 0.02 ms.

## What they only check

| What | Model | Recorded |
|---|---|---|
| Saw's harmonics up to 5 kHz, at 110, 440 and 1760 Hz | - | within 0.1 dB |
| ... 5 to 10 kHz / 10 to 15 kHz | - | 0.2 to 0.3 / 0.7 to 0.8 dB weaker on average, 1.1 at worst |
| Pulse against saw | +4.7 dB | +4.3 dB |
| Sub against saw | +4.5 dB | +3.9 dB |
| Noise's spectrum from 250 Hz up | - | within 0.6 dB; 1 to 2 dB more below 125 Hz |
| Pulse width at 0 / 2.5 / 5 / 7.5 / 10 | 50.0 / 61.3 / 72.5 / 83.7 / 94.9 % | 50.3 / 55.0 / 69.3 / 82.5 / 94.6 % |
| High-pass 1 / 2 / 3 | 235 / 516 / 1098 Hz | 255 / 557 / 1337 Hz |
| Low-pass, shape: a saw's harmonics at sliders 5 and 7.5 against the running filter at its best-fitting cutoff | - | 0.1 dB rms over 52 and 60 harmonics |
| ... at slider 2.5 with resonance 2.5 / 5 / 7.5 / 10 | the same resonance fits best | 0.5 / 1.1 / 1.4 / 2.1 dB rms over 4 to 5 harmonics |
| Cutoff at slider 0 / 2.5 / 5 / 7.5 | 15 / 155 / 1620 / 16900 Hz | 12 / 58 / 1247 / 15700 Hz |
| Key follow at 10, A2 / none / A4 | one octave an octave, about C4 | 423 / 1025 / 1705 Hz, the same |
| Attack to 90 % at 2.5 / 5 / 7.5 / 10 | 0.016 / 0.094 / 0.33 / 1.65 s | 0.017 / 0.101 / 0.31 / 1.58 s |
| Decay to -20 dB at 2.5 / 5 / 7.5 / 10 | 0.074 / 0.56 / 2.11 / 11.3 s | 0.066 / 0.65 / 2.91 / 11.4 s |
| Release to -20 dB at 2.5 / 5 / 7.5 / 10 | 0.074 / 0.55 / 2.10 / 11.2 s | 0.064 / 0.64 / 2.13 / 11.3 s |
| Difference against sum of the two sides, a saw at 110 Hz, chorus I / II / I+II | -2.2 / -2.2 / -16.1 dB | -2.3 / -2.0 / -18.7 dB |
| Saw, pulse, sub and noise together, each harmonic to the 8th | - | within 2 dB, most within 1 |
| Vibrato at half depth | 139 cents either way | about 94 |
| Vibrato at full depth | 277 cents either way | about 220 (441 from end to end) |

Three do not agree well. The cutoff at slider 2.5 is 1.4 octaves lower on the recording, where the other three are within
0.4. All recordings at 2.5 may share one slider set a division low, or the real scale bends there; the manual's own
figures for that scale contradict each other (JUNO-60 service notes), so ours is the straight line that
meets its 248 Hz trim. The pulse width's slider is slower at its start on the real one. Of the decays the one at 7.5 is a quarter short, while
the release at the same mark fits; both sliders were set by hand. The vibrato follows the parts and the printed 300 cents, and is a quarter deeper than recorded; the recording's
pitch was read in 30 ms windows, which at 2 Hz flattens the peaks only slightly, so most of that is a real difference.

## Tried and not usable

The recordings of the envelope and the LFO on the filter: the sustain level and the envelope's times are not given, so
no envelope or LFO depth was read from them.
