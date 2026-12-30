// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>

namespace antiphase
{
// Saturation, one channel, in samples of full scale. No circuit stands behind it: the rule was found by sending
// signals through an existing plugin and looking at what came back (docs/scorecard.md). It is one curve applied to
// each sample by itself. Up to full scale it is a polynomial that starts steeper than the straight line and meets it
// again at full scale, so quiet and middling levels come up and the peaks stay; from there to twice full scale it
// folds back down to nothing. In three bands, each goes through the same curve and the three are added.
struct Saturation
{
    void prepare (double sampleRate)
    {
        const double pi = 3.14159265358979323846;
        low = std::tan (pi * 240.0 / sampleRate);
        high = std::tan (pi * 2400.0 / sampleRate);
        glide = 1.0 - std::exp (-1.0 / (0.005 * sampleRate));
        reset();
    }

    void reset()
    {
        now = target;
        underLow = underHigh = 0.0;
    }

    // Decibels, 0 to 1, -50 to 50, decibels.
    void set (double inputDb, double amount, double curve, double outputDb, bool clipAtFullScale, bool threeBands)
    {
        target = { std::pow (10.0, inputDb / 20.0), std::clamp (amount, 0.0, 1.0), std::clamp (curve / 100.0, -0.5, 0.5), std::pow (10.0, outputDb / 20.0) };
        limit = clipAtFullScale ? 1.0 : 2.0;
        bands = threeBands;
    }

    double process (double sample)
    {
        now.input += glide * (target.input - now.input);
        now.amount += glide * (target.amount - now.amount);
        now.bend += glide * (target.bend - now.bend);
        now.output += glide * (target.output - now.output);

        const double x = std::clamp (sample * now.input, -limit, limit);
        const double lows = pass (x, low, underLow), rest = pass (x, high, underHigh);   // these run in one band too, ready for the switch
        double wet = 0.0;
        if (bands)
        {
            // Two first-order filters, 240 Hz and 2.4 kHz, and what is between them. That middle one goes through
            // the curve as a high-pass and a low-pass in a row would give it, a little louder than its share of the
            // sum, and is taken back by as much.
            const double share = 1.0 - low / high;
            wet = shape (lows) + share * shape ((rest - lows) / share) + shape (x - rest);
        }
        else
            wet = shape (x);
        return now.output * (x + now.amount * (wet - x));
    }

private:
    double shape (double x) const
    {
        const double a = std::abs (x), t = now.bend;
        if (a >= 2.0)   // a band can be there though the whole is not
            return 0.0;
        const double y = a > 1.0 ? a * (2.0 - a)
                                 : a * (1.5 + t + a * (-(1.0 + 28.0 * t + 4.0 * t * t) / 16.0 + a * ((4.0 * t * t + 4.0 * t - 3.0) / 8.0 - a * (1.0 - 2.0 * t) * (1.0 - 2.0 * t) / 16.0)));
        return std::copysign (y, x);
    }

    static double pass (double x, double g, double& held)   // a first-order low-pass by the trapezoidal rule
    {
        const double step = (x - held) * g / (1.0 + g), y = held + step;
        held = y + step;
        return y;
    }

    struct Knobs { double input = 1.0, amount = 0.5, bend = 0.0, output = 1.0; };
    Knobs target, now;
    double limit = 1.0, low = 0.0, high = 1.0, glide = 1.0;
    bool bands = false;
    double underLow = 0.0, underHigh = 0.0;
};
}
