// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Hpf.h"
#include "Noise.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace antiphase
{
// The stereo chorus on the jack board, in volts. One signal is low-pass filtered and fed to two 256-stage
// bucket-brigade delay lines whose clocks one triangle LFO sweeps in opposite directions; each output is
// its own dry signal plus one line. No compander and no feedback. In the instrument one mono signal feeds both
// lines; here each side has its own input filter and feeds its own line, which is the same thing whenever left
// and right are equal, and keeps a signal that is on one side only on that side.
struct Chorus
{
    static double parallel (double a, double b) { return a * b / (a + b); }

    // One low-pass section built around an emitter follower: r1 and r2 in series to the base, c1 from their
    // junction to the emitter, c2 from the base to ground. With an ideal follower this is
    // 1 / (1 + s c2 (r1 + r2) + s^2 r1 r2 c1 c2); the coefficients below are the same three-node circuit solved
    // with the transistor's small-signal model, because its finite gain costs up to 0.7 dB along the chain.
    // `load` is everything resistive from emitter to ground, `amps` the emitter's standing current.
    static void setSection (Section& s, double r1, double r2, double c1, double c2, double load, double amps, double sampleRate,
                            double beta = circuit::chorusBeta)
    {
        using namespace circuit;
        const double g1 = 1.0 / r1, g2 = 1.0 / r2, gl = 1.0 / load;
        const double ge = amps / (0.5 * twoVt), gb = ge / (beta + 1.0);   // emitter and base conductances
        s.set (g1 * g2 * ge, g1 * c1 * (g2 + gb), g1 * c1 * c2,
               g1 * (g2 * ge + g2 * gl + gb * gl) + g2 * gb * gl,
               c1 * (g2 + gb) * (g1 + gl) + c2 * (g1 + g2) * (ge + gl),
               c1 * c2 * (g1 + g2 + ge + gl), sampleRate);
    }

    // Ahead of the delay lines: two sections, then the coupling capacitor and the RC at each chip's input.
    struct Pre
    {
        void prepare (double sampleRate)
        {
            using namespace circuit;
            // ponytail: each follower's load is taken at its mid-band value, though the next stage draws more
            // near 10 kHz; ngspice puts the cost at 0.3 dB there. Solve the chain as one network if that matters.
            setSection (a, chorusR, chorusR, chorusC1a, chorusC2a, chorusRe22, chorusAmps[0], sampleRate);
            setSection (b, chorusR, chorusR, chorusC1b, chorusC2b, parallel (chorusRe10, chorusRbias), chorusAmps[1], sampleRate);
            // ponytail: the bias trimmer's network (under 10 k) counts as ground for the signal.
            const double t = chorusCin * chorusRbias;
            in.set (0.0, t, 0.0, 1.0, t + chorusCshunt * (chorusRbias + chorusRin), t * chorusRin * chorusCshunt, sampleRate);
        }

        void reset() { a.reset(); b.reset(); in.reset(); }
        double process (double v) { return in.process (b.process (a.process (v))); }

        Section a, b, in;
    };

    // After each delay line, up to the mixer: the chip's two outputs joined through 3.3 k each into 47 k and
    // 2.2 nF, two sections, the coupling capacitor, the mixer's input resistor. Scaled so that the dry signal
    // through its own mixer resistor reads 1.
    struct Post
    {
        void prepare (double sampleRate)
        {
            using namespace circuit;
            // The junction as a source: its open voltage, and its resistance added to the first section's.
            // ponytail: the 2.2 nF there is taken as a separate pole (48 kHz) rather than solved together with
            // the section; ngspice agrees to a few hundredths of a dB.
            const double source = parallel (0.5 * chorusRout, chorusRload);
            out.set (chorusRload / (0.5 * chorusRout + chorusRload), 0.0, 0.0, 1.0, chorusCshunt * parallel (source, chorusR), 0.0, sampleRate);
            setSection (a, chorusR + source, chorusR, chorusC1a, chorusC2a, chorusRe10, chorusAmps[2], sampleRate);
            const double mixer = parallel (chorusRgate, chorusMixWet);
            setSection (b, chorusR, chorusR, chorusC1b, chorusC2b, parallel (chorusRe10, mixer), chorusAmps[3], sampleRate);
            const double t = chorusCmix * mixer;
            coupling.set (0.0, t * chorusMixDry / chorusMixWet, 0.0, 1.0, t, 0.0, sampleRate);
        }

        void reset() { out.reset(); a.reset(); b.reset(); coupling.reset(); }
        double process (double v) { return coupling.process (b.process (a.process (out.process (v)))); }

        Section out, a, b, coupling;
    };

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        for (auto& line : lines)
        {
            line.pre.prepare (rate);
            line.post.prepare (rate);
        }
        gain = std::pow (10.0, circuit::chorusLineGainDb / 20.0);
        fadeCoef = 1.0 - std::exp (-1.0 / (circuit::chorusFadeSeconds * rate));
        reset();
    }

    void reset()
    {
        for (int i = 0; i < 2; ++i)
        {
            auto& line = lines[i];
            std::fill (std::begin (line.bucket), std::end (line.bucket), 0.0);
            line.pos = 0;
            line.phase = line.held = line.pending = line.previous = 0.0;
            line.noise.seed = (i == 0 ? 0x9E3779B9u : 0x85EBCA6Bu) ^ noiseSeed;   // the two lines hiss independently
            line.pre.reset();
            line.post.reset();
        }
        triangle = 0.0;
        direction = 1.0;
        fade = mode != 0 ? 1.0 : 0.0;
    }

    // 0 off, 1 Chorus I, 2 Chorus II. I and II differ in LFO rate only; the LFO keeps running when off.
    // (I+II is two of these side by side: see Engine.h.)
    void setMode (int newMode)
    {
        using namespace circuit;
        mode = newMode;
        if (mode == 0)
            return;
        // The Schmitt trigger's output reaches the integrator through R5 and R8, with R4 (plus R3 when the
        // rate FET is off) to ground between them. Its thresholds are R7 / R6 of its output either way.
        const double node = parallel (mode == 2 ? chorusLfoR4 + chorusLfoR3 : chorusLfoR4, chorusLfoR8);
        const double ampsPerVolt = node / (chorusLfoR5 + node) / chorusLfoR8;
        lfoHz = ampsPerVolt / (4.0 * chorusLfoC3 * chorusLfoR7 / chorusLfoR6);
    }

    // Channels apart: each line has its own clock, and its timing capacitor sets the delay.
    void setApart (bool apart)
    {
        lines[0].slow = apart ? 1.0 - circuit::apartCapacitors : 1.0;
        lines[1].slow = apart ? 1.0 + circuit::apartCapacitors : 1.0;
    }

    // For another instrument's LFO, after setMode: its rate, its depth against the full sweep, and whether both
    // lines move together instead of against each other.
    void setSweep (double hz, double depth, bool bothTheSameWay)
    {
        lfoHz = hz;
        swing = depth;
        together = bothTheSameWay;
    }

    // For another instrument's clocks: what a line's own makes of the sweep, and what it adds to it in seconds.
    void setClock (int line, double slow, double added)
    {
        lines[line].slow = slow;
        lines[line].added = added;
    }

    // The LFO rate the last mode set, in Hz.
    double sweepHz() const { return lfoHz; }

    // 0 dB is the delay chip's datasheet noise; -60 dB or below switches the hiss off.
    void setNoiseDb (double db) { noiseVolts = db <= -60.0 ? 0.0 : circuit::chorusLineNoise * std::pow (10.0, db / 20.0); }

    // The delay a line's clock gives, stages / (2 x clock frequency), for an LFO triangle value from -1 to 1.
    // The clock oscillator turns the LFO voltage into a ramp time, so the delay is a straight line in it.
    static double delayAt (double lfo)
    {
        using namespace circuit;
        return 0.5 * (chorusDelayMin + chorusDelayMax) + 0.5 * (chorusDelayMax - chorusDelayMin) * lfo;
    }

    double delaySeconds (int line) const { return lines[line].added + lines[line].slow * delayAt (swing * (line == 0 || together ? triangle : -triangle)); }

    // On, or still fading after being switched off.
    bool sounding() const { return mode != 0 || fade > 1.0e-4; }

    unsigned noiseSeed = 0;   // set before reset: lets a second unit hiss on its own

    // The delay chip's input/output curve around its bias point, unit slope for small signals.
    static double saturate (double v) { return circuit::chorusLineSwing * std::tanh (v / circuit::chorusLineSwing); }

    void process (double dryL, double dryR, double& outL, double& outR)
    {
        triangle += direction * 4.0 * lfoHz / rate;
        if (std::abs (triangle) > 1.0)
        {
            triangle = std::copysign (2.0, triangle) - triangle;
            direction = -direction;
        }
        fade += fadeCoef * ((mode != 0 ? 1.0 : 0.0) - fade);

        const double dry[2] = { dryL, dryR };
        double* out[2] = { &outL, &outR };
        for (int i = 0; i < 2; ++i)
        {
            auto& line = lines[i];
            const double x = line.pre.process (dry[i]);
            // Clock periods per sample: 0.2 at the rates the plugin runs the circuit at. One edge per sample at most.
            const double step = std::min (0.99, (double) size / (delaySeconds (i) * rate));
            double now = line.held, early = 0.0;
            line.phase += step;
            if (line.phase >= 1.0)
            {
                // A clock edge fell between the previous sample and this one, `since` samples ago. The chip
                // takes in the input as it stood at that instant and puts out what it took in 128 edges ago.
                line.phase -= 1.0;
                const double since = line.phase / step;
                const double next = line.bucket[line.pos] + noiseVolts * line.noise();
                line.bucket[line.pos] = gain * saturate (x - since * (x - line.previous));
                line.pos = (line.pos + 1) % size;
                // The output jumps at the edge and holds. A jump placed between two samples is spread over
                // both (two-sample polyBLEP), or its harmonics would fold back into the audio band.
                const double jump = next - line.held;
                early = 0.5 * jump * since * since;
                now = next - 0.5 * jump * (1.0 - since) * (1.0 - since);
                line.held = next;
            }
            const double wet = line.post.process (line.pending + early);   // one sample late, so that `early` can still reach it
            line.pending = now;
            line.previous = x;
            *out[i] = dry[i] + fade * wet;
        }
    }

private:
    static constexpr int size = circuit::chorusStages / 2;   // one sample per clock period, two stages each

    struct Line
    {
        double bucket[size] {};
        int pos = 0;
        double phase = 0.0, held = 0.0, pending = 0.0, previous = 0.0, slow = 1.0, added = 0.0;   // this line's delay against the nominal: times slow, plus added
        WhiteNoise noise;
        Pre pre;
        Post post;
    };

    double rate = 384000.0, gain = 1.0, fadeCoef = 1.0, noiseVolts = circuit::chorusLineNoise;
    double lfoHz = 0.5, triangle = 0.0, direction = 1.0, fade = 0.0;
    double swing = 1.0;
    bool together = false;
    int mode = 0;
    Line lines[2];
};
}
