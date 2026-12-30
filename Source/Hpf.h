// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include <complex>

namespace antiphase
{
// A transfer function (b0 + b1 s + b2 s^2) / (a0 + a1 s + a2 s^2) run through the bilinear transform.
// No pre-warping: the circuit runs at 352.8 kHz or more, where warping is far below anything audible.
struct Section
{
    void set (double b0, double b1, double b2, double a0, double a1, double a2, double rate)
    {
        const double k = 2.0 * rate, d = a0 + a1 * k + a2 * k * k;
        n0 = (b0 + b1 * k + b2 * k * k) / d;
        n1 = (2.0 * b0 - 2.0 * b2 * k * k) / d;
        n2 = (b0 - b1 * k + b2 * k * k) / d;
        d1 = (2.0 * a0 - 2.0 * a2 * k * k) / d;
        d2 = (a0 - a1 * k + a2 * k * k) / d;
    }

    void reset() { s1 = s2 = 0.0; }

    double process (double x)   // transposed direct form II
    {
        const double y = n0 * x + s1;
        s1 = n1 * x - d1 * y + s2;
        s2 = n2 * x - d2 * y;
        return y;
    }

    double n0 = 1.0, n1 = 0.0, n2 = 0.0, d1 = 0.0, d2 = 0.0, s1 = 0.0, s2 = 0.0;
};

// The four-position switch after the filters: 0 bass boost, 1 flat, 2 and 3 first-order high-pass.
// A 4052 routes the signal through one of four networks into an inverting summing amp; the bass boost
// position adds a side chain with gain 11 at DC. The amp's inversion is left out here (the output mixer
// inverts again in the instrument).
struct Hpf
{
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        setPosition (position);
    }

    void reset()
    {
        for (auto* s : { &coupling, &main, &sideA, &sideD })
            s->reset();
    }

    void setPosition (int pos)
    {
        using namespace circuit;
        position = pos;
        const double r = rate * capacitors;   // every capacitor times k is the same network run k times slower
        const double c = pos == 2 ? hpfC10 : hpfC11, load = 1.0 + hpfRon / hpfR1M;

        // Input coupling into R39 and whatever the selected channel presents at low frequencies.
        const double below = pos < 2 ? hpfRon + hpfRin : hpfRon + hpfR1M;
        const double tau = hpfC14 * (hpfR39 * below / (hpfR39 + below));
        coupling.set (0.0, tau, 0.0, 1.0, tau, 0.0, r);

        if (pos == 1)        // flat: 47 k / (47 k + Ron)
            main.set (hpfR29 / (hpfRon + hpfRin), 0.0, 0.0, 1.0, 0.0, 0.0, r);
        else if (pos >= 2)   // capacitor in series: first-order high-pass
            main.set (0.0, hpfR29 * c, 0.0, load, c * (hpfRin * load + hpfRon), 0.0, r);
        else
        {
            // Voltage on the selected channel after the on-resistance, loaded by 47 k and by the side
            // chain's input (R22 || C9 in series with C8 to ground).
            const double t = hpfR22 * (hpfC8 + hpfC9), g = 1.0 + hpfRon / hpfRin;
            main.set (1.0, t, 0.0, g, g * t + hpfRon * hpfC8, hpfRon * hpfC8 * hpfR22 * hpfC9, r);
            // Side chain: divider (R22 || C9) over C8, then the gain stage 1 + (R18 || C6) / R19.
            sideD.set (1.0, hpfR22 * hpfC9, 0.0, 1.0, t, 0.0, r);
            sideA.set (1.0 + hpfR18 / hpfR19, hpfR18 * hpfC6, 0.0, 1.0, hpfR18 * hpfC6, 0.0, r);
        }
        reset();
    }

    double process (double v)
    {
        const double w = main.process (coupling.process (v));
        if (position != 0)
            return w;
        return circuit::hpfR29 / circuit::hpfRin * w + circuit::hpfR29 / circuit::hpfR24 * sideA.process (sideD.process (w));
    }

    // The network's exact response, input coupling and on-resistance included.
    static std::complex<double> response (int pos, double hz)
    {
        using namespace circuit;
        using C = std::complex<double>;
        const C s (0.0, 2.0 * 3.14159265358979323846 * hz);
        C channel, current;   // impedance the selected channel presents; current into the summing node per volt on it

        if (pos == 1)
        {
            channel = hpfRin;
            current = 1.0 / hpfRin;
        }
        else if (pos >= 2)
        {
            const C branch = hpfRin + 1.0 / (s * (pos == 2 ? hpfC10 : hpfC11));
            channel = hpfR1M * branch / (hpfR1M + branch);
            current = 1.0 / branch;
        }
        else
        {
            const C z22 = hpfR22 / (1.0 + s * hpfR22 * hpfC9), zc8 = 1.0 / (s * hpfC8);
            const C divider = zc8 / (z22 + zc8);
            const C gain = 1.0 + hpfR18 / (1.0 + s * hpfR18 * hpfC6) / hpfR19;
            channel = 1.0 / (1.0 / hpfRin + 1.0 / (z22 + zc8));
            current = 1.0 / hpfRin + divider * gain / hpfR24;
        }

        const C atChannel = channel / (hpfRon + channel);
        const C atCommon = s * hpfC14 / (s * hpfC14 + 1.0 / hpfR39 + 1.0 / (hpfRon + channel));
        return hpfR29 * current * atChannel * atCommon;
    }

    double rate = 384000.0, capacitors = 1.0;   // capacitors: all of this network's against their printed values
    int position = 1;
    Section coupling, main, sideA, sideD;
};
}
