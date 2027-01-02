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
// The four-pole low-pass inside the voice module, in volts.
//
// Four inverting stages. Each is a transconductance amplifier whose input pin sums the previous stage and
// its own output through 68 k into 560 ohm, charging 240 pF, followed by a unity buffer:
//
//     C dv[i]/dt = -Ibias * tanh (pin[i] / 2Vt)          pin[i] = Rp * (v[i-1] + v[i]) / 68 k
//
// Stage 1's pin also takes the filter input through 10 k and the resonance amplifier's output current:
//
//     pin[1] = Rp1 * (vIn / 10 k + v[1] / 68 k + Ires)   Ires = Ir * tanh (a * (vIn - v[4]) / 2Vt)
//
// The amplifiers are bare differential pairs (no linearising diodes in either chip), hence the tanh.
// Solved with the trapezoidal rule and Newton's method on all four voltages at once, every sample.
struct LowPass
{
    void prepare (double sampleRate)
    {
        using namespace circuit;
        rate = sampleRate;
        rp1 = 1.0 / (1.0 / vcfRin + 1.0 / vcfRf + 1.0 / vcfRs);
        const double rp = 1.0 / (2.0 / vcfRf + 1.0 / vcfRs);
        vs = twoVt * vcfRf / rp;
        // The converter's 700 uA ceiling, as a cutoff; and never so near half the rate that the step blows up.
        maxHz = std::min (vcfMaxBias / (2.0 * pi * vcfC * vs), 0.45 * rate);

        const double load = 1.0 / (1.0 / (vcfRin + rp1) + 1.0 / (vcfRdivTop + vcfRdivBottom));
        couplingCoef = 1.0 - std::exp (-1.0 / (vcfCin * load * rate));
        cvCoef = 1.0 - std::exp (-1.0 / (vcfCvSeconds * rate));
        // Johnson noise of the 10 k input resistor over the band this rate can carry. Without it a silent
        // input would leave the model exactly at rest, and self-oscillation could never start.
        noiseVolts = std::sqrt (4.0 * 1.380649e-23 * 298.15 * vcfRin * 0.5 * rate);
        reset();
    }

    void reset()
    {
        for (int i = 0; i < 4; ++i)
            v[i] = term[i] = before[i] = 0.0;
        coupling = g = 0.0;
        cv = cvTarget;
        ir = irTarget;
        noise = {};
    }

    void setCutoffHz (double hz) { cvTarget = std::log2 (std::max (hz, 1.0)); }
    void setResonance (double amount) { setResonanceAmps (amount * circuit::vcfResonanceMaxAmps); }
    void setResonanceAmps (double amps) { irTarget = amps; }

    double process (double vIn)
    {
        using namespace circuit;

        coupling += couplingCoef * (vIn - coupling);            // the 10 uF coupling capacitor
        const double u = vIn - coupling + noiseVolts * noise();

        ir += cvCoef * (irTarget - ir);                          // not in the circuit: keeps a jump in resonance from clicking
        if (std::abs (cvTarget - cv) > 0.0 || g <= 0.0)
        {
            cv = std::abs (cvTarget - cv) < 1.0e-7 ? cvTarget : cv + cvCoef * (cvTarget - cv);   // control voltage through its RC network
            g = std::tan (pi * std::min (std::exp2 (cv), maxHz) / rate) * vs;   // pre-warped half step, times the stage scale
        }

        const double a = vcfRdivBottom / (vcfRdivTop + vcfRdivBottom) / twoVt, k1 = rp1 / twoVt;
        double c[4], t[4];
        for (int i = 0; i < 4; ++i)
        {
            c[i] = v[i] - term[i];
            const double last = v[i];
            v[i] += last - before[i];   // a first guess: on in the direction it was going
            before[i] = last;
        }

        double moved[4] {};
        for (iterations = 1; iterations <= maxIterations; ++iterations)
        {
            const double tq = std::tanh (a * (dryFeed * u - v[3]));
            t[0] = std::tanh (k1 * (u / vcfRin + v[0] / vcfRf + ir * tq));
            for (int i = 1; i < 4; ++i)
                t[i] = std::tanh ((v[i - 1] + v[i]) / vs);

            // Residuals f[i] = v[i] - c[i] + g t[i]; the Jacobian is bidiagonal plus one corner entry
            // (stage 1 depends on v[4] through the resonance amplifier). Eliminate forwards as d[i] = alpha[i] + beta[i] d[4].
            double alpha[3], beta[3];
            const double s0 = g * (1.0 - t[0] * t[0]) * k1;
            const double a0 = 1.0 + s0 / vcfRf, corner = -s0 * ir * (1.0 - tq * tq) * a;
            alpha[0] = -(v[0] - c[0] + g * t[0]) / a0;
            beta[0] = -corner / a0;
            double lower = 0.0, diag = 1.0;
            for (int i = 1; i < 4; ++i)
            {
                lower = g * (1.0 - t[i] * t[i]) / vs;
                diag = 1.0 + lower;
                if (i < 3)
                {
                    alpha[i] = (-(v[i] - c[i] + g * t[i]) - lower * alpha[i - 1]) / diag;
                    beta[i] = -lower * beta[i - 1] / diag;
                }
            }
            double d[4];
            d[3] = (-(v[3] - c[3] + g * t[3]) - lower * alpha[2]) / (diag + lower * beta[2]);
            for (int i = 0; i < 3; ++i)
                d[i] = alpha[i] + beta[i] * d[3];

            double biggest = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                double move = std::clamp (d[i], -vs, vs);   // tanh can send a full Newton step far past the answer
                if (iterations > 6 && move * moved[i] < 0.0 && std::abs (move) > 0.25 * std::abs (moved[i]))
                    move *= 0.5;   // wide open and singing, whole steps can go to and fro round the answer for ever
                moved[i] = move;
                v[i] += move;
                biggest = std::max (biggest, std::abs (d[i]));
            }
            if (biggest < 1.0e-5)   // each step leaves the square of itself over a few volts: under 1e-10 V
                break;
        }

        // Solved, so each stage's half step is what its equation leaves for it.
        for (int i = 0; i < 4; ++i)
            term[i] = c[i] - v[i];

        // The buffers cannot swing past about 10 V either way.
        if (std::max ({ std::abs (v[0]), std::abs (v[1]), std::abs (v[2]), std::abs (v[3]) }) > vcfSwing)
        {
            for (int i = 0; i < 4; ++i)
                v[i] = std::clamp (v[i], -vcfSwing, vcfSwing);
            term[0] = g * std::tanh (k1 * (u / vcfRin + v[0] / vcfRf + ir * std::tanh (a * (dryFeed * u - v[3]))));
            for (int i = 1; i < 4; ++i)
                term[i] = g * std::tanh ((v[i - 1] + v[i]) / vs);
        }
        return v[3];
    }

    int lastIterations() const { return iterations; }

    // How much of the input the resonance amplifier gets against how much of the output. One where both of its
    // dividers are the same; the older instruments' schematics print 47 k against 100 k.
    double dryFeed = 1.0;

    // The same circuit for signals small enough that every tanh is a straight line: volts out per volt in at
    // one frequency, for a stage corner frequency and a resonance amount from 0 to 1. With G the three later
    // stages and G1 the first (its corner a little lower: the 10 k input resistor loads its pin), and q the
    // gain once round the loop:   H = coupling * (68 k / 10 k + q) * G1 G^3 / (1 + q G1 G^3)
    static std::complex<double> response (double hz, double cutoffHz, double resonance)
    {
        using namespace circuit;
        const double load = 1.0 / (1.0 / (vcfRin + firstStageLoad()) + 1.0 / (vcfRdivTop + vcfRdivBottom));
        const std::complex<double> s (0.0, hz), coupling = s / (s + 1.0 / (2.0 * pi * vcfCin * load));
        const auto stage = 1.0 / (1.0 + s / cutoffHz), chain = stage * stage * stage / (1.0 + s / (cutoffHz * firstStageRatio()));
        const double q = resonance * loopGainAtMaximum();
        return coupling * (vcfRf / vcfRin + q) * chain / (1.0 + q * chain);
    }

    // The resonance amount from which that linear circuit is unstable, which is where the filter starts to sing
    // by itself: the loop's gain reaches one at the frequency where its four stages turn the signal right round.
    static double singsFrom()
    {
        double lo = 0.5, hi = 2.0;   // frequency over stage corner; the four phase lags add up to half a turn in between
        for (int i = 0; i < 60; ++i)
        {
            const double x = 0.5 * (lo + hi);
            (std::atan (x / firstStageRatio()) + 3.0 * std::atan (x) < pi ? lo : hi) = x;
        }
        const double x = 0.5 * (lo + hi), x1 = x / firstStageRatio();
        return std::sqrt (1.0 + x1 * x1) * std::pow (1.0 + x * x, 1.5) / loopGainAtMaximum();
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int maxIterations = 50;

    static double firstStageLoad() { using namespace circuit; return 1.0 / (1.0 / vcfRin + 1.0 / vcfRf + 1.0 / vcfRs); }
    static double firstStageRatio() { using namespace circuit; return firstStageLoad() * (2.0 / vcfRf + 1.0 / vcfRs); }
    static double loopGainAtMaximum()
    {
        using namespace circuit;
        return vcfRf * vcfResonanceMaxAmps * vcfRdivBottom / (vcfRdivTop + vcfRdivBottom) / twoVt;
    }

    double rate = 384000.0, rp1 = 0.0, vs = 1.0, maxHz = 20000.0;
    double couplingCoef = 0.0, cvCoef = 1.0, noiseVolts = 0.0;
    double v[4] {}, term[4] {};          // stage outputs, and each stage's half step from the previous sample
    double before[4] {};                 // the outputs a sample earlier
    double coupling = 0.0, g = 0.0;
    double cv = std::log2 (1000.0), cvTarget = std::log2 (1000.0), ir = 0.0, irTarget = 0.0;
    int iterations = 0;
    WhiteNoise noise;
};
}
