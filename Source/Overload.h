// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace antiphase
{
// Current gain of the board's NPN type at a collector current, as the netlist's transistor has it.
inline double tis97Gain (double collectorAmps)
{
    using namespace circuit;
    return collectorAmps / (collectorAmps / ladderBf + ladderIse * std::pow (collectorAmps / ladderIs, 1.0 / ladderNe));
}

// The way back from the ladder's output to its input when the instrument's LOW output jack is patched into its
// EXTERNAL INPUT: the voltage-controlled amplifier, the output wiring, the input's volume control and its
// pre-amplifier. In volts and amps of the real parts.
//
// The amplifier is three pairs of transistors in a row and has no memory; its curve is worked out from the
// pairs' equations once, at start-up, and kept as a table. It is the loop's limiter: one oscillator at full
// level already takes it most of the way to either end. The pre-amplifier is a pair and a PNP with feedback;
// the PNP's current against the pair's input is a table too, and the feedback is closed sample by sample. The
// five coupling capacitors on the way are slow and are stepped explicitly: together with the filter they decide
// the note the loop sings.
struct Overload
{
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        glide = 1.0 - std::exp (-1.0 / (0.0005 * rate));   // not in the circuit: keeps a turn of the knob from zipping
        amplifier();   // builds both tables here, not on the audio thread
        preamplifier();
        setAmount (turn);
        reset();
    }

    void reset()
    {
        inCap = outCap = potCap = 0.0;
        feedCap = outputCap = output = preamplifier().rest;
        track = trackTarget;
    }

    // EXTERNAL INPUT VOLUME, 0 to 1 of its rotation.
    void setAmount (double newTurn)
    {
        using namespace circuit;
        turn = std::clamp (newTurn, 0.0, 1.0);
        trackTarget = (std::pow (overloadTaper, turn) - 1.0) / (overloadTaper - 1.0);
    }

    // Volts at the filter's output node (less its resting voltage) to volts on the mixer side of the
    // pre-amplifier's 33 k.
    double process (double filterOut) { return preamp (lowJack (filterOut)); }

    // The first half: to the LOW output jack, with MAIN OUTPUT VOLUME full.
    double lowJack (double filterOut)
    {
        using namespace circuit;
        const double signal = (filterOut - inCap) * overloadR34 / (overloadR2 + overloadR34);
        inCap += (filterOut - inCap) / ((overloadR2 + overloadR34) * overloadC6 * rate);   // C6
        const double amps = amplifier().at (signal) - amplifier().rest;
        const double node = (amps + outCap / panelOhms) / (1.0 / overloadR29 + 1.0 / panelOhms);
        const double behind = node - outCap;
        outCap += behind / (panelOhms * overloadC2 * rate);   // C2
        return behind * lowShare;
    }

    // The second half: from the EXTERNAL INPUT jack.
    double preamp (double jack)
    {
        using namespace circuit;
        // The pot: the share of its track under the wiper, and what the wiper sees back into the two halves.
        track += glide * (trackTarget - track);
        const double potOhms = overloadRpot * track * (1.0 - track);
        const double in = (jack * track - potCap) / (potOhms + overloadR78 + preamplifier().inputOhms);
        potCap += in / (overloadC23 * rate);   // C23
        const double plus = in * preamplifier().inputOhms;

        // The PNP's current must be what the output node's three resistors take. Falling in the output
        // voltage, so there is one answer: Newton's method, kept between a low and a high that close in.
        const auto& table = preamplifier();
        const double top = ladderSupply - overloadSaturation;
        const auto short_ = [&] (double p, double& slope)
        {
            const auto f = table.at (plus - feedCap - foot * (p - feedCap));
            slope = -foot * f.slope - takes;
            return f.amps - (p + ladderSupply) / overloadR57 - (p - feedCap) / (overloadR61 + overloadR62) - (p - outputCap) / returnOhms;
        };
        double slope = 0.0, lo = -ladderSupply, hi = top;
        if (short_ (top, slope) >= 0.0)   // more current than the node can take: the PNP is saturated
            output = top;
        else
        {
            output = std::clamp (output, lo, hi);
            for (int i = 0; i < 60; ++i)
            {
                const double g = short_ (output, slope);
                const double move = -g / slope;
                if (std::abs (move) < 1.0e-6)   // the curve is straight between two points of its table: this lands on it
                {
                    output += move;
                    break;
                }
                (g > 0.0 ? lo : hi) = output;
                output = output + move > lo && output + move < hi ? output + move : 0.5 * (lo + hi);
            }
        }
        const double back = output - outputCap;
        feedCap += (output - feedCap) / ((overloadR61 + overloadR62) * overloadC26 * rate);   // C26
        outputCap += back / (returnOhms * overloadC20 * rate);                                // C20
        return back;
    }

    // The amplifier's curve, for the tests: amps in the last transistor's collector against the signal at its
    // input (the volts the input network would put on the first base if the base drew no current).
    static double amplifierAmps (double volts) { return amplifier().at (volts); }

    // The same worked out afresh, for tail currents other than those of an open loudness contour.
    static double amplifierAmps (double volts, double tail1, double tail2, double tail3) { return Amplifier::solve (volts, tail1, tail2, tail3); }

    // What the amplifier's output capacitor sees: 1 k and the volume pot twice over, the main one loaded by the
    // two jacks' resistors; and the LOW jack's share of what arrives behind the capacitor.
    static constexpr double jacks = circuit::overloadRjack + circuit::overloadRshunt;
    static constexpr double mainOhms = circuit::overloadRvolume * jacks / (circuit::overloadRvolume + jacks);
    static constexpr double panelOhms = (circuit::overloadR75 + mainOhms) * (circuit::overloadR75 + circuit::overloadRvolume)
                                        / (2.0 * circuit::overloadR75 + mainOhms + circuit::overloadRvolume);
    static constexpr double lowShare = mainOhms / (circuit::overloadR75 + mainOhms) * circuit::overloadRshunt / jacks;

private:
    // The pre-amplifier's load beyond its output capacitor: its own 33 k and, behind it, the mixer bus. With the
    // other two resistors on its output node, what that node takes per volt. And the feedback divider.
    static constexpr double returnOhms = circuit::ladderRmix + circuit::ladderRmix * circuit::ladderRin / (circuit::ladderRmix + circuit::ladderRin);
    static constexpr double takes = 1.0 / circuit::overloadR57 + 1.0 / (circuit::overloadR61 + circuit::overloadR62) + 1.0 / returnOhms;
    static constexpr double foot = circuit::overloadR62 / (circuit::overloadR61 + circuit::overloadR62);

    static double logistic (double x) { return 1.0 / (1.0 + std::exp (-x)); }

    struct Amplifier
    {
        static constexpr int half = 2000;   // the table runs this many steps of 50 uV either way
        static constexpr double step = 50.0e-6;

        Amplifier()
        {
            for (int k = -half; k <= half; ++k)
                amps[k + half] = solve (step * k);
            rest = amps[half];
        }

        double at (double volts) const
        {
            const double x = std::clamp (volts / step + half, 0.0, 2.0 * half);   // past either end the last value: all the current is on one side
            const int k = piece (x, 2 * half - 1);
            return amps[k] + (x - k) * (amps[k + 1] - amps[k]);
        }

        double amps[2 * half + 1], rest = 0.0;

        // A pair sharing `tail` between its emitters: the collector and base current of the side whose base is
        // `volts` above the other's.
        struct Side { double collector, base; };
        static Side npn (double tail, double share)
        {
            const double emitter = std::max (tail * share, 1.0e-12), gain = tis97Gain (emitter);
            return { emitter * gain / (gain + 1.0), emitter / (gain + 1.0) };
        }

        static double solve (double signal, double tail1 = circuit::overloadTail1, double tail2 = circuit::overloadTail2, double tail3 = circuit::overloadTail3)
        {
            using namespace circuit;
            const double vt = 0.5 * twoVt;
            // First pair: Q16's base behind R34, Q15's straight on the bias.
            double vd = signal;
            Side q16 {}, q15 {};
            for (int i = 0; i < 4; ++i)
            {
                const double share = logistic (vd / vt);
                q16 = npn (tail1, share);
                q15 = npn (tail1, 1.0 - share);
                vd = signal - overloadR34 * q16.base;
            }
            // Second pair, its bases on the first pair's collectors; its own base currents load them a little.
            const double ra = overloadR19 + overloadR14 * overloadBalance1, rb = overloadR19 + overloadR14 * (1.0 - overloadBalance1);
            Side q14 {}, q13 {};
            for (int i = 0; i < 4; ++i)
            {
                const double share = logistic ((-ra * (q16.collector + q14.base) + rb * (q15.collector + q13.base)) / vt);
                q14 = npn (tail2, share);
                q13 = npn (tail2, 1.0 - share);
            }
            // Output pair, PNP, an emitter resistor each: Q17's share of the current by bisection.
            const double rc = overloadR18 + overloadR12 * overloadBalance2, rd = overloadR18 + overloadR12 * (1.0 - overloadBalance2);
            double lo = -1.0, hi = 1.0;
            for (int i = 0; i < 60; ++i)
            {
                const double x = 0.5 * (lo + hi);
                const double e17 = 0.5 * tail3 * (1.0 + x), e12 = 0.5 * tail3 * (1.0 - x);
                const double between = -rc * (q14.collector - e12 / (overloadPnpBf + 1.0)) + rd * (q13.collector - e17 / (overloadPnpBf + 1.0));
                (twoVt * std::atanh (x) + overloadR8 * tail3 * x < between ? lo : hi) = x;
            }
            return 0.5 * tail3 * (1.0 + 0.5 * (lo + hi)) * overloadPnpBf / (overloadPnpBf + 1.0);
        }
    };

    struct Preamplifier
    {
        static constexpr int half = 3000;   // steps of 0.1 mV either way
        static constexpr double step = 1.0e-4;
        struct Point { double amps, slope; };

        Preamplifier()
        {
            using namespace circuit;
            const double vt = 0.5 * twoVt, side = tis97Gain (0.5 * overloadTailPre);
            for (int k = -half; k <= half; ++k)
            {
                // The driven side's collector current flows into R65 and the PNP's base, which sits a diode under +10 V.
                const double into = overloadTailPre * logistic (step * k / vt) * side / (side + 1.0);
                double e = std::min (overloadR65 * into, 0.6);
                for (int i = 0; i < 100; ++i)
                {
                    const double grown = std::exp (e / vt);
                    const double f = e + overloadR65 * overloadPnpIs / overloadPnpBf * (grown - 1.0) - overloadR65 * into;
                    const double move = f / (1.0 + overloadR65 * overloadPnpIs / overloadPnpBf * grown / vt);
                    e -= move;
                    if (std::abs (move) < 1.0e-15)
                        break;
                }
                amps[k + half] = overloadPnpIs * (std::exp (e / vt) - 1.0);
            }
            // At rest nothing flows in the feedback resistor: the inverting input sits at the output's own voltage.
            double lo = -1.0, hi = 1.0;
            for (int i = 0; i < 60; ++i)
            {
                const double p = 0.5 * (lo + hi);
                (at (-p).amps > (p + ladderSupply) / overloadR57 ? lo : hi) = p;
            }
            rest = 0.5 * (lo + hi);
            // The driven base draws its share of the pair's current. Around rest that is a resistor beside R66,
            // made bigger by the feedback, which leaves only a part of the input between the two bases.
            const double share = logistic (-rest / vt), round = foot * at (-rest).slope / takes;
            const double base = (side + 1.0) * vt * (1.0 + round) / (overloadTailPre * share * (1.0 - share));
            inputOhms = overloadR66 * base / (overloadR66 + base);
        }

        Point at (double volts) const
        {
            const double x = std::clamp (volts / step + half, 0.0, 2.0 * half);
            const int k = piece (x, 2 * half - 1);
            const double d = amps[k + 1] - amps[k];
            return { amps[k] + (x - k) * d, d / step };
        }

        double amps[2 * half + 1], rest = 0.0, inputOhms = 0.0;
    };

    static const Amplifier& amplifier()
    {
        static const Amplifier table;
        return table;
    }
    static const Preamplifier& preamplifier()
    {
        static const Preamplifier table;
        return table;
    }

    double rate = 384000.0, glide = 1.0, turn = 0.0, track = 0.0, trackTarget = 0.0;
    double inCap = 0.0, outCap = 0.0, potCap = 0.0;          // C6, C2, C23: each less its resting voltage
    double feedCap = 0.0, outputCap = 0.0, output = 0.0;     // C26, C20 and the pre-amplifier's output node, in volts as they are
};
}
