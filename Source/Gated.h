// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Fold.h"
#include "LowpassGate.h"
#include "Synth.h"

namespace antiphase
{
// The instrument without a filter as the others have one: a sine that is folded (Fold.h), a second oscillator that gets at its
// pitch, its timbre and its level, and a gate that closes by itself (LowpassGate.h). After two modules, which have neither
// voices nor an envelope of their own: here are six, each with both modules. The figures are worked out from the maker's
// drawings B2590-1A to -4A (11/78) unless their line says otherwise; the tags mean what they mean in Circuit.h.
namespace gated
{
inline constexpr double middleHz = 440.0;            // PRINTED  the scale goes eight octaves up from 27.5 Hz
inline constexpr double lowOctaves = 6.5;            // PRINTED  manual: about six octaves and a tritone between the two ranges
inline constexpr double lockLow = 0.9610, lockHigh = 1.0431;   // DERIVED  where the triangle turns back with LOCK on, against without: 39 k and 82 k pull at its comparator
inline constexpr double brightestMa = 7.1;           // DERIVED  the INDEX lamps, all in a row, with the knob right up
inline constexpr double oneMa = 1.0 / 16.0, steep = 0.86;   // BORROWED  millisiemens of a cell at 1 mA, and the power it goes up by: measured on two VTL5C3/2
inline constexpr double trim = 14.77;                // DERIVED  kilohms, 10 to 15 on the drawing: set so that with INDEX right up the sound swings evenly through nought
inline constexpr double foldVolts = 2.5;             // DERIVED  what Fold.h calls one
inline constexpr double darkest = 20.0, brightest = 65536.0;   // ASSUMED  Hz, the gate with OPEN right down, and as far as anything opens it
inline constexpr double glideSeconds = 0.5;          // ASSUMED  a time constant, the knob right up
inline constexpr double asleep = 1.0e-4;             // millisiemens: 70 dB down and more, and under 10 Hz
inline constexpr double centreHz = 5.0;               // ASSUMED  what stands still on the way into the gate is taken out: two waves of one pitch multiplied have a steady part
inline constexpr double fullScale = 0.149;             // ASSUMED  one voice as loud as the other models' one

// What INDEX does. One lamp current lights a cell in each of three places. They are taken as following at once: real ones
// take some milliseconds to go dark, which would make a fast modulation of the level weaker.
struct Index
{
    Index (double millisiemens = 0.0) : g (millisiemens)
    {
        // Two cells in a row with 22 k to ground behind each, into an amplifier that has the plain sound the other way up at its other end.
        const double through = g / (g + 1.0 / 22.0 + g / (1.0 + 22.0 * g)) * 22.0 * g / (22.0 * g + 1.0);
        share = through * (1.0 + 33.0 * (1.0 / 6.8 + 1.0 / 82.0)) * 82.0 / 33.0;
    }

    // `volts`: the second oscillator, 0 to 5. Times as loud as without; below nought the sound is turned over.
    double level (double volts) const
    {
        // The bridge: a servo makes its cell what it takes for the voltage that is asked for.
        const double x = 20.0 * (15.0 / 75.0 - volts / 49.9), cell = x / ((15.0 - x) / 30.1 - x / 20.0);
        return 1.0 - share * ((1.0 + 10.0 / 15.0) * cell / (cell + trim) - 10.0 / 15.0);
    }

    // The knob's place, 0 to 1, as the folder gets it. Right up the knob hardly counts: the wave goes over nearly all of it.
    double timbre (double knob, double volts) const
    {
        const double held = (12.0 * (1.0 - knob) / 39.0 + volts * g) / (1.0 / 39.0 + 1.0 / 33.0 + g);
        return std::clamp (1.0 - held / 5.5, 0.0, 1.0);
    }

    // Times the note's frequency, either way.
    double pitch() const { return 2.5 * 2.49 / 12.49 * g / (2.0 + g * 10.0 * 2.49 / 12.49) / 43.3e-3; }

private:
    double g, share;
};

// ASSUMED  squared: the pot is a straight one, on which all gentle vibrato lies in the first hundredth.
inline Index indexAt (double knob) { return Index { oneMa * std::pow (brightestMa * knob * knob, steep) }; }

// A triangle that climbs to a comparator's threshold and back to nought, and what two switches make of it. 0 to 1, a sample late.
struct Modulator
{
    double at = 0.0;       // the triangle, 1 where it turns without LOCK
    bool up = true;

    // Waves: triangle, square, saw (falling). `step`: periods a sample. `high`, `since`: with LOCK, whether the first oscillator's
    // square is up, and how many samples ago it went up. While it is up, the triangle turns earlier.
    double next (int wave, double step, bool lock = false, bool high = false, double since = 0.0)
    {
        const double rise = 2.0 * step;
        double early = 0.0, late = 0.0;
        const auto corner = [&] (double ago, double jump, double bend)   // spread over two samples (polyBLEP and its integral)
        {
            const double to = 1.0 - ago;
            early += 0.5 * jump * ago * ago + bend * ago * ago * ago / 6.0;
            late += -0.5 * jump * to * to + bend * to * to * to / 6.0;
        };
        at += up ? rise : -rise;
        if (up)
        {
            double ago = (at - (lock ? lockHigh : 1.0)) / rise;
            if (lock && high)
                ago = std::max (ago, std::min ((at - lockLow) / rise, since));
            if (ago >= 0.0)
            {
                ago = std::min (ago, 1.0);
                double top = at - ago * rise;
                if (lock)   // not on the drawing: it would go on turning early once and late once for ever, a faint tone an octave down. Here that dies away
                    top += 0.1 * (turned - top), turned = top;
                at = top - ago * rise, up = false;
                corner (ago, wave == 1 ? -1.0 : wave == 2 ? top : 0.0, wave == 0 ? -2.0 * rise : 0.0);
            }
        }
        else if (at <= 0.0)
        {
            corner (std::min (-at / rise, 1.0), wave == 1 ? 1.0 : 0.0, wave == 0 ? 2.0 * rise : 0.0);
            at = -at, up = true;
        }
        const double out = pending + early;
        pending = (wave == 0 ? at : wave == 1 ? (up ? 1.0 : 0.0) : 0.5 + (up ? -0.5 : 0.5) * at) + late;
        return out;
    }

private:
    double pending = 0.0, turned = 1.0;
};

// What makes them six voices and not one six times. ASSUMED, all of it; how much a real vactrol strays is far more.
struct Spread { double cents[2], light, fall; };
inline constexpr Spread spread[6] = {
    { { 0.3, -0.9 }, 1.00, 1.00 }, { { -0.6, 0.8 }, 0.94, 1.06 }, { { 0.7, 0.4 }, 1.05, 0.93 },
    { { -0.2, -1.1 }, 1.08, 0.97 }, { { 0.5, 1.2 }, 0.97, 1.09 }, { { -0.5, -0.3 }, 1.03, 0.95 },
};
}

// At 176.4 kHz or more.
struct Gated
{
    static constexpr int voices = 6;

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        for (auto& v : voice)
            for (auto& gate : v.gates)
                gate.prepare (rate);
        setParams (params);
        reset();
    }

    void reset()
    {
        fading = 0.0;
        for (int i = 0; i < voices; ++i)
        {
            auto& v = voice[i];
            v.note = -1, v.pressed = i;
            v.key = v.gate = v.awake = v.rising = false;
            v.env = v.stays = v.out = v.still = 0.0;
            v.fold = {};
            v.fold.phase = 0.13 + 0.15 * i;      // nothing resets them, a key least of all
            v.second = {};
            v.second.at = 0.08 + 0.15 * i;
        }
        turn = voices - 1;
        clock = voices;
        played = -1;
        pedal = false;
    }

    void setParams (const SynthParams& p)
    {
        using namespace gated;
        if (p.lowpassOnly != params.lowpassOnly)   // both gates run for 5 ms, and one fades into the other; it starts with the same lamp and capacitors
        {
            if (fading <= 0.0)
                for (auto& v : voice)
                {
                    auto &from = v.gates[params.lowpassOnly], &to = v.gates[p.lowpassOnly];
                    to.light = from.light;
                    std::copy (std::begin (from.held), std::end (from.held), std::begin (to.held));
                }
            fading = 1.0 - fading;
        }
        params = p;
        volume = fullScale * std::pow (10.0, p.volumeDb / 20.0);
        common = p.tuneCents / 1200.0;
        const double passes = synth::passSeconds * rate;   // ASSUMED  the newest model's sliders, without its steps
        rise = 1.0 / (Synth::attackPasses (p.attack) * passes);
        decay = std::pow (Synth::keeps (p.decay), 1.0 / passes);
        release = std::pow (Synth::keeps (p.release), 1.0 / passes);
        ends = 1.4 / 16384.0 / passes;
        handing = 1.0 / (0.005 * rate);
        centre = 1.0 - std::exp (-2.0 * 3.14159265358979323846 * centreHz / rate);
        glide = p.glide > 0.0 ? 1.0 - std::exp (-1.0 / (glideSeconds * p.glide * p.glide * rate)) : 1.0;
        secondOctaves = (p.modPitch + p.osc2Fine) / 12.0 - (p.modLow ? lowOctaves : 0.0);
        open = LowpassGate<double>::lit (darkest * std::pow (40000.0 / darkest, p.cutoff));
        strike = p.envToCutoff * p.envToCutoff * LowpassGate<double>::lit (brightest);   // squared as the effect's FOLLOW: it goes by octaves that way
        slower = std::pow (10.0, -std::clamp (p.resonance, 0.0, 1.0));
        moveIndex();
    }

    void noteOn (int note)
    {
        note = std::clamp (note, 0, 127);
        auto& v = voice[dealt (voice, turn, clock, note)];
        v.octaves = (params.glide > 0.0 && played >= 0 ? played : note) / 12.0;
        if (! v.awake)
        {
            v.fold.rest();
            v.gates[0].reset (0.0);
            v.gates[1].reset (std::min (open * keys (v), LowpassGate<double>::lit (gated::brightest)));   // that one has stood there for long
            v.env = v.stays = v.still = 0.0;
            v.awake = true;
        }
        played = note;
        v.key = v.gate = v.rising = true;
    }

    void noteOff (int note)
    {
        for (auto& v : voice)
            if (v.key && v.note == note)
                v.key = false, v.gate = pedal;
    }

    void setHold (bool on)
    {
        pedal = on;
        if (! pedal)
            for (auto& v : voice)
                v.gate = v.key;
    }

    void setBend (double amount) { bend = amount; }
    void setWheel (double amount) { wheel = amount; moveIndex(); }   // ASSUMED  as INDEX, whichever is further up

    void process (double& left, double& right)
    {
        using namespace gated;
        double sum = 0.0;
        for (int i = 0; i < voices; ++i)
        {
            auto& v = voice[i];
            if (! v.awake)
                continue;
            envelope (v);
            v.octaves += glide * (v.note / 12.0 - v.octaves);
            const double all = common + bend * params.bendSemitones / 12.0;
            v.hz = middleHz * std::exp2 (v.octaves - 69.0 / 12.0 + all + params.osc1Feet - 2 + spread[i].cents[0] / 1200.0);
            v.secondHz = middleHz * std::exp2 ((params.modKeys ? v.octaves - 69.0 / 12.0 + all : 0.0) + secondOctaves + spread[i].cents[1] / 1200.0);

            const double wave = v.second.next (params.modWave, std::min (v.secondHz / rate, 0.2), params.lock, v.fold.phase < 0.5, v.fold.phase / v.step);
            v.volts = 5.0 * wave;
            double turned = std::clamp (params.timbre + params.timbreEnv * v.env, 0.0, 1.0);
            if (params.indexTimbre)
                turned = index.timbre (turned, v.volts);
            // ponytail: in the low range the drawing lets the steady part through as well, and INDEX would pull the note down; here it swings evenly
            v.step = std::clamp (v.hz / rate * (params.indexPitch ? 1.0 + depth * (2.0 * wave - 1.0) : 1.0), 1.0e-9, 0.45);
            double x = v.fold.next (params.foldWave, v.step, 1.0 / rate, turned, params.symmetry, params.order);
            if (params.indexLevel)
                x *= index.level (v.volts);
            v.still += centre * (x - v.still);
            x -= v.still;

            // OPEN is there as long as the key is, and goes with the release; the envelope strikes the lamp.
            const auto through = [&] (bool lowpass)
            {
                auto& gate = v.gates[lowpass];
                gate.follow (std::min ((open * (lowpass ? 1.0 : v.stays) + strike * v.env) * keys (v), LowpassGate<double>::lit (brightest)), slower * spread[i].fall);
                return gate.process (foldVolts * x) / foldVolts * (lowpass ? v.env : 1.0);
            };
            v.out = through (params.lowpassOnly);
            if (fading > 0.0)
                v.out += fading * (through (! params.lowpassOnly) - v.out);
            sum += v.out;
            if (! v.gate && fading <= 0.0 && v.env <= 0.0 && (params.lowpassOnly || (v.stays <= 0.0 && v.gates[0].light < asleep)))
                v.awake = false, v.out = 0.0;
        }
        fading = std::max (0.0, fading - handing);
        left = right = volume * sum;
    }

    int noteOf (int v) const { return voice[v].note; }
    bool gated (int v) const { return voice[v].gate; }
    bool sounding (int v) const { return voice[v].awake; }
    double oscillatorHz (int v) const { return voice[v].hz; }          // without what INDEX does to it
    double modulatorHz (int v) const { return voice[v].secondHz; }     // without LOCK
    double modulatorVolts (int v) const { return voice[v].volts; }
    double phaseOf (int v) const { return voice[v].fold.phase; }
    double envelope (int v) const { return voice[v].env; }
    double light (int v) const { return voice[v].gates[params.lowpassOnly].light; }
    double voiceOut (int v) const { return voice[v].out; }

private:
    struct Voice
    {
        FoldOscillator fold;
        gated::Modulator second;
        LowpassGate<double> gates[2] { LowpassGate<double> { true }, LowpassGate<double> { false } };
        int note = -1, pressed = 0;
        bool key = false, gate = false, awake = false, rising = false;
        double octaves = 0.0, hz = 0.0, secondHz = 0.0, step = 0.001, volts = 0.0, out = 0.0, still = 0.0;
        double env = 0.0, stays = 0.0;   // the envelope, and how much of OPEN there is
    };

    // How much further open the gate stands for this key, and in this voice.
    double keys (const Voice& v) const { return std::exp2 (params.keyToCutoff * (v.octaves - 5.0)) * gated::spread[&v - voice].light; }

    void envelope (Voice& v) const
    {
        if (v.gate)
            v.stays = 1.0;
        else
            v.stays = std::max (0.0, v.stays * release - ends);
        if (v.gate && v.rising)
        {
            if ((v.env += rise) >= 1.0)
                v.env = 1.0, v.rising = false;
        }
        else if (v.gate)
            v.env = v.env <= params.sustain ? params.sustain : std::max (params.sustain, params.sustain + (v.env - params.sustain) * decay - ends);
        else
            v.env = std::max (0.0, v.env * release - ends), v.rising = false;
    }

    void moveIndex()
    {
        index = gated::indexAt (std::max (params.index, wheel));
        depth = index.pitch();
    }

    double rate = 192000.0;
    SynthParams params;
    Voice voice[voices];
    gated::Index index;
    double depth = 0.0, volume = 1.0, common = 0.0, bend = 0.0, wheel = 0.0;
    double rise = 1.0, decay = 1.0, release = 1.0, ends = 0.0, glide = 1.0, secondOctaves = 0.0, open = 0.0, strike = 0.0, slower = 1.0;
    double handing = 1.0, centre = 0.0, fading = 0.0;   // the last: how much of the other MODE is still there
    int turn = voices - 1, clock = voices, played = -1;
    bool pedal = false;
};
}
