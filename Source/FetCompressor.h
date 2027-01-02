// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>

namespace antiphase
{
// The compressor's second model: a field-effect transistor pulls the signal down behind a resistor, an amplifier makes up for
// it, and what leaves the amplifier decides how hard the transistor pulls. The loop answers within microseconds, so there is no
// sample of delay in it: every sample is solved for the one current that charges the timing capacitor.
// The amplifiers are straight lines with an end, read from ngspice, which has every part of them (spice/fet_core.inc).
// The tags mean what they mean in Circuit.h; here PRINTED is the factory's drawing, revision E.
// ponytail: from the input transformer's foot to the output control, no more. Both transformers and the line amplifier are left
// out: nobody prints what the output transformer is, and it sits inside that amplifier's feedback.
namespace fet
{
inline constexpr double fullScaleVolts = 0.6;               // ASSUMED  a full-scale sine's peak at the 27 k with INPUT at 0: 20:1 starts at -18 dB
inline constexpr double pinch = -1.35, idss = 2.4e-3;       // ASSUMED  the factory picked these by hand: with these its four ratio tests pass
inline constexpr double beta = idss / (pinch * pinch);
// At the transistor's drain, source and gate and behind the amplifier: so much per volt in, and so much per ampere it takes.
inline constexpr double drain = 0.95376, drainOhms = 25751.0;       // DERIVED  ngspice, 700 Hz, as the next four
inline constexpr double source = 0.49212, sourceOhms = 89.6;        // of the drain's volts, and of its own current
inline constexpr double back = 1.50447, backOhms = 91.0;            // what is fed back; half of it reaches the gate
inline constexpr double gain = 20.407, gainOhms = 3450.0;
inline constexpr double endLow = -4.0, endHigh = 6.73;              // DERIVED  where the amplifier ends, about its rest
inline constexpr double restGain = 17.2;                            // DERIVED  all of it, with the 1 dB that is always gone
inline constexpr double upper = 8.8437, lower = -9.0361;            // DERIVED  the side chain, which has the signal twice, once turned over
inline constexpr double upperEnds[2] = { -10.13, 9.01 }, lowerEnds[2] = { -9.79, 10.26 }, upperOhms = 49.5, lowerOhms = 88.9;
inline constexpr double diodeAmps = 2.78e-10, diodeVolts = 1.71 * 0.025865;          // BORROWED  a fit to measured parts
inline constexpr double timingFarad = 0.22e-6, holdFarad = 6.8e-6, holdOhms = 47.0e3, gateOhms = 4.4e6;   // PRINTED
inline constexpr double attackOhm = 470.0, attackPot = 25.0e3, attackFarad = 0.022e-6;                    // PRINTED
inline constexpr double releaseLeast = 256.17e3, releaseMost = 5.0e6;                                     // PRINTED  5 M beside 270 k, and 5 M
inline constexpr double outHz = 1.2, sideHz = 1.3;                  // DERIVED  1 uF each, into what follows
inline constexpr double attackUs[2] = { 20.0, 800.0 };              // PRINTED  what the maker says of the knob's two ends
inline constexpr double releaseMs[2] = { 56.0, 1100.0 };            // DERIVED  of the parts; the maker says 50 to 1100
// A button sets how much the side chain hears and how far its diodes are held off. All four at once also pull the
// transistor's bias down, which one alone does not. DERIVED: ngspice, bias set by the factory's rule, 1 dB gone at rest.
struct Button { double bias, held, heard; };
inline constexpr Button buttons[5] = { { -1.34655, -1.65713, 0.110419 }, { -1.34650, -2.63016, 0.197496 }, { -1.34646, -3.78945, 0.296255 },
                                       { -1.34641, -6.89463, 0.508300 }, { -2.55135, -3.22868, 0.343398 } };
}

struct FetCompressor
{
    struct Settings
    {
        double inputDb = 0.0;
        int button = 0;   // 4, 8, 12, 20 to one, and all of them
        double attackUs = 200.0, releaseMs = 300.0, outputDb = 0.0;
    };

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        smoothing = 1.0 - std::exp (-1.0 / (0.005 * rate));   // not in the circuit: keeps the two level knobs from zipping
        outSlip = 1.0 - std::exp (-6.283185307179586 * fet::outHz / rate);
        sideSlip = 1.0 - std::exp (-6.283185307179586 * fet::sideHz / rate);
        set (settings);
        reset();
    }

    // As it stands after a long silence.
    void reset()
    {
        control = slow = now.bias;
        early = last = held[0] = held[1] = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            out[ch] = side[ch] = 0.0;
        input = inputTarget;
        output = outputTarget;
        deepest = 2.0 * now.bias;
    }

    void set (const Settings& s)
    {
        using namespace fet;
        settings = s;
        now = buttons[std::clamp (s.button, 0, 4)];
        inputTarget = std::pow (10.0, s.inputDb / 20.0);
        outputTarget = std::pow (10.0, s.outputDb / 20.0) / restGain;
        charge = 1.0 / (rate * timingFarad);
        // The attack pot's wiper: one part of it beside the 470 ohms and the small capacitor, the other behind them.
        const double after = attackPot * std::clamp ((s.attackUs - attackUs[0]) / (attackUs[1] - attackUs[0]), 0.0, 1.0), beside = attackPot - after + 1.0e-3;
        earlySiemens = attackFarad * rate;
        const double both = earlySiemens + 1.0 / attackOhm + 1.0 / beside;
        earlyKeeps = earlySiemens / both;
        earlyOhms = 1.0 / both;
        path = charge + after + earlyOhms + 1.0;   // the last is the diode's own
        release = 1.0 / std::clamp (1.0e-3 * s.releaseMs / timingFarad, releaseLeast, releaseMost);
    }

    // A full-scale sine's volts at the 27 k in; the same out as long as it leaves them alone.
    void process (double& left, double& right)
    {
        using namespace fet;
        input += smoothing * (inputTarget - input);
        output += smoothing * (outputTarget - output);
        const double in[2] = { std::clamp (input * left, -20.0, 20.0), std::clamp (input * right, -20.0, 20.0) };
        const double before = control + charge * ((now.bias - control) * release - (control - slow) / gateOhms);
        const double foot = before + earlyKeeps * early;   // where the diodes' far end stands with no current

        Side s = listen (in, before);
        double amps = 0.0;
        if (s.volts - foot > 0.2)   // else they pass nothing to speak of
        {
            // Newton on the current. The diode's logarithm makes the function convex and falling, so from below it cannot overshoot;
            // from above it might land under zero, hence the tenth.
            // The last sample's current is the better guess when there was one.
            amps = last > 1.0e-7 ? last : std::max ((s.volts - foot - 0.5) / (path + s.ohms - s.slope * charge), 1.0e-7);
            for (int n = 0; n < 20; ++n)
            {
                s = listen (in, before + charge * amps);
                const double off = s.volts - foot - (path + s.ohms) * amps - diodeVolts * std::log1p (amps / diodeAmps);
                const double next = std::max (amps - off / (s.slope * charge - path - s.ohms - diodeVolts / (amps + diodeAmps)), 0.1 * amps);
                const bool there = std::abs (next - amps) < 1.0e-4 * next + 1.0e-10;
                amps = next;
                if (there)
                    break;
            }
        }
        last = amps;
        control = before + charge * amps;
        early = earlyKeeps * early + earlyOhms * amps;
        slow += charge / gateOhms * (control - slow);   // 0.22 uF from the feedback to the gate: a second behind
        deepest = std::max (deepest, control + slow);

        if (amps > 0.0)   // else it is what was heard already
            s = listen (in, control);
        const double upperSide = std::clamp (upper * s.heard, upperEnds[0], upperEnds[1]), lowerSide = std::clamp (lower * s.heard, lowerEnds[0], lowerEnds[1]);
        held[0] += ((s.isLower ? 0.0 : amps) + (upperSide - held[0]) / holdOhms) / (holdFarad * rate);
        held[1] += ((s.isLower ? amps : 0.0) + (lowerSide - held[1]) / holdOhms) / (holdFarad * rate);
        double* const io[2] = { &left, &right };
        for (int ch = 0; ch < 2; ++ch)
        {
            out[ch] += outSlip * (behind[ch] - out[ch]);
            const double y = behind[ch] - out[ch];
            side[ch] += sideSlip * (y - side[ch]);
            *io[ch] = output * y;
        }
    }

    double controlVolts() const { return control; }

    // By how many decibels it has turned down at the most since this was last asked, as a negative number. The 1 dB that is gone at rest does not count.
    double takeReductionDb()
    {
        const double most = std::exchange (deepest, control + slow);
        return std::min (0.0, 20.0 * std::log10 (load (2.0 * now.bias) / load (most)));
    }

private:
    struct Side { double volts, slope, ohms, heard; bool isLower; };

    // What the two amplifiers make of the input with this control voltage: the higher of the two halves of the louder side, its
    // slope over the control voltage, and what it lets the diode feel.
    // ponytail: a gate that conducts only stops there. After 40 dB too much the first tenth of a second is up to 7 dB off; give
    // `slow` and `control` its current if that is ever heard.
    // ASSUMED: the louder side leads both. In the hardware a cable joins two units' control lines, which settles at the same.
    Side listen (const double (&in)[2], double volts)
    {
        using namespace fet;
        const double open = std::min (volts + slow, 1.0) - 2.0 * pinch;   // the gate begins to conduct half a volt over the source
        Side s { -1.0e9, 0.0, 0.0, 0.0, false };
        double loudest = -1.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            double slope = 0.0;
            const double amps = cell (in[ch], open, slope), y = gain * drain * in[ch] - (gain * drainOhms + gainOhms) * amps;
            behind[ch] = std::clamp (y, endLow, endHigh);
            slope *= y > endLow && y < endHigh ? -(gain * drainOhms + gainOhms) : 0.0;
            const double heard = now.heard * (behind[ch] - out[ch] - side[ch]);
            const double a = std::clamp (upper * heard, upperEnds[0], upperEnds[1]) + now.held - held[0];
            const double b = std::clamp (lower * heard, lowerEnds[0], lowerEnds[1]) + now.held - held[1];
            const double falls = std::min (0.0, now.heard * slope * (b > a ? lower : upper));
            if (std::max (a, b) > s.volts)
                s.volts = std::max (a, b), s.slope = falls, s.ohms = b > a ? lowerOhms : upperOhms, s.isLower = b > a;
            if (std::abs (heard) > loudest)
                loudest = std::abs (heard), s.heard = heard;
        }
        return s;
    }

    // The transistor's current and its slope over the control voltage. Below pinch-off at both ends it is the square law's
    // beta v (2 (vgs - vp) - v), which with half of the feedback on the gate is beta (d0 - d1 i) (q0 - q1 i), a quadratic;
    // with one end pinched off beta w^2, another; with both nothing.
    static double cell (double in, double open, double& slope)
    {
        using namespace fet;
        constexpr double tilt = back - 1.0 - source, d1 = (1.0 - source) * drainOhms + sourceOhms, q1 = tilt * drainOhms + backOhms + sourceOhms;
        const double d0 = (1.0 - source) * drain * in, q0 = open + tilt * drain * in;
        const double b = 1.0 + beta * (d0 * q1 + d1 * q0), c = beta * d0 * q0, under = b * b - 4.0 * beta * d1 * q1 * c;
        if (b > 0.0 && under > 0.0)
        {
            const double i = 2.0 * c / (b + std::sqrt (under)), v = d0 - d1 * i, q = q0 - q1 * i;
            if (q >= std::abs (v))
            {
                slope = beta * v / (1.0 + beta * (v * q1 + q * d1));
                return i;
            }
        }
        const double sign = d0 < 0.0 ? -1.0 : 1.0, w0 = 0.5 * (q0 + sign * d0), w1 = 0.5 * (sign * q1 + d1);
        slope = 0.0;
        if (w0 <= 0.0)
            return 0.0;
        const double z = 1.0 + 2.0 * beta * w0 * w1;
        const double i = 2.0 * beta * w0 * w0 / (z + std::sqrt (z * z - 4.0 * beta * beta * w0 * w0 * w1 * w1)), w = w0 - w1 * i;
        slope = sign * beta * w / (1.0 + 2.0 * beta * w * w1);
        return sign * i;
    }

    // How many times smaller a small signal is than without the transistor.
    static double load (double bothVolts)
    {
        return 1.0 + fet::beta * std::max (0.0, std::min (bothVolts, 1.0) - 2.0 * fet::pinch) * ((1.0 - fet::source) * fet::drainOhms + fet::sourceOhms);
    }

    double rate = 384000.0;
    Settings settings;
    fet::Button now = fet::buttons[0];
    double smoothing = 1.0, outSlip = 0.0, sideSlip = 0.0, inputTarget = 1.0, outputTarget = 1.0, input = 1.0, output = 1.0;
    double charge = 0.0, path = 1.0, release = 0.0, earlySiemens = 0.0, earlyKeeps = 0.0, earlyOhms = 0.0;
    double control = 0.0, slow = 0.0, early = 0.0, last = 0.0, held[2] {}, out[2] {}, side[2] {}, behind[2] {}, deepest = 0.0;
};
}
