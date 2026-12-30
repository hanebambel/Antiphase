// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Overload.h"

namespace antiphase
{
// The transistor-ladder instrument's amplifier with its loudness contour moving: the same three pairs as in
// Overload.h, whose first pair's tail current the contour sets. No memory, so a table over the contour and the
// signal, filled at start-up. Volts of contour and of signal in, amps in the last transistor's collector out.
struct Loudness
{
    static double amps (double contour, double signal) { return table().at (contour, signal); }

    // The first pair's tail current: a transistor with 6.8 k and 270 k at its emitter and 68 k at its base.
    static double tail (double contour)
    {
        double lo = 0.0, hi = ceiling;
        for (int i = 0; i < 50; ++i)
        {
            const double amps = 0.5 * (lo + hi), gain = tis97Gain (std::max (amps, 1.0e-12));
            const double emitter = (amps * (1.0 + 1.0 / gain) - 10.0 / 270.0e3) / (1.0 / 6.8e3 + 1.0 / 270.0e3);   // PRINTED parts, here and below
            const double junction = 0.5 * circuit::twoVt * std::log1p (amps / circuit::ladderIs);
            (emitter + junction + 68.0e3 * amps / gain < contour ? lo : hi) = amps;
        }
        return 0.5 * (lo + hi);
    }

private:
    static constexpr double ceiling = 0.556e-3;          // DERIVED  from there the transistor is saturated (spice/vca_contour.cir)
    static constexpr int tails = 32, half = 400, contours = 1200;
    static constexpr double step = 250.0e-6, contourStep = 0.005, lowest = -0.5;

    struct Table
    {
        Table()
        {
            for (int i = 0; i <= contours; ++i)
                position[i] = tails * tail (lowest + contourStep * i) / ceiling;
            for (int t = 0; t <= tails; ++t)
            {
                // What the first pair takes changes the supply of the other two a little: DERIVED, straight lines through the netlist's.
                const double first = ceiling * t / tails, second = 1.42699e-3 - 0.0785 * first, third = 9.38788e-3 + 1.01848 * first;
                for (int k = -half; k <= half; ++k)
                    curve[t][k + half] = Overload::amplifierAmps (step * k, first, second, third);
            }
        }

        double at (double contour, double signal) const
        {
            const double c = std::clamp ((contour - lowest) / contourStep, 0.0, contours - 1.0e-6), s = std::clamp (signal / step + half, 0.0, 2.0 * half - 1.0e-6);
            const int i = piece (c, contours - 1), k = piece (s, 2 * half - 1);
            const double p = std::min (position[i] + (c - i) * (position[i + 1] - position[i]), tails - 1.0e-6), x = s - k;
            const int t = piece (p, tails - 1);
            const auto along = [&] (const double* row) { return row[k] + x * (row[k + 1] - row[k]); };
            const double low = along (curve[t]);
            return low + (p - t) * (along (curve[t + 1]) - low);
        }

        double position[contours + 1], curve[tails + 1][2 * half + 1];
    };

    static const Table& table()
    {
        static const Table filled;
        return filled;
    }
};
}
