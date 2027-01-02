// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Circuit.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>

namespace antiphase
{
namespace saw   // spice/hm2_core.inc and hm2_parts.inc, where each value's source stands. PRINTED unless it says otherwise
{
inline constexpr double supply = 9.0, half = 4.5, vt = 0.0256926;   // vt: 25 C
inline constexpr double fetBeta = 1.6e-3, fetPinch = 1.1;   // DATASHEET 2SK30A-Y
inline constexpr double switchOhms = 243.3;                 // DERIVED  a conducting 2SK30A-Y (ref/hm2_rest.txt)
struct Transistor { double is, bf, br, vaf, cbc; };         // cbc: DERIVED, the collector junction's capacitance at rest
inline constexpr Transistor first { 1.13e-13, 274.0, 0.8, 200.0, 2.9e-12 };    // DATASHEET 2SC2240-GR
inline constexpr Transistor second { 1.3e-13, 254.0, 0.44, 47.0, 2.3e-12 };    // DATASHEET 2SA970-GR, upside down
inline constexpr double followerGm = 0.0130209, followerGpi = 4.60103e-5;      // DERIVED  2SC732-GR at its 0.33 mA
inline constexpr double siliconIs = 22.0e-12, siliconN = 1.3;     // BORROWED 1SS133 for the 1S2473
inline constexpr double germaniumIs = 160.0e-9, germaniumN = 1.15, germaniumOhms = 60.0;   // BORROWED a measured 1N34A for the 1S188FM
inline constexpr double highest = 8.4, lowest = 1.25;             // DATASHEET M5218: where an op-amp's output stops on 9 V
inline constexpr double potEnd = 100.0;                           // ASSUMED  what DIST's wiper leaves at either end
inline constexpr double makeupDb = 3.0;                           // CHOSEN   tones and saws as loud as they came, its tone controls in the middle
inline constexpr double taperA = 32.11, taperD = 81.0;            // ASSUMED  15 % and 10 % of the track at half rotation
}

// The third pedal with its effect on, both channels at once, in volts and amps of the real parts: two transistors that each
// feed their collector back to their base, an op-amp with diodes across its feedback, a pair of germanium diodes in series
// with the signal and a pair of silicon ones to ground, then three resonances hung between the inputs of an op-amp.
// Each solver goes on until both sides are there; the one that is there first stays where it is.
struct Saw
{
    Pair capacitors { 1.0, 1.0 };   // every capacitor of a side times this: a second unit inside its tolerances

    void prepare (double sampleRate)
    {
        using namespace saw;
        const Pair k = capacitors;
        rate = sampleRate;
        c1 = { behindOhms (k * 47.0e-9) };
        c3 = { behindOhms (k * 1.0e-6) };
        c4 = { behindOhms (k * 1.0e-6) };
        c5 = { behindOhms (k * 47.0e-6) };
        c6 = { behindOhms (k * 47.0e-9) };
        c7 = { behindOhms (k * 47.0e-9) };
        c11 = { behindOhms (k * 47.0e-9) };
        c31 = { behindOhms (k * 10.0e-6) };
        c32 = { behindOhms (k * 1.0e-6) };
        c34 = { behindOhms (k * 10.0e-6) };
        c22 = { behindOhms (k * 47.0e-9) };
        c9 = { behindOhms (k * 100.0e-12) };
        c12 = { behindOhms (k * 1.0e-6) };
        c15 = { behindOhms (k * 1.0e-6) };
        c16 = { behindOhms (k * 1.0e-9) };
        c33 = { behindOhms (k * 470.0e-12) };
        one.set (first, 22.0, 100.0e3, 470.0e3, k * 100.0e-12, rate);     // R18, R21, R16, C10
        two.set (second, 120.0, 100.0e3, 470.0e3, k * 100.0e-12, rate);   // R28, R26, R29, C14
        lows.set (k * 1.5e-6, k * 68.0e-9, 100.0e3, rate);
        highs[0].set (k * 0.15e-6, k * 6.8e-9, 82.0e3, rate);
        highs[1].set (k * 0.1e-6, k * 4.7e-9, 100.0e3, rate);
        y1 = 1.0 / (10.0e3 + c1.ohms + 1.0e6);                  // R1, C1, R8
        y3 = 1.0 / (1.0e3 + c3.ohms + jackOhms);                // R4, C3, R3 and what it feeds
        y6 = 1.0 / (22.0e3 + switchOhms + c6.ohms);
        y11 = 1.0 / (22.0e3 + c11.ohms);
        y9 = 1.0 / 220.0e3 + 1.0 / c9.ohms;
        y15 = 1.0 / (68.0e3 + c15.ohms);
        y16 = 1.0 / c16.ohms + y15;
        y33 = 1.0 / 3.3e3 + 1.0 / c33.ohms;
        pots();

        // At rest no capacitor carries current. The two transistors' supply hangs behind 1 k on what they take.
        restFollower = follower (both (half), both (0.0));
        Pair rail = both (8.2);
        for (int i = 0; i < 40; ++i)
        {
            one.rest (rail / 10.0e3, 1.0 / 10.0e3);
            two.rest (rail / 10.0e3 + (rail - supply) / 68.0e3, 1.0 / 10.0e3 + 1.0 / 68.0e3);
            const Pair takes = (rail - one.collector) / 10.0e3 + two.base / 100.0e3 + two.emitterAmps;
            rail += 0.8 * (supply - 1.0e3 * takes - rail);
        }
        restRail = rail;
        restOne = one;
        restTwo = two;
        reset();
    }

    void reset()
    {
        const Pair none = both (0.0);
        one = restOne;
        two = restTwo;
        s = c5.held = restRail;
        feedAmps = none;
        c4.held = none;   // against rest, as the follower's swing is
        c6.held = saw::half - one.base;
        const Pair c = one.collector, d = s - two.collector;
        c11.held = c - (s - two.base);
        c31.held = c;
        c22.held = c12.held = d;
        for (auto* part : { &c1, &c3, &c7, &c32, &c34, &c9, &c15, &c16, &c33 })
            part->held = none;
        across = acrossBefore = clipped = clippedBefore = limit = none;
        lows.reset();
        highs[0].reset();
        highs[1].reset();
    }

    // DIST, the two COLOR MIX knobs and LEVEL, each 0 to 1 of its rotation.
    void set (double dist, double lowTurn, double highTurn, double level)
    {
        const double now[4] = { std::clamp (dist, 0.0, 1.0), std::clamp (lowTurn, 0.0, 1.0), std::clamp (highTurn, 0.0, 1.0), std::clamp (level, 0.0, 1.0) };
        if (std::equal (now, now + 4, turns))
            return;
        std::copy (now, now + 4, turns);
        pots();
    }

    double process (double volts) { return process (both (volts))[0]; }

    // Volts at INPUT to volts at OUTPUT.
    Pair process (Pair volts)
    {
        using namespace saw;
        const Pair i1 = y1 * (volts - c1.held);
        c1.take (i1);
        // What the next stage took from the follower and from the first transistor a sample ago is near enough: each
        // gives way by a fortieth of what is asked of it.
        const Pair fed = half + follower (half + 1.0e6 * i1, feedAmps) - restFollower - c4.held;

        // The first transistor. Its collector feeds R17's supply, DIST's near end and the second one's base.
        const Pair base2 = s - two.base;
        one.solve (y6, y6 * (fed - c6.held), s / 10.0e3 + y31 * c31.held + y11 * (base2 + c11.held), 1.0 / 10.0e3 + y31 + y11);
        const Pair i6 = y6 * (fed - c6.held - one.base), c = one.collector;
        c6.take (i6);
        feedAmps = i6 + (fed - half) / 500.0e3;
        c4.held += 2.0 * c4.ohms * feedAmps;
        c31.take (y31 * (c - c31.held));

        // The second, a PNP: the same circuit hanging from its supply.
        const Pair from = s - c + c11.held;
        two.solve (y11, y11 * from, s / 10.0e3 + (s - supply) / 68.0e3, both (1.0 / 10.0e3 + 1.0 / 68.0e3));
        c11.take (y11 * (two.base - from));
        const Pair d = s - two.collector;
        // The supply they share: what they take against what R10 brings.
        const Pair takes = (s - c) / 10.0e3 + two.base / 100.0e3 + two.emitterAmps;
        s += 2.0 * c5.ohms * ((supply - s) / 1.0e3 - takes);

        // The op-amp: its output is where the current through its feedback is the one its leg takes. Out of reach of
        // its output, it lets go of its input, and the leg takes what the feedback brings.
        const Pair back = c9.held / c9.ohms, brings = y22 * (d - c22.held) + back, start = across + within (across - acrossBefore, -0.02, 0.02);
        acrossBefore = across;
        // Against its limit it mostly stays there: one look at what the feedback would take tells.
        Mask stopped = limit != 0.0;
        if (any (stopped))
        {
            const Pair would = diodeAmps (y9, limit - d);
            stopped &= limit > half ? would < brings : would > brings;
        }
        across = diodes (stopped ? y9 + y22 : y9, stopped ? y22 * (limit - c22.held) + back : brings, start);
        Pair o = stopped ? limit : d + across;
        const Mask over = o > highest, under = o < lowest;
        limit = stopped ? limit : over ? both (highest) : under ? both (lowest) : both (0.0);
        if (const Mask now = ~stopped & (over | under); any (now))
        {
            const Pair there = diodes (y9 + y22, y22 * (limit - c22.held) + back, start);
            across = now ? there : across;
            o = now ? limit : o;
            stopped |= now;
        }
        c22.take (y22 * ((stopped ? o - across : d) - c22.held));
        c9.take ((across - c9.held) / c9.ohms);

        // Through the germanium pair to the silicon pair.
        const Pair p = clip (o - c12.held);

        // The resonances.
        const Pair e0 = lows.behind(), e1 = (highs[0].y * highs[0].behind() + highs[1].y * highs[1].behind()) / highY, held = c33.held / c33.ohms;
        Pair plus = (p / 3.3e3 + plusLow * e0 + plusHigh * e1) * plusOhms, other = plus;
        Pair q = plus + (minusLow * (plus - e0) + minusHigh * (plus - e1) + held) / y33;
        if (const Mask out = (q > highest - half) | (q < lowest - half); any (out))
        {
            // Its output stopped: its inputs part, two nodes to find.
            q = within (q, lowest - half, highest - half);
            const Pair a = 1.0 / 3.3e3 + lowPlus + highPlus - lowPlus * lowPlus / lowAll - highPlus * highPlus / highAll;
            const Pair b = lowPlus * lowMinus / lowAll + highPlus * highMinus / highAll;
            const Pair f = y33 + lowMinus + highMinus - lowMinus * lowMinus / lowAll - highMinus * highMinus / highAll;
            const Pair u = p / 3.3e3 + plusLow * e0 + plusHigh * e1, w = q * y33 - held + minusLow * e0 + minusHigh * e1;
            const Pair det = a * f - b * b;
            plus = out ? (u * f + b * w) / det : plus;
            other = out ? (a * w + b * u) / det : other;
        }
        c33.take ((q - other - c33.held) / c33.ohms);
        const Pair wiperLow = (plus * lowPlus + other * lowMinus + lows.y * e0) / lowAll;
        const Pair wiperHigh = (plus * highPlus + other * highMinus + highY * e1) / highAll;
        lows.step (wiperLow);
        highs[0].step (wiperHigh);
        highs[1].step (wiperHigh);

        // LEVEL, the switch, and the follower to the jack, worked out from the far end.
        const Pair behind32 = c32.held + y7 * c7.held * node3;
        const Pair v2 = (y34 * (q - c34.held) + y32 * behind32) * node2, i32 = y32 * (v2 - behind32), i7 = y7 * ((i32 + y7 * c7.held) * node3 - c7.held);
        c34.take (y34 * (q - c34.held - v2));
        c32.take (i32);
        c7.take (i7);
        const Pair i3 = y3 * (loop / (1.0 + loop) * followerOhms * i7 - c3.held);
        c3.take (i3);
        return jackOhms * i3;
    }

    struct Rest { double follower, base1, collector1, rail, base2, collector2; };
    Rest rest() const { return { restFollower[0], restOne.base[0], restOne.collector[0], restRail[0], (restRail - restTwo.base)[0], (restRail - restTwo.collector)[0] }; }

private:
    Pair behindOhms (Pair farads) const { return 0.5 / (farads * rate); }

    // A capacitor by the trapezoidal rule: `ohms` in series with the voltage it holds against the current.
    struct Capacitor
    {
        Pair ohms { 1.0, 1.0 }, held {};
        void take (Pair amps) { held += 2.0 * ohms * amps; }
    };

    static Pair follower (Pair gate, Pair load)   // the input FET's source, which feeds 10 k and `load` amps
    {
        using namespace saw;
        const double g = 1.0 / 10.0e3;
        const Pair room = (gate + fetPinch) * g + load, kept = room > 0.0 ? room : both (0.0);
        return gate + fetPinch - (root (g * g + 4.0 * fetBeta * kept) - g) / (2.0 * fetBeta);
    }

    // An NPN with a resistor in its emitter, one from its base to ground, and one with a capacitor from its collector
    // back to its base. The junctions' two voltages are the unknowns: from them follow all currents and nodes.
    struct Stage
    {
        saw::Transistor t {};
        double emitterOhms = 1.0, baseY = 0.0, backY = 0.0;
        Pair y {};
        Capacitor across;
        Pair be { 0.6, 0.6 }, bc { -3.0, -3.0 }, beBefore = be, bcBefore = bc;
        Pair base {}, collector {}, emitterAmps {};

        void set (const saw::Transistor& type, double emitter, double toGround, double back, Pair farads, double sampleRate)
        {
            t = type;
            emitterOhms = emitter;
            baseY = 1.0 / toGround;
            backY = 1.0 / back;
            across = { 0.5 / ((farads + t.cbc) * sampleRate) };
        }

        void rest (Pair brings, double siemens)
        {
            const Pair none = both (0.0);
            y = both (backY);
            newton (none, none, brings, both (siemens), none, 200);
            beBefore = be;
            bcBefore = bc;
            across.held = collector - base;
        }

        // `source` amps into the base from a source of `sourceY`, `brings` amps into the collector from what hangs on
        // it, which takes `siemens` per volt.
        void solve (Pair sourceY, Pair source, Pair brings, Pair siemens)
        {
            y = backY + 1.0 / across.ohms;
            const Pair b = be, c = bc;
            be += within (be - beBefore, -0.02, 0.02);
            bc += within (bc - bcBefore, -0.5, 0.02);
            beBefore = b;
            bcBefore = c;
            newton (sourceY, source, brings, siemens, across.held / across.ohms, 40);
            across.take ((collector - base - across.held) / across.ohms);
        }

        void newton (Pair sourceY, Pair source, Pair brings, Pair siemens, Pair held, int most)
        {
            using saw::vt;
            Mask there {};
            for (int i = 0; i < most; ++i)
            {
                const Mask conducts = bc > -0.5;   // less than a picoamp under that
                const Pair up = t.is * exp (be / vt), down = any (conducts) ? (conducts ? t.is * exp (bc / vt) : both (0.0)) : both (0.0);
                const Pair through = up - down, early = 1.0 - bc / t.vaf;
                const Pair ic = through * early - down / t.br, ib = up / t.bf + down / t.br;
                const Pair icBe = up / vt * early, icBc = -down / vt * (early + 1.0 / t.br) - through / t.vaf;
                const Pair ibBe = up / (vt * t.bf), ibBc = down / (vt * t.br);
                const Pair ve = emitterOhms * (ic + ib), veBe = emitterOhms * (icBe + ibBe), veBc = emitterOhms * (icBc + ibBc);
                const Pair vb = ve + be, vc = vb - bc, vbBe = veBe + 1.0, vcBc = veBc - 1.0;   // the base by bc moves as the emitter, the collector by be as the base
                // What flows into the base, and into the collector.
                const Pair f = source - (sourceY + baseY) * vb - y * bc - held - ib;
                const Pair g = brings - siemens * vc + y * bc + held - ic;
                const Pair fBe = -(sourceY + baseY) * vbBe - ibBe, fBc = -(sourceY + baseY) * veBc - y - ibBc;
                const Pair gBe = -siemens * vbBe - icBe, gBc = -siemens * vcBc + y - icBc;
                const Pair over = -1.0 / (fBe * gBc - fBc * gBe);
                Pair dBe = (f * gBc - g * fBc) * over, dBc = (fBe * g - gBe * f) * over;
                const Pair farBc = magnitude (dBc);
                const Mask near = (magnitude (dBe) < 2.0e-5) & ((farBc < 2.0e-5) | (bc + farBc < -0.5));
                // A junction must not be thrown far up its exponential: beyond that it is let climb by the logarithm.
                if (const Mask far = (dBe > 2.0 * vt) & (be + dBe > 0.5); any (far))
                    dBe = far ? vt * log (far ? 1.0 + dBe / vt : both (1.0)) : dBe;
                if (const Mask far = (bc + dBc > 0.45) & (dBc > 2.0 * vt); any (far))
                    dBc = far ? (bc > 0.4 ? vt * log (far ? 1.0 + dBc / vt : both (1.0)) : 0.45 - bc) : dBc;
                dBe = there ? both (0.0) : dBe;
                dBc = there ? both (0.0) : dBc;
                be += dBe;
                bc += dBc;
                base = there ? base : vb + vbBe * dBe + veBc * dBc;
                there |= near;
                if (all (there))
                    break;
            }
            collector = base - bc;
            emitterAmps = (base - be) / emitterOhms;
        }
    };

    static constexpr double diodeVolts = saw::siliconN * saw::vt;

    // What the op-amp's feedback takes at `v` volts, output over input.
    static Pair diodeAmps (Pair y, Pair v)
    {
        const Pair grown = saw::siliconIs * exp (least (v > 0.0 ? v / (2.0 * diodeVolts) : -v / diodeVolts, both (100.0)));
        return y * v + (v > 0.0 ? grown : -grown);
    }

    // The volts across it, output over input: `y` times them and the diodes' currents make `amps`. Two in
    // series one way, one the other.
    static Pair diodes (Pair y, Pair amps, Pair v)
    {
        const double n = diodeVolts;
        Mask there {};
        for (int i = 0; i < 40; ++i)
        {
            const Mask two = v > 0.0, opens = (v > 0.2) | (v < -0.1);   // under a nanoamp short of that
            const Pair per = two ? both (0.5 / n) : both (-1.0 / n), grown = opens ? saw::siliconIs * exp (v * per) : both (0.0);
            Pair move = (amps - y * v - (two ? grown : -grown)) / (y + grown * magnitude (per));
            const Pair far = magnitude (move), scale = move > 0.0 ? both (2.0 * n) : both (n);
            const Mask near = far < 1.0e-5;
            if (const Mask leaps = (far > 2.0 * scale) & (move > 0.0 ? v + move > 0.8 : v + move < -0.4); any (leaps))
            {
                const Pair climbs = scale * log (1.0 + far / scale);
                move = leaps ? (move > 0.0 ? climbs : -climbs) : move;
            }
            v += there ? both (0.0) : move;
            there |= near;
            if (all (there))
                break;
        }
        return v;
    }

    // From the op-amp's output, less what C12 holds, to the next one's input against rest.
    Pair clip (Pair from)
    {
        using namespace saw;
        const double n = diodeVolts, g = germaniumN * vt;
        const Pair ohms = 20.0e3 + germaniumOhms + c12.ohms, y = y16, back = c16.held / c16.ohms + y15 * c15.held;
        Pair k = clipped + within (clipped - clippedBefore, -0.05, 0.05), amps {};
        clippedBefore = clipped;
        Mask there {};
        for (int i = 0; i < 40; ++i)
        {
            const Pair grown = exp (magnitude (k) / n), other = 1.0 / grown, drawn = siliconIs * (grown - other);
            const Pair now = y * k - back + (k < 0.0 ? -drawn : drawn);
            const Pair slope = y + siliconIs * (grown + other) / n, half2 = now / (2.0 * germaniumIs), long2 = root (half2 * half2 + 1.0);
            const Pair falls = g * log (magnitude (half2) + long2);
            const Pair f = from - ohms * now - (now < 0.0 ? -falls : falls) - k, fall = (ohms + g / (2.0 * germaniumIs * long2)) * slope + 1.0;
            Pair move = f / fall;
            const Pair far = magnitude (move);
            const Mask near = far < 1.0e-5;
            if (const Mask leaps = (far > 2.0 * n) & (magnitude (k + move) > 0.4); any (leaps))
            {
                const Pair climbs = n * log (1.0 + far / n);
                move = leaps ? (move < 0.0 ? -climbs : climbs) : move;
            }
            k += there ? both (0.0) : move;
            amps = there ? amps : near ? now + slope * move : now;
            there |= near;
            if (all (there))
                break;
        }
        clipped = k;
        c12.take (amps);
        const Pair i15 = y15 * (k - c15.held);
        c16.take ((k - c16.held) / c16.ohms);
        c15.take (i15);
        return 68.0e3 * i15;
    }

    // A capacitor in series with an op-amp that turns another into a coil: from the wiper it is `y` times the wiper's volts
    // over behind().
    struct Tuned
    {
        Pair y {};
        void set (Pair series, Pair turned, double toHalf, double sampleRate)
        {
            a = { 0.5 / (series * sampleRate) };
            b = { 0.5 / (turned * sampleRate) };
            coil = (toHalf + b.ohms) / (1.0 + b.ohms / 330.0);
            y = 1.0 / (a.ohms + coil);
        }
        void reset() { a.held = b.held = both (0.0); }
        Pair behind() const { return a.held + b.held * (1.0 - coil / 330.0); }
        void step (Pair volts)
        {
            const Pair amps = y * (volts - behind()), inB = (amps - b.held / 330.0) / (1.0 + b.ohms / 330.0);
            a.take (amps);
            b.take (inB);
        }
        Capacitor a, b;
        Pair coil {};
    };

    void pots()
    {
        using namespace saw;
        const auto law = [] (double base, double turn) { return (std::pow (base, turn) - 1.0) / (base - 1.0); };
        const auto mirrored = [&] (double turn) { return turn < 0.5 ? 0.5 * law (taperA, 2.0 * turn) : 1.0 - 0.5 * law (taperA, 2.0 - 2.0 * turn); };
        const double dist = law (taperD, turns[0]), l = mirrored (turns[1]), h = mirrored (turns[2]), level = law (taperA, turns[3]), end = 1.0e-3;
        y31 = 1.0 / (150.0 + (250.0e3 * dist + potEnd) + c31.ohms);
        y22 = 1.0 / (47.0e3 + (250.0e3 * (1.0 - dist) + potEnd) + c22.ohms);
        lowMinus = 1.0 / (10.0e3 * (1.0 - l) + end);
        lowPlus = 1.0 / (10.0e3 * l + end);
        highMinus = 1.0 / (10.0e3 * (1.0 - h) + end);
        highPlus = 1.0 / (10.0e3 * h + end);
        highY = highs[0].y + highs[1].y;
        lowAll = lowMinus + lowPlus + lows.y;
        highAll = highMinus + highPlus + highY;
        plusLow = lowPlus * lows.y / lowAll;
        minusLow = lowMinus * lows.y / lowAll;
        plusHigh = highPlus * highY / highAll;
        minusHigh = highMinus * highY / highAll;
        plusOhms = 1.0 / (1.0 / 3.3e3 + plusLow + plusHigh);
        // Behind them R53 with C34, LEVEL, C32 with the switch, R50 beside R48, C7 and the follower's base with R12.
        y34 = 1.0 / (10.0e3 + c34.ohms + 10.0e3 * (1.0 - level) + end);
        y7 = 1.0 / (c7.ohms + followerOhms);
        node3 = 1.0 / (1.0 / 500.0e3 + y7);
        y32 = 1.0 / (switchOhms + c32.ohms + node3);
        node2 = 1.0 / (y34 + 1.0 / (10.0e3 * level + end) + y32);
    }

    // The output follower between its base's resistors and what its emitter feeds.
    static constexpr double jackOhms = 1.0 / (1.0 / 100.0e3 + 1.0 / circuit::odLoad);
    static constexpr double loop = (saw::followerGm + saw::followerGpi) / (1.0 / 10.0e3 + 1.0 / (1.0e3 + jackOhms));
    static constexpr double followerOhms = 1.0 / (1.0 / 470.0e3 + saw::followerGpi / (1.0 + loop));

    double rate = 384000.0, turns[4] { 0.5, 0.5, 0.5, 1.0 }, lowMinus = 0.0, lowPlus = 0.0, highMinus = 0.0, highPlus = 0.0;
    Capacitor c1, c3, c4, c5, c6, c7, c9, c11, c12, c15, c16, c22, c31, c32, c33, c34;
    Pair y1 {}, y3 {}, y6 {}, y7 {}, y9 {}, y11 {}, y15 {}, y16 {}, y22 {}, y31 {}, y32 {}, y33 {}, y34 {}, node2 {}, node3 {};   // what each capacitor is in series with, or a node hangs on: siemens, and for the nodes ohms
    Stage one, two, restOne, restTwo;
    Tuned lows, highs[2];
    Pair restFollower {}, restRail {}, s {}, feedAmps {}, across {}, acrossBefore {}, clipped {}, clippedBefore {}, limit {};
    Pair highY { 1.0, 1.0 }, lowAll { 1.0, 1.0 }, highAll { 1.0, 1.0 }, plusLow {}, minusLow {}, plusHigh {}, minusHigh {}, plusOhms {};
};
}
