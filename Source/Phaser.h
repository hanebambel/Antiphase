// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Noise.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace antiphase
{
// The phaser: five all-pass stages whose corner a current moves, a sixth that stands still, and the sum of what went in and
// what came out: where the two are half a turn apart there is a hole. An oscillator sweeps the current by octaves.
// Values from the unit's service manual (drawing 993-040060). The tags mean what they mean in Circuit.h; here PRINTED is that manual.
//
// A moving stage is a transconductance amplifier that looks at 1/28 of input plus output and loads a capacitor hung from the input:
//     C d(y - x)/dt = -I tanh ((x + y) / 28 / 2Vt)          but for the follower at its output, which loses 2 %
// Small signals turn round it, their level unchanged; large ones ask for more than I and are flattened. That is all the
// distortion there is up to the level the manual allows (spice/phaser_driven.cir).
namespace phase
{
inline constexpr double fullScaleVolts = 0.3464;       // PRINTED level: the most the manual recommends, -10 dBm. ASSUMED use of it: a full-scale sine's peak
inline constexpr int moving = 5;                       // PRINTED
inline constexpr double share = (1.0 / 39.0) / (2.0 / 39.0 + 1.0 / 1.5);   // PRINTED  39 k from either end, 1.5 k to the middle of the supply
inline constexpr double farads = 0.001e-6;             // PRINTED  C5 to C9, and C10 of the stage that stands still
inline constexpr double stillOhms = 200.0e3;           // PRINTED  R33
inline constexpr double middleAmps = 24.612e-6;       // DERIVED  per stage, from spice/phaser_small.cir as the next two: R50 turned until the second hole is at 2.25 kHz
inline constexpr double follower = 0.9804;             // DERIVED  what a stage's Darlington lets through: its 120 ohms into 10 k. Slow signals do not notice, the feedback resistor sees to that
inline constexpr double lagHz = 133.0e3;               // DERIVED  one pole for the lag of all the amplifiers in the loop
inline constexpr double sourceBase = 0.006;            // DERIVED  the current source's own base current, of its output
inline constexpr double inFarads = 0.01e-6, inOhms = 1.01e6;               // PRINTED  C1 with R1 and R2
inline constexpr double sumFarads = 0.22e-6, sumOhms = 33.0e3, sumBack = 47.0e3;                          // PRINTED  C2, R3, R5
inline constexpr double backFarads = 0.22e-6, backOhms = 120.0e3, footOhms = 62.0e3, footFarads = 220.0e-12;   // PRINTED  C4, R6, R4, C3
inline constexpr double potOhms = 1.0e6;               // PRINTED  R35
inline constexpr double opAmpSwing = 3.5;              // PRINTED  the drawing's square wave, 1.0 to 8.0 V about 4.5
inline constexpr double noiseVolts = 2.05e-4;          // DERIVED  rms, white, per sample at 384 kHz at the input jack: what brings the output to the printed -82 dBm
inline constexpr double slowest = 0.1, fastest = 10.0;   // PRINTED  0.10 Hz in the text; 100 ms for a cycle on the drawing (the text says 6.5 Hz)
}

// From the input jack to the output jack, both sides at once, for a given current in the moving stages. All of it is one
// loop, and it is closed within the sample: every amplifier's curve is a straight line from sample to sample, laid at the place
// where the last two say the next one will be, and with that the whole chain is y = a x + b.
struct PhaserPath
{
    void prepare (double internalRate)
    {
        using namespace phase;
        rate = internalRate;
        half = 0.5 / rate;
        const double in = std::tan (half / (inFarads * inOhms));
        inGain = 1.0e6 / inOhms / (1.0 + in);
        inPole = (1.0 - in) / (1.0 + in);
        sumStep = half / sumFarads;
        sumPer = 1.0 / (sumOhms + sumStep);
        backStep = half / backFarads;
        footPer = footFarads / half;
        const double g = std::tan (half / (farads * stillOhms));
        stillA = (1.0 - g) / (1.0 + g);
        stillB = 1.0 / (1.0 + g);
        still = g;
        const double lag = std::tan (2.0 * 3.141592653589793 * lagHz * half);
        late = lag / (1.0 + lag);
        latePole = (1.0 - lag) / (1.0 + lag);
        setWiper (wiper);
        reset();
    }

    void reset()
    {
        for (auto* memory : { &before1, &high1, &sum1, &back1, &foot1, &still1, &fresh1, &last1 })
            *memory = Pair {};
        for (int k = 0; k < phase::moving; ++k)
            w[k] = before[k] = older[k] = moved[k] = Pair {};
    }

    // The share of the last stage's output at the feedback control's wiper.
    void setWiper (double part)
    {
        using namespace phase;
        wiper = part;
        backPer = 1.0 / (backOhms + potOhms * part * (1.0 - part) + backStep);
        foot = 1.0 / (1.0 / footOhms + footPer + backPer);
    }

    // Volts at the jacks. `ratio`: each side's current against the middle of the sweep.
    void process (double (&v)[2], const double (&ratio)[2])
    {
        using namespace phase;
        const double unit = half * middleAmps / farads;
        const Pair now = Pair { ratio[0], ratio[1] } * unit;
        Pair a[moving], b[moving], slope[moving], level[moving];
        for (int k = 0; k < moving; ++k)
        {
            // Where the curve's argument will be, from the sample before last and the one before that: this way none of the work here
            // waits for the sample just done, and the processor does it meanwhile.
            const Pair at = within (3.0 * before[k] - 2.0 * older[k], -3.8, 3.8), t = tanh (at);
            slope[k] = 1.0 - t * t;
            level[k] = t - slope[k] * at;
            const Pair turn = now * slope[k] * scale, under = follower / (1.0 + follower * turn);
            a[k] = (1.0 - turn) * under;
            b[k] = (w[k] - moved[k] - now * level[k]) * under;
        }
        const Pair in = within (Pair { v[0], v[1] }, -opAmpSwing, opAmpSwing), high = inGain * (in - before1) + inPole * high1;
        before1 = in;
        high1 = high;
        Pair forward = a[0], rest = b[0];
        for (int k = 1; k < moving; ++k)
        {
            rest = a[k] * rest + b[k];
            forward *= a[k];
        }
        // The last stage in the same form, then the way back and the sum.
        const double q1 = 1.0 + sumBack * sumPer, p1 = foot * backPer * wiper;
        const Pair kept = stillB * still1, slow = late * fresh1 + latePole * last1, p0 = foot * (foot1 - backPer * back1);
        const Pair sixth = late * stillA * forward, sixthRest = late * (stillA * rest + kept) + slow;
        Pair x = within ((q1 * (p0 + p1 * sixthRest) - sumBack * sumPer * (high - sum1)) / (1.0 - q1 * p1 * sixth), -opAmpSwing, opAmpSwing);
        const Pair first = x;
        for (int k = 0; k < moving; ++k)
        {
            const Pair y = a[k] * x + b[k], arg = scale * (x + y);
            w[k] = (1.0 / follower) * y - x;
            older[k] = before[k];
            before[k] = arg;
            moved[k] = now * (level[k] + slope[k] * arg);
            x = y;
        }
        const Pair fresh = within (stillA * x + kept, -opAmpSwing, opAmpSwing), last = late * fresh + slow;
        still1 = fresh - x - still * (fresh + x);
        fresh1 = fresh;
        last1 = last;
        const Pair p = p0 + p1 * last;
        sum1 += 2.0 * sumStep * (high - p - sum1) * sumPer;
        back1 += 2.0 * backStep * (wiper * last - p - back1) * backPer;
        foot1 = 2.0 * footPer * p - foot1;
        const Pair out = 0.5 * outGain * (first + last);
        v[0] = out[0];
        v[1] = out[1];
    }

    // The same path for a small signal, as a formula: for the panel, and for the trim.
    static std::complex<double> response (double hz, double ratio, double wiper)
    {
        using namespace phase;
        const std::complex<double> jw (0.0, 2.0 * 3.141592653589793 * hz);
        const double corner = ratio * middleAmps * share / (farads * circuit::twoVt), fixed = 1.0 / (farads * stillOhms);
        const auto one = follower * (jw - corner) / (jw + follower * corner);
        const auto chain = one * one * one * one * one * (jw - fixed) / (jw + fixed) / (1.0 + jw / (2.0 * 3.141592653589793 * lagHz));
        const auto sum = sumBack / (sumOhms + 1.0 / (jw * sumFarads));
        const auto foot = 1.0 / (1.0 / footOhms + jw * footFarads);
        const auto back = wiper * foot / (foot + backOhms + potOhms * wiper * (1.0 - wiper) + 1.0 / (jw * backFarads));
        const auto high = 1.0e6 / (inOhms + 1.0 / (jw * inFarads));
        return -0.5 * outGain * high * sum * (1.0 + chain) / (1.0 - (1.0 + sum) * back * chain);
    }

    // Within 0.0018 of the function up to 3.8, where it is taken to end: a quotient of two short polynomials.
    static Pair tanh (Pair x)
    {
        const Pair q = x * x;
        return x * (945.0 + q * (105.0 + q)) / (945.0 + q * (420.0 + q * 15.0));
    }

    static constexpr double scale = phase::share / circuit::twoVt;
    static constexpr double outGain = 1.0e6 / 1.005e6;   // PRINTED  R38 behind R36 and R37. ponytail: C11's corner, 0.7 Hz, is left out

    Pair before1 {}, high1 {}, sum1 {}, back1 {}, foot1 {}, still1 {}, fresh1 {}, last1 {};   // what the others remember
    Pair w[phase::moving] {}, before[phase::moving] {}, older[phase::moving] {}, moved[phase::moving] {};   // a capacitor's volts; the argument of the curve a sample ago and two; the last half step
    double rate = 384000.0, half = 1.0, inGain = 1.0, inPole = 0.0, sumStep = 0.0, sumPer = 0.0, backStep = 0.0, backPer = 0.0, footPer = 0.0, foot = 0.0;
    double still = 0.0, stillA = 1.0, stillB = 1.0, late = 1.0, latePole = 0.0, wiper = 0.0;
};

// The oscillator, all volts from the middle of the supply: a comparator and an integrator make a triangle; a capacitor round the
// comparator (C14) lets it change over only slowly, so the triangle overshoots by a little that counts for more the faster it runs.
// Behind it a shelf takes most of the swing away from fast sweeps, and a divider brings it to the base of the current source.
// ponytail: stepped once in 32 samples, a straight line between; the fastest edge takes milliseconds.
struct PhaserSweep
{
    static constexpr double trigger = 1.0e-3;            // PRINTED  R41 C14
    static constexpr double r46 = 30.0e3, r47 = 3.0e3, r48 = 30.0e3, r49 = 2.0e3, c17 = 10.0e-6;   // PRINTED

    void reset() { *this = PhaserSweep { .seconds = seconds }; }

    // The integrator's time: 5 uF with 10 k to 1.01 megohm.
    void setSeconds (double s) { seconds = s; }

    // Cycles a second. The time for the comparator to change over comes on top of the triangle's own; a fit to ngspice (spice/phaser_lfo.cir).
    void setSpeed (double hz)
    {
        double s = 0.75 / hz;
        for (int i = 0; i < 4; ++i)
            s = std::max (0.02, 0.75 * (1.0 / hz - 0.022 - 0.020 * std::log10 (s / 0.05)));
        seconds = s;
    }

    void advance (double step)
    {
        using phase::opAmpSwing;
        const double was = square;
        const double seen = 0.25 * square + 0.75 * triangle;   // R42, R44
        if (stopped)
        {
            held *= std::exp (-step / trigger);
            stopped = square > 0.0 ? seen > held : seen < held;
        }
        if (! stopped)
        {
            square += step * (seen / (0.75 * trigger) - square / seconds);
            if (std::abs (square) >= opAmpSwing)
            {
                square = std::copysign (opAmpSwing, square);
                held = 0.25 * square + 0.75 * triangle;
                stopped = true;
            }
        }
        triangle -= 0.5 * step * (was + square) / seconds;
        const double shelf = (triangle / r46 + across / r47) / (1.0 / r46 + 1.0 / r47 + 1.0 / (r48 + r49));
        across += (shelf - across) * std::min (1.0, step / (r47 * c17));
        base = shelf * r49 / (r48 + r49);
    }

    double ratio() const { return ratioAt (base); }

    // The current source: an octave for 18 mV (PRINTED), a little less towards the top.
    static double ratioAt (double volts)
    {
        const double wanted = std::exp (-volts / (0.5 * circuit::twoVt));
        return wanted / (1.0 + phase::sourceBase * (wanted - 1.0));
    }

    double seconds = 0.5, triangle = 0.0, square = phase::opAmpSwing, held = 0.0, across = 0.0, base = 0.0;
    bool stopped = true;   // the comparator is at one of its ends
};

// The pedal as the engine sees it: volts at its jacks, both sides, its two controls and its hiss.
struct Phaser
{
    void prepare (double internalRate)
    {
        rate = internalRate;
        path.prepare (rate);
        noise[1].seed = 0xC2B2AE35u;
        reset();
    }

    void reset()
    {
        path.reset();
        for (auto& sweep : sweeps)
            sweep.reset();
        for (int side = 0; side < 2; ++side)
        {
            ratio[side] = sweeps[side].ratio();
            glide[side] = 0.0;
        }
        left = 0;
    }

    // `speed` in cycles a second; `feedback` 0 to 1 of the control's rotation. Its track is printed as reversed audio, with no curve:
    // nine tenths at half way is ASSUMED. The other control's track is not needed, it is set by what it does.
    // Channels apart: each side is its own pedal. R50 is trimmed on both alike; what is left is the oscillator's capacitor, and with
    // it two sweeps that start together and wander apart.
    void set (double speed, double feedback, double noiseDb, bool twoUnits)
    {
        if (twoUnits && ! apart)
            sweeps[1] = sweeps[0];
        apart = twoUnits;
        const double lean = apart ? circuit::apartCapacitors : 0.0;
        sweeps[0].setSpeed (speed / (1.0 - lean));
        sweeps[1].setSpeed (speed / (1.0 + lean));
        path.setWiper (wiperFor (feedback));
        hiss = noiseDb <= -60.0 ? 0.0 : phase::noiseVolts * std::sqrt (rate / 384000.0) * std::pow (10.0, noiseDb / 20.0);
    }

    static double wiperFor (double turn) { return 1.0 - (std::pow (81.0, 1.0 - turn) - 1.0) / 80.0; }

    void process (double& l, double& r)
    {
        if (left == 0)
        {
            left = every;
            for (int side = 0; side < 2; ++side)
            {
                if (side == 1 && ! apart)
                    break;
                sweeps[side].advance (every / rate);
                glide[side] = (sweeps[side].ratio() - ratio[side]) / every;
            }
        }
        --left;
        ratio[0] += glide[0];
        ratio[1] = apart ? ratio[1] + glide[1] : ratio[0];
        double v[2] = { l + hiss * noise[0](), r + hiss * noise[1]() };
        path.process (v, ratio);
        l = -v[0];   // the pedal turns the signal over; here it leaves as it came, so that switching it in moves nothing else
        r = -v[1];
    }

    static constexpr int every = 32;
    PhaserPath path;
    PhaserSweep sweeps[2];
    WhiteNoise noise[2];
    double rate = 384000.0, hiss = 0.0, ratio[2] = { 1.0, 1.0 }, glide[2] {};
    int left = 0;
    bool apart = false;
};
}
