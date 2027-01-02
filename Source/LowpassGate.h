// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <complex>

namespace antiphase
{
// A low-pass whose two resistors are the two halves of a vactrol, a lamp beside light-sensitive resistors: after the maker's drawing
// B2920C (9/77). Volts in and out. The first amplifier stops at its supply; there is nothing else in it that bends.
//
//   in > [amplifier] > half > m > half > p > [follower] > out        220 pF from m, 910 pF from p; 4.7 nF from the output back to m
//
// `both`: the module's middle position. 10 k from p make a divider of it, so that it gets quieter as it gets darker; the amplifier doubles.
// T: double for one of them, or a vector for as many side by side.
template <class T> struct LowpassGate
{
    explicit LowpassGate (bool gate) : both (gate) {}

    T light {};      // what either half lets through, in millisiemens
    T held[3] {};    // the three capacitors: twice their conductance times their volts, and their current

    static constexpr double megahertz = 97.2, octaves = 16.56866;   // over the kilohms is where the low-pass is 3 dB down; and its logarithm: that many octaves over 1 Hz at 1 k

    // The light that puts the low-pass at `hz`.
    static constexpr double lit (double hz) { return hz / (1.0e3 * megahertz); }

    // What it does to a small signal with the light held still.
    static std::complex<double> response (bool both, double hz, double cutoffHz)
    {
        const std::complex<double> s { 0.0, 2.0 * 3.14159265358979323846 * hz };
        const double g = 1.0e-3 * lit (cutoffHz);
        const auto end = s * 910.0e-12 + 1.0 / 4.7e6 + (both ? 1.0 / 10.0e3 : 0.0), middle = (g + end) / g;
        return (both ? 2.0 : 1.0) * g / ((2.0 * g + s * (220.0e-12 + 4.7e-9)) * middle - (g + s * 4.7e-9));
    }

    void prepare (double sampleRate)
    {
        ms = 1000.0 / sampleRate;
        perFarad = 2.0e3 * sampleRate;
    }
    void reset (T to)
    {
        for (auto& h : held) h = T {};
        light = to;
    }

    // The light on its way to `to`. Fitted to the chart of a VTL5C3: lit, within half an octave of it; dark, within 0.35.
    // `slower`: 1 as there, 0.1 takes ten times as long to go dark. Not the circuit's.
    void follow (T to, T slower)
    {
        const T up = light + ms * speed * 0.049 * (to - light) * (1.0 + 31.2 * light);
        const T down = light - ms * speed * 0.4162 * slower * light * light / (light + 0.03796);
        light = to > light ? least (up, to) : most (down, to);
    }

    T process (T volts)
    {
        const T in = least (most ((both ? 2.0 : 1.0) * volts, T {} - supply), T {} + supply);
        const double one = 220.0e-12 * perFarad, back = 4.7e-9 * perFarad, two = 910.0e-12 * perFarad;
        const T g = light, a = one + back + 2.0 * g, b = two + (1.0e3 / 4.7e6 + (both ? 0.1 : 0.0)) + g;
        const T into = g * in + held[0] + held[1], over = 1.0 / (a * b - g * (back + g));
        const T p = (a * held[2] + g * into) * over, m = (b * into + (back + g) * held[2]) * over;
        held[0] = 2.0 * one * m - held[0];
        held[1] = 2.0 * back * (m - p) - held[1];
        held[2] = 2.0 * two * p - held[2];
        return p;
    }

private:
    bool both;
    static constexpr double supply = 13.5;
    static constexpr double speed = 1.0;   // ponytail: real vactrols differ by more than the fit does. One number, to be set by ear
    static T least (T a, T b) { return a < b ? a : b; }
    static T most (T a, T b) { return a > b ? a : b; }

    double ms = 0.005, perFarad = 1.0;   // milliseconds a sample; a farad's millisiemens
};
}
