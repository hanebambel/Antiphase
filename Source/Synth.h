// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Chorus.h"
#include "Filter.h"
#include "Hpf.h"
#include <array>

namespace antiphase
{
// The instrument's panel. Sliders run 0 to 1 (the panel's 0 to 10).
struct SynthParams
{
    int model = 2;                      // 0 and 1: the two older instruments, 2: the newest
    double lfoRate = 0.4, lfoDelay = 0.0;
    int range = 1;                      // 0: 16', 1: 8', 2: 4'
    double pitchLfo = 0.0, pwm = 0.0, sub = 0.0, noise = 0.0, tuneCents = 0.0;
    int pwmSource = 1;                  // 0 the LFO, 1 the slider alone, 2 the envelope
    bool saw = true, pulse = false;
    double hpf = 0.0;                   // 0 to 3: four positions, or anything between on the oldest
    double cutoff = 0.6, resonance = 0.0, envToCutoff = 0.0, lfoToCutoff = 0.0, keyToCutoff = 0.0;
    bool envInverted = false;
    bool gate = false;                  // the amplifier follows the key instead of the envelope
    double level = 0.76;
    double attack = 0.0, decay = 0.4, sustain = 1.0, release = 0.1;
    int chorus = 0;                     // 0 off, 1 I, 2 II, 3 both
    double bendSemitones = 2.0, bendToCutoff = 0.0, wheel = 0.0;   // the bend reaches 12 on the newest and 7 on the older two
    double volumeDb = 0.0;

    // Model 3 is another instrument (Mono.h) with a panel of its own. It takes the bend range, tune, wheel and volume
    // from above, and these. Its mixer switches are off where the level knob is right down.
    int oscRange[3] = { 3, 3, 3 };      // 0: LO, then 32', 16', 8', 4', 2'
    int oscWave[3] = { 2, 2, 2 };       // triangle, triangle-saw (the third: a rising ramp), saw, square, wide, narrow pulse, round saw
    double osc2Tune = 0.0, osc3Tune = 0.0;   // semitones, +-7.5; the third's go further when it is off the keyboard
    double osc1Level = 0.7, osc2Level = 0.0, osc3Level = 0.0, monoNoise = 0.0, feedback = 0.0;
    bool pink = false, osc3Control = true, oscMod = false, filterMod = false;
    double modMix = 0.0, modDepth = 0.0, glide = 0.0;   // the mix: oscillator 3 to noise; the depth: a wheel on the panel
    double monoCutoff = 3.0, emphasis = 0.0, contourAmount = 0.0;   // the cutoff in octaves, -5 to 5
    int follow = 0;                     // thirds of the keyboard
    double filterAttack = 0.0, filterDecay = 0.5, filterSustain = 1.0;
    double loudAttack = 0.0, loudDecay = 0.5, loudSustain = 1.0;
    bool monoRelease = false;           // the decay knobs count after the key as well

    // Model 4 is a third instrument (Five.h). It shares whatever means the same on it: saw and pulse for its first oscillator,
    // the four envelope sliders for its amplifier, the cutoff knobs, the LFO's rate, the bend, and from the mono model the
    // levels, the filter's contour, the glide, the modulation mix and depth. These are its own.
    double osc1Pitch = 0.0, osc2Pitch = 0.0, osc2Fine = 0.0;   // semitones: whole ones, -36 to 12; the fine one goes up by one
    double osc1Width = 0.5, osc2Width = 0.5;
    double polyEnv = 0.0, polyOsc = 0.0;       // what the filter's envelope and oscillator 2 send, in each voice for itself
    double filterRelease = 0.1;
    bool sync = false, osc2Saw = true, osc2Triangle = false, osc2Pulse = false, osc2Low = false, osc2Keys = true;
    bool polyPitch = false, polyWidth = false, polyFilter = false;   // and where to: oscillator 1's pitch and width, the cutoff
    bool lfoSaw = false, lfoTriangle = true, lfoSquare = false;
    int wheelPitch = 3, wheelWidth = 0;        // 0 off, 1 or 2 that oscillator, 3 both
    bool unison = false;

    // Model 5 is a fourth one (Semi.h), of two oscillators and two filters in a row. From above it takes the LFO's rate and its
    // three depths, the cutoff knobs and the envelope for its low-pass, the levels, the glide, the bend. These are its own.
    int osc1Form = 1, osc2Form = 0;            // triangle, saw, pulse, noise; saw, square, narrow pulse, ring
    int osc1Feet = 2, osc2Feet = 1;            // 32', 16', 8', 4'; an octave higher
    double pulseWidth = 0.0, osc2Interval = 0.0;   // 0 is a square; semitones, +-13.4
    double hpCutoff = 0.0, hpResonance = 0.0, lfoToHp = 0.0, envToHp = 0.0;
    double lfoShape = 0.5;                     // falling, even, rising
    double pitchDelay = 0.0, pitchAttack = 0.0, pitchRelease = 0.0, pitchEnv = 0.0;   // an envelope for the pitch alone
    double hold = 0.0;                         // how long the other one takes a key that is up for one that is down

    // Model 6 (Gated.h) has a folding oscillator, one that modulates it, and a gate. From above it takes the four envelope sliders,
    // the glide, the bend, osc1Feet, osc2Fine, and for its gate the cutoff knobs: how far it stands open, what the envelope
    // and the keys add, and in place of the resonance how long it takes to close. These are its own.
    int foldWave = 0, modWave = 0;             // shaped, sine, square; triangle, square, saw
    double timbre = 0.3, symmetry = 0.5, order = 0.5, timbreEnv = 0.0;
    double modPitch = 0.0, index = 0.0;        // semitones, +-48, from the key or from A4
    bool modLow = false, modKeys = true, lock = false;
    bool indexPitch = false, indexTimbre = true, indexLevel = false;
    bool lowpassOnly = true;                   // the gate gets darker only, and the envelope turns the loudness
};

// What the instrument's own circuits need beyond Circuit.h. The figures are from the three
// service notes unless their line says otherwise; the tags mean what they mean there.
namespace synth
{
inline constexpr double vt = 0.5 * circuit::twoVt;
inline constexpr double passSeconds = 4.2e-3;        // PRINTED  the control processor's loop: everything it moves, moves in these steps
inline constexpr double clockHz = 2.0e6;             // PRINTED  the counters' clock at 8'; half and double at 16' and 4'
inline constexpr double tuningHz = 440.8;            // DERIVED  A4 with the tuning knob in the middle
inline constexpr double sawVolts = 12.0;             // PRINTED  peak to peak, the same at every pitch
inline constexpr double comparatorVolts = 13.5;      // ASSUMED  the pulse comparator's swing
inline constexpr double diode = 0.6;                 // ASSUMED  a silicon junction
// The mixer in front of the filter. The hybrid's inner resistors are BORROWED (a third party's drawing), the rest PRINTED.
inline constexpr double sawR1 = 47.0e3, sawR2 = 68.0e3, pulseR1 = 121.0e3, pulseR2 = 68.0e3, nodeR = 10.0e3;
inline constexpr double subR1 = 33.0e3, subR2 = 27.0e3, noiseR = 39.0e3, filterR = 9.56e3;
inline constexpr double noiseHighHz = 4.8e3, noiseLowHz = 34.0;   // PRINTED parts round the noise amplifier
inline constexpr double noiseReading = 4.15;         // BORROWED  what peak-to-peak off a scope is in rms: the one that gives a recorded instrument's noise level
inline constexpr double noiseVoltsRms = 4.5 / noiseReading;   // DERIVED  4.5 V p-p there gives the 4 V p-p trim target
inline constexpr double countsPerOctave = 1143.0, cutoffAtZero = 248.0 * 0.022300;   // DERIVED  from the two PRINTED cutoff trims
inline constexpr double vcaK = 470.0 / 66470.0 / circuit::twoVt;  // BORROWED  the older models' divider ahead of the same amplifier
inline constexpr double vcaGain = 1.25 / 0.9652;     // DERIVED  PRINTED trims: 4.8 V p-p at the filter is 6 V p-p behind the amplifier, its curve included
inline constexpr double voiceSum = 0.1;              // PRINTED  33 k into 3.3 k

// ---- The two older instruments (juno6.md, juno60.md) -------------------------------------------------------------
// Their waves are the newest one's upside down: the ramp falls and the pulse and the sub only pull down, through a diode
// each. The filter is the same either way up, so the same code runs and the sign is left out.
inline constexpr double olderClockHz = 1.90281e6 * 440.0 / 442.0;   // PRINTED  one tuned circuit; set to A4 = 442 in the notes, to 440 here
inline constexpr double olderPassSeconds = 0.25e-3;  // not theirs: their control voltages are analog, and this is often enough
inline constexpr double olderSaw = 83.0e3, olderSawOff = 68.0e3, olderPulse = 95.0e3, olderSub = 80.0e3;   // PRINTED  15 k + 68 k, 39 k + 56 k, 33 k + 47 k
inline constexpr double olderNoiseVoltsRms = 5.0 / noiseReading;   // PRINTED  5 V p-p
inline constexpr double olderDryFeed = (1.5 / 48.5) / (1.5 / 101.5);   // PRINTED  47 k and 100 k into 1.5 k at the resonance amplifier
inline constexpr double olderResonanceAmps = 223.03e-6, olderTrim = 1.0 / 0.9100;   // DERIVED  the PRINTED trims, 4 V p-p and 248 Hz, run on the model
inline constexpr double olderVcaGain = 1.0340;       // DERIVED  the PRINTED trims in their order: a pulse is 4 V p-p behind the amplifier, then the filter's own tone is
inline constexpr double envelopeVolts = 7.5;         // PRINTED  as the envelope chip's reference; that the peak is there is ASSUMED
// BORROWED, the next six: measured on recordings of a Juno-60 (docs/juno-60-recordings.md). The envelope chip's times are exponential
// in the slider's voltage, the same for all three; 5 V would be the longest.
inline constexpr double attackAim = 2.6;             // the attack heads for this many times the peak: it bends only a little
inline constexpr double attackLongest = 1.98, fallLongest = 5.27;   // seconds: from nothing to the peak, and a time constant
inline constexpr double foldsPerTravel = 10.2;       // powers of e from 0 to 5 V
inline constexpr double olderKnee = 0.15;            // volts of envelope below which the amplifier is shut; its parts with a 0.6 V junction would give 0.36
inline constexpr double olderClocks[2][2] = { { 0.992, 0.248e-3 }, { 1.052, 0.172e-3 } };   // its delay lines against the newest one's: times, plus seconds
}

// What differs between the two older ones, 0 the oldest.
struct Older
{
    double cutoffAt, slider, octaves;            // Hz, with the slider there; octaves over its travel
    int pivot;                                   // the note where key follow does nothing
    double envOctaves, envInverted, lfoOctaves;
    double vibratoCents, widest;                 // the pulse at the slider's end
    double subVolts, voiceSum;
    double sliderOhms, pullOhms, attackFoot;     // the envelope's time sliders: the pot, what bends it, what stands under the attack
    double chorusHz[3], bothDepth;
};
inline constexpr Older older[2] = {
    { 248.0, 0.5, 15.6, 24, 10.4, 11.5, 3.0, 150.0, 0.967, 14.0, 0.122, 100.0e3, 39.0e3, 3.3e3, { 0.408, 0.686, 8.14 }, 0.13 },
    { 248.0, 0.3, 13.54, 60, 11.0, 11.8, 3.3, 280.0, 0.950, 12.6, 0.1, 50.0e3, 18.0e3, 1.8e3, { 0.5, 0.83, 9.75 }, 0.102 },
};

// Which voice gets a key, where they take turns: the one that had it last; else the next that is free; with all of them sounding the one
// struck longest ago.
template <class Voice, size_t count> int dealt (Voice (&voice)[count], int& turn, int& clock, int note)
{
    const int voices = (int) count;
    int best = -1;
    for (int i = 0; i < voices && best < 0; ++i)
        if (voice[i].note == note)
            best = i;
    for (int i = 1; i <= voices && best < 0; ++i)
        if (! voice[(turn + i) % voices].gate)
            best = (turn + i) % voices;
    if (best < 0)
        best = (int) (std::min_element (std::begin (voice), std::end (voice), [] (const Voice& a, const Voice& b) { return a.pressed < b.pressed; }) - voice);
    turn = best;
    voice[best].note = note;
    voice[best].pressed = clock++;
    return best;
}

// Six voices round one control processor, one high-pass switch, one level control and one chorus. In volts, at a rate
// of 176.4 kHz or more.
struct Synth
{
    static constexpr int voices = 6;

    void prepare (double sampleRate)
    {
        using namespace synth;
        rate = sampleRate;
        for (auto& v : voice)
            v.filter.prepare (rate);
        hpf.prepare (rate);
        chorus.prepare (rate);
        const auto coef = [this] (double seconds) { return 1.0 - std::exp (-1.0 / (seconds * rate)); };
        vcaCoef = coef (0.69e-3);     // PRINTED parts, all four: what smooths each control voltage behind its hold
        pwmCoef = coef (3.2e-3);
        subCoef = coef (10.0e-3);
        levelCoef = coef (9.0e-3);
        noiseHigh = coef (1.0 / (2.0 * pi * noiseHighHz));
        noiseLow = coef (1.0 / (2.0 * pi * noiseLowHz));
        noiseScale = noiseVoltsRms / std::sqrt (noiseHigh / (2.0 - noiseHigh));
        quick = coef (0.1e-3);
        gateUp = coef (0.8e-3);       // PRINTED parts: the older ones' gate has its own capacitor
        gateDown = coef (2.6e-3);
        reset();
    }

    void reset()
    {
        for (int i = 0; i < voices; ++i)
        {
            auto& v = voice[i];
            auto filter = v.filter;
            v = Voice {};
            v.filter = filter;
            v.filter.reset();
            v.released = i;           // the first notes go to voices 1, 2, 3 ...
        }
        hpf.reset();
        olderHpf.reset();
        chorus.reset();
        noise = {};
        hissed = rumble = 0.0;
        lfoStep = 0.0;
        falling = negative = false;
        holdPasses = fade = 0.0;
        clock = voices;
        turn = voices - 1;
        hold = false;
        untilPass = 0.0;
        if (params.model < 2)
            olderControls();
        else
            controlPass();
        pwm = pwmTarget;
        sub = subTarget;
        level = levelTarget;
    }

    void setParams (const SynthParams& p)
    {
        const bool newest = p.model >= 2;
        const auto& kind = older[newest ? 0 : std::max (p.model, 0)];
        if (newest && rate > 0.0 && (int) std::lround (p.hpf) != hpf.position)
            hpf.setPosition (std::clamp ((int) std::lround (p.hpf), 0, 3));
        // The newest has no third chorus.
        chorus.setMode (newest ? std::min (p.chorus, 2) : p.chorus == 3 ? 1 : p.chorus);
        if (newest)
            chorus.setSweep (chorus.sweepHz(), 1.0, false);
        else if (p.chorus > 0)
            chorus.setSweep (kind.chorusHz[p.chorus - 1], p.chorus == 3 ? kind.bothDepth : 1.0, p.chorus == 3);
        for (int line = 0; line < 2; ++line)
            chorus.setClock (line, newest ? 1.0 : synth::olderClocks[line][0], newest ? 0.0 : synth::olderClocks[line][1]);
        chorus.setNoiseDb (0.0);
        params = p;
        volume = std::pow (10.0, p.volumeDb / 20.0) / circuit::fullScaleVolts;   // the effect's full scale, so the chorus works at the same volts in both
        if (! newest)   // ASSUMED: turned down until one key is as loud as on the newest with the same settings and its high-pass flat
            volume *= p.model == 0 ? 0.765 : 0.293;
        for (auto& v : voice)
        {
            v.filter.dryFeed = newest ? 1.0 : synth::olderDryFeed;
            if (newest)
                v.filter.setResonance (std::max (0.0, 0.26 + 10.0 * p.resonance - synth::diode) / (10.26 - synth::diode));
            else
                v.filter.setResonanceAmps (synth::olderResonanceAmps * std::max (0.0, 5.0 * p.resonance - synth::diode) / (5.0 - synth::diode));
        }
    }

    void noteOn (int note)
    {
        // A free voice that last played this note, the most recently released first; otherwise the one free the longest.
        // With six keys down there is none, and the seventh is not heard.
        int best = -1;
        if (params.model < 2)   // the older ones go round, and a seventh key takes the voice whose key came first
        {
            for (int i = 1; i <= voices && best < 0; ++i)
                if (! voice[(turn + i) % voices].key)
                    best = (turn + i) % voices;
            if (best < 0)
                best = (int) (std::min_element (std::begin (voice), std::end (voice), [] (const Voice& a, const Voice& b) { return a.pressed < b.pressed; }) - voice);
            turn = best;
        }
        else
            for (int i = 0; i < voices; ++i)
                if (! voice[i].key && voice[i].note == note && (best < 0 || voice[i].released > voice[best].released))
                    best = i;
        if (best < 0)
            for (int i = 0; i < voices; ++i)
                if (! voice[i].key && (best < 0 || voice[i].released < voice[best].released))
                    best = i;
        if (best < 0)
            return;
        const bool silent = std::none_of (std::begin (voice), std::end (voice), [] (const Voice& v) { return v.gate; });
        if (silent)
            holdPasses = fade = 0.0;   // the LFO's delay starts over once every key has been up
        auto& v = voice[best];
        if (! v.gate && v.note != note)
            v.phase = 0.0;             // its counter is started again
        v.note = note;
        v.pressed = clock++;
        v.key = v.gate = v.rising = true;
        untilPass = 0.0;               // a key makes the processor start its loop again
    }

    void noteOff (int note)
    {
        for (auto& v : voice)
            if (v.key && v.note == note)
            {
                v.key = false;
                v.gate = hold;
                v.released = clock++;
                untilPass = 0.0;
            }
    }

    void setHold (bool down)
    {
        hold = down;
        if (! hold)
            for (auto& v : voice)
                v.gate = v.key;
    }

    void setBend (double amount) { bend = amount; }     // -1 to 1
    void setWheel (double amount) { wheel = amount; }   // 0 to 1

    void process (double& left, double& right)
    {
        using namespace synth;
        if (untilPass <= 0.0)
        {
            if (params.model < 2)
                olderControls();
            else
                controlPass();
            untilPass += (params.model < 2 ? olderPassSeconds : passSeconds) * rate;
        }
        untilPass -= 1.0;

        pwm += pwmCoef * (pwmTarget - pwm);
        sub += subCoef * (subTarget - sub);
        level += levelCoef * (levelTarget - level);
        hissed += noiseHigh * (noiseScale * noise() - hissed);
        rumble += noiseLow * (hissed - rumble);
        const double hiss = noiseTarget * (hissed - rumble);

        // Where the amplifier's transistor starts to conduct, and the control voltage at full level; the older ones' has a
        // resistor to +5 V that takes most of its threshold away.
        const bool old = params.model < 2;
        const double knee = old ? olderKnee : diode, full = old ? envelopeVolts : 10.36;
        double sum = 0.0;
        for (auto& v : voice)   // all six, always: a silent one's oscillator and filter run on, as in the instruments
        {
            v.vcaVolts += (! old ? vcaCoef : ! params.gate ? quick : v.vcaTarget > v.vcaVolts ? gateUp : gateDown) * (v.vcaTarget - v.vcaVolts);
            const double open = (v.vcaVolts - knee) / vt;
            const double amps = (open > 30.0 ? open : std::log1p (std::exp (open))) * vt / (full - knee);   // a transistor's knee, then a straight line
            v.in = oscillator (v, hiss);
            v.out = v.filter.process (v.in);
            v.heard = amps * (old ? olderVcaGain : vcaGain) * std::tanh (vcaK * v.out) / vcaK;
            sum += v.heard;
        }
        const double x = level * (old ? olderHpf.process (older[params.model < 1 ? 0 : 1].voiceSum * sum) : hpf.process (voiceSum * sum));
        chorus.process (x, x, left, right);
        left *= volume;
        right *= volume;
    }

    int noteOf (int v) const { return voice[v].note; }
    bool gated (int v) const { return voice[v].gate; }
    double filterIn (int v) const { return voice[v].in; }
    double filterOut (int v) const { return voice[v].out; }
    double envelope (int v) const { return voice[v].env / top; }
    double voiceOut (int v) const { return voice[v].heard; }              // behind the voice's amplifier
    double chorusDelay (int line) const { return chorus.delaySeconds (line); }
    double lfo() const { return (negative ? -lfoStep : lfoStep) / 8191.0; }

    // Passes from nothing to full for an attack slider, and what a level loses per pass for a decay or release slider.
    // The firmware looks both up; these curves are fitted to where its tables lead (worst: 9 % of a time, 17 % of a loss).
    static double attackPasses (double x) { const double s = 127.0 * x; return s < 1.0 ? 1.0 : std::max (1.0, 1.832 * s + 555.0 * std::pow (x, 4.755)); }
    static double keeps (double x)
    {
        const double s = 127.0 * x;
        return 1.0 - (s < 16.0 ? 0.811 * std::exp (-14.56 * x - 101.0 * std::pow (x, 2.33))
                    : s < 43.5 ? 0.347 * std::pow (0.385 - x, 1.265) + 0.0011
                               : 0.0114 * std::pow (1.0 - x, 1.381) + 0.00019);
    }

private:
    static constexpr double pi = 3.14159265358979323846, top = 16383.0;

    struct Voice
    {
        LowPass filter;
        int note = -1, released = 0, pressed = 0;
        bool key = false, gate = false, rising = false;
        double env = 0.0;                          // 0 to 16383
        double phase = 0.0, step = 0.0;            // since the ramp's last reset, in periods; periods per sample
        double threshold = 0.5, width = 0.5;       // the pulse comparator's level, as a phase; what the older ones' envelope makes of it
        bool high = false, subOn = false;
        double pending = 0.0;
        double vcaVolts = 0.0, vcaTarget = 0.0;
        double in = 0.0, out = 0.0, heard = 0.0;
    };

    // The filter's input for one state of the sources: every source through its resistors onto one node. The saw
    // and the pulse always load it; the sub only while its diode conducts.
    double node (double phase, bool high, bool subOn, double hiss) const
    {
        using namespace synth;
        double amps = hiss / noiseR, load = 1.0 / nodeR + 1.0 / noiseR + 1.0 / filterR;
        if (params.model < 2)
        {
            load += params.saw ? 1.0 / olderSaw : 1.0 / olderSawOff;
            amps += params.saw ? sawVolts * phase / olderSaw : 0.0;
            // The pulse from its 15 V supply and the sub from its slider's: each through a diode, or not there at all.
            if (params.pulse && high)
            {
                amps += (circuit::supplyVolts - diode) / olderPulse;
                load += 1.0 / olderPulse;
            }
            if (subOn && (sub - diode) * load > amps)
            {
                amps += (sub - diode) / olderSub;
                load += 1.0 / olderSub;
            }
            return amps / load;
        }
        if (params.saw)
        {
            amps += sawVolts * phase / (sawR1 + sawR2);
            load += 1.0 / (sawR1 + sawR2);
        }
        else
            load += 1.0 / sawR2;      // switched off by grounding the middle of its two resistors
        if (high || ! params.pulse)   // off: the comparator stays high, and the direct voltage goes no further than C56
        {
            amps += comparatorVolts / (pulseR1 + pulseR2);
            load += 1.0 / (pulseR1 + pulseR2);
        }
        else
        {
            amps -= diode / pulseR2;  // a diode holds the low half there
            load += 1.0 / pulseR2;
        }
        const double open = amps / load;
        if (! subOn || sub - diode <= open)
            return open;
        return (amps + (sub - diode) / (subR1 + subR2)) / (load + 1.0 / (subR1 + subR2));
    }

    // One sample of a voice's sources. The ramp's reset, the comparator's edges and the sub's steps fall between
    // samples; each one's jump on the node is spread over two (polyBLEP), one sample late.
    double oscillator (Voice& v, double hiss)
    {
        const double threshold = params.model < 2 && params.pwmSource == 2 ? v.width : pwm / synth::sawVolts;
        double early = 0.0, late = 0.0, from = v.phase, was = v.threshold;
        const auto jump = [&] (double since, double size)
        {
            early += 0.5 * size * since * since;
            late -= 0.5 * size * (1.0 - since) * (1.0 - since);
        };
        const auto compare = [&] (double to, double now, double begin, double end)   // the ramp against the moving threshold
        {
            const double before = from - was, after = to - now;
            if (params.pulse && (after > 0.0) != v.high)
            {
                const double part = std::clamp (std::abs (before - after) > 0.0 ? before / (before - after) : 0.0, 0.0, 1.0);
                const double at = from + part * (to - from);
                jump (std::clamp (1.0 - (begin + part * (end - begin)), 0.0, 1.0), node (at, ! v.high, v.subOn, hiss) - node (at, v.high, v.subOn, hiss));
                v.high = ! v.high;
            }
        };
        double to = v.phase + v.step;
        const auto toggleSub = [&] (double at)
        {
            const double before = node (from + at * v.step, v.high, v.subOn, hiss);
            v.subOn = ! v.subOn;
            jump (1.0 - at, node (from + at * v.step, v.high, v.subOn, hiss) - before);
        };
        if (params.model < 2 && from < 0.5 && to >= 0.5)   // their divider steps half way between two resets
            toggleSub ((0.5 - from) / v.step);
        if (to >= 1.0)
        {
            const double at = (1.0 - from) / v.step, there = was + at * (threshold - was);
            compare (1.0, there, 0.0, at);
            const double before = node (1.0, v.high, v.subOn, hiss);
            v.high = 0.0 > there;
            if (params.model >= 2)
                v.subOn = ! v.subOn;
            jump (1.0 - at, node (0.0, v.high, v.subOn, hiss) - before);
            to -= 1.0;
            from = 0.0;
            was = there;
            compare (to, threshold, at, 1.0);
        }
        else
            compare (to, threshold, 0.0, 1.0);
        v.phase = to;
        v.threshold = threshold;
        const double out = v.pending + early;
        v.pending = node (to, v.high, v.subOn, hiss) + late;
        return out;
    }

    // One pass of the control processor. Its numbers are whole; what it drops when it multiplies is 1.4 on average,
    // which is what bends long decays towards straight lines.
    void controlPass()
    {
        using namespace synth;
        const auto& p = params;

        // The LFO: up, down, and every second hump negative. No key touches it.
        const double x = p.lfoRate, hz = 127.0 * x < 1.0 ? 0.036 + 9.0 * x : 0.0832 * (127.0 * x + 0.45) + 21.3 * std::pow (x, 10.2);
        lfoStep += (falling ? -1.0 : 1.0) * std::round (137.6 * hz);
        if (lfoStep >= 8191.0) { lfoStep = 8191.0; falling = true; }
        else if (lfoStep <= 0.0 && falling) { lfoStep = 0.0; falling = false; negative = ! negative; }
        if (holdPasses < attackPasses (p.lfoDelay) && p.lfoDelay > 0.0)
            holdPasses += 1.0;
        else
            fade = std::min (1.0, fade + passSeconds / std::max (passSeconds, 0.262 * std::floor (127.0 * p.lfoDelay / 16.0)));
        const double wave = lfo();

        const double travel = p.pitchLfo / (1.0 + 5.0 * p.pitchLfo * (1.0 - p.pitchLfo));   // that slider has a resistor from its wiper to ground
        const double depth = std::clamp (0.957 * (127.0 * travel - 2.0) + 147.0 * std::pow (travel, 4.81), 0.0, 255.0);
        const double offset = p.tuneCents / 100.0 + std::clamp (p.bendSemitones, 0.0, 12.0) * bend
                            + 3.98 * wave * std::min (1.0, depth * fade / 255.0 + 0.25 * wheel);   // ASSUMED: the wheel's reach, a semitone
        const double base = 16256.0 * p.cutoff + 4063.0 * (wave * p.lfoToCutoff * fade + p.bendToCutoff * bend);
        const double clockNow = clockHz * std::exp2 (p.range - 1);

        const double attack = 16384.0 / attackPasses (p.attack), decay = keeps (p.decay), release = keeps (p.release), rest = 16256.0 * p.sustain;
        for (auto& v : voice)
        {
            if (v.gate && v.rising)
            {
                v.env += attack;
                if (v.env >= 16383.0) { v.env = 16383.0; v.rising = false; }
            }
            else if (v.gate)
                v.env = v.env <= rest ? rest : rest + std::max (0.0, (v.env - rest) * decay - 1.4);
            else
                v.env = std::max (0.0, v.env * release - 1.4);

            const double note = std::max (v.note, 0) + offset;
            const double divider = std::floor (clockNow / (tuningHz * std::exp2 ((std::clamp (note, 24.0, 127.0) - 69.0) / 12.0 + p.range - 1)));
            v.step = clockNow / divider / rate;
            const double counts = base + (p.envInverted ? -1.0 : 1.0) * v.env * p.envToCutoff + 95.25 * (std::max (v.note, 0) - 60) * p.keyToCutoff;
            v.filter.setCutoffHz (cutoffAtZero * std::exp2 (std::clamp (counts, 0.0, 16383.0) / countsPerOctave) * circuit::vcfFrequencyTrim);
            v.vcaTarget = 0.26 + 10.1 * (p.gate ? (v.gate ? 1.0 : 0.0) : v.env / 16384.0);
        }

        // One-sided: from half and half to the width the slider sets.
        const double width = (p.pwmSource == 0 ? 0.5 * (1.0 + wave) : 1.0) * p.pwm;
        pwmTarget = 6.0 - 5.46 * width;
        subTarget = 9.94 * p.sub;
        noiseTarget = std::max (0.0, 0.26 + 10.1 * p.noise - diode) / (10.36 - diode);
        levelTarget = std::pow (10.0, (21.1 * p.level - 16.0) / 20.0);
    }

    // An audio-taper pot: 15 % of the way at half its travel.
    static double audio (double x) { return x < 0.5 ? 0.3 * x : 0.15 + 1.7 * (x - 0.5); }

    static double table (const double (&y)[5], double x)
    {
        const int i = piece (4.0 * x, 3);
        return y[i] + (4.0 * x - i) * (y[i + 1] - y[i]);
    }

    // An envelope time from its slider: the pot from 5 V, bent upwards by a resistor to 5 V (PRINTED parts), then the
    // chip's exponential law, down to the shortest time printed.
    static double timeAt (const Older& kind, double x, double foot, double longest)
    {
        const double over = kind.sliderOhms * (1.0 - x), under = kind.sliderOhms * x + foot;
        const double volts = under / (under + over * kind.pullOhms / (over + kind.pullOhms));
        return std::max (1.0e-3, longest * std::exp (synth::foldsPerTravel * (volts - 1.0)));
    }

    // The older instruments' control voltages: analog circuits, stepped finely enough here to pass for it.
    void olderControls()
    {
        using namespace synth;
        const auto& p = params;
        const bool oldest = p.model < 1;
        const auto& kind = older[oldest ? 0 : 1];

        // The LFO: a triangle that nothing restarts. Its rates are BORROWED: recorded at the slider's five marks.
        static constexpr double octaves[5] = { -1.737, -0.218, 1.770, 3.577, 4.479 };   // log2 of 0.3, 0.86, 3.41, 11.93, 22.3 Hz
        lfoStep += (falling ? -1.0 : 1.0) * 4.0 * 8191.0 * std::exp2 (table (octaves, p.lfoRate)) * olderPassSeconds;
        if (lfoStep >= 8191.0) { lfoStep = 2.0 * 8191.0 - lfoStep; falling = true; }
        else if (lfoStep <= 0.0 && falling) { lfoStep = -lfoStep; falling = false; negative = ! negative; }
        const double triangle = lfo(), wave = oldest ? std::sin (0.5 * pi * triangle) : triangle;   // the oldest rounds it for pitch and cutoff

        // The delay: the oldest fades in from the start, the other waits first (BORROWED: recorded).
        static constexpr double waits[5] = { 0.0, 0.064, 0.85, 1.2, 2.79 }, fades[5] = { 0.0, 0.053, 0.188, 0.348, 1.0 };
        const double wait = oldest ? 0.0 : table (waits, p.lfoDelay), rise = oldest ? 6.0 * audio (p.lfoDelay) : table (fades, p.lfoDelay);
        holdPasses += 1.0;
        fade = std::clamp ((holdPasses * olderPassSeconds - wait) / std::max (olderPassSeconds, rise), 0.0, 1.0);

        // One clock for all: bend, vibrato and tuning move every voice alike and without steps.
        const double depth = std::min (1.0, (oldest ? audio (p.pitchLfo) : p.pitchLfo) * fade + 0.25 * wheel);
        const double clockNow = olderClockHz * std::exp2 ((p.tuneCents + kind.vibratoCents * wave * depth) / 1200.0 + std::clamp (p.bendSemitones, 0.0, 7.0) * bend / 12.0);

        const auto share = [] (double seconds) { return 1.0 - std::exp (-olderPassSeconds / seconds); };
        const double attack = share (timeAt (kind, p.attack, kind.attackFoot, attackLongest) / std::log (attackAim / (attackAim - 1.0)));
        const double decay = share (timeAt (kind, p.decay, 0.0, fallLongest)), release = share (timeAt (kind, p.release, 0.0, fallLongest));
        const double slide = p.cutoff + p.bendToCutoff * bend * 3.9 / kind.octaves;
        for (auto& v : voice)
        {
            if (v.gate && v.rising)
            {
                v.env += attack * (attackAim * top - v.env);
                if (v.env >= top) { v.env = top; v.rising = false; }
            }
            else
                v.env += v.gate ? decay * (0.98 * p.sustain * top - v.env) : -release * v.env;

            const int note = std::max (v.note, 0);
            const double divider = std::floor (olderClockHz / (440.0 * std::exp2 ((note - 69) / 12.0 + p.range - 1)));
            v.step = std::min (0.45, clockNow / divider / rate);
            const double risen = v.env / top;
            const double up = (slide - kind.slider) * kind.octaves + (p.envInverted ? -kind.envInverted : kind.envOctaves) * p.envToCutoff * risen
                            + kind.lfoOctaves * wave * p.lfoToCutoff * fade + p.keyToCutoff * ((note - kind.pivot) / 12.0 + p.range - 1);
            v.filter.setCutoffHz (olderTrim * std::clamp (kind.cutoffAt * std::exp2 (up), 4.0, 4.0e4));
            v.vcaTarget = envelopeVolts * (p.gate ? (v.gate ? 1.0 : 0.0) : risen);
            v.width = 1.0 - (0.5 + (kind.widest - 0.5) * p.pwm * risen);
        }

        // The LFO reaches the pulse width before its delay, and one-sided.
        pwmTarget = sawVolts * (1.0 - (0.5 + (kind.widest - 0.5) * p.pwm * (p.pwmSource == 0 ? 0.5 * (1.0 + triangle) : 1.0)));
        subTarget = kind.subVolts * (oldest ? audio (p.sub) : p.sub);
        noiseTarget = olderNoiseVoltsRms / noiseVoltsRms * (oldest ? audio (p.noise) : p.noise);
        levelTarget = oldest ? 1.0 : std::pow (10.0, (21.8 * p.level - 6.5) / 20.0);   // the oldest has no such slider

        // The high-pass: one capacitor, and what it works into.
        double tau = 1.0;
        if (oldest)
        {
            // An amplifier chip as a resistor to ground, its current from the slider: 8 Hz for a microampere (DERIVED from PRINTED parts).
            const double x = std::clamp (p.hpf / 3.0, 0.0, 1.0), volts = 15.0 * x - diode;
            const double amps = volts <= 0.0 ? 2.0 : 14.4 + 1.0e6 * volts / (39.0e3 + 50.0e3 * x * (1.0 - x));
            tau = 1.0 / (2.0 * pi * 8.0 * amps);
        }
        else
            tau = std::array { 10.0, 0.022e-6, 0.010e-6, 0.0047e-6 }[(size_t) std::clamp ((int) std::lround (p.hpf), 0, 3)] * 30.84e3;   // 470 k beside 33 k; the first is a wire
        olderHpf.set (0.0, tau, 0.0, 1.0, tau, 0.0, rate);
    }

    SynthParams params;
    Voice voice[voices];
    Hpf hpf;
    Chorus chorus;
    WhiteNoise noise;
    double rate = 0.0, untilPass = 0.0, volume = 1.0, bend = 0.0, wheel = 0.0;
    double vcaCoef = 1.0, pwmCoef = 1.0, subCoef = 1.0, levelCoef = 1.0, noiseHigh = 1.0, noiseLow = 1.0, noiseScale = 0.0;
    double pwm = 6.0, pwmTarget = 6.0, sub = 0.0, subTarget = 0.0, level = 1.0, levelTarget = 1.0, noiseTarget = 0.0, hissed = 0.0, rumble = 0.0;
    double lfoStep = 0.0, holdPasses = 0.0, fade = 0.0;
    bool falling = false, negative = false, hold = false;
    int clock = voices;               // counts keys up and down: who has been free, or held, the longest
    int turn = voices - 1;            // the voice that got the last key
    Section olderHpf;
    double quick = 1.0, gateUp = 1.0, gateDown = 1.0;
};
}
