// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Noise.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <utility>

namespace antiphase
{
// The fourth filter: two poles round one amplifier, whose limiter is six diodes. It is one circuit that is a low-pass or a
// high-pass by where the signal comes in. The later of the two boards its instrument was made with, from the maker's one
// sheet of it. The tags mean what they mean in Circuit.h.
namespace twopole
{
inline constexpr double twoVt = 0.0517;
inline constexpr double farad = 2.2e-9;                     // PRINTED  both capacitors of both filters
inline constexpr double into = 10.0e3, shunt = 220.0;       // PRINTED  what divides a voltage down to the cells
inline constexpr double cellLow = shunt / (into + 2.0 * shunt), cell = shunt / (into + shunt);   // DERIVED  the low-pass's first cell has the input beside it
inline constexpr double supply = 15.0;
inline constexpr double lowPull[2] = { 10.0e3, 10.0e3 }, highPull[2] = { 4.7e3, 47.0e3 };   // PRINTED  what pulls the two followers down
inline constexpr double lowLoad = 3.52e3, highLoad = 10.211e3;   // PRINTED  the amplifier behind the low-pass, the low-pass behind the high-pass
inline constexpr double outFarad = 33.0e-6;                 // PRINTED
inline constexpr double before = 8.2e3, pot = 10.0e3, across = 2.2e3;   // PRINTED  the PEAK control: 8.2 k, then 10 k with 2.2 k from its top to its wiper
inline constexpr double back = 10.0e3, foot = 2.2e3;        // PRINTED  the amplifier's two resistors; the trimmer lies below the second
inline constexpr double trim = 500.0;                       // ASSUMED  of 2.2 k. Nobody prints a setting. This one lets it sing from 7, as somebody says of theirs
inline constexpr double diodeAmps = 2.52e-9, threeDiodes = 3.0 * 1.752 * 0.5 * twoVt;   // ASSUMED  the type is not on the sheet; three in a row each way
inline constexpr double top = 13.0, bottom = -15.6;         // DERIVED  how far a cell can take its capacitor, from where it rests: the data sheet's +14.2 and -14.4 V
inline constexpr double highestLow = 38.0e3, highestHigh = 25.0e3;   // DERIVED  what 3.2 k and 8.2 k (PRINTED) let the converter give
inline constexpr double tuning = 1.1111;                    // DERIVED  the factory tunes it by its pitch with PEAK right up, where its diodes make it sing this much under its corner
inline constexpr double sourceVolts = 1.0;                  // DERIVED  one oscillator's saw at the mixer, its peak
inline constexpr double hiss = 87.0e-9;                     // DERIVED  volts per root hertz: the resistors at the first cell, as seen from the input

// A curve over x >= 0 as cubic pieces that meet in value and slope. Doubling x + offset doubles a piece's length, so the number's own
// exponent and the first bits behind it say which piece it is.
template <int logBins, int start, int octaves> struct Grid
{
    struct Piece { double a, b, c, d; };
    static constexpr int bins = 1 << logBins, shift = 52 - logBins;
    static constexpr double offset = 1.0 / (1 << -start), most = offset * ((1 << octaves) - 1);
    static constexpr int64_t first = (int64_t) (1023 + start) * bins;
    Piece data[bins * octaves];

    // `curve (x, from)`: value and slope at x, for the piece that begins at `from`.
    void build (auto curve)
    {
        for (int i = 0; i < bins * octaves; ++i)
        {
            const double h = std::ldexp (offset / bins, i / bins), x = h * (bins + i % bins) - offset;
            const auto [y, m] = curve (x, x);
            const auto [z, n] = curve (x + h, x);
            const double mean = (z - y) / h;
            data[i] = { y, m, (3.0 * mean - 2.0 * m - n) / h, (m + n - 2.0 * mean) / (h * h) };
        }
    }

    double operator() (double x, double& slope) const
    {
        const double t = x + offset, at = t < most ? t : most;   // what is not a number too must land inside
        const auto bits = std::bit_cast<int64_t> (at) >> shift;
        const double u = at - std::bit_cast<double> (bits << shift);
        const Piece& p = data[bits - first];
        slope = p.b + u * (2.0 * p.c + u * (3.0 * p.d));
        return p.a + u * (p.b + u * (p.c + u * p.d));
    }
};

// The filters' two bent things, worked out once.
struct Curves
{
    static constexpr double shift = 17.0;   // below t = -17 a follower gives less than 1.1 nV; and t = 30, where its series begins, falls between two pieces
    Grid<6, -3, 10> diodes;                 // volts across them, over the volts at the amplifier's input, with the trimmer at `trim`
    Grid<6, 0, 14> follower;                // w of w + log (w) = t, over t + shift

    Curves()
    {
        diodes.build ([] (double x, double)
        {
            double lo = 0.0, hi = 4.0;
            for (int i = 0; i < 55; ++i)
            {
                const double d = 0.5 * (lo + hi);
                (d / back + 2.0 * diodeAmps * std::sinh (d / threeDiodes) < x / (foot + trim) ? lo : hi) = d;
            }
            const double d = x > 0.0 ? 0.5 * (lo + hi) : 0.0;
            return std::pair { d, 1.0 / ((foot + trim) * (1.0 / back + 2.0 * diodeAmps / threeDiodes * std::cosh (d / threeDiodes))) };
        });
        follower.build ([] (double x, double from)
        {
            const double t = x - shift, l = std::log (std::max (t, 1.0));
            double w = t > 1.0 ? t : std::exp (t);
            if (from >= shift + 30.0)   // the same series as below, or the two would be microvolts apart
                w = t - l + l / t * (1.0 + 0.5 * (l - 2.0) / t);
            else
                for (int i = 0; i < 10; ++i)
                    w *= (1.0 + t - std::log (w)) / (1.0 + w);
            return std::pair { w, w / (1.0 + w) };
        });
    }
};
inline const Curves& curves() { static const Curves all; return all; }   // the first one to ask makes them: before there is any sound
}

// In volts, everything measured from where it rests.
//
//     da/dt = -w * tanh (k1 (in + A))      A = follower (a + back (B))
//     db/dt =  w * tanh (k2 (A - B))       B = follower (b + in')      in' is the high-pass's input, in the low-pass's
//
// A follower is a transistor that pushes, over a resistor that pulls: it gives a little less than it gets, by the
// logarithm of its current, and lets go where the resistor alone no longer gets the load down.
struct TwoPole
{
    explicit TwoPole (bool isHigh = false) : high (isHigh) {}

    double trimOhms = twopole::trim;
    bool solved = false;   // both curves worked out anew at every step, not looked up, and to the last digit: what the tests hold the tables against

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        smoothing = 1.0 - std::exp (-1.0 / (0.0005 * rate));   // not in the circuit: keeps a jump of either control from clicking
        noiseVolts = twopole::hiss * std::sqrt (0.5 * rate);
        reset();
    }

    void reset()
    {
        for (int i = 0; i < 2; ++i)
            v[i] = term[i] = 0.0;
        A = B = beforeA = beforeB = last = outCap = 0.0;
        cv = cvTarget;
        knob = knobTarget;
        turn();
        wire();
        noise = {};
    }

    void setCutoffHz (double hz) { cvTarget = std::log2 (std::max (hz, 1.0)); }
    void setResonance (double x) { knobTarget = std::clamp (x, 0.0, 1.0); }

    // For the instrument, whose modulation arrives at every sample.
    void moveCutoffHz (double hz)
    {
        setCutoffHz (hz);
        cv = cvTarget;
        turn (hz);
    }

    double process (double in)
    {
        using namespace twopole;
        if (std::abs (cvTarget - cv) > 0.0)
        {
            cv = std::abs (cvTarget - cv) < 1.0e-7 ? cvTarget : cv + smoothing * (cvTarget - cv);
            turn();
        }
        if (std::abs (knobTarget - knob) > 0.0)
        {
            knob = std::abs (knobTarget - knob) < 1.0e-7 ? knobTarget : knob + smoothing * (knobTarget - knob);
            wire();
        }

        const double first = (high ? 0.0 : in) + noiseVolts * noise(), under = high ? in : 0.0;
        const double* pull = high ? highPull : lowPull;
        const auto* table = solved ? nullptr : &curve->follower;
        const Follower lead (supply / pull[0], 1.0 / pull[0] + 2.0 / (into + shunt), 0.0, table);
        const Follower second (supply / pull[1], 1.0 / pull[1] + 1.0 / (into + shunt) + 1.0 / load, outCap / load, table);
        const double k1 = (high ? cell : cellLow) / twoVt, k2 = cell / twoVt;
        const double ca = v[0] + term[0], cb = v[1] + term[1];

        // Two unknowns, the followers' inputs. Each cell answers what it is given at once, so the pair has one answer; Newton
        // finds it from where the last sample ended.
        double a = 2.0 * A - beforeA, b = 2.0 * B - beforeB, fed = 0.0, outB = 0.0;
        for (iterations = 1; iterations <= maxIterations; ++iterations)
        {
            double perA = 0.0, perB = 0.0, perVolt = 0.0;
            const double outA = lead (a, perA);
            outB = second (b, perB);
            fed = amplifier (share * (outB - outCap), perVolt);
            const double t1 = std::tanh (k1 * (first + outA)), t2 = std::tanh (k2 * (outA - outB));
            const double offA = a - fed - ca + step * t1, offB = b - under - cb - step * t2;
            const double s1 = step * k1 * (1.0 - t1 * t1), s2 = step * k2 * (1.0 - t2 * t2);
            const double aa = 1.0 + s1 * perA, ab = -share * perVolt * perB, ba = -s2 * perA, bb = 1.0 + s2 * perB;
            const double det = aa * bb - ab * ba;
            const double da = (bb * offA - ab * offB) / det, db = (aa * offB - ba * offA) / det;
            // Far from the answer the tangents of the cells and the diodes point nowhere: no step longer than a volt or two.
            const double most = std::max (std::abs (da), std::abs (db)), limit = iterations < 8 ? 8.0 : 1.0;
            const double part = most > limit ? limit / most : 1.0;
            a -= part * da;
            b -= part * db;
            fed -= share * perVolt * perB * part * db;
            outB -= perB * part * db;
            if (most < (solved ? 1.0e-11 : 1.0e-4))   // what is left is this step's square
                break;
        }
        beforeA = A;
        beforeB = B;
        A = a;
        B = b;
        term[0] = a - fed - ca;   // solved, so each cell's half step is what its equation leaves for it
        term[1] = b - under - cb;
        v[0] = std::clamp (a, bottom, top) - fed;   // a cell at its end charges nothing more
        v[1] = std::clamp (b, bottom, top) - under;
        const double out = outB - outCap;
        outCap += out * outCoef;
        return out;
    }

    int lastIterations() const { return iterations; }

    // For signals small enough that nothing bends: volts out per volt in. The corner is where it sings.
    static std::complex<double> response (bool high, double hz, double cutoffHz, double knob, double trimOhms = twopole::trim)
    {
        using namespace twopole;
        const std::complex<double> s (0.0, hz / std::min (cutoffHz, high ? highestHigh : highestLow));
        const double even = std::sqrt ((high ? cell : cellLow) / cell);   // the cells differ a little; the corner lies between them
        const auto one = even / s, two = 1.0 / (even * s);
        const auto through = 1.0 / (1.0 + 1.0 / (std::complex<double> (0.0, 2.0 * pi * hz) * outFarad * loadOhms (high, knob)));
        const double f = followed (high, 0, 1.0e12), g = followed (high, 1, loadOhms (high, knob));
        const auto below = (1.0 + f * one) * (1.0 + g * two) - f * g * two * gainOf (knob, trimOhms) * through;
        return through * g * (high ? 1.0 + f * one : -f * one * two) / below;
    }

    // The knob's place, 0 to 1, from which the low-pass sings: the way back makes up for both cells. (The high-pass: 7.0 to 7.5.)
    static double singsFrom (double trimOhms = twopole::trim)
    {
        double lo = 0.0, hi = 1.0;
        const double f = followed (false, 0, 1.0e12), g = followed (false, 1, loadOhms (false, 0.7)), needed = (f * twopole::cellLow / twopole::cell + g) / (f * g);
        for (int i = 0; i < 40; ++i)
        {
            const double x = 0.5 * (lo + hi);
            (gainOf (x, trimOhms) < needed ? lo : hi) = x;
        }
        return 0.5 * (lo + hi);
    }

private:
    // `rest`: its amperes with nothing to do; `siemens`: all that hangs on it; `held`: amperes that flow in from outside.
    struct Follower
    {
        Follower (double rest, double siemens, double held, const decltype (twopole::Curves::follower)* t = nullptr)
            : low ((held - rest) / siemens), offset (std::log (rest / (siemens * vt)) - low / vt), table (t) {}

        double operator() (double x, double& slope) const
        {
            // y - low = vt * w with w + log (w) = x / vt + offset
            if (table != nullptr)
            {
                const double at = x / vt + offset + twopole::Curves::shift;
                return low + vt * (*table) (at > 0.0 ? at : 0.0, slope);
            }
            const double t = std::max (x / vt + offset, -40.0);
            double w = 0.0;
            if (t > 30.0)   // nearly always: the series is good to a microvolt
            {
                const double l = std::log (t);
                w = t - l + l / t * (1.0 + 0.5 * (l - 2.0) / t);
            }
            else
            {
                w = t > 2.0 ? t - std::log (t) : std::exp (t - (t > -1.0 ? 0.6 : 0.0));
                for (int n = 0; n < 4; ++n)
                    w = w * (1.0 + t - std::log (w)) / (1.0 + w);
            }
            slope = w / (1.0 + w);
            return low + vt * w;
        }

        static constexpr double vt = 0.5 * twopole::twoVt;
        const double low, offset;
        const decltype (twopole::Curves::follower)* table;
    };

    // What a follower lets through of a small signal.
    static double followed (bool high, int which, double ohms)
    {
        using namespace twopole;
        const double pull = (high ? highPull : lowPull)[which], amps = supply / pull;
        return 1.0 / (1.0 + Follower::vt * (1.0 / pull + (which == 0 ? 2.0 : 1.0) / (into + shunt) + 1.0 / ohms) / amps);
    }

    static constexpr double pi = 3.14159265358979323846;
    static constexpr int maxIterations = 50;

    // The PEAK control: what hangs on the output with it, and how much of the output its wiper has.
    static double chain (double x) { return twopole::before + upper (x) + twopole::pot * x; }
    static double upper (double x) { const double r = twopole::pot * (1.0 - x); return r * twopole::across / (r + twopole::across); }
    static double loadOhms (bool high, double x) { const double r = high ? twopole::highLoad : twopole::lowLoad; return r * chain (x) / (r + chain (x)); }
    static double gainOf (double x, double trimOhms) { return twopole::pot * x / chain (x) * (1.0 + twopole::back / (twopole::foot + trimOhms)); }

    void turn() { turn (std::exp2 (cv)); }
    void turn (double hz)   // pre-warped half step, in volts for a cell that gives all it has
    {
        using namespace twopole;
        const double g = std::tan (pi * std::min ({ hz, high ? highestHigh : highestLow, 0.14 * rate }) / rate);
        step = g * twoVt / std::sqrt ((high ? cell : cellLow) * cell);
    }

    void wire()
    {
        load = loadOhms (high, knob);
        share = twopole::pot * knob / chain (knob);
        outCoef = 1.0 / (load * twopole::outFarad * rate);
    }

    // The amplifier in the way back, `x` volts at its input: that, and on top what its current makes of 10 k and the diodes.
    double amplifier (double x, double& perVolt)
    {
        using namespace twopole;
        if (! solved && ! (std::abs (trimOhms - trim) > 0.0))
        {
            const double d = curve->diodes (std::abs (x), perVolt);
            perVolt += 1.0;
            return x + std::copysign (d, x);
        }
        const double below = foot + trimOhms, amps = x / below;
        // Newton from the last answer. From above it comes down without passing the answer, and from below it lands above;
        // a long step starts from the lower of the two bounds that 10 k alone and the diodes alone would give.
        const double sign = amps < 0.0 ? -1.0 : 1.0, i = std::abs (amps), straight = i * twopole::back;
        double d = std::min (straight, last), slope = 1.0;
        for (int n = 0; n < 20; ++n)
        {
            const double e = diodeAmps * std::exp (d / threeDiodes), other = diodeAmps * diodeAmps / e;
            slope = 1.0 / twopole::back + (e + other) / threeDiodes;
            const double by = (d / twopole::back + e - other - i) / slope;
            if (n == 0 && std::abs (by) > 0.1)
                d = std::min (straight, threeDiodes * std::asinh (0.5 * i / diodeAmps));
            else
                d -= by;
            if (std::abs (by) < (solved ? 1.0e-13 : 1.0e-4))   // what is left is this step's square, as below
                break;
        }
        last = d;
        perVolt = 1.0 + 1.0 / (slope * below);
        return x + sign * d;
    }

    const twopole::Curves* curve = &twopole::curves();
    bool high;
    double rate = 384000.0, smoothing = 1.0, noiseVolts = 0.0;
    double v[2] {}, term[2] {}, A = 0.0, B = 0.0, beforeA = 0.0, beforeB = 0.0, last = 0.0, outCap = 0.0;   // the capacitors, each one's half step from the last sample, the followers' inputs now and a sample earlier
    double cv = std::log2 (1000.0), cvTarget = std::log2 (1000.0), knob = 0.0, knobTarget = 0.0;
    double step = 0.0, load = 1.0, share = 0.0, outCoef = 0.0;
    int iterations = 0;
    WhiteNoise noise;
};
}
