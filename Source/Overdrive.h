// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>

namespace antiphase
{
// A few resistors and capacitors between a few nodes, stepped by the trapezoidal rule as they are wired. Node 0
// is driven from outside, -1 is ground. Each part is a resistor and a capacitor in series (either may be left
// out), so the point between the two needs no node of its own. All volts are what the nodes have moved from
// rest: a resistor to a supply or to a bias is one to ground here.
// `Volts` is a double, or a Pair for both sides at once, whose capacitors may differ. `maxHeld`: how many capacitors it has room for.
// ponytail: a full matrix, inverted whenever a part changes. Fine for ten nodes; a ladder solver if it grows.
template <class Volts, int maxHeld>
struct NetworkOf
{
    static constexpr int maxNodes = 10, maxParts = 20;

    // Farads 0: no capacitor. Ohms 0: none of that either.
    template <class Farads>
    int add (int from, int to, double ohms, Farads farads)
    {
        parts[count] = { from, to, ohms, Volts {} + farads, any (farads > 0.0) ? held++ : -1 };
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
        std::fill (std::begin (q), std::end (q), Volts {});
        std::fill (std::begin (was), std::end (was), Volts {});
        driven = drawn = Volts {};
    }

    // What the driven node gives the network is conductance() times its voltage, less history(): the current the
    // capacitors push back by what they hold. history() opens a sample, step() closes it.
    Volts conductance() const { return taken; }

    Volts history()
    {
        if (stale)
            solve();
        Volts sum {};
        for (int m = 0; m < maxHeld; ++m)   // here and below: all of them, the unused ones zero, which unrolls
            sum += pushes[m] * q[m];
        return sum;
    }

    // `step` for two capacitors, and the current it took from what drives it. The two are summed apart, as the compiler does it in
    // the loops for more of them, so that the last bit stays.
    double draw (double to) requires (maxHeld == 2)
    {
        if (stale) solve();
        const Pair old { q[0], q[1] };
        const Pair back = fused (Pair { pushes[0], pushes[1] }, old, Pair {});
        driven = to;
        drawn = 0.0;
        was[0] = q[0], was[1] = q[1];
        for (int m = 0; m < 2; ++m)
        {
            const Pair sum = fused (Pair { onward[m][0], onward[m][1] }, old, Pair { 0.0, byDriven[m] * to });
            q[m] = sum[0] + sum[1];
        }
        return taken * to - (back[0] + back[1]);
    }

    // Everything between the capacitors is resistors, so a sample is one multiplication: what each capacitor
    // holds afterwards is so much of what each held before and so much of the driven node's voltage.
    void step (Volts to)
    {
        driven = to;
        drawn = Volts {};
        std::copy (q, q + maxHeld, was);
        for (int m = 0; m < held; ++m)
        {
            Volts sum = byDriven[m] * to;
            for (int k = 0; k < maxHeld; ++k)
                sum += onward[m][k] * was[k];
            q[m] = sum;
        }
    }

    // The same with a junction on `node` that takes `is` amps times e to the power of how far the node is over
    // `knee`, in units of `vt`: the node stops where what the junction takes is what the network brings. For both sides only.
    void step (Pair to, int node, double is, Pair knee, double vt)
    {
        step (to);
        const Pair open = volts (node), gives = inverse[node][node];   // volts the node gives way per amp taken
        const Mask conducts = open > knee - 0.6;   // further under, the junction takes nothing worth the arithmetic
        if (! any (conducts))
            return;
        // x + gives * is * exp ((x - knee) / vt) = open. The left side rises and bends upward, so Newton from
        // above the answer comes down on it without passing it: start just above.
        const Pair w = gives * is, turn = knee + vt * log (vt / w);   // where the junction's share is vt
        const Mask over = open > turn;
        Pair x = over ? turn + vt * log (over ? 1.0 + (open - turn) / vt : both (1.0)) : open;
        Mask there = ~conducts;
        for (int i = 0; i < 30 && ! all (there); ++i)
        {
            const Pair share = w * exp ((x - knee) / vt), move = (x + share - open) / (1.0 + share / vt);
            x -= there ? both (0.0) : move;
            there |= magnitude (move) < 1.0e-9;
        }
        junction = node;
        drawn = conducts ? is * exp ((x - knee) / vt) : both (0.0);
        for (int m = 0; m < held; ++m)
            q[m] -= byDrawn (m, node) * drawn;
    }

    // Of the sample just stepped.
    Volts volts (int node) const
    {
        if (node == 0)
            return driven;
        Volts sum = fromDriven[node] * driven - inverse[node][junction] * drawn;
        for (int m = 0; m < maxHeld; ++m)
            sum += sees[node][m] * was[m];
        return sum;
    }

    Volts amps (int part) const   // from its first node to its second
    {
        const auto& p = parts[part];
        return p.y * (volts (p.from) - (p.to >= 0 ? volts (p.to) : Volts {}) - (p.slot >= 0 ? was[p.slot] : Volts {}));
    }

private:
    // What a capacitor holds less per amp taken out of `node`.
    Volts byDrawn (int m, int node) const
    {
        const auto& p = parts[capacitor[m]];
        return twice[m] * ((p.from >= 1 ? inverse[p.from][node] : Volts {}) - (p.to >= 1 ? inverse[p.to][node] : Volts {}));
    }

    void solve()
    {
        stale = false;
        Volts g[maxNodes][maxNodes] {};
        for (int k = 0; k < count; ++k)
        {
            auto& p = parts[k];
            p.half = p.slot >= 0 ? 0.5 / (p.farads * rate) : Volts {};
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
                inverse[i][j] = Volts {} + (i == j ? 1.0 : 0.0);
        Volts a[maxNodes][maxNodes];
        for (int i = 1; i < nodes; ++i)
            for (int j = 1; j < nodes; ++j)
                a[i][j] = g[i][j];
        for (int c = 1; c < nodes; ++c)
        {
            const Volts scale = 1.0 / a[c][c];
            for (int j = 1; j < nodes; ++j)
            {
                a[c][j] *= scale;
                inverse[c][j] *= scale;
            }
            for (int i = 1; i < nodes; ++i)
            {
                if (i == c)
                    continue;
                const Volts f = a[i][c];
                for (int j = 1; j < nodes; ++j)
                {
                    a[i][j] -= f * a[c][j];
                    inverse[i][j] -= f * inverse[c][j];
                }
            }
        }
        Volts weight[maxNodes] {};   // of a current into each node, how much comes out of the driven one
        taken = g[0][0];
        for (int i = 1; i < nodes; ++i)
        {
            fromDriven[i] = Volts {};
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
        fromDriven[0] = Volts {} + 1.0;
        for (int k = 0; k < count; ++k)
        {
            const auto& p = parts[k];
            if (p.slot < 0)
                continue;
            capacitor[p.slot] = k;
            twice[p.slot] = 2.0 * p.half * p.y;
            sees[0][p.slot] = Volts {};
            for (int i = 1; i < nodes; ++i)   // the volts it puts on each node
                sees[i][p.slot] = p.y * ((p.from >= 1 ? inverse[i][p.from] : Volts {}) - (p.to >= 1 ? inverse[i][p.to] : Volts {}));
            pushes[p.slot] = p.y * ((p.from == 0 ? 1.0 : 0.0) - (p.to == 0 ? 1.0 : 0.0) - (p.from >= 1 ? weight[p.from] : Volts {}) + (p.to >= 1 ? weight[p.to] : Volts {}));
        }
        for (int m = 0; m < held; ++m)
        {
            const auto& p = parts[capacitor[m]];
            for (int k = 0; k < held; ++k)
                onward[m][k] = twice[m] * (sees[p.from][k] - (p.to >= 0 ? sees[p.to][k] : Volts {}));
            onward[m][m] += 1.0 - twice[m];
            byDriven[m] = twice[m] * (fromDriven[p.from] - (p.to >= 0 ? fromDriven[p.to] : Volts {}));
        }
    }

    struct Part { int from = 0, to = -1; double ohms = 0.0; Volts farads {}; int slot = -1; Volts half {}, y {}; };
    Part parts[maxParts];
    int count = 0, nodes = 1, held = 0, junction = 1;   // `held`: how many parts hold something
    bool stale = false;
    double rate = 384000.0;
    Volts taken {}, driven {}, drawn {};
    Volts inverse[maxNodes][maxNodes] {}, fromDriven[maxNodes] {}, sees[maxNodes][maxHeld] {};
    Volts q[maxHeld] {}, was[maxHeld] {}, pushes[maxHeld] {}, twice[maxHeld] {}, byDriven[maxHeld] {}, onward[maxHeld][maxHeld] {};
    int capacitor[maxHeld] {};
};

using Network = NetworkOf<double, 6>;

// The overdrive pedal with its effect on, both channels at once, in volts and amps of the real parts. Its three amplifiers
// have no memory at audio frequencies: each is the pair's two square laws on their shared resistor, solved in
// closed form, and the PNP's current against the first FET's drain current from a table made at start-up. The
// feedback round each is closed sample by sample; everything linear around them is a network.
// Each solver goes on until both sides are there; the one that is there first stays where it is.
struct Overdrive
{
    double trim = circuit::odTrim;   // RT-1's wiper, 0 to 1 of its track. The tests turn it.
    Pair capacitors { 1.0, 1.0 };    // every capacitor of a side times this: a second unit inside its tolerances

    void prepare (double sampleRate)
    {
        using namespace circuit;
        const Pair k = capacitors;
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

    double process (double volts) { return process (both (volts))[0]; }

    // Volts at INPUT to volts at OUTPUT.
    Pair process (Pair volts)
    {
        using namespace circuit;
        in.history();
        in.step (volts);
        // The input FET as a follower: its square law against what its source feeds, a quadratic.
        const Pair pushed = feed.history(), takes = feed.conductance();
        const Pair stay = followerOver + in.volts (1);   // its volts above pinch-off if the source did not move
        const Pair room = followerAmps + takes * stay - pushed;
        feed.step (room > 0.0 ? stay - (-takes + root (takes * takes + 4.0 * odFetBeta * greatest (room, both (0.0)))) / (2.0 * odFetBeta)
                              : (pushed - followerAmps) / takes);   // shut: the source is where its resistors leave it

        hard += fade * (hardTarget - hard);
        if (std::abs (hardTarget - hard) < 1.0e-4)
            hard = hardTarget;
        Pair mixed {};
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

    int lost() const { return a.lost + b.lost + c.lost; }   // for the tests, which want none

    // One amplifier's collector current, its two inputs and its output held: for the tests.
    static double amplifierAmps (double supply, double plus, double minus, double out) { return amplifier (supply, both (plus), both (minus), both (out)).amps[0]; }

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
        struct Point { Pair amps, slope, volts, voltsSlope; };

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
                table[k] = { odPnpIs * std::exp (e / vt), e };
            }
        }

        Point at (Pair into) const
        {
            const Pair x = within (into / step, 0.0, steps);
            const int l = piece (x[0], steps - 1), r = piece (x[1], steps - 1);
            const Pair left = table[l], right = table[r], leftOn = table[l + 1] - left, rightOn = table[r + 1] - right, on = x - Pair { (double) l, (double) r };
            const Pair da { leftOn[0], rightOn[0] }, dv { leftOn[1], rightOn[1] };
            return { Pair { left[0], right[0] } + on * da, da / step, Pair { left[1], right[1] } + on * dv, dv / step };
        }

        Pair table[steps + 1];   // here not left and right, but the current and the volts
    };

    static const Pnp& pnp()
    {
        static const Pnp table;
        return table;
    }

    // An amplifier's collector current, and what a volt at the feedback input and a volt at the output do to it.
    struct Amps { Pair amps, perMinus, perOut, under; };   // under: the first FET's drain, in volts under the supply
    static Amps amplifier (double supply, Pair plus, Pair minus, Pair out)
    {
        using namespace circuit;
        // The pair: each FET's current is odFetBeta times the square of its volts above pinch-off, and the two
        // together are what the shared resistor takes at the sources' voltage.
        const double g = 1.0 / odRtail;
        const Pair none = both (0.0), reach = plus + odFetPinch, apart = plus - minus;
        const Pair b = g - 2.0 * odFetBeta * apart, under = b * b - 8.0 * odFetBeta * (odFetBeta * apart * apart - reach * g);
        const Pair shared = under > 0.0 ? (root (greatest (under, none)) - b) / (4.0 * odFetBeta) : both (-1.0);
        const Mask two = (shared > 0.0) & (shared > apart), one = ~two & (apart > 0.0) & (reach > 0.0);   // one: the second FET is shut
        Pair over = two ? shared : none;   // the first FET's volts above pinch-off
        const Pair perMinus = two ? -4.0 * odFetBeta * odFetBeta * over * (over - apart) / (2.0 * odFetBeta * (2.0 * over - apart) + g) : none;   // its current per volt at the other's gate
        if (any (one))
            over = one ? (root (g * g + 4.0 * odFetBeta * greatest (reach, none) * g) - g) / (2.0 * odFetBeta) : over;
        // ponytail: the first FET is taken as never short of drain voltage. It is, with its gate within a volt
        // of the supply, and by then the PNP is hard on whichever law the FET follows.
        //
        // The PNP. Within a few tenths of a volt of the supply its collector's own junction conducts into the
        // base: for the same base voltage the base then takes `more` times the current, which on the table is
        // the same as a little more current into it and a base voltage that much lower. How near the supply the
        // collector stops depends on how hard the base is driven, so a stage leaves its clipping gradually.
        const double vt = 0.5 * twoVt;
        const Pair below = supply - out;
        const Mask near = below < 0.8;   // further off nothing of that yet: back and lower at nothing and more at one
        Pair back = none, more = both (1.0), lower = none;
        if (any (near))
        {
            back = near ? exp (-below / vt) : none;
            more = 1.0 + odPnpBf * back / odPnpBr;
            lower = vt * log (more);
        }
        const auto p = pnp().at (odFetBeta * over * over + lower / odRdrain);
        const Pair early = 1.0 + (below - p.volts + lower) / odPnpVaf;
        const Amps far { p.amps * early, (p.slope * early - p.amps * p.voltsSlope / odPnpVaf) * perMinus, -p.amps / odPnpVaf, p.volts };
        if (! any (near))
            return far;
        const Pair perMore = 1.0 / more, shape = (1.0 - back) * early - back / odPnpBr;
        // Per volt the output falls:
        const Pair turned = (more - 1.0) * perMore, lowerSlope = turned * (1.0 - p.voltsSlope / odRdrain);
        const Pair shapeSlope = back / vt * (early + 1.0 / odPnpBr) + (1.0 - back) * (1.0 - lowerSlope) / odPnpVaf;
        const Pair perBelow = (-p.slope * turned / odRdrain * shape + p.amps * shape * turned / vt + p.amps * shapeSlope) * perMore;
        const Pair perInto = (p.slope * shape - p.amps * (1.0 - back) * p.voltsSlope / odPnpVaf) * perMore;
        return { near ? p.amps * shape * perMore : far.amps, near ? perInto * perMinus : far.perMinus, near ? -perBelow : far.perOut, near ? p.volts - lower : far.under };
    }

    template <int capacitors>
    struct Stage
    {
        NetworkOf<Pair, capacitors> load;   // what hangs on the output: node 0
        double acrossOhms = 1.0e-3;  // the resistor from the output to the feedback input
        bool turned = true;          // that or the load has changed since the last sample
        double rest = 0.0;           // the output's voltage with nothing playing
        Pair channel {};             // the first FET's drain: where its gate conducts to
        int lost = 0;                // samples whose answer was not found in sixty rounds

        void prepare (double sampleRate, double supplyVolts, double biasVolts, double legOhms, Pair legFarads, Pair acrossFarads, bool withDiodes, double restSiemens)
        {
            supply = supplyVolts;
            bias = biasVolts;
            diodes = withDiodes;
            legHalf = 0.5 / (legFarads * sampleRate);
            perLeg = legOhms + legHalf;
            legY = 1.0 / perLeg;
            acrossY = 2.0 * acrossFarads * sampleRate;
            load.prepare (sampleRate);
            // At rest no current flows in the feedback resistor: the feedback input is at the output's voltage,
            // and the PNP's current is what the output's resistors to ground take.
            double lo = 0.0, hi = supply;
            for (int i = 0; i < 60; ++i)
            {
                const double v = 0.5 * (lo + hi);
                (amplifierAmps (supply, bias, v, v) > v * restSiemens ? lo : hi) = v;
            }
            rest = 0.5 * (lo + hi);
            restAmps = rest * restSiemens;
            reset();
        }

        void reset()
        {
            load.reset();
            legHeld = legAmps = across = acrossAmps = before = needs = needsStep = stopStep = both (0.0);
            stops = both (0.08);
            follows = stuck = Mask {};
            channel = supply - amplifier (supply, both (bias), both (rest), both (rest)).under;
        }

        // The signal input's volts from rest to the output's, which the load is then to be stepped with.
        Pair process (Pair signal)
        {
            using namespace circuit;
            const Pair none = both (0.0), plus = bias + signal, legBack = legY * (legHeld + legHalf * legAmps), acrossBack = acrossY * across + acrossAmps;
            const Pair pushed = load.history(), takes = load.conductance();
            if (turned)
            {
                turned = false;
                y = 1.0 / acrossOhms + acrossY;
                perY = 1.0 / y;
                perSpread = 1.0 / (legY + y);
                perShut = 1.0 / (y + takes * (y * perLeg + 1.0));
            }
            // The answer lies between these. Without diodes no further up than the supply itself: there the PNP gives nothing.
            Pair lo = both (diodes ? -0.9 : -2.0 * supply), hi = diodes ? both (1.8) : ((supply - rest) * legY + acrossBack - legBack) * perSpread;
            const Pair start = least (greatest (startFrom (signal, legBack, acrossBack, pushed, takes), lo), hi);
            before = across;

            // Newton on what the PNP gives less what its output node takes, against the volts across the feedback resistor
            // (output above feedback input). Falling, so there is one answer: it is kept between a point known to be under it
            // and one over it, and where a step turns back by more than half of the last one the middle between them is next: the curve is
            // flat on one side of a PNP that is about to shut and steep on the other, and Newton can go to and fro there for ever. Within a microvolt the rest of the way is a straight line and needs no
            // further look at the amplifier: what that leaves is the square of the step over a junction's 26 mV,
            // some 1e-10 V. A microvolt of the output, that is: with DRIVE at zero the resistor is the pot's last
            // milliohm, and a microvolt across it is volts at the output.
            Pair v = start, minus = none, gives = none, went = none;
            Mask there {};
            for (int i = 0;; ++i)
            {
                Pair through = y * v - acrossBack, throughSlope = y;
                if (diodes)
                {
                    const auto d = pairOfDiodes (v);
                    through += d.amps;
                    throughSlope += d.slope;
                }
                const Pair at = (through + legBack) * perLeg, atSlope = throughSlope * perLeg, output = at + v;
                const auto amp = amplifier (supply, plus, rest + at, rest + output);
                const Pair slope = amp.perMinus * atSlope + (amp.perOut - takes) * (atSlope + 1.0) - throughSlope;
                const Pair f = amp.amps - restAmps - through - takes * output + pushed, move = -f / slope;
                const Mask near = magnitude (move) * (1.0 + atSlope) < 1.0e-6;
                lo = f > 0.0 ? v : lo;
                hi = f > 0.0 ? hi : v;
                const Pair last = near ? move : none;
                minus = at + atSlope * last;   // for a side that is there the same again, since its v stays
                across = v + last;
                channel = supply - amp.under;
                gives = amp.amps;
                there |= near | ((hi - lo) * (1.0 + atSlope) < 1.0e-6);   // or as near as it gets
                if (all (there))
                    break;
                if (i == 59)
                {
                    ++lost;
                    break;
                }
                const Pair next = v + move;
                const Mask good = (next > lo) & (next < hi) & ((move * went >= 0.0) | (magnitude (move) < 0.5 * magnitude (went)));
                went = there ? none : good ? move : 0.5 * (lo + hi) - v;
                v += went;
            }
            const Pair output = minus + across, below = supply - rest - output, need = signal - minus;
            const Mask stuckNow = below < 0.15, followsNow = (below > 0.4) & (gives > 2.0e-5);
            stopStep = stuck & stuckNow ? below - stops : none;
            stops = stuckNow ? below : stops;
            needsStep = follows & followsNow ? need - needs : none;
            needs = followsNow ? need : needs;
            stuck = stuckNow;
            follows = followsNow;

            const Pair leg = legY * minus - legBack;
            legHeld += legHalf * (leg + legAmps);
            legAmps = leg;
            acrossAmps = acrossY * across - acrossBack;
            return output;
        }

    private:
        static constexpr double diodeVolts = circuit::odDiodeN * 0.5 * circuit::twoVt;

        struct Diodes { Pair amps, slope; };
        static Diodes pairOfDiodes (Pair v)   // two in series one way, one the other
        {
            const Pair grown = exp (v / (2.0 * diodeVolts)), up = circuit::odDiodeIs * grown, down = circuit::odDiodeIs / (grown * grown);
            return { up - down, up / (2.0 * diodeVolts) + down / diodeVolts };
        }

        // Where to begin. The last answers say little about this one when the stage swings from end to end within two samples; the
        // signal does. A stage is in one of three states: it follows its input, and its two inputs are as far apart as
        // they were (and go on moving apart as they did); it is stuck under the supply, as far from it as it was; or its PNP is
        // shut, and the output is where the resistors leave it. All three are straight lines, and the middle one of them it is.
        Pair startFrom (Pair signal, Pair legBack, Pair acrossBack, Pair pushed, Pair takes) const
        {
            const Pair fed = legY * (signal - needs - needsStep) - legBack + acrossBack;
            if (! diodes)
            {
                const Pair full = ((supply - rest - greatest (stops + stopStep, both (0.02))) * legY + acrossBack - legBack) * perSpread;
                const Pair shut = (pushed - restAmps + acrossBack - takes * (legBack - acrossBack) * perLeg) * perShut;
                return greatest (least (fed * perY, full), shut);
            }
            // With diodes the first is a curve; the amplifier with them stays clear of the other two.
            Pair v = within (2.0 * across - before, -0.9, 1.8);
            Mask there {};
            for (int i = 0; i < 4 && ! all (there); ++i)
            {
                const auto d = pairOfDiodes (v);
                Pair move = (fed - y * v - d.amps) / (y + d.slope);
                const Pair far = magnitude (move), scale = move > 0.0 ? both (2.0 * diodeVolts) : both (diodeVolts);
                // Not thrown far up an exponential: beyond that it is let climb by the logarithm.
                if (const Mask leaps = (far > 2.0 * scale) & (move > 0.0 ? v + move > 0.5 : v + move < -0.25); any (leaps))
                {
                    const Pair climbs = scale * log (1.0 + far / scale);
                    move = leaps ? (move > 0.0 ? climbs : -climbs) : move;
                }
                v += there ? both (0.0) : move;
                there |= far < 1.0e-4;
            }
            return v;
        }

        double supply = 0.0, bias = 0.0, restAmps = 0.0;
        bool diodes = false;
        Pair legHalf {}, perLeg {}, legY {}, acrossY {}, y {}, perY {}, perSpread {}, perShut {};
        Pair legHeld {}, legAmps {};        // the capacitor in the leg from the feedback input to ground, and the leg's current
        Pair across {}, acrossAmps {};      // volts across the feedback resistor, and the current in the capacitor beside it
        Pair before {};                     // those volts a sample earlier
        Pair needs {}, needsStep {};        // how far the feedback input was under the signal when the stage last followed it, and how much further than a sample before
        Pair stops {}, stopStep {};         // how far under the supply the output was when it was last stuck there, and the same
        Mask follows {}, stuck {};
    };

    // From the node behind a switch on: R54, TONE with C35 and C39, LEVEL, R62 and C4, the switch Q3, C5 and the
    // output follower's base. The last node, five on, is that base.
    template <class Net>
    void behind (Net& net, int node, int* potParts)
    {
        using namespace circuit;
        const Pair k = capacitors;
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
        const auto turn = [this] (auto& way, const int* parts)
        {
            way.load.set (parts[0], odTonePot * (1.0 - tone) + odPotEnd);
            way.load.set (parts[1], odTonePot * tone + odPotEnd);
            way.load.set (parts[2], odLevelPot * (1.0 - volume) + odPotEnd);
            way.load.set (parts[3], odLevelPot * volume + odPotEnd);
        };
        turn (b, bParts);
        turn (c, cParts);
        a.turned = b.turned = c.turned = true;
    }

    NetworkOf<Pair, 1> in, out;
    NetworkOf<Pair, 4> feed;
    Stage<3> a;
    Stage<6> b, c;
    int toA = 0, toC = 0, bParts[4] {}, cParts[4] {};
    double gain = 0.5, tone = 0.5, volume = 1.0, hard = 0.0, hardTarget = 0.0, fade = 1.0;
    double followerOver = 0.0, followerAmps = 0.0;
    Rest atRest {};
};
}
