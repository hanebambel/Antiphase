// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Noise.h"
#include "Overload.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace antiphase
{
// The second low-pass: a transistor ladder with its whole board around it, in volts.
//
// Five pairs of transistors stacked on one tail current, a capacitor across the emitters of each of the upper
// four. A pair's two emitter currents stand in the ratio exp (v / Vt) of the capacitor voltage v across them,
// which gives each rung, exactly for ideal transistors,
//
//     C dv[i]/dt = I[i] / 2 * (tanh (v[i-1] / 2Vt) - tanh (v[i] / 2Vt))
//
// with v[0] the voltage between the two bases of the bottom pair: input on the left, feedback on the right.
// Each pair hands up a little less current than it takes (base currents), so I[i] falls slightly rung by rung.
//
// Around it: the top rung feeds a differential amplifier through two capacitors; the amplifier's collector
// load has a tap; the tap goes back through a capacitor, the EMPHASIS pot and a trimmer to the right base.
// The amplifier is four transistors whose curve is solved from their equations once, at start-up, and kept
// as a table. Everything is in volts and amps of the real board.
//
// Solved like the first filter: trapezoidal rule and Newton's method on the four rung voltages together.
// The three capacitors of the surrounding network are slow (corners under 40 Hz) and are stepped explicitly.
struct Ladder
{
    double closeEnough = 1.0e-6;   // volts: the solver's last step. The tests turn it down.

    void prepare (double sampleRate)
    {
        using namespace circuit;
        rate = sampleRate;
        amplifier();   // builds the table here, not on the audio thread
        smoothing = 1.0 - std::exp (-1.0 / (0.0005 * rate));   // not in the circuit: keeps a jump of either control from clicking
        overload.prepare (rate);
        wire();
        reset();
    }

    void reset()
    {
        for (int i = 0; i < 4; ++i)
            v[i] = term[i] = before[i] = 0.0;
        coupling = filtered = tapCap = ampCap = fedBack = 0.0;
        overload.reset();
        cv = cvTarget;
        res = resTarget;
        update();
        noise = {};
    }

    void setCutoffHz (double hz) { cvTarget = std::log2 (std::max (hz, 1.0)); }
    void setResonance (double amount) { resTarget = std::clamp (amount, 0.0, 1.0); }

    // For the instrument, whose contours and oscillators move the cutoff: there at once, not glided to.
    void moveCutoffHz (double hz)
    {
        setCutoffHz (hz);
        if (std::abs (cv - cvTarget) <= 0.0)
            return;
        cv = cvTarget;
        update();
    }

    // And for its mixer: what stands between the source and the input capacitor, in place of one oscillator's 33 k.
    void setMixOhms (double ohms)
    {
        if (std::abs (mix - ohms) <= 0.0)
            return;
        mix = ohms;
        wire();
        update();
    }

    // The instrument's LOW output patched into its EXTERNAL INPUT, and that input's volume from 0 to 1 (Overload.h).
    // At 0 the input's mixer switch is off and nothing of the loop is there; above, the pre-amplifier's 33 k
    // hangs on the mixer beside the source's.
    void setOverload (double turn)
    {
        const bool was = looped;
        looped = turn > 0.0;
        overload.setAmount (turn);
        if (looped == was)
            return;
        // ponytail: the second 33 k arrives at once, as the instrument's own switch brings it: a step of 0.12 dB
        // in what is playing. Glide `mix` if that is ever heard.
        fedBack = 0.0;
        overload.reset();
        mix = looped ? 0.5 * circuit::ladderRmix : circuit::ladderRmix;
        wire();
        update();
    }

    // Volts on the mixer side of the 33 k in, volts at the output node out (less its resting 3 V).
    double process (double vSource)
    {
        using namespace circuit;
        if (looped)   // two sources through 33 k each are their mean through half of it; the loop's is a sample old
            vSource = 0.5 * (vSource + fedBack);
        coupling += couplingCoef * (vSource - coupling);   // C27
        const double u = inputGain (mix) * (vSource - coupling) + noiseVolts * noise();

        if (std::abs (cvTarget - cv) + std::abs (resTarget - res) > 0.0)
        {
            cv = std::abs (cvTarget - cv) < 1.0e-7 ? cvTarget : cv + smoothing * (cvTarget - cv);
            res = std::abs (resTarget - res) < 1.0e-7 ? resTarget : res + smoothing * (resTarget - res);
            update();
        }

        // With the slow capacitors held, the collector load, the emphasis network and the next stage are plain
        // resistors: the voltage fed back is a straight line in the amplifier's current.
        const double fedBackAtRest = kf * (zt * filtered / ladderR7 + (zt / rf - 1.0) * tapCap);
        const double fedBackPerAmp = -kf * zt * loaded;
        const auto& amp = amplifier();

        double c[4], t[5] {}, w = 0.0;
        Amplifier::Point a {};
        for (int i = 0; i < 4; ++i)
        {
            c[i] = v[i] + term[i];
            const double last = v[i];
            v[i] += last - before[i];   // a first guess: on in the direction it was going
            before[i] = last;
        }

        for (iterations = 1; iterations <= maxIterations; ++iterations)
        {
            w = v[3] - ampCap;
            a = amp.at (w);
            t[0] = std::tanh (base * (u - fedBackAtRest - fedBackPerAmp * a.amps) / twoVt);
            for (int i = 0; i < 4; ++i)
                t[i + 1] = std::tanh (v[i] / twoVt);

            // Residuals f[i] = v[i] - c[i] - g[i] (t[i] - t[i+1]), the top rung's also carrying its load. The
            // Jacobian is bidiagonal plus one corner entry (the bottom pair hears the top rung through the
            // amplifier). Eliminate forwards as d[i] = alpha[i] + beta[i] d[4].
            double alpha[3], beta[3], lower = 0.0;
            for (int i = 0; i < 3; ++i)
            {
                const double f = v[i] - c[i] - g[i] * (t[i] - t[i + 1]);
                const double diag = 1.0 + g[i] * (1.0 - t[i + 1] * t[i + 1]) / twoVt;
                lower = -g[i] * (1.0 - t[i] * t[i]) / twoVt;
                alpha[i] = i == 0 ? -f / diag : (-f - lower * alpha[i - 1]) / diag;
                beta[i] = i == 0 ? lower * base * fedBackPerAmp * a.slope / diag : -lower * beta[i - 1] / diag;
            }
            const double f = v[3] - c[3] - g[3] * (t[3] - t[4]) + ampLoad * w - baseLoad * a.base * (1.0 - t[4]);
            const double diag = 1.0 + g[3] * (1.0 - t[4] * t[4]) / twoVt + ampLoad
                                - baseLoad * (a.baseSlope * (1.0 - t[4]) - a.base * (1.0 - t[4] * t[4]) / twoVt);
            lower = -g[3] * (1.0 - t[3] * t[3]) / twoVt;
            double d[4];
            d[3] = (-f - lower * alpha[2]) / (diag + lower * beta[2]);
            for (int i = 0; i < 3; ++i)
                d[i] = alpha[i] + beta[i] * d[3];

            double biggest = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                v[i] += std::clamp (d[i], -twoVt, twoVt);   // tanh can send a full Newton step far past the answer
                biggest = std::max (biggest, std::abs (d[i]));
            }
            if (biggest < closeEnough)   // each step leaves the square of itself over some 50 mV: under 1e-10 V
            {
                w += d[3];
                a.amps += a.slope * d[3];
                a.base += a.baseSlope * d[3];
                break;
            }
        }

        for (int i = 0; i < 4; ++i)   // solved, so each rung's half step is what its equation leaves for it
            term[i] = v[i] - c[i];

        const double tap = zt * (filtered / ladderR7 + tapCap / rf - loaded * a.amps);
        const double fedBackAmps = (tap - tapCap) / rf;
        filtered += (-filtered / ladderR6 - (filtered - tap) / ladderR7) / (ladderC9 * rate);   // C9
        tapCap += fedBackAmps / (ladderC10 * rate);                                             // C10
        ampCap += (w / ladderRamp - a.base) / (ladderCamp * rate);                              // C5 and C1, as one
        const double out = loaded * (tap - ladderR3 * a.amps);
        if (looped)
            fedBack = overload.process (out);
        return out;
    }

    int lastIterations() const { return iterations; }

    // The same board for signals small enough that every curve is a straight line: volts at the output node per
    // volt at the source, at one frequency, for a dial setting in Hz and a resonance from 0 to 1 (the EMPHASIS
    // knob's 0 to 10).
    static std::complex<double> response (double hz, double dialHz, double resonance)
    {
        const auto p = linear (hz, dialHz, resonance);
        return p.forward / (1.0 - p.loop);
    }

    // The resonance from which that linear board is unstable, which is where the filter starts to sing: the
    // gain once round the loop reaches one at the frequency where the loop turns the signal right round.
    // Above 1 means never: low down, the coupling capacitors in the loop take too much away.
    static double singsFrom (double dialHz)
    {
        const auto gain = [dialHz] (double resonance)
        {
            const double corner = tailAmps (dialHz) / (4.0 * pi * circuit::ladderC * circuit::twoVt);
            double lo = 0.5 * corner, hi = 3.0 * corner;
            for (int i = 0; i < 50; ++i)
            {
                const double x = 0.5 * (lo + hi);
                (linear (x, dialHz, resonance).loop.imag() > 0.0 ? lo : hi) = x;
            }
            return linear (0.5 * (lo + hi), dialHz, resonance).loop.real();
        };
        if (gain (1.0) < 1.0)
            return 2.0;
        double lo = 0.0, hi = 1.0;
        for (int i = 0; i < 40; ++i)
        {
            const double x = 0.5 * (lo + hi);
            (gain (x) < 1.0 ? lo : hi) = x;
        }
        return 0.5 * (lo + hi);
    }

    // The amplifier's table, for the tests: amps drawn from the collector load, and the left input transistor's
    // base current less the right one's, against the voltage between the two inputs.
    static double amplifierAmps (double volts) { return amplifier().rest + amplifier().at (volts).amps; }
    static double amplifierBaseAmps (double volts) { return amplifier().restBase + amplifier().at (volts).base; }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr int maxIterations = 50;

    // ---- the pieces the running filter and the formula share ----
    static double tailAmps (double dialHz)
    {
        using namespace circuit;
        return std::min (ladderAmpsAt440 * std::pow (dialHz / 440.0, ladderScale), ladderMaxAmps);
    }
    static double currentGain (double collectorAmps) { return tis97Gain (collectorAmps); }
    static double emphasisOhms (double turn)
    {
        using namespace circuit;
        return ladderRpot * (std::pow (ladderTaper, 1.0 - turn) - 1.0) / (ladderTaper - 1.0);
    }
    // `mixOhms` is what stands between the source and the input capacitor: one 33 k, or two side by side.
    static double inputGain (double mixOhms = circuit::ladderRmix) { return circuit::ladderRin / (mixOhms + circuit::ladderRin); }
    static double inputOhms (double mixOhms = circuit::ladderRmix) { return mixOhms * inputGain (mixOhms); }
    // What the right base sees looking back into the trimmer, and what the bottom pair's base currents make of
    // that and the input resistors: both bases move a little towards each other.
    static double baseLoss (double tail, double loopOhms, double mixOhms = circuit::ladderRmix)
    {
        using namespace circuit;
        const double behind = (ladderRegenCal + ladderR76) * (loopOhms - ladderRegenCal - ladderR76) / loopOhms;
        return 1.0 / (1.0 + (inputOhms (mixOhms) + behind) * tail / (2.0 * currentGain (0.5 * tail) * twoVt));
    }
    static constexpr double loaded = circuit::ladderRnext / (circuit::ladderRnext + circuit::ladderR3);   // the next stage's share

    struct Linear { std::complex<double> forward, loop; };
    static Linear linear (double hz, double dialHz, double resonance)
    {
        using namespace circuit;
        const std::complex<double> s (0.0, 2.0 * pi * hz);
        const double tail = tailAmps (dialHz), beta = currentGain (0.5 * tail), alpha = beta / (beta + 1.0);
        const double loopOhms = emphasisOhms (std::clamp (resonance, 0.0, 1.0)) + ladderRtrim + ladderR76;
        const auto intoAmp = s * ladderRamp * ladderCamp / (1.0 + s * ladderRamp * ladderCamp);
        std::complex<double> rungs = 1.0;
        double current = tail;
        for (int i = 0; i < 4; ++i)
        {
            current *= alpha;
            const double corner = current / (2.0 * ladderC * twoVt);
            rungs *= corner / (s + corner + (i == 3 ? intoAmp / (2.0 * ladderRamp * ladderC) : 0.0));
        }
        const auto supply = 1.0 / (s * ladderC9 + 1.0 / ladderR6), branch = loopOhms + 1.0 / (s * ladderC10);
        const auto tapOhms = 1.0 / (1.0 / (ladderR7 + supply) + 1.0 / (ladderRnext + ladderR3) + 1.0 / branch);
        const double slope = amplifier().slope, loss = baseLoss (tail, loopOhms);
        const auto coupling = s / (s + 1.0 / (ladderCin * (ladderRmix + ladderRin)));
        return { inputGain() * coupling * loss * rungs * intoAmp * (-loaded * slope) * (loaded * tapOhms + ladderR3),
                 loss * rungs * intoAmp * slope * loaded * tapOhms * (ladderRegenCal + ladderR76) / branch };
    }

    // What depends on the mixer's resistance alone.
    void wire()
    {
        using namespace circuit;
        couplingCoef = 1.0 - std::exp (-1.0 / (ladderCin * (mix + ladderRin) * rate));
        // Johnson noise of the input resistors over the band this rate can carry: without it a silent input
        // would leave the model exactly at rest, and it could never start to sing.
        noiseVolts = std::sqrt (4.0 * 1.380649e-23 * 298.15 * inputOhms (mix) * 0.5 * rate);
    }

    void update()
    {
        using namespace circuit;
        const double tail = tailAmps (std::exp2 (cv)), beta = currentGain (0.5 * tail), alpha = beta / (beta + 1.0);
        double current = tail;
        for (int i = 0; i < 4; ++i)
        {
            current *= alpha;
            g[i] = twoVt * std::tan (std::min (current / (4.0 * ladderC * twoVt * rate), 1.4));   // pre-warped half step
        }
        rf = emphasisOhms (res) + ladderRtrim + ladderR76;
        zt = 1.0 / (1.0 / ladderR7 + 1.0 / (ladderRnext + ladderR3) + 1.0 / rf);
        kf = (ladderRegenCal + ladderR76) / rf;
        base = baseLoss (tail, rf, mix);
        ampLoad = 1.0 / (4.0 * ladderRamp * ladderC * rate);
        baseLoad = 1.0 / (4.0 * ladderC * rate);
    }

    // ---- the output amplifier: Q8 and Q7 on the left, Q6 and Q5 on the right, emitters joined on R26 ----
    struct Amplifier
    {
        static constexpr int half = 400;   // the table runs this many millivolts either way
        struct Point { double amps, slope, base, baseSlope; };

        Amplifier()
        {
            using namespace circuit;
            // At rest: each base behind its 47 k, the load current through R6 as well.
            double nodes[4] = { -0.5, -0.55, -1.15, 3.0 }, b8 = 0.0, b6 = 0.0, supply = ladderSupply;
            Solved r {};
            for (int i = 0; i < 8; ++i)
            {
                r = solve (nodes, b8, b6, supply);
                b8 = -ladderRamp * r.base8;
                b6 = -ladderRamp * r.base6;
                supply = ladderSupply - ladderR6 * r.amps;
            }
            rest = r.amps;
            restBase = r.base8 - r.base6;
            amps[half] = base[half] = 0.0;
            // Then swept around that point, on the load the signal sees: R3 and R7 up to the filtered supply.
            for (int side : { 1, -1 })
            {
                double n[4] = { nodes[0], nodes[1], nodes[2], nodes[3] };
                for (int k = 1; k <= half; ++k)
                {
                    const double w = 0.001 * side * k;
                    const auto p = solve (n, b8 - 0.5 * w, b6 + 0.5 * w, supply);
                    amps[half + side * k] = p.amps - rest;
                    base[half + side * k] = p.base8 - p.base6 - restBase;
                }
            }
            slope = (amps[half + 1] - amps[half - 1]) / 0.002;
        }

        Point at (double volts) const
        {
            const double x = volts * 1000.0 + half;
            const int k = piece (x, 2 * half - 1);   // past either end: the last straight piece, carried on
            const double f = x - k, da = amps[k + 1] - amps[k], db = base[k + 1] - base[k];
            return { amps[k] + f * da, 1000.0 * da, base[k] + f * db, 1000.0 * db };
        }

        double amps[2 * half + 1], base[2 * half + 1];   // both less their values at rest
        double rest = 0.0, restBase = 0.0, slope = 0.0;

    private:
        struct Currents { double collector, base; };
        // Ebers-Moll with the Early effect and the low-current fall of the gain: the subset of ngspice's
        // transistor model the netlist uses (reverse gain 1, its default).
        static Currents transistor (double vbe, double vbc)
        {
            using namespace circuit;
            const double vt = 0.5 * twoVt, forward = std::exp (vbe / vt), reverse = std::exp (vbc / vt);
            return { ladderIs * (forward - reverse) * (1.0 - vbc / ladderVaf) - ladderIs * (reverse - 1.0),
                     ladderIs / ladderBf * (forward - 1.0) + ladderIse * (std::exp (vbe / (ladderNe * vt)) - 1.0) + ladderIs * (reverse - 1.0) };
        }

        struct Solved { double amps, base8, base6; };
        // Kirchhoff at the four inner nodes (Q8's emitter, Q6's emitter, the joined emitters, the output node)
        // for given base voltages, by Newton's method from wherever `nodes` stands.
        static Solved solve (double nodes[4], double b8, double b6, double supply)
        {
            using namespace circuit;
            Solved out {};
            const auto residual = [&] (const double* n, double* f)
            {
                const auto q8 = transistor (b8 - n[0], b8 - n[3]), q7 = transistor (n[0] - n[2], n[0] - n[3]);
                const auto q6 = transistor (b6 - n[1], b6 - ladderSupply), q5 = transistor (n[1] - n[2], n[1] - ladderSupply);
                f[0] = q8.collector + q8.base - q7.base - (n[0] + ladderSupply) / ladderR24;
                f[1] = q6.collector + q6.base - q5.base - (n[1] + ladderSupply) / ladderR20;
                f[2] = q7.collector + q7.base + q5.collector + q5.base - (n[2] + ladderSupply) / ladderR26;
                f[3] = (supply - n[3]) / (ladderR3 + ladderR7) - q7.collector - q8.collector;
                out = { q7.collector + q8.collector, q8.base, q6.base };
            };
            double f[4];
            for (int pass = 0; pass < 200; ++pass)
            {
                double m[4][5];
                residual (nodes, f);
                for (int j = 0; j < 4; ++j)
                {
                    double moved[4] = { nodes[0], nodes[1], nodes[2], nodes[3] }, g[4];
                    moved[j] += 1.0e-7;
                    residual (moved, g);
                    for (int i = 0; i < 4; ++i)
                        m[i][j] = (g[i] - f[i]) / 1.0e-7;
                }
                for (int i = 0; i < 4; ++i)
                    m[i][4] = -f[i];
                for (int col = 0; col < 4; ++col)   // Gauss-Jordan with pivoting
                {
                    int pivot = col;
                    for (int row = col + 1; row < 4; ++row)
                        if (std::abs (m[row][col]) > std::abs (m[pivot][col]))
                            pivot = row;
                    std::swap_ranges (m[col], m[col] + 5, m[pivot]);
                    for (int row = 0; row < 4; ++row)
                        if (row != col)
                        {
                            const double factor = m[row][col] / m[col][col];
                            for (int k = col; k < 5; ++k)
                                m[row][k] -= factor * m[col][k];
                        }
                }
                double biggest = 0.0;
                for (int i = 0; i < 4; ++i)
                {
                    const double step = m[i][4] / m[i][i];
                    nodes[i] += std::clamp (step, -0.05, 0.05);
                    biggest = std::max (biggest, std::abs (step));
                }
                if (biggest < 1.0e-13)
                    break;
            }
            residual (nodes, f);
            return out;
        }
    };

    static const Amplifier& amplifier()
    {
        static const Amplifier table;
        return table;
    }

    double rate = 384000.0, smoothing = 1.0, couplingCoef = 0.0, noiseVolts = 0.0;
    double g[4] {}, rf = 1.0, zt = 1.0, kf = 0.0, base = 1.0, ampLoad = 0.0, baseLoad = 0.0;   // set by update()
    double v[4] {}, term[4] {};          // rung voltages, and each rung's half step from the previous sample
    double before[4] {};                 // the voltages a sample earlier
    double coupling = 0.0, filtered = 0.0, tapCap = 0.0, ampCap = 0.0;   // the slow capacitors, each less its resting voltage
    double cv = std::log2 (1000.0), cvTarget = std::log2 (1000.0), res = 0.0, resTarget = 0.0;
    int iterations = 0;
    WhiteNoise noise;
    Overload overload;
    bool looped = false;
    double mix = circuit::ladderRmix, fedBack = 0.0;   // the mixer's resistance as the filter sees it; what the loop brought back last sample
};
}
