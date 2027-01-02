// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>

namespace antiphase
{
// The reverb: a digital delay of a quarter of a second, listened to in twenty-three places at once. Fifteen of them drift, and
// their sum goes back in through an analogue path; the other eight stand still and are what one hears, four on each side.
// The tags mean what they mean in Circuit.h; PRINTED is the service manual's drawings and parts list, PATENT the table in the
// patent by its designer, US 4,268,717, which has lapsed.
// ponytail: the patent's one set of places. The unit has fifteen more in a memory chip whose contents nobody printed.
// ponytail: no echo mode, the delay does that; one level for its four pairs of outputs; one unit for both sides, also with the
// channels apart, since it has one clock and one input. Left out: coupling capacitors under 7 Hz on the way out, the 60 us over
// which one word's taps are spread, and hiss other than the converter's own.
namespace verb
{
inline constexpr double rate = 16000.0;                     // PRINTED  8.192 MHz over 512
inline constexpr int words = 4096, drift = 128;             // PATENT
inline constexpr int drifting = 15, still = 8;              // PRINTED  the sixteenth drifting one is the echo's
inline constexpr int driftMs[drifting] = { 47, 120, 134, 146, 158, 169, 180, 190, 200, 209, 217, 225, 233, 240, 244 };   // PATENT
inline constexpr int stillMs[still] = { 60, 77, 137, 112, 175, 160, 190, 212 };                                      // PATENT  left, right, left ...
inline constexpr int pace[8] = { 11, 10, 9, 8, 7, 5, 3, 2 };   // DERIVED  1024ths of a step per word: the patent's 1.5 to 8.2 s, all eight
// The converter: a sign, one of four ranges, and 256 steps in it. Where the ranges end, against the last: from the resistors
// that set its two references (PRINTED), 5 V behind 200 ohms and the switch, each range taken to begin where the last ends.
inline constexpr double edges[4] = { 0.0328, 0.1863, 0.528, 1.0 };   // DERIVED
inline constexpr double headroom = 0.355;                   // ASSUMED  a full-scale sample against the converter's end: 9 dB, for what comes back on top
inline constexpr double tapGain = 3.01 / 47.0;              // PRINTED  each tap into the sum that goes back
inline constexpr double backGain = 2.0 * 23.5 / 12.4;       // PRINTED  the mixer, and the amplifier behind the low-pass
inline constexpr double wet = 0.5;                          // ASSUMED  each of a side's four taps against the dry sound: as loud, together
// The low-pass, seventh order: 25.5 23.2 24.3 12.4 k in a row, three simulated branches and 1000 pF (PRINTED), as its roots.
inline constexpr double poleHz[3] = { 5065.222, 6813.682, 7457.429 }, poleQ[3] = { 1.15673, 3.76668, 16.18607 };       // DERIVED
inline constexpr double zeroHz[3] = { 15352.931, 9726.064, 8644.326 }, singleHz = 3138.126;                            // DERIVED
inline constexpr double liftOhms = 57.6e3, liftFarad1 = 1.0e-9, liftFarad2 = 120.0e-12;   // PRINTED
inline constexpr double lowOhms = 24.0e3, lowFarad = 0.047e-6, highFarad = 1.2e-9;       // PRINTED  the two tone controls, 50 k each
inline constexpr double backLowSeconds = 0.5 * 12.0e3 * 0.047e-6, backHighSeconds = 39.51e3 * 1.0e-9;   // PRINTED  what the way back always takes off
inline constexpr double backCoupling[2] = { 4.7e-6 * 24.0e3, 4.7e-6 * 9.94e3 }, inCoupling = 4.7e-6 * 10.1e3, inShare = 10.0 / 10.1;   // PRINTED
inline constexpr double lowestDb = -9.79, highestDb = -8.98;   // DERIVED  Low right down, at the bottom; High right down, at 7 kHz
inline constexpr double longest = 3.5;                      // PRINTED  seconds
// How the time follows from the feedback: one round takes `round` seconds and passes `loop` of it with the control right up.
// That would be some 5 s; it does not run away even there, because the taps drift.
inline constexpr double round = 0.178, loop = 0.78;   // DERIVED  measured on this model: 0.8 s at 0.3 of the control, 3.5 at 0.9
}

struct Reverb
{
    static constexpr double pi = 3.14159265358979323846;

    // What happens once per word.
    struct Memory
    {
        // One word in; out come the sum that goes back, the left and the right.
        void clock (double x, double (&out)[3])
        {
            at = (at + 1) % verb::words;
            word[at] = (float) convert (x);
            for (int i = 0; i < 8; ++i)
                turn[i] = (turn[i] + verb::pace[i]) % (2 * verb::drift * 1024);
            const auto back = [this] (int delay) { return (double) word[(at + verb::words - delay) % verb::words]; };
            out[0] = out[1] = out[2] = 0.0;
            for (int i = 0; i < verb::drifting; ++i)
                out[0] += verb::tapGain * back (drifting (i));
            for (int i = 0; i < verb::still; ++i)
                out[1 + i % 2] += back (16 * verb::stillMs[i]);
        }

        // How many words behind a drifting tap is: up and down again a word at a time, its neighbour the other way.
        int drifting (int tap) const
        {
            const int count = turn[tap / 2] / 1024, up = count < verb::drift ? count : 2 * verb::drift - 1 - count;
            return 16 * verb::driftMs[tap] + (tap % 2 == 0 ? up : verb::drift - 1 - up);
        }

        static double convert (double x)
        {
            const double size = std::min (std::abs (x), 1.0);
            double from = 0.0;
            int range = 0;
            while (range < 3 && size > verb::edges[range])
                from = verb::edges[range++];
            const double span = verb::edges[range] - from;
            return std::copysign (from + span * std::floor (256.0 * (size - from) / span + 0.5) / 256.0, x);
        }

        float word[verb::words] {};
        int at = 0, turn[8] {};
    };

    // Second-order sections in bilinear form, `lanes` signals side by side.
    template <int lanes>
    struct Section
    {
        void set (double sampleRate, double pole, double q, double zero)   // zero 0: none
        {
            const double c = 2.0 * sampleRate / (2.0 * pi), p = c * c / (pole * pole), z = zero > 0.0 ? c * c / (zero * zero) : 0.0, a0 = p + c / (pole * q) + 1.0;
            b0 = (z + 1.0) / a0;
            b1 = 2.0 * (1.0 - z) / a0;
            a1 = 2.0 * (1.0 - p) / a0;
            a2 = (p - c / (pole * q) + 1.0) / a0;
        }

        void process (double (&x)[lanes])
        {
            for (int i = 0; i < lanes; ++i)
            {
                const double y = b0 * x[i] + s1[i];
                s1[i] = b1 * x[i] - a1 * y + s2[i];
                s2[i] = b0 * x[i] - a2 * y;
                x[i] = y;
            }
        }

        double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0, s1[lanes] {}, s2[lanes] {};
    };

    // The three low-passes, all alike: ahead of the converter, and behind it on the left and on the right.
    struct LowPass
    {
        void prepare (double sampleRate)
        {
            for (int i = 0; i < 3; ++i)
                section[i].set (sampleRate, verb::poleHz[i], verb::poleQ[i], verb::zeroHz[i]);
            const double c = sampleRate / (pi * verb::singleHz);
            b = 1.0 / (1.0 + c);
            a = (1.0 - c) * b;
        }

        void process (double (&x)[3])
        {
            for (int i = 0; i < 3; ++i)
            {
                const double y = b * x[i] + s[i];
                s[i] = b * x[i] - a * y;
                x[i] = y;
            }
            for (auto& one : section)
                one.process (x);
        }

        Section<3> section[3];
        double b = 1.0, a = 0.0, s[3] {};
    };

    struct OnePole
    {
        double low (double x, double k) { return v += k * (x - v); }
        double high (double x, double k) { return x - low (x, k); }
        double v = 0.0;
    };

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        step = verb::rate / rate;
        lowPass.prepare (rate);
        lift.set (rate, 1.0 / (2.0 * pi * verb::liftOhms * std::sqrt (verb::liftFarad1 * verb::liftFarad2)), 0.5 * std::sqrt (verb::liftFarad1 / verb::liftFarad2), 0.0);
        kBackLow = coef (verb::backLowSeconds);
        kBackHigh = coef (verb::backHighSeconds);
        for (int i = 0; i < 2; ++i)
            kBack[i] = coef (verb::backCoupling[i]);
        kIn = coef (verb::inCoupling);
        glide = coef (0.005);   // not in the circuit: keeps the knobs from zipping
        set (decay, lowDb, highDb, mix);
        reset();
    }

    void reset()
    {
        memory = {};
        for (auto& one : lowPass.section)
            std::fill (std::begin (one.s1), std::end (one.s1), 0.0), std::fill (std::begin (one.s2), std::end (one.s2), 0.0);
        std::fill (std::begin (lowPass.s), std::end (lowPass.s), 0.0);
        lift.s1[0] = lift.s2[0] = 0.0;
        backLow = backHigh = back1 = back2 = in = toneLow = toneHigh = {};
        std::fill (std::begin (held), std::end (held), 0.0);
        std::fill (std::begin (pending), std::end (pending), 0.0);
        phase = before = 0.0;
        feedback = feedbackTo;
        dry = dryTo;
        wet = wetTo;
    }

    // Seconds to die away by 60 dB; the two tone controls in the decibels they take off, Low at the bottom and High at 7 kHz, on
    // every round; and 0 to 1 from the dry sound alone over both in full to the reverb alone.
    void set (double seconds, double low, double high, double balance)
    {
        decay = std::clamp (seconds, 0.1, verb::longest);
        lowDb = std::clamp (low, verb::lowestDb, 0.0);
        highDb = std::clamp (high, verb::highestDb, 0.0);
        mix = balance;
        feedbackTo = std::min (1.0, std::pow (10.0, -3.0 * verb::round / decay) / verb::loop);
        const double lowPot = verb::lowOhms * (std::pow (10.0, -lowDb / 20.0) - 1.0);
        lowShare = lowPot / (lowPot + verb::lowOhms);
        kLow = coef (std::max (1.0e-9, lowShare * verb::lowOhms * verb::lowFarad));
        kHigh = coef (std::max (200.0 * verb::highFarad, std::sqrt (std::pow (10.0, -highDb / 10.0) - 1.0) / (2.0 * pi * 7000.0)));
        dryTo = std::min (1.0, 2.0 * (1.0 - mix));
        wetTo = std::min (1.0, 2.0 * mix) * verb::wet / verb::headroom;
    }

    // The analogue way into the converter, for the input and the taps' sum with the feedback control right up.
    double intoConverter (double x, double sum)
    {
        double back = back1.high (sum, kBack[0]);
        back -= 0.5 * backLow.low (back, kBackLow);
        back = back2.high (backHigh.low (back, kBackHigh), kBack[1]);
        double lifted[1] = { x };
        lift.process (lifted);
        lanes[0] = lifted[0] - verb::backGain * back;   // an odd number of amplifiers that turn it over on the way round
        lowPass.process (lanes);
        double v = lanes[0];
        v -= lowShare * toneLow.low (v, kLow);
        return verb::inShare * in.high (toneHigh.low (v, kHigh), kIn);
    }

    // Full scale is 1 on both sides.
    void process (double& l, double& r)
    {
        feedback += glide * (feedbackTo - feedback);
        dry += glide * (dryTo - dry);
        wet += glide * (wetTo - wet);
        lanes[1] = pending[1];
        lanes[2] = pending[2];
        const double x = intoConverter (std::clamp (0.5 * verb::headroom * (l + r), -2.0, 2.0), feedback * pending[0]);
        std::copy (std::begin (held), std::end (held), std::begin (pending));
        phase += step;
        if (phase >= 1.0)   // a word since the last sample, `since` samples ago: as in the chorus
        {
            phase -= 1.0;
            const double since = phase / step;
            double next[3];
            memory.clock (x - since * (x - before), next);
            for (int i = 0; i < 3; ++i)
            {
                pending[i] = held[i] + since * (next[i] - held[i]);
                held[i] = next[i];
            }
        }
        before = x;
        l = dry * l + wet * lanes[1];
        r = dry * r + wet * lanes[2];
    }

    double coef (double seconds) const { return 1.0 - std::exp (-1.0 / (seconds * rate)); }

    Memory memory;
    LowPass lowPass;
    Section<1> lift;
    OnePole backLow, backHigh, back1, back2, in, toneLow, toneHigh;
    double lanes[3] {}, held[3] {}, pending[3] {};
    double rate = 352800.0, step = 0.05, phase = 0.0, before = 0.0;
    double decay = 1.8, lowDb = 0.0, highDb = 0.0, mix = 0.3;
    double kBackLow = 1.0, kBackHigh = 1.0, kBack[2] {}, kIn = 0.0, kLow = 1.0, kHigh = 1.0, lowShare = 0.0, glide = 1.0;
    double feedback = 0.0, feedbackTo = 0.0, dry = 1.0, dryTo = 1.0, wet = 0.0, wetTo = 0.0;
};
}
