// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Synth.h"
#include "TwoPole.h"

namespace antiphase
{
// The instrument with two filters in a row: two oscillators with a gate between them for a ring modulator, a high-pass and a
// low-pass of the same kind (TwoPole.h), two envelopes, played one key at a time. The later board, with its amplifier.
// What its wires do inside is here; what takes a patch cord is not. The figures are worked out from the maker's drawings
// unless their line says otherwise; the tags mean what they mean in Circuit.h.
// ponytail: it answers a key 8 ms late and opens its amplifier 7 ms after that; here a note lands where the host puts it
namespace semi
{
inline constexpr double lowestHz = 130.8128;         // DERIVED  the lowest C at 8': the only C its trimmer reaches
inline constexpr int lowestKey = 48;
inline constexpr double strayCents[2] = { 0.7, -0.6 };   // ASSUMED  PRINTED is the factory's tolerance, 2 cents
inline constexpr double swing = 2.97;                // DERIVED  the saw either way, by ngspice's run of the core; PRINTED are 3.75 V, with which the width knob could not shut it up
inline constexpr double rail = 13.5, slew = 1.0e6;   // ASSUMED  the comparators' ends, and volts a second: a 4558
inline constexpr double diode = 0.38, soft = 0.05;   // DERIVED  where the triangle's two diodes let go, and how gently
inline constexpr double tip = 1.364, turned = 0.909; // PRINTED  parts: 10 k and 100 k to +15 V
inline constexpr double pulse = 0.86 / rail;         // PRINTED  parts: 100 k over 6.8 k
inline constexpr double widthVolts = 3.49, narrowVolts = 2.70;   // PRINTED  parts
inline constexpr double gateAt = 7.5, ringHigh = 0.693, ringLow = -0.615;   // PRINTED  parts round the CD4011; where it switches is ASSUMED half way
inline constexpr double noiseRms = 0.755, noiseHz = 4.1e3;   // ASSUMED  5 V p-p PRINTED, read as 3.3 times the rms either way; BORROWED  its pole
inline constexpr double sawOhms = 100.0e3, triangleOhms = 9.09e3, pulseOhms = 6.37e3, noiseOhms = 1.0e3, ringOhms = 4.1e3;   // PRINTED  parts; the second saw's is on the layout only, its value ASSUMED
inline constexpr double levelPot = 100.0e3, mixOhms = 100.0e3;   // PRINTED
inline constexpr double pitchPerVolt = 1.178;        // DERIVED  octaves, a modulation knob right up
inline constexpr double cutoffPerVolt = 2.37, cutoffSpan = 6.2;   // DERIVED  the same for a filter, and what its own knob does either way
inline constexpr double middleHz = 500.0, floorPart = 0.042;   // PRINTED  what the factory trims it to; DERIVED  10 M that keeps it from closing
inline constexpr double highTuning = 1.1227;         // DERIVED  as TwoPole.h's: the high-pass sings a little lower still
inline constexpr double lfoVolts = 2.7, lfoSlowest = 0.096, lfoSpan = 20.0;   // DERIVED
inline constexpr double wheelPerVolt = 2.0 / 12.0 / lfoVolts;   // ASSUMED  the wheel does nothing in it without a cord; here two semitones of vibrato
inline constexpr double pitchRest = -5.0;            // DERIVED  what the first envelope sends the oscillators at rest; 0 at its peak
inline constexpr double pitchFarad = 3.3e-6, loudFarad = 6.8e-6, holdFarad = 10.0e-6;   // PRINTED
inline constexpr double aim = 8.87, peak = 5.42, fullSustain = 4.96;   // DERIVED
inline constexpr double glideFarad = 0.22e-6;        // PRINTED
inline constexpr double fullScale = 0.1055;           // ASSUMED  one oscillator as loud as the other models' one

inline double audio (double x) { return (std::pow (32.1, std::clamp (x, 0.0, 1.0)) - 1.0) / 31.1; }   // ASSUMED  15 % of the track half way
// A pot's wiper with a resistor hanging on it.
inline double loaded (double part, double pot, double sourceOhms, double onWiper)
{
    const double under = part * pot * onWiper / (part * pot + onWiper);
    return under / (under + sourceOhms + (1.0 - part) * pot);
}
// The two timers: a capacitor through the knob towards 15 V until a gate trips, whose own 11 M hold it back.
inline double timer (double knob, double farad)
{
    const double r = 2.2e3 + 2.0e6 * audio (knob), leak = 11.0e6, to = 15.0 * leak / (leak + r);
    return r * leak / (r + leak) * farad * std::log (to / (to - 8.25));
}
}

// The amplifier: a transistor as a resistor the envelope's current opens, with a second one beside it that makes it bend the
// same way for both halves of a wave.
struct SemiAmp
{
    SemiAmp()
    {
        // Base current for volts ahead of the resistors: they and a junction share them.
        for (int i = 0; i < size; ++i)
        {
            const double volts = i * span / (size - 1);
            double lo = -60.0, hi = std::log (span / ohms);
            for (int n = 0; n < 60; ++n)
            {
                const double at = 0.5 * (lo + hi);
                (ohms * std::exp (at) + vt * std::log1p (std::exp (at) * 0.5 * reverse / saturation) < volts ? lo : hi) = at;
            }
            table[i] = std::exp (lo);
        }
        table[0] = 0.0;
    }

    void prepare (double sampleRate) { rate = sampleRate; reset(); }
    void reset() { w = coupled = shelf = 0.0; }

    // Volts at the low-pass's output in, volts behind the amplifier out.
    double process (double in, double envelope)
    {
        const double amps = current (in, envelope, coupled);
        coupled += (amps - coupled / 100.0e3) / (10.0e-6 * rate);
        // 100 k in its feedback, and beside it 100 k and 4.7 nF: what is low comes out twice as loud.
        const double out = 0.5 * (feedback * amps + shelf);
        shelf += (out - shelf) / (feedback * 4.7e-9 * rate);
        return out;
    }

    // The same for something that stands still, without the capacitors.
    double settled (double in, double envelope)
    {
        w = 0.0;
        return feedback * current (in, envelope, 0.0);
    }

private:
    double current (double in, double envelope, double emitter)
    {
        // Ebers and Moll for both; `w` is the first one's collector over its emitter. The divider in front has 206 ohms.
        const double wanted = in * divided - emitter, other = std::exp (emitter / vt) / reverse + 2.0 / forward;
        const double open = envelope * 1.0e6 / 1.1e6 - emitter;   // PRINTED  100 k, 1 M to ground
        double e = 0.0, all = 1.0, base = 0.0;
        for (int n = 0; n < 30; ++n)
        {
            e = std::exp (-std::max (w, -20.0 * vt) / vt);
            all = other + e / reverse;
            // The more its junctions take, the lower the base stands, and the more the envelope can push in.
            const double at = std::clamp ((open + vt * std::log (0.5 * reverse * all)) / span, 0.0, 1.0) * (size - 1);
            const int i = std::min ((int) at, size - 2);
            const double perStep = table[i + 1] - table[i], through = 1.0 - e * (1.0 + 1.0 / reverse);
            base = table[i] + (at - i) * perStep;
            const double amps = base * through / all;
            const double slope = (base * ((1.0 + 1.0 / reverse) * all + through / reverse) / vt - through * perStep * (size - 1) / (span * reverse)) * e / (all * all);
            const double by = std::clamp ((w + source * amps - wanted) / (1.0 + source * slope), -0.05, 0.05);
            w -= by;
            if (std::abs (by) < 1.0e-8)
                break;
        }
        return base / all * (2.0 + 2.0 / forward - e - std::exp (emitter / vt));
    }

    static constexpr double vt = 0.025852, forward = 283.0, reverse = 3.0, saturation = 2.0e-14;   // ASSUMED  they were selected for it
    static constexpr double divided = 220.0 / 3520.0, source = 3300.0 * divided, ohms = 330.0e3 + 1.0e6 / 11.0, feedback = 100.0e3;   // PRINTED
    static constexpr double span = 6.0;
    static constexpr int size = 1025;
    double table[size] {}, rate = 192000.0, w = 0.0, coupled = 0.0, shelf = 0.0;
};

// Volts throughout, at 176.4 kHz or more.
struct Semi
{
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        high.prepare (rate);
        low.prepare (rate);
        amp.prepare (rate);
        noiseTop = coef (1.0 / (2.0 * pi * semi::noiseHz));
        block = coef (10.0e-6 * 11.0e3);   // PRINTED  into 1 k and the volume knob
        setParams (params);
        reset();
    }

    void reset()
    {
        std::fill (std::begin (down), std::end (down), false);
        held = gate = pedal = rising = climbing = false;
        waiting = holding = 0.0;
        key = hertz = 1.0;
        loud = pitch = hiss = outCap = 0.0;
        lfoPhase = 0.25;
        for (int i = 0; i < 2; ++i)
        {
            const double width = osc[i].low;           // the width knob stays where it is
            osc[i] = {}, osc[i].low = width;
            osc[i].phase = 0.31 + 0.4 * i;             // nothing resets them, a key least of all
        }
        moveCutoffs();
        high.reset();
        low.reset();
        amp.reset();
    }

    void setParams (const SynthParams& p)
    {
        using namespace semi;
        params = p;
        volume = fullScale * std::pow (10.0, p.volumeDb / 20.0);
        glideCoef = coef ((980.0 + 2.0e6 * audio (p.glide)) * glideFarad);
        const auto over = [&] (double ohms, double pot, double knob, double farad) { return coef ((ohms + pot * audio (knob)) * farad); };
        climb = over (212.0, 2.0e6, p.pitchAttack, pitchFarad);
        sink = over (848.0, 2.0e6, p.pitchRelease, pitchFarad);
        up = over (485.0, 2.0e6, p.attack, loudFarad);
        fall = over (1.44e3, 1.0e6, p.decay, loudFarad);
        off = over (206.0, 1.0e6, p.release, loudFarad);
        sustain = fullSustain * std::clamp (p.sustain, 0.0, 1.0);
        lfoStep = (lfoSlowest + lfoSpan * p.lfoRate) / rate;
        lean = 0.01 + 0.98 * std::clamp (p.lfoShape, 0.0, 1.0);

        const double sources[2][4] = { { triangleOhms, sawOhms, pulseOhms, noiseOhms }, { sawOhms, pulseOhms, pulseOhms, ringOhms } };
        gains[0] = loaded (audio (p.osc1Level), levelPot, sources[0][p.osc1Form], mixOhms);
        gains[1] = loaded (audio (p.osc2Level), levelPot, sources[1][p.osc2Form], mixOhms);
        // The first one's pulse is there for the ring modulator whatever it sounds itself; so is the second's square.
        osc[0].low = 0.5 - 0.5 * widthVolts * std::clamp (p.pulseWidth, 0.0, 1.0) / swing;
        osc[1].low = p.osc2Form == 2 ? 0.5 - 0.5 * narrowVolts / swing : 0.5;

        const auto depth = [] (double knob, double perVolt, double sourceOhms, double onWiper) { return perVolt * loaded (audio (knob), 100.0e3, sourceOhms, onWiper); };   // PRINTED parts
        lfoToPitch = depth (p.pitchLfo, pitchPerVolt, 0.0, 100.0e3);
        envToPitch = depth (p.pitchEnv, pitchPerVolt, 667.0, 100.0e3);
        const double lfoTo[2] = { p.lfoToHp, p.lfoToCutoff }, envTo[2] = { p.envToHp, p.envToCutoff }, knob[2] = { p.hpCutoff, p.cutoff };
        for (int i = 0; i < 2; ++i)
        {
            lfoToFilter[i] = depth (lfoTo[i], cutoffPerVolt, 0.0, 49.0e3);
            envToFilter[i] = depth (envTo[i], cutoffPerVolt, 1.0e3, 49.0e3);
            const double k = std::clamp (knob[i], 0.0, 1.0);
            cutoffAt[i] = cutoffSpan * (2.0 * k - 1.0) / (1.0 + k * (1.0 - k) * 100.0 / 272.0);   // 100 k into 270 k
        }
        high.setResonance (p.hpResonance);
        low.setResonance (p.resonance);
        common = p.tuneCents / 1200.0;
    }

    void noteOn (int note) { down[std::clamp (note, 0, 127)] = true; keysMoved(); }
    void noteOff (int note) { down[std::clamp (note, 0, 127)] = false; keysMoved(); }
    void setHold (bool on) { pedal = on; keysMoved(); }   // not the instrument's: it keeps the envelopes open
    void setBend (double amount) { bend = amount; }
    void setWheel (double amount) { wheel = amount; }

    void process (double& left, double& right)
    {
        using namespace semi;
        // The key's voltage doubles with every octave, and so does what the glide's capacitor holds: hertz. With no key
        // down the capacitor hangs in the air.
        if (held)
            hertz += glideCoef * (key - hertz);

        lfoPhase += lfoStep;
        lfoPhase -= lfoPhase >= 1.0 ? 1.0 : 0.0;
        lfo = lfoVolts * (lfoPhase < lean ? 2.0 * lfoPhase / lean - 1.0 : 1.0 - 2.0 * (lfoPhase - lean) / (1.0 - lean));
        envelopes();

        const double octaves = common + bend * params.bendSemitones / 12.0 + std::max (lfoToPitch, wheel * wheelPerVolt) * lfo + envToPitch * pitchRest * (1.0 - pitch);
        const double at = lowestHz * hertz * std::exp2 (octaves);
        osc[0].hz = at * std::exp2 (params.osc1Feet - 2 + strayCents[0] / 1200.0);
        osc[1].hz = at * std::exp2 (params.osc2Feet - 1 + strayCents[1] / 1200.0 + params.osc2Interval / 12.0);
        const double ring = gated2();
        hiss += noiseTop * (noise() - hiss);
        const double first = params.osc1Form == 0 ? tip - turned * folded (osc[0].falling())
                           : params.osc1Form == 1 ? osc[0].saw : params.osc1Form == 2 ? pulse * osc[0].comparator
                                                                                      : noiseRms * hiss / std::sqrt (noiseTop / (2.0 - noiseTop));
        const double second = params.osc2Form == 0 ? osc[1].saw : params.osc2Form == 3 ? ring : pulse * osc[1].comparator;
        mixed = -(gains[0] * first + gains[1] * second);

        moveCutoffs();
        through = low.process (high.process (mixed));
        out = -amp.process (through, loud);
        outCap += block * (out - outCap);
        left = right = volume * (out - outCap);
    }

    bool gated() const { return gate; }
    double oscillatorHz (int i) const { return osc[i].hz; }
    double mixer() const { return mixed; }             // volts into the high-pass
    double filtered() const { return through; }        // out of the low-pass
    double amplified() const { return out; }           // behind the amplifier
    double contour() const { return loud; }            // the second envelope, as the amplifier gets it
    double toFilters() const { return loud - sustain; }
    double pitchContour() const { return pitch; }      // the first one, 0 to 1
    double slow() const { return lfo; }
    double cutoffHz (bool ofHigh) const { return corner[ofHigh ? 0 : 1]; }   // where it sings with its peak right up

private:
    static constexpr double pi = 3.14159265358979323846;

public:
    // A capacitor that falls at an even rate and is snapped back up; and a comparator on it, whose output takes 27 us to turn.
    struct Oscillator
    {
        double phase = 0.0, hz = 0.0, low = 0.5;       // `low`: the part of a period its comparator is down for, from the snap on
        double saw = 0.0, pending = 0.0, comparator = -semi::rail;
        struct Flip { double since; bool to; } flips[4];   // where the gate behind it changed its mind within the last sample
        int flipped = 0;
        bool gate = false;

        double falling() const { return semi::swing * (1.0 - 2.0 * phase); }

        void next (double perSecond)
        {
            const double inc = std::min (hz / perSecond, 0.45), most = semi::slew / perSecond;
            flipped = 0;
            double left = 1.0, early = 0.0, late = 0.0;
            for (;;)
            {
                const bool isLow = phase < low;
                const double end = isLow && low < 1.0 ? low : 1.0, part = std::min (left, (end - phase) / inc);
                turn (isLow ? -semi::rail : semi::rail, part, left, most);
                if (part >= left)
                {
                    phase += left * inc;
                    break;
                }
                left -= part;
                phase = end;
                if (end >= 1.0)   // the snap, spread over two samples (polyBLEP), which makes the saw one sample late
                {
                    phase = 0.0;
                    early += semi::swing * left * left;
                    late -= semi::swing * (1.0 - left) * (1.0 - left);
                }
            }
            saw = pending + early;
            pending = falling() + late;
        }

        void turn (double to, double part, double left, double most)
        {
            const double was = comparator, by = std::clamp (to - was, -most * part, most * part);
            comparator = was + by;
            const bool now = comparator > semi::gateAt;
            if (now != gate && flipped < 4)
                flips[flipped++] = { std::clamp (left - (semi::gateAt - was) / (by > 0.0 ? most : -most), 0.0, 1.0), now };
            gate = now;
        }
    };

    static double folded (double saw)   // both halves of the saw through a diode each
    {
        const double x = (std::abs (saw) - semi::diode) / semi::soft;
        return semi::soft * (x > 30.0 ? x : std::log1p (std::exp (x)));
    }

private:
    // Both oscillators a sample on, and the gate that is high when their comparators differ.
    double gated2()
    {
        using namespace semi;
        bool a = osc[0].gate, b = osc[1].gate;
        osc[0].next (rate);
        osc[1].next (rate);
        double early = 0.0, late = 0.0;
        for (int i = 0, k = 0; i < osc[0].flipped || k < osc[1].flipped;)
        {
            const bool first = k >= osc[1].flipped || (i < osc[0].flipped && osc[0].flips[i].since >= osc[1].flips[k].since);
            const auto& flip = first ? osc[0].flips[i++] : osc[1].flips[k++];
            const bool was = a != b;
            (first ? a : b) = flip.to;
            if (was == (a != b))
                continue;
            const double jump = (was ? -1.0 : 1.0) * (ringHigh - ringLow), x = 1.0 - flip.since;
            early += 0.5 * jump * flip.since * flip.since;
            late -= 0.5 * jump * x * x;
        }
        const double now = ringPending + early;
        ringPending = (a != b ? ringHigh : ringLow) + late;
        return now;
    }

    double coef (double seconds) const { return 1.0 - std::exp (-1.0 / (seconds * rate)); }

    void keysMoved()
    {
        // The highest key wins: its 15 V hide what the ones below put on the same row of resistors. The envelopes start
        // only when there was none down before.
        const bool was = held;
        held = false;
        for (int note = 127; note >= 0 && ! held; --note)
            if (down[note])
                held = true, key = std::exp2 ((note - semi::lowestKey) / 12.0);
        if (held && ! was)
        {
            rising = true;
            waiting = semi::timer (params.pitchDelay, 6.8e-6);
        }
        if (was && ! held)
            holding = semi::timer (params.hold, semi::holdFarad);
        climbing = held || (pedal && climbing);
    }

    void envelopes()
    {
        using namespace semi;
        // The first: it waits, goes up as long as the key is down and stays there, and goes down.
        waiting -= climbing && waiting > 0.0 ? 1.0 / rate : 0.0;
        if (climbing && waiting <= 0.0)
            pitch += climb * (1.0 - pitch);
        else
            pitch -= sink * pitch;
        // The second: the key's end reaches it late, by the hold knob.
        if (! climbing)
            holding -= 1.0 / rate;
        gate = climbing || holding > 0.0;
        if (! gate)
        {
            rising = false;
            loud -= off * loud;
        }
        else if (rising)
        {
            loud += up * (aim - loud);
            if (loud >= peak)
                loud = peak, rising = false;
        }
        else
            loud += fall * (sustain - loud);
    }

    void moveCutoffs()
    {
        using namespace semi;
        const double tuned[2] = { highTuning, twopole::tuning };
        TwoPole* filters[2] = { &high, &low };
        for (int i = 0; i < 2; ++i)
        {
            const double octaves = cutoffAt[i] + lfoToFilter[i] * lfo + envToFilter[i] * (loud - sustain);
            corner[i] = middleHz * ((1.0 - floorPart) * std::exp2 (std::min (octaves, 8.0)) + floorPart);
            filters[i]->moveCutoffHz (tuned[i] * corner[i]);
        }
    }

    double rate = 192000.0;
    SynthParams params;
    TwoPole high { true }, low { false };
    SemiAmp amp;
    Oscillator osc[2];
    WhiteNoise noise;
    bool down[128] {}, held = false, gate = false, pedal = false, rising = false, climbing = false;
    double waiting = 0.0, holding = 0.0;               // seconds left of the first one's delay and the second one's hold
    double key = 1.0, hertz = 1.0, bend = 0.0, wheel = 0.0, common = 0.0, volume = semi::fullScale;
    double loud = 0.0, pitch = 0.0, lfoPhase = 0.25, lfo = 0.0, hiss = 0.0, ringPending = semi::ringLow;
    double glideCoef = 1.0, climb = 1.0, sink = 1.0, up = 1.0, fall = 1.0, off = 1.0, sustain = 0.0, lfoStep = 0.0, lean = 0.5, noiseTop = 1.0, block = 0.0;
    double gains[2] {}, lfoToPitch = 0.0, envToPitch = 0.0, lfoToFilter[2] {}, envToFilter[2] {}, cutoffAt[2] {}, corner[2] {};
    double mixed = 0.0, through = 0.0, out = 0.0, outCap = 0.0;
};
}
