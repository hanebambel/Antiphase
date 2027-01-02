// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace antiphase
{
// One stage of the folder, with 100 k back: nothing comes out below `from` volts, `slope` amperes a volt above.
struct FoldCell
{
    double from, slope;
    constexpr FoldCell (double in, double to, double way) : from (6.0 * in / 100.0e3), slope (way / in / (1.0 / in + 1.0 / 100.0e3 + 1.0 / to) / to) {}
};

// A sine that is folded over on itself, after the maker's drawings B2590-2A, -3A and -4A (11/78); what was read from them and
// what had to be assumed is in docs/scorecard.md. Volts, amperes and seconds; what comes out counts 2.5 V as one.
//
//   triangle > sine > + offset > folder > limiter > + > out
//                 \ > + ramps made of the triangle > /
//
// Taken as ideal: the op-amps, and the transistors that make the sine and turn TIMBRE up. The vactrols here follow at once.
template <class T> struct Folder
{
    T phase {};
    T folder {}, low {};   // the last sample of the two ways, in volts
    T lastSine {}, pending {}, middle {}, dulled {}, into {}, areaNow {}, standing {}, rolled {};   // what its capacitors hold, and what the sample before was
    bool fresh = true;

    // `step`: periods a sample, over nought and under a half. `seconds`: a sample. The knobs 0 to 1. Waves: shaped, sine, square.
    [[gnu::always_inline]] T next (int wave, T step, double seconds, T timbre, T symmetry, T order)
    {
        const T from = phase;
        phase += step;
        const auto over = phase >= 1.0;
        const auto half = (from < 0.5) && (phase >= 0.5);
        phase = over ? phase - 1.0 : phase;
        const auto rising = phase < 0.5;
        const T triangle = 1.0 - 4.0 * __builtin_elementwise_abs (phase - 0.5);   // -1 to 1 and back
        const T sine = sineVolts * quarter (triangle), sineWas = lastSine;
        lastSine = sine;
        if (wave == 1)
            return sine * unit;

        const T since = (over ? phase : half ? phase - 0.5 : T {}) / step;   // samples since the corner of the triangle
        const auto smooth = [&] (T value, T atEnd, T atHalf)   // a jump goes over two samples, and all of it comes one late
        {
            const T size = over ? atEnd : half ? atHalf : T {};
            const T out = pending + 0.5 * size * since * since;
            pending = value - 0.5 * size * (1.0 - since) * (1.0 - since);
            return out;
        };
        if (wave == 2)
        {
            if (fresh) pending = rising ? fill (sineVolts) : fill (-sineVolts), fresh = false;
            return unit * smooth (rising ? fill (sineVolts) : fill (-sineVolts), fill (2.0 * sineVolts), fill (-2.0 * sineVolts));
        }

        // The ramps: the triangle less two diodes, turned over by the square; then, while the triangle is above nought, `turned` as
        // far as SYMMETRY says, by a vactrol in a bridge.
        const T volts = coreVolts * triangle, past = __builtin_elementwise_abs (volts) - diode, x = past > 0.0 ? __builtin_elementwise_copysign (past, volts) : T {};
        const T amps = 15.0 / 49.9e3 - 13.0 / 68.0e3 * symmetry, across = 20.0e3 * amps, lack = positive ((15.0 - across) / 30.1e3 - amps);
        const T turned = 3.0 * across / (across + 18.0e3 * lack) - 2.0;
        const T value = x * (rising ? fill (up) : fill (-down)) * (triangle > 0.0 ? turned : fill (1.0)), top = fill ((coreVolts - diode) * (up + down));
        if (fresh) pending = value;
        const T ramp = smooth (value, -top, -top * turned);

        // TIMBRE lets them in beside the sine, through a vactrol whose lamp is dark for the first sixth of the knob.
        const T lamp = 8.3 * clamp ((timbre - 0.17) / 0.83, 0.0, 1.0), through = 47.6e-6 * lamp * (1.0 - 0.0155 * lamp);
        const T share = through / (through + 1.0 / 22.0e3), stores = fill (2.0e-9 / seconds);
        if (fresh) middle = ramp;
        middle = (middle * stores + ramp * through + sineWas * share / 22.0e3) / (stores + through + (1.0 + share) / 22.0e3);
        const T mixed = sineWas + share * (middle - sineWas);
        low = mixed + 12.0 / 22.0 * (mixed - sineWas);

        // The folder. Between two samples the sine is taken as a straight line, and the mean of what the folder makes of it is exact.
        const double dulls = seconds / (seconds + 33.0e3 * 470.0e-12);
        const T all = drive (timbre), aside = shift (timbre, symmetry);
        if constexpr (std::is_same_v<T, double>)   // only started one at a time
        {
            if (fresh)
            {
                const T quick = 6.283185307179586 * 33.0e3 * 470.0e-12 * step / seconds, sure = straight * sineVolts, reach = sure + (all - sure) / std::sqrt (1.0 + quick * quick);
                dulled = sine, into = reach / sineVolts * sine + aside, areaNow = area (into), standing = 0.0;
                for (int i = 0; i < 32; ++i) standing += folded (reach * quarter ((i + 0.5) / 16.0 - 1.0) + aside) / 32.0;   // a round of it
            }
        }
        dulled += dulls * (sine - dulled);
        const T was = into, areaWas = areaNow;
        into = (straight * sine + (all / sineVolts - straight) * dulled) + aside;
        areaNow = area (into);
        const T apart = into - was;
        const auto close = __builtin_elementwise_abs (apart) <= 1.0e-6;
        T folds = (areaNow - areaWas) / (close ? fill (1.0) : apart);
        if (any (close)) folds = close ? folded (0.5 * (into + was)) : folds;
        standing += seconds / (0.11 + seconds) * (folds - standing);                // 10 uF, and about 11 k round it
        const T beside = fresh ? T {} : 100.0e-12 * (sine - sineWas) / seconds;   // a small capacitor past the folder keeps the top
        if (fresh) folder = clamp ((standing - folds) * 1.2e6, -knee, knee);
        stop (standing - folds + beside, seconds);

        const T share2 = clamp (0.5 + 1.22 * (order - 0.5), 0.0, 1.0), both = low + share2 * (folder - low);   // a pair of transistors
        if (fresh) rolled = both;
        rolled += dulls * (both - rolled);                                                // 33 k and 470 pF again
        fresh = false;
        return unit * rolled;
    }

    void rest() { fresh = true; }   // what its capacitors hold is made up anew

    // How far the sine is driven into the folder, and how far it is pushed aside, in volts.
    static T drive (T timbre) { return 0.43 + 5.33 * timbre; }
    static T shift (T timbre, T symmetry) { return -0.622 * (1.0 - symmetry) * (10.0 * timbre < 1.0 ? 10.0 * timbre : fill (1.0)); }

    // Volts in, amperes out. Five inverting stages on 6 V: nothing comes out of one until it can't follow any more.
    static T folded (T v)
    {
        const T a = __builtin_elementwise_abs (v);
        T sum = -a / 240.0e3;
        for (const auto& c : cells) sum += c.slope * positive (a - c.from);
        return v < 0.0 ? -sum : sum;
    }
    static T area (T v)   // what `folded` is the slope of
    {
        const T a = __builtin_elementwise_abs (v);
        T sum = -0.5 / 240.0e3 * v * v;
        for (const auto& c : cells) { const T over = positive (a - c.from); sum += 0.5 * c.slope * over * over; }
        return sum;
    }

    // The amplifier behind it: 1.2 M and 100 pF, and a ring of diodes round a Zener that lets no more than 2.3 V or so across.
    T stop (T amps, double seconds)
    {
        const double stores = 100.0e-12 / seconds, all = stores + 1.0 / 1.2e6;
        const T in = stores * folder + amps, open = in / all;
        T v = __builtin_elementwise_abs (open);
        if (any (v > 1.7))   // below, the ring takes less than a ten thousandth of a microampere
        {
            const T want = __builtin_elementwise_abs (in);
            v = v > 2.5 ? fill (2.5) : v;
            for (int i = 0; i < 3; ++i)
            {
                const T a = v / knee, b = a * a, c = b * b, d = c * c, e = d * d, f = ring * e * e;   // to the 32nd
                v -= (all * v + f * a - want) / (all + 33.0 * f / knee);
            }
            v = __builtin_elementwise_abs (open) > 1.7 ? v : __builtin_elementwise_abs (open);
        }
        return folder = __builtin_elementwise_copysign (v, open);
    }

private:
    static T fill (double x) { return T {} + x; }
    static T positive (T x) { return x > 0.0 ? x : T {}; }
    static T clamp (T x, double lowEnd, double highEnd) { return x < lowEnd ? fill (lowEnd) : x > highEnd ? fill (highEnd) : x; }
    static bool any (bool m) { return m; }
    template <class M> static bool any (M m) { return __builtin_reduce_or (m) != 0; }

    static constexpr double coreVolts = 2.5, diode = 0.6, sineVolts = 2.04, unit = 1.0 / 2.5;
    static constexpr double up = 1.47, down = 47.0 / 33.0, straight = 3.3 / 71.3;
    static constexpr double knee = 2.3, ring = 0.416e-6;   // the ring's current at the knee. Chosen so that it stops at the 2.2 V on the drawing

    static constexpr FoldCell cells[5] { { 10.0e3, 100.0e3, 1.0 }, { 49.9e3, 43.2e3, 1.0 }, { 91.0e3, 56.0e3, 1.0 }, { 30.0e3, 68.0e3, -1.0 }, { 68.0e3, 33.0e3, -1.0 } };

    // The sine of x quarter turns, from -1 to 1.
    static T quarter (T x)
    {
        const T c = 1.5707963267948966 * x, q = c * c;
        return c * (1.0 - q * (1.0 / 6 - q * (1.0 / 120 - q * (1.0 / 5040 - q * (1.0 / 362880 - q * (1.0 / 39916800 - q * (1.0 / 6227020800.0 - q * (1.0 / 1307674368000.0))))))));
    }

};
using FoldOscillator = Folder<double>;
}
