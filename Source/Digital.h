// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Delay.h"
#include "Overdrive.h"
#include <cstdint>

namespace antiphase
{
// The echo of a digital delay pedal (see Circuit.h), in that pedal's own volts, each stage measured from where it rests and all
// of them the same way up. Per side: pre-emphasis, three low-pass sections, a compressor, a sampler with twelve bits, a memory,
// two more sections, an expander, and the mixer that takes the pre-emphasis back. The repeats go from the expander straight
// into the compressor again. The time knob turns the clock, so it bends the pitch of what is in the memory.
// ponytail: left out are the input buffer and the mixer's headroom (the dry signal is the untouched one), the coupling
// capacitors below 2 Hz, and the ladder's tolerance: its steps are all one size here.
struct Digital
{
    // A resistor with another and a capacitor in series across it, fed a current: the volts over it.
    struct Across
    {
        void prepare (double rate, double ohms, double series, double farads)
        {
            half = 0.5 / (farads * rate);
            y = 1.0 / (series + half);
            all = 1.0 / (1.0 / ohms + y);
        }

        double process (double amps, double least, double most)
        {
            const double v = std::clamp ((amps + y * q) * all, least, most);
            q += 2.0 * half * y * (v - q);
            return v;
        }

        double half = 0.0, y = 0.0, all = 0.0, q = 0.0;
    };

    struct Side
    {
        Side()
        {
            using namespace circuit;
            in.add (0, 1, 0.0, digitalC2);
            in.add (1, -1, digitalR7, 0.0);
            in.add (1, -1, digitalR8, digitalC4);
            out.add (0, 1, 0.0, digitalCout);
            out.add (1, -1, digitalRbias, 0.0);
            out.add (1, 2, 0.0, digitalCout);
            out.add (2, -1, 0.5 * digitalPot, 0.0);
            out.add (2, -1, digitalR14, digitalC13);
            again.add (0, 1, 0.0, digitalC26);
            again.add (1, -1, digitalR28, 0.0);
            again.add (1, -1, digitalR29, digitalC19);
        }

        void prepare (double sampleRate)
        {
            using namespace circuit;
            rate = sampleRate;
            in.prepare (rate), out.prepare (rate), again.prepare (rate);
            Followers<3, true, true>::Values first[3];
            for (int i = 0; i < 3; ++i)
                first[i] = { digitalC1[0][i], digitalCground[0][i] + digitalCbase, digitalR, digitalAmps[0][i], false };
            Followers<2, false, true>::Values second[2];
            for (int i = 0; i < 2; ++i)
                second[i] = { digitalC1[1][i], digitalCground[1][i] + digitalCbase, digitalR, digitalAmps[1][i], false };
            pre.solve (first, rate, 0.0, digitalR28, 1.0, digitalR29, digitalC19);
            post.solve (second, rate, 0.0, digitalCellOhms + 2.7e3);
            raise.prepare (rate, digitalR12, 0.0, digitalC5);
            widen.prepare (rate, digitalR28, digitalR29, digitalC19);
            mix.prepare (rate, digitalR16, digitalR15, digitalC10);
            k39 = 1.0 - std::exp (-1.0 / (digitalC39 * digitalR50 * rate));
            kRect = 1.0 - std::exp (-1.0 / (digitalRectSeconds * rate));
            setClock (period, length);
            reset();
        }

        void reset()
        {
            in.reset(), out.reset(), again.reset();
            pre.reset();
            post.reset();
            raise.q = widen.q = mix.q = 0.0;
            std::fill (std::begin (memory), std::end (memory), restCode());
            pos = 0;
            code = restCode();
            c39 = level = levelOut = phase = held = pending = previous = repeated = 0.0;
        }

        // The sampling clock's period, and how many of them the memory is long.
        void setClock (double seconds, int words)
        {
            period = seconds;
            length = words;
            step = std::min (0.99, 1.0 / (period * rate));
        }

        // F.BACK's place, 0 to 1. Its wiper's own resistance stands in series with what it feeds.
        void setRepeats (double turn)
        {
            repeats = turn;
            again.set (0, circuit::digitalPot * turn * (1.0 - turn));
        }

        static double drawn (NetworkOf<double, 2>& net, double v)   // the current a network takes from what drives it, which is what arrives at its far end
        {
            return net.draw (v);
        }

        double emphasis (double v)   // to check point 1
        {
            return raise.process (drawn (in, v), -circuit::digitalAmpSwing, circuit::digitalAmpSwing);
        }

        double filter (double v) { return pre.process (v); }
        double front (double v) { return filter (emphasis (v)); }   // to check point 2

        double into (double v) const { return v / circuit::digitalR28 + pre.v[pre.nodes - 1] / circuit::digitalR29; }   // the current from there into the compressor

        // The compressor's output is what sends this current back through its gain cell, whose gain goes with the output's own mean
        // level. That level already contains this sample: a quadratic.
        double compress (double amps)
        {
            using namespace circuit;
            const double b = (1.0 - kRect) * level + echoRectFloor, wanted = digitalCell * std::abs (amps);
            const double seen = 2.0 * wanted / (b + std::sqrt (b * b + 4.0 * kRect * wanted));
            const double v = std::clamp (std::copysign (seen / digitalPressShare, amps), digitalChipLow - digitalRest, digitalChipHigh - digitalRest);
            level += kRect * (std::abs (v) * digitalPressShare - level);
            return v;
        }

        static double codeOf (double v)   // the last of the ladder's steps under it, as successive approximation leaves it
        {
            using namespace circuit;
            return std::clamp (std::floor ((v + digitalRest - digitalLow) / digitalStep), 0.0, 4095.0);
        }

        static uint16_t restCode() { return (uint16_t) codeOf (0.0); }

        // Sampled, written, and what went in `length` clocks earlier put out and held.
        double line (double v)
        {
            double now = held, early = 0.0;
            phase += step;
            if (phase >= 1.0)   // a clock edge since the last sample, `since` samples ago: as in the chorus
            {
                phase -= 1.0;
                const double since = phase / step;
                const double next = ((double) memory[(pos - length) & (circuit::digitalWords - 1)] - restCode()) * circuit::digitalStep;
                code = codeOf (v - since * (v - previous));
                if (! hold)   // the converter goes on, nothing is written
                    memory[pos] = (uint16_t) code;
                pos = (pos + 1) & (circuit::digitalWords - 1);
                const double jump = next - held;
                early = 0.5 * jump * since * since;
                now = next - 0.5 * jump * (1.0 - since) * (1.0 - since);
                held = next;
            }
            const double y = pending + early;
            pending = now;
            previous = v;
            return y;
        }

        double rebuild (double v)   // to check point 4
        {
            c39 += k39 * (v - c39);
            return post.process (v - c39);
        }

        double expand (double v)
        {
            using namespace circuit;
            const double seen = v * digitalWidenShare;
            levelOut += kRect * (std::abs (seen) - levelOut);
            return widen.process (seen * (levelOut + echoRectFloor) / digitalCell, digitalWideRest - digitalChipHigh, digitalWideRest - digitalChipLow);   // it inverts
        }

        double leave (double v)   // through the mixer, E.LEVEL at its top
        {
            out.step (v);
            return mix.process (out.amps (4), -100.0, 100.0);
        }

        double process (double dry)
        {
            const double pressed = compress (into (front (dry) + noiseVolts * noise()) + repeated);
            const double heard = leave (expand (rebuild (line (pressed))));
            repeated = drawn (again, repeats * out.volts (2));
            return heard;
        }

        NetworkOf<double, 2> in, again;
        Network out;
        Followers<3, true, true> pre;
        Followers<2, false, true> post;
        Across raise, widen, mix;
        uint16_t memory[circuit::digitalWords] {};
        int pos = 0, length = 16384;
        bool hold = false;
        double rate = 384000.0, period = 25.0e-6, step = 0.1, k39 = 1.0, kRect = 1.0, repeats = 0.0, repeated = 0.0, noiseVolts = 0.0;
        double c39 = 0.0, level = 0.0, levelOut = 0.0, phase = 0.0, held = 0.0, pending = 0.0, previous = 0.0, code = 0.0;
        WhiteNoise noise;
    };

    void prepare (double sampleRate)
    {
        for (auto& side : sides)
            side.prepare (sampleRate);
        sides[1].noise.seed = 0x85EBCA6Bu;
    }

    void reset()
    {
        for (auto& side : sides)
            side.reset();
    }

    // The time knob's place, 0 to 1, as the clock's period, and what that makes of each of the three memory lengths.
    static double periodAt (double turn) { return circuit::digitalPeriodMin * std::pow (circuit::digitalPeriodMax / circuit::digitalPeriodMin, turn); }
    static double secondsAt (int range, double turn) { return circuit::digitalLengths[range] * periodAt (turn); }
    static double turnFor (int range, double seconds)
    {
        using namespace circuit;
        return std::clamp (std::log (seconds / (digitalLengths[range] * digitalPeriodMin)) / std::log (digitalPeriodMax / digitalPeriodMin), 0.0, 1.0);
    }

    // On hold the memory is as long as it gets. Channels apart: each side is its own pedal with its own clock.
    void setTime (int range, double turn, bool hold, bool apart)
    {
        const double lean = apart ? circuit::apartEchoClock : 0.0, seconds = periodAt (turn);
        for (int i = 0; i < 2; ++i)
        {
            sides[i].hold = hold;
            sides[i].setClock (seconds * (i == 0 ? 1.0 - lean : 1.0 + lean), circuit::digitalLengths[hold ? 2 : range]);
        }
    }

    double delaySeconds (int side) const { return sides[side].length * sides[side].period; }

    void setRepeats (double turn)
    {
        for (auto& side : sides)
            side.setRepeats (turn);
    }

    // What a repeat is of the one before it at mid pitch, for the panel: F.BACK's wiper has resistance, most of it halfway round.
    static double repeatGain (double turn)
    {
        using namespace circuit;
        return digitalTop * turn * digitalR28 / (digitalR28 + digitalPot * turn * (1.0 - turn));
    }

    // The first echo against the dry signal. E.LEVEL stops at -0.1 dB; over that it is made louder afterwards.
    void setLevelDb (double db) { volume = std::pow (10.0, db / 20.0) / circuit::digitalTop * circuit::fullScaleVolts / circuit::digitalFullScaleVolts; }

    // 0 dB is the printed residual noise; -60 dB or below switches it off, and only the rounding to twelve bits is left.
    void setNoiseDb (double db)
    {
        for (auto& side : sides)
            side.noiseVolts = db <= -60.0 ? 0.0 : circuit::digitalNoiseVolts * std::sqrt (side.rate / 384000.0) * std::pow (10.0, db / 20.0);
    }

    // Both sides, in the volts the rest of the chain uses. The dry signal is inverted twice, the echo four times: all one way up.
    void process (double& left, double& right)
    {
        double* io[2] = { &left, &right };
        for (int i = 0; i < 2; ++i)
            *io[i] += volume * sides[i].process (*io[i] * (circuit::digitalFullScaleVolts / circuit::fullScaleVolts));
    }

    Side sides[2];
    double volume = 0.0;
};
}
