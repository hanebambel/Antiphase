// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Noise.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace antiphase
{
// The third low-pass: four stages that take currents, with the board around them (voice 1 of the late instrument).
// The tags mean what they mean in Circuit.h. Nobody has published the inside of the chip: what a stage does is its data sheet's
// equation, not transistors, so the parts around it are the circuit's and the chip is its maker's description of it.
namespace current
{
inline constexpr double twoVt = 0.0517;
inline constexpr double feedback = 100.0e3, coupling = 91.0e3, farad = 150.0e-12;   // PRINTED
inline constexpr double outputOhms = 1.0e6;                 // PRINTED  data sheet, typical; as if beside the feedback resistor
inline constexpr double restAmps = 62.5e-6;                 // PRINTED  data sheet: what a stage draws at rest, and so has to lose
inline constexpr double loadOhms = feedback * outputOhms / (feedback + outputOhms);
inline constexpr double highestHz = 35.0e3;                 // DERIVED  the cell's largest gain, 3, into those parts
inline constexpr double stageSwing = 6.0;                   // PRINTED  data sheet: 12 V p-p at clipping
inline constexpr double outFarad = 2.2e-6, outOhms = 68.0e3, outGain = 3.4;   // PRINTED  the coupling to the output amplifier; 240 k over 100 k
inline constexpr double supplySwing = 13.5;                 // ASSUMED  that amplifier on +-15 V
inline constexpr double backOhms = 51.0e3, pinOhms = 3.6e3, shuntOhms = 3.0e3, shuntFarad = 10.0e-6;   // PRINTED  its way back to the resonance amplifier
inline constexpr double knobOhms = 200.0e3;                 // PRINTED  10 V of resonance control through it
// PRINTED  the data sheet's curve of the resonance amplifier's transconductance, read off it: microamperes, microsiemens.
inline constexpr double curve[][2] = { { 0, 0 }, { 15, 218 }, { 20, 286 }, { 25, 350 }, { 30, 417 }, { 35, 477 }, { 40, 532 }, { 50, 648 }, { 60, 748 } };
// Fitted: with that curve as printed it would sing from 6.0 on the knob. The factory's test page says between 7 and 9.5, and nothing
// found so far explains the difference; this puts it in the middle, 8.25. That it then sings as loud as the manual's photograph
// shows was not asked for.
inline constexpr double loopTrim = 0.764;

// The mixer in front of it: an amplifier for each oscillator, without the diodes that would straighten it.
inline constexpr double mixerAmps = 9.4 / 33.0e3 / 5.0;     // DERIVED  PRINTED parts; one control current for five voices, taken as shared evenly
inline constexpr double mixerShare = 0.82;                  // PRINTED  data sheet: how much of it can come out
inline constexpr double sawVolts = 10.0 * 330.0 / 150330.0; // PRINTED  one oscillator's saw at its input, peak to peak
inline double mixer (double volts, double amps = mixerAmps) { return mixerShare * amps * std::tanh (volts / twoVt); }
}

// In amperes into the first stage, in volts behind the output amplifier; everything measured from where it rests.
//
//     dv[i]/dt = -w * (max (in[i] + v[i] * both / 100 k, -limit) + v[i] * both / 1 M)      limit = 62.5 uA * both
//
// in[1] is the mixer's current less the resonance amplifier's, times `both`; in[i] is the stage before through 91 k. A stage is
// straight until its input has nothing left to give, on one side only. The resonance amplifier is the one thing that bends.
struct Current
{
    double swing = current::stageSwing, rail = current::supplySwing;   // the tests take them away

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        smoothing = 1.0 - std::exp (-1.0 / (0.0005 * rate));   // not in the circuit: keeps a jump of either control from clicking
        const double load = 1.0 / current::backOhms + 1.0 / current::pinOhms + 1.0 / current::shuntOhms;
        pinOfOut = current::outGain / current::backOhms / load;
        pinOfCap = 1.0 / current::shuntOhms / load;
        outCoef = 1.0 / (current::outOhms * current::outFarad * rate);
        pinCoef = 1.0 / (current::shuntOhms * current::shuntFarad * rate);
        noiseAmps = std::sqrt (4.0 * 1.380649e-23 * 298.15 / current::feedback * 0.5 * rate);   // or it could never start to sing
        reset();
    }

    void reset()
    {
        for (int i = 0; i < 4; ++i)
            v[i] = term[i] = 0.0;
        outCap = pinCap = before = 0.0;
        cv = cvTarget;
        gm = gmTarget;
        turn();
        noise = {};
    }

    void setCutoffHz (double hz) { cvTarget = std::log2 (std::max (hz, 1.0)); }
    void setResonance (double knob) { setResonanceSiemens (siemens (knob)); }
    void setResonanceSiemens (double conductance) { gmTarget = conductance; }

    // For the instrument, whose modulation arrives at every sample.
    void moveCutoffHz (double hz)
    {
        setCutoffHz (hz);
        cv = cvTarget;
        g = std::tan (pi * std::min ({ hz, current::highestHz, 0.45 * rate }) / rate);
    }

    double process (double amps)
    {
        using namespace current;
        if (std::abs (cvTarget - cv) > 0.0)
        {
            cv = std::abs (cvTarget - cv) < 1.0e-7 ? cvTarget : cv + smoothing * (cvTarget - cv);
            turn();
        }
        gm += smoothing * (gmTarget - gm);

        // Everything before the resonance amplifier's current is known, and the four stages follow from that current one by one. So
        // there is one unknown: the last stage's voltage, with which the current has to agree. It falls where that voltage rises,
        // so there is one answer, and it lies inside the swing.
        const double in = loadOhms * (amps + noiseAmps * noise()), back = loadOhms * gm * twoVt;
        const double atRest = (pinOfCap * pinCap - pinOfOut * outCap) / twoVt, perVolt = pinOfOut / twoVt;
        double c[4], w[4] {}, lo = -swing, hi = swing, y = std::clamp (2.0 * v[3] - before, lo, hi);
        for (int i = 0; i < 4; ++i)
            c[i] = v[i] - term[i];
        before = v[3];
        for (iterations = 1; iterations <= maxIterations; ++iterations)
        {
            const double t = std::tanh (atRest + perVolt * y);
            double x = in - back * t, slope = -back * (1.0 - t * t) * perVolt;
            for (int i = 0; i < 4; ++i)
            {
                w[i] = (c[i] - g * x) / (1.0 + g);
                double per = -g / (1.0 + g);
                if (x + w[i] * (loadOhms / feedback) < -restAmps * loadOhms)
                    w[i] = (c[i] + g * restAmps * loadOhms) / (1.0 + g * (loadOhms / outputOhms)), per = 0.0;
                if (std::abs (w[i]) > swing)
                    w[i] = std::clamp (w[i], -swing, swing), per = 0.0;
                x = w[i] * (loadOhms / coupling);
                slope *= per * (loadOhms / coupling);
            }
            const double off = w[3] - y;
            (off > 0.0 ? lo : hi) = y;
            double next = y - off / (slope * (coupling / loadOhms) - 1.0);
            if (! (next >= lo && next <= hi))
                next = 0.5 * (lo + hi);
            if (std::abs (next - y) < 1.0e-6 || std::abs (off) < 1.0e-9)   // what is left is this step's square
                break;
            y = next;
        }
        for (int i = 0; i < 4; ++i)   // solved, so each stage's half step is what its equation leaves for it; at a limit it stands still
        {
            v[i] = w[i];
            term[i] = std::abs (w[i]) < swing ? c[i] - w[i] : 0.0;
        }

        const double pin = pinOfOut * (v[3] - outCap) + pinOfCap * pinCap;
        const double out = std::clamp (outGain * (v[3] - outCap), -rail, rail);
        outCap += outCoef * (v[3] - outCap);
        pinCap += pinCoef * (pin - pinCap);
        return out;
    }

    int lastIterations() const { return iterations; }

    // The resonance amplifier's transconductance for its knob, 0 to 1.
    static double siemens (double knob)
    {
        using namespace current;
        const double amps = 1.0e6 * 10.0 * std::clamp (knob, 0.0, 1.0) / knobOhms;
        int i = 0;
        while (i < (int) std::size (curve) - 2 && amps > curve[i + 1][0])
            ++i;
        return 1.0e-6 * loopTrim * (curve[i][1] + (amps - curve[i][0]) / (curve[i + 1][0] - curve[i][0]) * (curve[i + 1][1] - curve[i][1]));
    }

    // For signals small enough that nothing bends: volts out per ampere in, for a stage's corner and the resonance amplifier's
    // transconductance. The filter sings at that corner.
    static std::complex<double> response (double hz, double cutoffHz, double gm)
    {
        using namespace current;
        const std::complex<double> s (0.0, 2.0 * pi * hz), pole = 1.0 / (1.0 + std::complex<double> (0.0, hz / std::min (cutoffHz, highestHz)));
        const auto high = s / (s + 1.0 / (outOhms * outFarad)), forward = loadOhms * std::pow (loadOhms / coupling, 3.0) * pole * pole * pole * pole * high * outGain;
        const auto pin = 1.0 / (1.0 / pinOhms + 1.0 / (shuntOhms + 1.0 / (s * shuntFarad)));
        return forward / (1.0 + forward * gm * pin / (pin + backOhms));
    }

    // The knob's place, 0 to 1, from which it sings: the four stages turn the signal right round where each has lost half its power.
    static double singsFrom()
    {
        using namespace current;
        const double pin = 1.0 / (1.0 / pinOhms + 1.0 / shuntOhms), needed = 4.0 / (loadOhms * std::pow (loadOhms / coupling, 3.0) * outGain * pin / (pin + backOhms));
        double lo = 0.0, hi = 1.0;
        for (int i = 0; i < 40; ++i)
        {
            const double x = 0.5 * (lo + hi);
            (siemens (x) < needed ? lo : hi) = x;
        }
        return 0.5 * (lo + hi);
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int maxIterations = 50;

    void turn() { g = std::tan (pi * std::min ({ std::exp2 (cv), current::highestHz, 0.45 * rate }) / rate); }   // pre-warped half step

    double rate = 384000.0, smoothing = 1.0, noiseAmps = 0.0;
    double pinOfOut = 0.0, pinOfCap = 0.0, outCoef = 0.0, pinCoef = 0.0;
    double v[4] {}, term[4] {}, before = 0.0;   // the stages, each one's half step from the last sample, and the last stage a sample earlier
    double outCap = 0.0, pinCap = 0.0, g = 0.0;
    double cv = std::log2 (1000.0), cvTarget = std::log2 (1000.0), gm = 0.0, gmTarget = 0.0;
    int iterations = 0;
    WhiteNoise noise;
};
}
