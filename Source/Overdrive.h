// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include <algorithm>
#include <cmath>

namespace antiphase
{
// A few resistors and capacitors between a few nodes, stepped by the trapezoidal rule as they are wired. Node 0
// is driven from outside, -1 is ground. Each part is a resistor and a capacitor in series (either may be left
// out), so the point between the two needs no node of its own. All volts are what the nodes have moved from
// rest: a resistor to a supply or to a bias is one to ground here.
// ponytail: a full matrix, inverted whenever a part changes. Fine for ten nodes; a ladder solver if it grows.
struct Network
{
    static constexpr int maxNodes = 10, maxParts = 20, maxHeld = 6;

    // Farads 0: no capacitor. Ohms 0: none of that either.
    int add (int from, int to, double ohms, double farads)
    {
        parts[count] = { from, to, ohms, farads, farads > 0.0 ? held++ : -1 };
        nodes = std::max ({ nodes, from + 1, to + 1 });
        return count++;
    }

    void set (int part, double ohms)
    {
        stale = stale || std::abs (parts[part].ohms - ohms) > 1.0e-9;
        parts[part].ohms = ohms;
    }

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        solve();
        reset();
    }

    void reset()
    {
        std::fill (std::begin (q), std::end (q), 0.0);
        std::fill (std::begin (was), std::end (was), 0.0);
        driven = drawn = 0.0;
    }

    // What the driven node gives the network is conductance() times its voltage, less history(): the current the
    // capacitors push back by what they hold. history() opens a sample, step() closes it.
    double conductance() const { return taken; }

    double history()
    {
        if (stale)
            solve();
        double sum = 0.0;
        for (int m = 0; m < maxHeld; ++m)   // here and below: all of them, the unused ones zero, which unrolls
            sum += pushes[m] * q[m];
        return sum;
    }

    // Everything between the capacitors is resistors, so a sample is one multiplication: what each capacitor
    // holds afterwards is so much of what each held before and so much of the driven node's voltage.
    void step (double to)
    {
        driven = to;
        drawn = 0.0;
        std::copy (q, q + maxHeld, was);
        for (int m = 0; m < held; ++m)
        {
            double sum = byDriven[m] * to;
            for (int k = 0; k < maxHeld; ++k)
                sum += onward[m][k] * was[k];
            q[m] = sum;
        }
    }

    // The same with a junction on `node` that takes `is` amps times e to the power of how far the node is over
    // `knee`, in units of `vt`: the node stops where what the junction takes is what the network brings.
    void step (double to, int node, double is, double knee, double vt)
    {
        step (to);
        const double open = volts (node), gives = inverse[node][node];   // volts the node gives way per amp taken
        if (open <= knee - 0.6)   // further under, the junction takes nothing worth the arithmetic
            return;
        // x + gives * is * exp ((x - knee) / vt) = open. The left side rises and bends upward, so Newton from
        // above the answer comes down on it without passing it: start just above.
        const double w = gives * is, turn = knee + vt * std::log (vt / w);   // where the junction's share is vt
        double x = open > turn ? turn + vt * std::log (1.0 + (open - turn) / vt) : open;
        for (int i = 0; i < 30; ++i)
        {
            const double share = w * std::exp ((x - knee) / vt), move = (x + share - open) / (1.0 + share / vt);
            x -= move;
            if (std::abs (move) < 1.0e-9)
                break;
        }
        junction = node;
        drawn = is * std::exp ((x - knee) / vt);
        for (int m = 0; m < held; ++m)
            q[m] -= byDrawn (m, node) * drawn;
    }

    // Of the sample just stepped.
    double volts (int node) const
    {
        if (node == 0)
            return driven;
        double sum = fromDriven[node] * driven - inverse[node][junction] * drawn;
        for (int m = 0; m < maxHeld; ++m)
            sum += sees[node][m] * was[m];
        return sum;
    }

    double amps (int part) const   // from its first node to its second
    {
        const auto& p = parts[part];
        return p.y * (volts (p.from) - (p.to >= 0 ? volts (p.to) : 0.0) - (p.slot >= 0 ? was[p.slot] : 0.0));
    }

private:
    // What a capacitor holds less per amp taken out of `node`.
    double byDrawn (int m, int node) const
    {
        const auto& p = parts[capacitor[m]];
        return twice[m] * ((p.from >= 1 ? inverse[p.from][node] : 0.0) - (p.to >= 1 ? inverse[p.to][node] : 0.0));
    }

    void solve()
    {
        stale = false;
        double g[maxNodes][maxNodes] {};
        for (int k = 0; k < count; ++k)
        {
            auto& p = parts[k];
            p.half = p.farads > 0.0 ? 0.5 / (p.farads * rate) : 0.0;
            p.y = 1.0 / (p.ohms + p.half);
            g[p.from][p.from] += p.y;
            if (p.to >= 0)
            {
                g[p.to][p.to] += p.y;
                g[p.from][p.to] -= p.y;
                g[p.to][p.from] -= p.y;
            }
        }
        // The inverse of the part without the driven node, by elimination. Every node has a way to ground, so the
        // diagonal leads and no rows need swapping.
        for (int i = 1; i < nodes; ++i)
            for (int j = 1; j < nodes; ++j)
                inverse[i][j] = i == j ? 1.0 : 0.0;
        double a[maxNodes][maxNodes];
        for (int i = 1; i < nodes; ++i)
            for (int j = 1; j < nodes; ++j)
                a[i][j] = g[i][j];
        for (int c = 1; c < nodes; ++c)
        {
            const double scale = 1.0 / a[c][c];
            for (int j = 1; j < nodes; ++j)
            {
                a[c][j] *= scale;
                inverse[c][j] *= scale;
            }
            for (int i = 1; i < nodes; ++i)
            {
                if (i == c)
                    continue;
                const double f = a[i][c];
                for (int j = 1; j < nodes; ++j)
                {
                    a[i][j] -= f * a[c][j];
                    inverse[i][j] -= f * inverse[c][j];
                }
            }
        }
        double weight[maxNodes] {};   // of a current into each node, how much comes out of the driven one
        taken = g[0][0];
        for (int i = 1; i < nodes; ++i)
        {
            fromDriven[i] = 0.0;
            for (int j = 1; j < nodes; ++j)
            {
                fromDriven[i] -= inverse[i][j] * g[j][0];
                weight[i] += g[0][j] * inverse[j][i];
            }
        }
        for (int i = 1; i < nodes; ++i)
            taken += g[0][i] * fromDriven[i];

        // A capacitor with what is in series with it is a conductance `y` and a voltage `q` it holds against the
        // current: its own voltage and half a sample of its current. Its current is then y times (the volts
        // across the part less q), and q moves on by twice `half` times that current.
        fromDriven[0] = 1.0;
        for (int k = 0; k < count; ++k)
        {
            const auto& p = parts[k];
            if (p.slot < 0)
                continue;
            capacitor[p.slot] = k;
            twice[p.slot] = 2.0 * p.half * p.y;
            sees[0][p.slot] = 0.0;
            for (int i = 1; i < nodes; ++i)   // the volts it puts on each node
                sees[i][p.slot] = p.y * ((p.from >= 1 ? inverse[i][p.from] : 0.0) - (p.to >= 1 ? inverse[i][p.to] : 0.0));
            pushes[p.slot] = p.y * ((p.from == 0 ? 1.0 : 0.0) - (p.to == 0 ? 1.0 : 0.0) - (p.from >= 1 ? weight[p.from] : 0.0) + (p.to >= 1 ? weight[p.to] : 0.0));
        }
        for (int m = 0; m < held; ++m)
        {
            const auto& p = parts[capacitor[m]];
            for (int k = 0; k < held; ++k)
                onward[m][k] = twice[m] * (sees[p.from][k] - (p.to >= 0 ? sees[p.to][k] : 0.0));
            onward[m][m] += 1.0 - twice[m];
            byDriven[m] = twice[m] * (fromDriven[p.from] - (p.to >= 0 ? fromDriven[p.to] : 0.0));
        }
    }

    struct Part { int from = 0, to = -1; double ohms = 0.0, farads = 0.0; int slot = -1; double half = 0.0, y = 0.0; };
    Part parts[maxParts];
    int count = 0, nodes = 1, held = 0, junction = 1;   // `held`: how many parts hold something
    bool stale = false;
    double rate = 384000.0, taken = 0.0, driven = 0.0, drawn = 0.0;
    double inverse[maxNodes][maxNodes] {}, fromDriven[maxNodes] {}, sees[maxNodes][maxHeld] {};
    double q[maxHeld] {}, was[maxHeld] {}, pushes[maxHeld] {}, twice[maxHeld] {}, byDriven[maxHeld] {}, onward[maxHeld][maxHeld] {};
    int capacitor[maxHeld] {};
};

// The overdrive pedal with its effect on, one channel, in volts and amps of the real parts. Its three amplifiers
// have no memory at audio frequencies: each is the pair's two square laws on their shared resistor, solved in
// closed form, and the PNP's current against the first FET's drain current from a table made at start-up. The
// feedback round each is closed sample by sample; everything linear around them is a Network.
struct Overdrive
{
    double trim = circuit::odTrim;   // RT-1's wiper, 0 to 1 of its track. The tests turn it.
    double capacitors = 1.0;         // every capacitor times this: a second unit inside its tolerances

    void prepare (double sampleRate)
    {
        using namespace circuit;
        const double k = capacitors;
        fade = 1.0 - std::exp (-1.0 / (odSwitchSeconds * sampleRate));
        // INPUT to Q5's gate.
        in = {};
        in.add (0, 1, odR1, k * odC1);
        in.add (1, -1, odR10, 0.0);
        in.prepare (sampleRate);
        // Q5's source: 1 behind C10, 2 behind the switch.
        feed = {};
        feed.add (0, -1, odR14, 0.0);
        feed.add (0, -1, odR13, k * odC9);
        feed.add (0, 1, 0.0, k * odC10);
        feed.add (1, -1, odR15, 0.0);
        feed.add (1, 2, odSwitchOhms, 0.0);
        feed.add (2, -1, odR18, 0.0);
        toA = feed.add (2, -1, odR41, k * odC33);
        toC = feed.add (2, -1, odR46, k * odC31);
        feed.prepare (sampleRate);
        // The input FET at rest: its source's voltage, its current, and its volts above pinch-off.
        const double g = 1.0 / odR14;
        followerOver = (-g + std::sqrt (g * g + 4.0 * odFetBeta * (odHalf + odFetPinch) * g)) / (2.0 * odFetBeta);
        atRest.follower = odHalf + odFetPinch - followerOver;
        followerAmps = atRest.follower * g;
        atRest.bias = odSupplyAB * (odR28 + trim * odRT1) / (odR29 + odRT1 + odR28);

        // Stage A's output: 1 behind C29, 2 behind R36, 3 behind C23: stage B's gate.
        a.load = {};
        a.load.add (0, -1, odR45, 0.0);
        a.load.add (0, 1, 0.0, k * odC29);
        a.load.add (1, -1, odR37, 0.0);
        a.load.add (1, 2, odR36, 0.0);
        a.load.add (2, -1, 0.0, k * odC24);
        a.load.add (2, 3, 0.0, k * odC23);
        a.load.add (3, -1, odR33, 0.0);
        a.prepare (sampleRate, odSupplyAB, atRest.bias, odR38, k * odC25, k * odC28, false, 1.0 / odR45);
        // Stage B's output: 1 between R39 and R32, 2 behind R43, 3 behind C27, 4 behind the switch.
        b.load = {};
        b.load.add (0, 1, odR39, 0.0);
        b.load.add (1, -1, odR32, 0.0);
        b.load.add (1, 2, odR43, 0.0);
        b.load.add (2, -1, odR42, k * odC26);
        b.load.add (2, 3, 0.0, k * odC27);
        b.load.add (3, -1, odR51, 0.0);
        b.load.add (3, 4, odSwitchOhms, 0.0);
        behind (b.load, 4, bParts);
        b.prepare (sampleRate, odSupplyAB, atRest.bias, odR30, k * odC21, k * odC22, false, 1.0 / (odR39 + odR32));
        b.acrossOhms = odR35;
        // Stage C's output: 1 behind R48, 2 behind C34, 3 behind the switch.
        c.load = {};
        c.load.add (0, -1, odR49, 0.0);
        c.load.add (0, 1, odR48, 0.0);
        c.load.add (1, -1, 0.0, k * odC32);
        c.load.add (1, 2, 0.0, k * odC34);
        c.load.add (2, -1, odR52, 0.0);
        c.load.add (2, 3, odSwitchOhms, 0.0);
        behind (c.load, 3, cParts);
        c.prepare (sampleRate, odSupply, odHalf, odR47, k * odC20, k * odC37, true, 1.0 / odR49);
        atRest.a = a.rest;
        atRest.b = b.rest;
        atRest.c = c.rest;
        // Behind the output follower: C3, R5, and R4 into what the jack feeds.
        out = {};
        out.add (0, 1, 0.0, k * odC3);
        out.add (1, -1, odR5, 0.0);
        out.add (1, -1, odR4 + odLoad, 0.0);
        out.prepare (sampleRate);
        pots();
        reset();
    }

    void reset()
    {
        in.reset();
        feed.reset();
        a.reset();
        b.reset();
        c.reset();
        out.reset();
        hard = hardTarget;
    }

    // DRIVE, TONE and LEVEL, each 0 to 1 of its rotation, and the TURBO switch.
    void setGain (double turn) { gain = std::clamp (turn, 0.0, 1.0); pots(); }
    void setTone (double turn) { tone = std::clamp (turn, 0.0, 1.0); pots(); }
    void setVolume (double turn) { volume = std::clamp (turn, 0.0, 1.0); pots(); }
    void setHard (bool on)
    {
        // ponytail: the way switched in starts from rest. The pedal's own runs all the time, unheard, and is
        // already settled; that costs it nothing and would cost this twice the work.
        const double target = on ? 1.0 : 0.0;
        if (target > hardTarget && hard <= 0.0)
        {
            a.reset();
            b.reset();
        }
        if (target < hardTarget && hard >= 1.0)
            c.reset();
        hardTarget = target;
    }

    // Volts at INPUT to volts at OUTPUT.
    double process (double volts)
    {
        using namespace circuit;
        in.history();
        in.step (volts);
        // The input FET as a follower: its square law against what its source feeds, a quadratic.
        const double pushed = feed.history(), takes = feed.conductance();
        const double stay = followerOver + in.volts (1);   // its volts above pinch-off if the source did not move
        const double room = followerAmps + takes * stay - pushed;
        feed.step (room > 0.0 ? stay - (-takes + std::sqrt (takes * takes + 4.0 * odFetBeta * room)) / (2.0 * odFetBeta)
                              : (pushed - followerAmps) / takes);   // shut: the source is where its resistors leave it

        hard += fade * (hardTarget - hard);
        if (std::abs (hardTarget - hard) < 1.0e-4)
            hard = hardTarget;
        double mixed = 0.0;
        if (hard > 0.0)
        {
            // Stage B's gate is a junction onto its first FET's channel, a diode under the supply. Driven hard,
            // stage A lifts it there on every swing, and what the junction takes comes off C23: stage B then
            // rests lower for as long as the playing lasts.
            // ponytail: stage A is not told what the gate takes from it (tens of microamps, while its PNP gives
            // 2.5 mA), and stages A's and C's own gates never conduct here: that takes 2.6 V at INPUT.
            a.load.step (a.process (feed.amps (toA) * odR41), 3, odGateIs * odGateEnds, b.channel - atRest.bias, 0.5 * twoVt);
            b.load.step (b.process (a.load.volts (3)));
            mixed += hard * b.load.volts (9);
        }
        if (hard < 1.0)
        {
            c.load.step (c.process (feed.amps (toC) * odR46));
            mixed += (1.0 - hard) * c.load.volts (8);
        }
        out.history();
        out.step (followerGain * mixed);
        return out.volts (1) * odLoad / (odR4 + odLoad);
    }

    struct Rest { double follower, bias, a, b, c; };
    Rest rest() const { return atRest; }

    // One amplifier's collector current, its two inputs and its output held: for the tests.
    static double amplifierAmps (double supply, double plus, double minus, double out) { return amplifier (supply, plus, minus, out).amps; }

private:
    // The output follower Q2 between its base's resistors and its emitter's: its gain, and what its base takes.
    static constexpr double emitterOhms = 1.0 / (1.0 / circuit::odR6 + 1.0 / circuit::odR5 + 1.0 / (circuit::odR4 + circuit::odLoad));
    static constexpr double followerLoop = (circuit::odFollowerGm + circuit::odFollowerGpi) * emitterOhms;
    static constexpr double followerGain = followerLoop / (1.0 + followerLoop);
    static constexpr double baseOhms = 1.0 / (1.0 / circuit::odR7 + circuit::odFollowerGpi / (1.0 + followerLoop));

    // The PNP on the first FET's drain: the drain current divides between the 2.2 k and the base, which sits a
    // diode under the supply. Per step of that current, the collector's (before the Early effect) and the diode's volts.
    struct Pnp
    {
        static constexpr int steps = 4000;
        static constexpr double step = 0.5e-6;
        struct Point { double amps, slope, volts, voltsSlope; };

        Pnp()
        {
            using namespace circuit;
            const double vt = 0.5 * twoVt;
            for (int k = 0; k <= steps; ++k)
            {
                const double into = step * k;
                double e = std::min (odRdrain * into, 0.6);
                for (int i = 0; i < 100; ++i)
                {
                    const double grown = std::exp (e / vt);
                    const double f = e + odRdrain * odPnpIs / odPnpBf * (grown - 1.0) - odRdrain * into;
                    const double move = f / (1.0 + odRdrain * odPnpIs / odPnpBf * grown / vt);
                    e -= move;
                    if (std::abs (move) < 1.0e-15)
                        break;
                }
                amps[k] = odPnpIs * std::exp (e / vt);
                volts[k] = e;
            }
        }

        Point at (double into) const
        {
            const double x = std::clamp (into / step, 0.0, (double) steps);
            const int k = piece (x, steps - 1);
            const double da = amps[k + 1] - amps[k], dv = volts[k + 1] - volts[k];
            return { amps[k] + (x - k) * da, da / step, volts[k] + (x - k) * dv, dv / step };
        }

        double amps[steps + 1], volts[steps + 1];
    };

    static const Pnp& pnp()
    {
        static const Pnp table;
        return table;
    }

    // An amplifier's collector current, and what a volt at the feedback input and a volt at the output do to it.
    struct Amps { double amps, perMinus, perOut, under; };   // under: the first FET's drain, in volts under the supply
    static Amps amplifier (double supply, double plus, double minus, double out)
    {
        using namespace circuit;
        // The pair: each FET's current is odFetBeta times the square of its volts above pinch-off, and the two
        // together are what the shared resistor takes at the sources' voltage.
        const double g = 1.0 / odRtail, reach = plus + odFetPinch, apart = plus - minus;
        const double b = g - 2.0 * odFetBeta * apart, under = b * b - 8.0 * odFetBeta * (odFetBeta * apart * apart - reach * g);
        const double both = under > 0.0 ? (-b + std::sqrt (under)) / (4.0 * odFetBeta) : -1.0;
        double over = 0.0, perMinus = 0.0;   // the first FET's volts above pinch-off, and its current per volt at the other's gate
        if (both > 0.0 && both > apart)
        {
            over = both;
            perMinus = -4.0 * odFetBeta * odFetBeta * over * (over - apart) / (2.0 * odFetBeta * (2.0 * over - apart) + g);
        }
        else if (apart > 0.0 && reach > 0.0)   // the second FET is shut
            over = (-g + std::sqrt (g * g + 4.0 * odFetBeta * reach * g)) / (2.0 * odFetBeta);
        // ponytail: the first FET is taken as never short of drain voltage. It is, with its gate within a volt
        // of the supply, and by then the PNP is hard on whichever law the FET follows.
        //
        // The PNP. Within a few tenths of a volt of the supply its collector's own junction conducts into the
        // base: for the same base voltage the base then takes `more` times the current, which on the table is
        // the same as a little more current into it and a base voltage that much lower. How near the supply the
        // collector stops depends on how hard the base is driven, so a stage leaves its clipping gradually.
        const double vt = 0.5 * twoVt, below = supply - out;
        if (below >= 0.8)   // nothing of that yet: what follows with back and lower at nothing and more at one
        {
            const auto p = pnp().at (odFetBeta * over * over);
            const double early = 1.0 + (below - p.volts) / odPnpVaf;
            return { p.amps * early, (p.slope * early - p.amps * p.voltsSlope / odPnpVaf) * perMinus, -p.amps / odPnpVaf, p.volts };
        }
        const double back = std::exp (-below / vt), more = 1.0 + odPnpBf * back / odPnpBr, lower = vt * std::log (more);
        const auto p = pnp().at (odFetBeta * over * over + lower / odRdrain);
        const double early = 1.0 + (below - p.volts + lower) / odPnpVaf;
        const double shape = (1.0 - back) * early - back / odPnpBr;
        // Per volt the output falls:
        const double turned = (more - 1.0) / more, lowerSlope = turned * (1.0 - p.voltsSlope / odRdrain);
        const double shapeSlope = back / vt * (early + 1.0 / odPnpBr) + (1.0 - back) * (1.0 - lowerSlope) / odPnpVaf;
        const double perBelow = (-p.slope * turned / odRdrain * shape + p.amps * shape * turned / vt + p.amps * shapeSlope) / more;
        const double perInto = (p.slope * shape - p.amps * (1.0 - back) * p.voltsSlope / odPnpVaf) / more;
        return { p.amps * shape / more, perInto * perMinus, -perBelow, p.volts - lower };
    }

    struct Stage
    {
        Network load;                // what hangs on the output: node 0
        double acrossOhms = 1.0e-3;  // the resistor from the output to the feedback input
        double rest = 0.0;           // the output's voltage with nothing playing
        double channel = 0.0;        // the first FET's drain: where its gate conducts to

        void prepare (double sampleRate, double supplyVolts, double biasVolts, double legOhms, double legFarads, double acrossFarads, bool withDiodes, double restSiemens)
        {
            supply = supplyVolts;
            bias = biasVolts;
            diodes = withDiodes;
            legHalf = 0.5 / (legFarads * sampleRate);
            legY = 1.0 / (legOhms + legHalf);
            acrossY = 2.0 * acrossFarads * sampleRate;
            load.prepare (sampleRate);
            // At rest no current flows in the feedback resistor: the feedback input is at the output's voltage,
            // and the PNP's current is what the output's resistors to ground take.
            double lo = 0.0, hi = supply;
            for (int i = 0; i < 60; ++i)
            {
                const double v = 0.5 * (lo + hi);
                (amplifier (supply, bias, v, v).amps > v * restSiemens ? lo : hi) = v;
            }
            rest = 0.5 * (lo + hi);
            restAmps = rest * restSiemens;
            reset();
        }

        void reset()
        {
            load.reset();
            legHeld = legAmps = across = acrossAmps = before = 0.0;
            channel = supply - amplifier (supply, bias, rest, rest).under;
        }

        // The signal input's volts from rest to the output's, which the load is then to be stepped with.
        double process (double signal)
        {
            using namespace circuit;
            const double plus = bias + signal, nvt = odDiodeN * 0.5 * twoVt;
            const double legBack = legY * (legHeld + legHalf * legAmps), acrossBack = acrossY * across + acrossAmps;
            const double y = 1.0 / acrossOhms + acrossY, pushed = load.history(), takes = load.conductance();
            double through = 0.0, minus = 0.0, output = 0.0, minusSlope = 0.0;
            // What the PNP gives less what its output node takes, against the volts across the feedback resistor
            // (output above feedback input). Falling, so there is one answer.
            const auto shortBy = [&] (double v, double& slope)
            {
                double throughSlope = y;
                through = y * v - acrossBack;
                if (diodes)   // two in series one way, one the other
                {
                    const double up = odDiodeIs * std::exp (v / (2.0 * nvt)), down = odDiodeIs * std::exp (-v / nvt);
                    through += up - down;
                    throughSlope += up / (2.0 * nvt) + down / nvt;
                }
                minus = (through + legBack) / legY;
                output = minus + v;
                minusSlope = throughSlope / legY;
                const auto amp = amplifier (supply, plus, rest + minus, rest + output);
                channel = supply - amp.under;
                slope = amp.perMinus * minusSlope + (amp.perOut - takes) * (minusSlope + 1.0) - throughSlope;
                return amp.amps - restAmps - through - takes * output + pushed;
            };
            double slope = 0.0, lo = -2.0 * supply, hi = 2.0 * supply;
            if (diodes)
            {
                lo = -0.9;
                hi = 1.8;
            }
            else   // no further than the supply itself: there the PNP gives nothing
                hi = ((supply - rest) * legY + acrossBack - legBack) / (legY + y);
            // Newton from where the last two samples' answers point, kept between a point known to be under the
            // answer and one over it. Within a microvolt the rest of the way is a straight line and needs no
            // further look at the amplifier: what that leaves is the square of the step over a junction's 26 mV,
            // some 1e-10 V. A microvolt of the output, that is: with DRIVE at zero the resistor is the pot's last
            // milliohm, and a microvolt across it is volts at the output.
            double v = std::clamp (2.0 * across - before, lo, hi);
            before = across;
            for (int i = 0;; ++i)
            {
                const double f = shortBy (v, slope), move = -f / slope;
                if (std::abs (move) * (1.0 + minusSlope) < 1.0e-6)
                {
                    v += move;
                    minus += minusSlope * move;
                    output = minus + v;
                    break;
                }
                (f > 0.0 ? lo : hi) = v;
                if (i == 59 || (hi - lo) * (1.0 + minusSlope) < 1.0e-6)   // as near as it gets: what was just worked out is for this v
                    break;
                v = v + move > lo && v + move < hi ? v + move : 0.5 * (lo + hi);
            }
            across = v;
            const double leg = legY * minus - legBack;
            legHeld += legHalf * (leg + legAmps);
            legAmps = leg;
            acrossAmps = acrossY * across - acrossBack;
            return output;
        }

    private:
        double supply = 0.0, bias = 0.0, restAmps = 0.0, legHalf = 0.0, legY = 0.0, acrossY = 0.0;
        bool diodes = false;
        double legHeld = 0.0, legAmps = 0.0;        // the capacitor in the leg from the feedback input to ground, and the leg's current
        double across = 0.0, acrossAmps = 0.0;      // volts across the feedback resistor, and the current in the capacitor beside it
        double before = 0.0;                        // those volts a sample earlier
    };

    // From the node behind a switch on: R54, TONE with C35 and C39, LEVEL, R62 and C4, the switch Q3, C5 and the
    // output follower's base. The last node, five on, is that base.
    void behind (Network& net, int node, int* potParts)
    {
        using namespace circuit;
        const double k = capacitors;
        net.add (node, -1, odR54, 0.0);
        potParts[0] = net.add (node, node + 1, odTonePot, k * odC35);
        potParts[1] = net.add (node + 1, -1, odTonePot, k * odC39);
        potParts[2] = net.add (node + 1, node + 2, odLevelPot, 0.0);
        potParts[3] = net.add (node + 2, -1, odLevelPot, 0.0);
        net.add (node + 2, node + 3, odR62, k * odC4);
        net.add (node + 3, -1, odR16, 0.0);
        net.add (node + 3, node + 4, odSwitchOhms, 0.0);
        net.add (node + 4, -1, odR12, 0.0);
        net.add (node + 4, node + 5, 0.0, k * odC5);
        net.add (node + 5, -1, baseOhms, 0.0);
    }

    void pots()
    {
        using namespace circuit;
        // Each DRIVE gang is a variable resistor from a stage's output (terminal 1) to its feedback input (wiper
        // and terminal 3); TONE and LEVEL are dividers, terminal 3 the clockwise end.
        const double track = (std::pow (odDriveTaper, gain) - 1.0) / (odDriveTaper - 1.0);
        a.acrossOhms = c.acrossOhms = odDrivePot * track + odPotEnd;
        for (auto* way : { &b, &c })
        {
            const int* parts = way == &b ? bParts : cParts;
            way->load.set (parts[0], odTonePot * (1.0 - tone) + odPotEnd);
            way->load.set (parts[1], odTonePot * tone + odPotEnd);
            way->load.set (parts[2], odLevelPot * (1.0 - volume) + odPotEnd);
            way->load.set (parts[3], odLevelPot * volume + odPotEnd);
        }
    }

    Network in, feed, out;
    Stage a, b, c;
    int toA = 0, toC = 0, bParts[4] {}, cParts[4] {};
    double gain = 0.5, tone = 0.5, volume = 1.0, hard = 0.0, hardTarget = 0.0, fade = 1.0;
    double followerOver = 0.0, followerAmps = 0.0;
    Rest atRest {};
};
}
