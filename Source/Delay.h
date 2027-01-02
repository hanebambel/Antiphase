// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Chorus.h"
#include "Pair.h"
#include <cstring>
#include <vector>

namespace antiphase
{
// A row of low-pass sections on emitter followers, solved as one network of three nodes per section: the resistors'
// junction, the base and the emitter. One at a time will not do here, because each follower also drives the next
// section's first resistor, and at 3.9 k that load shifts the sharper sections' peaks.
// A tracked section has gates in series with its resistors that close for a share of the time; while they are open
// its capacitors hold, so its time runs only for that share. Seen from outside that is the same section with
// larger capacitors, which is how it follows the clock. What does not stop with the gates is the base
// current that the emitter resistor's share of the emitter current asks for; it counts for more by the same
// factor.
// With `branch`, a capacitor and a resistor in series hang on the last emitter as well, and the point between them is a node.
// With `cuts`, a transistor stops when the signal asks it for less than no current: its emitter resistor then pulls down
// alone, which is as far as a low swing goes. Each set of stopped ones is a network of its own, solved beforehand.
// ponytail: a transistor's resistance is what it is at rest until it stops, a corner where the real one bends. A peak that
// just reaches it goes 8 % too low (spice/dd2_factory.cir). The exponential, solved for all of a row at once, if there is time for it.
template <int sections, bool branch = false, bool cuts = false>
struct Followers
{
    static constexpr int end = 3 * sections - 1, nodes = 3 * sections + (branch ? 1 : 0), sets = cuts ? 1 << sections : 1, rows = nodes + nodes % 2;   // an even number of rows: they go in pairs

    struct Values { double c1, c2, ohms, amps; bool tracked; };   // junction to emitter, base to ground, each of the two resistors, standing current

    static double parallel (double a, double b) { return a * b / (a + b); }

    // `behind`: the resistance of what drives the row. `load`: on the last emitter, beside its own resistor.
    void solve (const Values (&s)[sections], double rate, double behind, double load, double closed = 1.0, double branchOhms = 0.0, double branchFarads = 0.0)
    {
        for (int off = 0; off < sets; ++off)
            solveWith (off, s, rate, behind, load, closed, branchOhms, branchFarads);
    }

    void solveWith (int off, const Values (&s)[sections], double rate, double behind, double load, double closed, double branchOhms, double branchFarads)
    {
        using namespace circuit;
        const double share = 1.0 / (echoBeta + 1.0);
        constexpr int last = 2 * nodes + (cuts ? sections : 0);
        double a[nodes][last + 1] = {};   // (2 C / T + G) v = (2 C / T - G) v' + b (u + u') + i, columns: v, v', b, and with `cuts` one for each transistor's current
        auto slow = [&s, closed] (int i) { return s[i].tracked ? 1.0 / closed : 1.0; };
        auto put = [&a, rate] (int row, int column, double g, double c)   // a conductance and a capacitance between a row and a node
        {
            a[row][column] += 2.0 * rate * c + g;
            a[row][nodes + column] += 2.0 * rate * c - g;
        };
        for (int i = 0; i < sections; ++i)
        {
            const bool final = i == sections - 1;
            const int n = 3 * i, b = n + 1, e = n + 2;
            const double g1 = 1.0 / (i == 0 ? s[0].ohms + parallel (behind, echoRe) : s[i].ohms), g2 = 1.0 / s[i].ohms;
            const double next = final ? 0.0 : 1.0 / s[i + 1].ohms;   // the following section's first resistor, on this emitter
            const double c1 = slow (i) * s[i].c1, c2 = slow (i) * s[i].c2;
            idle[i] = s[i].amps;
            gives[i] = s[i].amps / (0.5 * twoVt);
            const double ge = (off >> i & 1) ? 0.0 : gives[i];
            const double gl = 1.0 / (final ? parallel (echoRe, load) : echoRe);
            put (n, n, g1 + g2, c1);
            put (n, e, 0.0, -c1);
            put (n, b, -g2, 0.0);
            if (i == 0)
                a[n][2 * nodes] = g1;
            else
                put (n, e - 3, -g1, 0.0);
            put (e, e, ge + gl + next, c1);
            put (e, n, 0.0, -c1);
            put (e, b, -ge, 0.0);
            if constexpr (cuts)   // what its transistor brought a sample ago is remembered, not worked out from the volts: it may have been stopped
            {
                a[e][nodes + e] += ge;
                a[e][nodes + b] -= ge;
                a[e][2 * nodes + 1 + i] = 1.0;
            }
            // The base supplies its share of everything that leaves the emitter. What flows all the time
            // weighs 1 / closed in a tracked section; what flows only through closed gates weighs 1.
            const double through = final ? 0.0 : share * next * slow (i) / slow (i + 1);
            put (b, b, g2, c2);
            put (b, n, -g2, -share * c1);
            put (b, e, share * slow (i) * gl + through, share * c1);
            if (! final)
            {
                put (e, n + 3, -next, 0.0);
                put (b, n + 3, -through, 0.0);
            }
        }
        if constexpr (branch)
        {
            put (nodes - 1, nodes - 1, 1.0 / branchOhms, branchFarads);
            put (nodes - 1, end, 0.0, -branchFarads);
            put (end, end, 0.0, branchFarads);
            put (end, nodes - 1, 0.0, -branchFarads);
            put (end - 1, end, 0.0, share * branchFarads);
            put (end - 1, nodes - 1, 0.0, -share * branchFarads);
        }
        for (int column = 0; column < nodes; ++column)   // Gauss-Jordan with row pivoting
        {
            int pivot = column;
            for (int row = column + 1; row < nodes; ++row)
                if (std::abs (a[row][column]) > std::abs (a[pivot][column]))
                    pivot = row;
            std::swap_ranges (a[column], a[column] + last + 1, a[pivot]);
            for (int row = 0; row < nodes; ++row)
                if (row != column)
                {
                    const double f = a[row][column] / a[column][column];
                    for (int j = column; j <= last; ++j)
                        a[row][j] -= f * a[column][j];
                }
        }
        for (int row = 0; row < nodes; ++row)
        {
            for (int j = 0; j < nodes; ++j)
                step[off][j][row] = a[row][nodes + j] / a[row][row];
            drive[off][row] = a[row][2 * nodes] / a[row][row];
            if constexpr (cuts)
                for (int i = 0; i < sections; ++i)
                    bring[off][i][row] = a[row][2 * nodes + 1 + i] / a[row][row];
        }
    }

    void reset()
    {
        std::fill (std::begin (v), std::end (v), 0.0);
        before = 0.0;
        std::fill (std::begin (brought), std::end (brought), 0.0);
        stopped = 0;
    }

    double process (double in)
    {
        const double u = in + before;
        before = in;
        double next[rows];
        for (int tries = 0; tries < (cuts ? 4 : 1); ++tries)
        {
            if constexpr (nodes == 10 && cuts)
            {
                // The digital delay's three sections: two rows in a register, the even and the odd columns summed apart, which is
                // also how the compiler adds up the loop below, so that the last bit stays. The five pairs don't wait for each other.
                const auto pair = [] (const double* p) { Pair x; std::memcpy (&x, p, sizeof x); return x; };
                for (int row = 0; row < rows; row += 2)
                {
                    Pair even = pair (&drive[stopped][row]) * u, odd {};
                    for (int j = 0; j < nodes; j += 2)
                    {
                        even = fused (pair (&step[stopped][j][row]), both (v[j]), even);
                        odd = fused (pair (&step[stopped][j + 1][row]), both (v[j + 1]), odd);
                    }
                    const Pair sum = even + odd;
                    std::memcpy (&next[row], &sum, sizeof sum);
                }
            }
            else
            {
                for (int row = 0; row < rows; ++row)
                    next[row] = drive[stopped][row] * u;
                for (int j = 0; j < nodes; ++j)
                    for (int row = 0; row < rows; ++row)
                        next[row] += step[stopped][j][row] * v[j];
            }
            if constexpr (cuts)
            {
                for (int i = 0; i < sections; ++i)
                {
                    const double amps = brought[i] - ((stopped >> i & 1) ? idle[i] : 0.0);
                    for (int row = 0; row < rows; ++row)
                        next[row] += bring[stopped][i][row] * amps;
                }
                int off = 0;
                for (int i = 0; i < sections; ++i)
                    off |= (idle[i] + gives[i] * (next[3 * i + 1] - next[3 * i + 2]) < 0.0 ? 1 : 0) << i;
                if (off == stopped)
                    break;
                stopped = off;
            }
        }
        std::copy (std::begin (next), std::end (next), std::begin (v));
        if constexpr (cuts)
            for (int i = 0; i < sections; ++i)
                brought[i] = std::max (-idle[i], gives[i] * (v[3 * i + 1] - v[3 * i + 2]));
        return v[end];
    }

    double step[sets][nodes][rows] {}, drive[sets][rows] {}, v[rows] {}, before = 0.0;   // a column at a time; an odd row is filled up with nothing
    double bring[sets][sections][rows] {}, brought[sections] {};   // what each transistor's current does; that current over the standing one, a sample ago
    double idle[sections] {}, gives[sections] {};                   // the standing currents, and what each gives per volt
    int stopped = 0;   // a bit for each
};

// The echo of a bucket-brigade delay unit (see Circuit.h), in that unit's own volts, each stage measured from
// where it rests. Per side: the dry signal and the repeats meet in a limiter, pass five low-pass sections and a
// compressor into 8192 delay stages, then five more sections and an expander. What comes out goes to the output
// beside the untouched dry signal, and back into the limiter for the repeats.
// ponytail: left out are the coupling capacitors below 4 Hz (C30, C31, C35, C36, C39), the followers' own
// headroom, the clock that the tracked filters let through, and each amplifier's noise.
struct Delay
{
    static double parallel (double a, double b) { return a * b / (a + b); }

    // A diode in series with a resistance, `volts` across the two.
    static double diodeAmps (double volts, double ohms)
    {
        using namespace circuit;
        const double nvt = echoDiodeN * 0.5 * twoVt;
        double lo = -echoDiodeIs, hi = std::max (volts, 0.0) / ohms + echoDiodeIs;
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (mid < echoDiodeIs * std::expm1 ((volts - mid * ohms) / nvt) ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    }

    // The current into the limiter's inverting input that holds its output at `v`: through R25, through D1
    // into its tap between R23 (output) and R22 (+14 V), and back out of D2's tap between R24 and R21 (ground).
    static double limiterAmps (double v)
    {
        using namespace circuit;
        const double rest = 0.5 * echoSupply;
        const double a = (v * echoR22 + rest * echoR23) / (echoR22 + echoR23);
        const double b = (v * echoR21 - rest * echoR24) / (echoR21 + echoR24);
        return -v / echoR25 + diodeAmps (-a, parallel (echoR22, echoR23)) - diodeAmps (b, parallel (echoR21, echoR24));
    }

    // That, turned round into a table: output volts for input amps.
    struct Limiter
    {
        static constexpr int points = 8192, solved = 4096;
        static constexpr double maxAmps = 0.25e-3;

        Limiter()
        {
            const double swing = circuit::echoAmpSwing;
            std::vector<double> amps (solved);   // falls as the output rises
            auto volts = [swing] (int k) { return swing * (2.0 * k / (solved - 1) - 1.0); };
            for (int k = 0; k < solved; ++k)
                amps[(size_t) k] = limiterAmps (volts (k));
            for (int j = 0, k = solved - 1; j <= points; ++j)
            {
                const double i = maxAmps * (2.0 * j / points - 1.0);
                while (k > 0 && amps[(size_t) k] < i)
                    --k;
                if (k == solved - 1 || amps[(size_t) k] < i)   // more than the amplifier's swing allows
                    table[j] = volts (k);
                else
                    table[j] = volts (k) + (volts (k + 1) - volts (k)) * (amps[(size_t) k] - i) / (amps[(size_t) k] - amps[(size_t) k + 1]);
            }
            const double rest = table[points / 2];   // microvolts, from the two diodes' unequal leakage; C28 would block it
            for (auto& v : table)
                v -= rest;
        }

        double operator() (double amps) const
        {
            const double t = std::clamp ((amps + maxAmps) * (points / (2.0 * maxAmps)), 0.0, (double) points);
            const int k = piece (t, points - 1);
            return table[k] + (t - k) * (table[k + 1] - table[k]);
        }

        double table[points + 1];
    };

    static double limit (double amps)
    {
        static const Limiter limiter;
        return limiter (amps);
    }

    // One of the two rows of five followers: 0 ahead of the compressor, 1 after the delay chips (with the
    // follower Q8 that drives it). See Followers for how the tracked sections follow the clock; ngspice with the
    // gates really switching agrees (spice/dc30_filters.cir).
    // ponytail: a follower's emitter sits a little higher between closures than during them (its own emitter
    // resistance times the current the gates let through); the closed value is used throughout.
    struct Chain : Followers<5>
    {
        void prepare (double sampleRate, int which)
        {
            rate = sampleRate;
            chain = which;
            setPeriod (period);
            reset();
        }

        void setPeriod (double seconds)
        {
            using namespace circuit;
            period = seconds;
            Values values[5];
            for (int i = 0; i < 5; ++i)
                values[i] = { echoC1[chain][i], echoC2[chain][i] + echoCbase, echoTracked[chain][i] ? echoRtracked + echoRgate : echoRfixed, echoAmps[chain][i], echoTracked[chain][i] };
            // What drives the row: the limiter's output, or Q8's emitter (its gain and output resistance).
            const double behind = chain == 0 ? 0.0 : 0.5 * twoVt / echoAmpsQ8 + echoRq8 * (1.0 / (echoBeta + 1.0));
            gain = echoRe / (echoRe + behind);
            solve (values, rate, behind, chain == 0 ? echoR28 : echoRexpand, std::min (1.0, echoGatesPerPeriod * echoGateSeconds / period));
        }

        double process (double in) { return Followers<5>::process (in * gain); }

        double rate = 384000.0, period = 38.5e-6, gain = 1.0;
        int chain = 0;
    };

    // One delay chip's curve around its bias point, unit slope for small signals.
    static double chip (double v, double swing = circuit::echoLineSwing)
    {
        const double x = (v + circuit::echoLineSecond * v * v) / swing, x2 = x * x, x4 = x2 * x2, x8 = x4 * x4;
        return swing * x / std::sqrt (std::sqrt (std::sqrt (std::sqrt (1.0 + x8 * x8))));
    }

    struct Side
    {
        void prepare (double sampleRate)
        {
            using namespace circuit;
            rate = sampleRate;
            auto corner = [this] (double seconds) { return 1.0 - std::exp (-1.0 / (seconds * rate)); };
            k17 = corner (echoC17 * parallel (echoR19, echoR20));
            k28 = corner (echoC28 * echoR28);
            k32 = corner (echoC32 * echoR32);
            k34 = corner (echoC34 * echoR34);
            kRect = corner (echoRectSeconds);
            // Charge a stage fails to pass on arrives one clock period late: over both chips the output is
            // the input spread across a few periods with Poisson weights.
            w0 = std::exp (-2.0 * echoLineLoss);
            w1 = w0 * 2.0 * echoLineLoss;
            pre.prepare (rate, 0);
            post.prepare (rate, 1);
            setPeriod (pre.period);
            reset();
        }

        void reset()
        {
            pre.reset();
            post.reset();
            std::fill (std::begin (bucket), std::end (bucket), 0.0);
            pos = 0;
            c17 = c28 = c32 = c34 = level = levelOut = 0.0;
            phase = held = pending = previous = raw1 = raw2 = last = 0.0;
        }

        // The clock's period at the delay chips: the delay is 4096 of them.
        void setPeriod (double seconds)
        {
            if (std::abs (seconds - pre.period) > 0.0)
            {
                pre.setPeriod (seconds);
                post.setPeriod (seconds);
            }
            step = std::min (0.99, 1.0 / (seconds * rate));
        }

        // Dry signal (volts at the first mixer's output) and repeats into the limiter, on through the first
        // row of followers to the compressor's input.
        double front (double dry, double back)
        {
            const double amps = dry / circuit::echoR19 + back / circuit::echoR20;
            c17 += k17 * (amps - c17);
            const double v = pre.process (limit (amps - c17));
            c28 += k28 * (v - c28);
            return v - c28;
        }

        // The compressor divides by its own output's mean rectified level: out = in * 0.7 V / level, where the
        // level already contains this sample's output. That is a quadratic in the output's size.
        double compress (double v)
        {
            using namespace circuit;
            const double b = (1.0 - kRect) * level + echoRectFloor, drive = echoCompVolts * std::abs (v);
            const double out = std::min (2.0 * drive / (b + std::sqrt (b * b + 4.0 * kRect * drive)), echoAmpSwing);
            level += kRect * (out - level);
            return std::copysign (out, v);
        }

        // From the compressor's output (J9) through both delay chips and the second row of followers to the
        // expander's input (J28).
        double between (double v)
        {
            c32 += k32 * (v - c32);
            const double x = v - c32;
            double now = held, early = 0.0;
            phase += step;
            if (phase >= 1.0)   // a clock edge since the last sample, `since` samples ago: as in the chorus
            {
                phase -= 1.0;
                const double since = phase / step;
                const double raw = bucket[pos] + noiseVolts * noise();
                const double next = w0 * raw + w1 * raw1 + (1.0 - w0 - w1) * raw2;
                raw2 = raw1;
                raw1 = raw;
                bucket[pos] = chip (chip (x - since * (x - previous)));   // the trimmer between the chips puts both at one level
                pos = (pos + 1) % size;
                const double jump = next - held;
                early = 0.5 * jump * since * since;
                now = next - 0.5 * jump * (1.0 - since) * (1.0 - since);
                held = next;
            }
            const double out = post.process (lineGain * (pending + early));
            pending = now;
            previous = x;
            return out;
        }

        // The expander multiplies by its input's mean rectified level over 0.7 V.
        double expand (double v)
        {
            using namespace circuit;
            levelOut += kRect * (std::abs (v) - levelOut);
            return std::clamp (v * (levelOut + echoRectFloor) / echoCompVolts, -echoAmpSwing, echoAmpSwing);
        }

        // One sample: what the expander puts out into the ECHO VOLUME and INTENSITY pots.
        double process (double dry, double back)
        {
            const double v = expand (between (compress (front (dry, back))));
            c34 += k34 * (v - c34);
            return v - c34;
        }

        static constexpr int size = circuit::echoStages / 2;   // one sample per clock period, two stages each

        Chain pre, post;
        double bucket[size] {};
        int pos = 0;
        double rate = 384000.0, step = 0.1, k17 = 1.0, k28 = 1.0, k32 = 1.0, k34 = 1.0, kRect = 1.0, w0 = 1.0, w1 = 0.0;
        double c17 = 0.0, c28 = 0.0, c32 = 0.0, c34 = 0.0, level = 0.0, levelOut = 0.0;
        double phase = 0.0, held = 0.0, pending = 0.0, previous = 0.0, raw1 = 0.0, raw2 = 0.0, last = 0.0;
        double lineGain = circuit::echoLineGain, noiseVolts = 0.0;
        WhiteNoise noise;
    };

    void prepare (double sampleRate)
    {
        limit (0.0);   // builds the table here, not on the first sample
        for (auto& side : sides)
            side.prepare (sampleRate);
        sides[1].noise.seed = 0x85EBCA6Bu;
    }

    void reset()
    {
        for (auto& side : sides)
            side.reset();
    }

    // Delay time in seconds. Channels apart: each side is its own unit with its own clock.
    void setTime (double seconds, bool apart)
    {
        const double lean = apart ? circuit::apartEchoClock : 0.0;
        sides[0].setPeriod (seconds * (1.0 - lean) / Side::size);
        sides[1].setPeriod (seconds * (1.0 + lean) / Side::size);
    }

    double delaySeconds (int side) const { return Side::size * sides[side].pre.period; }

    // INTENSITY from 0 to 1, and the first echo's level against the dry signal in dB (ECHO VOLUME; at its top
    // the echo is 9.9 dB louder than the dry signal).
    void setRepeats (double turn) { repeats = turn * circuit::echoRepeatsMax; }
    void setLevelDb (double db)
    {
        using namespace circuit;
        const double top = (echoR25 / echoR19) * (echoR101 / echoR102);
        volume = std::min (1.0, std::pow (10.0, db / 20.0) / top) * (echoR101 / echoR102) * fullScaleVolts / echoFullScaleVolts;
    }

    // 0 dB is two delay chips' datasheet noise; -60 dB or below switches it off.
    void setNoiseDb (double db)
    {
        for (auto& side : sides)
            side.noiseVolts = db <= -60.0 ? 0.0 : std::sqrt (2.0) * circuit::echoLineNoise * std::pow (10.0, db / 20.0);
    }

    // Both sides, in the volts the rest of the chain uses. The limiter inverts and so do compressor, expander
    // and the tone stage, which leaves the first echo the same way up as the dry signal and turns each repeat
    // over. (That the delay chips do not invert is ASSUMED.)
    void process (double& left, double& right)
    {
        double* io[2] = { &left, &right };
        for (int i = 0; i < 2; ++i)
        {
            auto& side = sides[i];
            side.last = side.process (*io[i] * (circuit::echoFullScaleVolts / circuit::fullScaleVolts), repeats * side.last);
            *io[i] -= volume * side.last;
        }
    }

    Side sides[2];
    double repeats = 0.0, volume = 0.0;
};
}
