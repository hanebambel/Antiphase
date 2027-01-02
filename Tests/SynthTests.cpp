// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel

// The instrument: every law of its voice against the figure it comes from.
#include "../Source/Five.h"
#include "../Source/Fold.h"
#include "../Source/Gated.h"
#include "../Source/LowpassGate.h"
#include "../Source/Mono.h"
#include "../Source/Pair.h"
#include "../Source/Semi.h"
#include "../Source/Synth.h"
#include <fstream>
#include <sstream>
#include <array>
#include <complex>
#include <cstdio>
#include <iostream>
#include <vector>

using namespace antiphase;
static int failures = 0;
#define CHECK(c) do { if (! (c)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " << #c << std::endl; } } while (false)

static constexpr double rate = 192000.0;

static double dB (double v) { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

// Amplitude of one frequency in x, over a Hann window.
static double tone (const std::vector<double>& x, double hz)
{
    std::complex<double> sum;
    double weight = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * (double) i / (double) x.size());
        sum += w * x[i] * std::polar (1.0, -2.0 * M_PI * hz * (double) i / rate);
        weight += w;
    }
    return 2.0 * std::abs (sum) / weight;
}

static double span (const std::vector<double>& x) { const auto [a, b] = std::minmax_element (x.begin(), x.end()); return *b - *a; }

// Pitch from the rising crossings of the mean.
static double pitch (const std::vector<double>& x)
{
    double mean = 0.0, first = -1.0, last = -1.0;
    for (double v : x) mean += v / (double) x.size();
    int count = -1;
    for (size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < mean && x[i] >= mean)
        {
            last = (double) i - (x[i] - mean) / (x[i] - x[i - 1]);
            if (++count == 0) first = last;
        }
    return count > 0 ? count * rate / (last - first) : 0.0;
}

template <typename F> static std::vector<double> run (Synth& s, double seconds, F probe)
{
    std::vector<double> out;
    for (int i = 0; i < (int) (seconds * rate); ++i)
    {
        double l, r;
        s.process (l, r);
        out.push_back (probe (l, r));
    }
    return out;
}

static Synth fresh (const SynthParams& p) { Synth s; s.prepare (rate); s.setParams (p); s.reset(); return s; }
static double cents (double a, double b) { return 1200.0 * std::log2 (a / b); }

// One clock divided by whole numbers: A4 sits at 440.8 Hz, ranges are exact octaves, two voices never beat.
static void testPitch()
{
    SynthParams p;
    for (int range = 0; range < 3; ++range)
        for (int note : { 36, 69, 96 })
        {
            p.range = range;
            auto s = fresh (p);
            s.noteOn (note);
            run (s, 0.05, [] (double, double) { return 0.0; });
            const double hz = pitch (run (s, 0.5, [&] (double, double) { return s.filterIn (0); }));
            const double want = 440.8 * std::exp2 ((note - 69) / 12.0 + range - 1);
            std::cout << "note " << note << " range " << range << ": " << hz << " Hz, " << cents (hz, want) << " cents from the law\n";
            CHECK (std::abs (cents (hz, want)) < 2.0);
        }
}

// What each source puts on the filter's input (section 1 of the notes; the hybrid's inner resistors are borrowed).
static void testMixer()
{
    struct Case { const char* name; bool saw, pulse; double sub, noise, want, within; };
    for (const auto& c : { Case { "saw", true, false, 0, 0, 0.42, 0.02 }, { "pulse", false, true, 0, 0, 0.33, 0.02 }, { "sub", false, false, 1, 0, 0.60, 0.04 } })
    {
        SynthParams p;
        p.saw = c.saw; p.pulse = c.pulse; p.sub = c.sub; p.noise = c.noise; p.cutoff = 1.0;
        auto s = fresh (p);
        s.noteOn (48);
        run (s, 0.05, [] (double, double) { return 0.0; });
        const double got = span (run (s, 0.1, [&] (double, double) { return s.filterIn (0); }));
        std::cout << c.name << ": " << got << " V p-p at the filter's input, " << c.want << " worked out\n";
        CHECK (std::abs (got - c.want) < c.within);
    }
    // Both at once: they add, and the sub is an octave down.
    SynthParams p;
    p.pulse = true; p.sub = 1.0;
    auto s = fresh (p);
    s.noteOn (69);
    run (s, 0.05, [] (double, double) { return 0.0; });
    const auto x = run (s, 0.5, [&] (double, double) { return s.filterIn (0); });
    CHECK (tone (x, 220.4) > 0.1);
    CHECK (tone (x, 440.8) > 0.1);
}

static void testPulseWidth()
{
    for (double slider : { 0.0, 0.5, 1.0 })
    {
        SynthParams p;
        p.saw = false; p.pulse = true; p.pwm = slider;
        auto s = fresh (p);
        s.noteOn (48);
        run (s, 0.05, [] (double, double) { return 0.0; });
        const auto x = run (s, 0.2, [&] (double, double) { return s.filterIn (0); });
        const auto [lo, hi] = std::minmax_element (x.begin(), x.end());
        double high = 0.0;
        for (double v : x) high += v > 0.5 * (*lo + *hi) ? 1.0 / (double) x.size() : 0.0;
        std::cout << "pulse width at " << slider << ": " << 100.0 * high << " %\n";
        CHECK (std::abs (high - (0.5 + 0.455 * slider)) < 0.01);
    }
}

// The highest key's harmonics must not fold back into the audible range.
static void testAliasing()
{
    SynthParams p;
    p.pulse = true; p.pwm = 0.3; p.range = 2;
    auto s = fresh (p);
    s.noteOn (95);
    run (s, 0.05, [] (double, double) { return 0.0; });
    const auto x = run (s, 0.5, [&] (double, double) { return s.filterIn (0); });
    const double f = pitch (x), top = tone (x, f);
    double worst = 0.0;
    for (int k = 1; k < 200; ++k)
    {
        const double folded = std::abs (k * f - rate * std::round (k * f / rate));
        if (k * f > 0.5 * rate && folded < 20000.0 && std::abs (folded / f - std::round (folded / f)) > 0.02)
            worst = std::max (worst, tone (x, folded));
    }
    std::cout << "highest key, " << f << " Hz: worst fold-back under 20 kHz " << dB (worst / top) << " dB\n";
    CHECK (dB (worst / top) < -60.0);
}

// The factory's cutoff trim: resonance and key follow full, slider at 49 of 127, C4 sings at 248 Hz and C6 at 992.
static void testCutoff()
{
    SynthParams p;
    p.saw = false; p.cutoff = 49.0 / 127.0; p.resonance = 1.0; p.keyToCutoff = 1.0;
    for (auto [note, want] : { std::pair { 60, 248.0 }, { 84, 992.0 } })
    {
        auto s = fresh (p);
        s.noteOn (note);
        run (s, 1.5, [] (double, double) { return 0.0; });
        const auto x = run (s, 0.5, [&] (double, double) { return s.filterOut (0); });
        std::cout << "key " << note << ": the filter sings at " << pitch (x) << " Hz (" << want << "), " << span (x) << " V p-p (4.8)\n";
        CHECK (std::abs (cents (pitch (x), want)) < 10.0);
        CHECK (std::abs (span (x) - 4.8) < 0.15);
    }
}

// Straight attack from one pass to 3.3 s; the fall to 10 % as the firmware's arithmetic gives it.
static void testEnvelope()
{
    const auto time = [] (SynthParams p, bool falling, double level)
    {
        auto s = fresh (p);
        s.noteOn (60);
        double t = 0.0, peak = -1.0;
        for (;; t += 1.0 / rate)
        {
            double l, r;
            s.process (l, r);
            if (! falling && s.envelope (0) >= level) return t;
            if (falling && peak < 0.0 && s.envelope (0) > 0.999) peak = t;
            if (falling && peak >= 0.0 && s.envelope (0) <= level) return t - peak;
            if (t > 30.0) return 99.0;
        }
    };
    SynthParams p;
    p.attack = 1.0;
    const double slow = time (p, false, 0.999);
    p.attack = 0.0;
    const double fast = time (p, false, 0.999);
    std::cout << "attack: " << 1000 * fast << " ms to " << slow << " s\n";
    CHECK (fast < 0.0045);
    CHECK (std::abs (slow - 3.28) < 0.1);
    p.sustain = 0.0;
    for (auto [slider, want] : { std::pair { 0.2, 0.22 }, { 0.5, 2.2 }, { 0.8, 5.3 } })
    {
        p.decay = slider;
        const double got = time (p, true, 0.1);
        std::cout << "decay at " << 10 * slider << ": " << got << " s to 10 % (" << want << ")\n";
        CHECK (std::abs (got / want - 1.0) < 0.2);
    }
    // Steps: between two passes the level stands still.
    p.attack = 0.5;
    auto s = fresh (p);
    s.noteOn (60);
    const auto e = run (s, 0.1, [&] (double, double) { return s.envelope (0); });
    int moves = 0;
    for (size_t i = 1; i < e.size(); ++i) moves += e[i] != e[i - 1];
    CHECK (std::abs (moves - 24) <= 1);
}

static void testLfo()
{
    for (auto [slider, want] : { std::pair { 1.0, 29.8 }, { 0.5, 5.3 } })
    {
        SynthParams p;
        p.lfoRate = slider;
        auto s = fresh (p);
        const double got = pitch (run (s, 3.0, [&] (double, double) { return s.lfo(); }));
        std::cout << "LFO at " << 10 * slider << ": " << got << " Hz\n";
        CHECK (std::abs (got / want - 1.0) < 0.12);
    }
    // Full depth on pitch is four semitones either way.
    SynthParams p;
    p.lfoRate = 0.0; p.pitchLfo = 1.0;
    auto s = fresh (p);
    s.noteOn (69);
    double lo = 1e9, hi = 0.0;
    for (int i = 0; i < 300; ++i)
    {
        const double f = pitch (run (s, 0.1, [&] (double, double) { return s.filterIn (0); }));
        lo = std::min (lo, f); hi = std::max (hi, f);
    }
    std::cout << "vibrato at full: " << cents (hi, 440.8) << " and " << cents (lo, 440.8) << " cents\n";
    CHECK (std::abs (cents (hi, 440.8) - 398) < 15);
    CHECK (std::abs (cents (lo, 440.8) + 398) < 15);
}

static void testAssignment()
{
    SynthParams p;
    auto s = fresh (p);
    for (int n = 60; n < 67; ++n) s.noteOn (n);
    int held = 0;
    for (int v = 0; v < Synth::voices; ++v) { held += s.gated (v); CHECK (s.noteOf (v) == 60 + v); }
    CHECK (held == 6);                              // the seventh key is not heard
    s.noteOff (62);
    s.noteOff (61);
    s.noteOn (62);                                  // the voice that played it last
    CHECK (s.noteOf (2) == 62 && s.gated (2) && ! s.gated (1));
    s.noteOff (64);
    s.noteOn (70);                                  // otherwise the one free the longest
    CHECK (s.noteOf (1) == 70 && ! s.gated (4));
    s.setHold (true);
    s.noteOff (60);
    CHECK (s.gated (0));
    s.setHold (false);
    CHECK (! s.gated (0));
}

// Silent when nothing is played; a chord comes out finite and under full scale; the amplifier's level law.
static void testOutput()
{
    SynthParams p;
    auto s = fresh (p);
    CHECK (span (run (s, 0.2, [] (double l, double) { return l; })) < 1.0e-6);
    double level[2];
    for (int i = 0; i < 2; ++i)
    {
        p.level = i;
        auto q = fresh (p);
        for (int n : { 48, 55, 60, 64, 67, 72 }) q.noteOn (n);
        run (q, 0.2, [] (double, double) { return 0.0; });
        const auto x = run (q, 0.5, [] (double l, double) { return l; });
        double sum = 0.0;
        for (double v : x) { CHECK (std::isfinite (v)); sum += v * v; }
        level[i] = 10.0 * std::log10 (sum / (double) x.size());
        std::cout << "six keys, level " << i << ": " << level[i] << " dBFS rms, " << dB (0.5 * span (x)) << " peak\n";
        CHECK (0.5 * span (x) < 1.0);
    }
    CHECK (std::abs (level[1] - level[0] - 21.1) < 0.3);
}

// ---- The two older instruments. "Recorded" figures were measured on a real one's published recordings
// (docs/juno-60-recordings.md); the model takes its attack's shape and its LFO's rates from them,
// and nothing else that is checked here.

static double steadyTone (SynthParams p, int note, double hz)
{
    auto s = fresh (p);
    s.noteOn (note);
    run (s, 0.3, [] (double, double) { return 0.0; });
    return tone (run (s, 0.5, [] (double l, double) { return l; }), hz);
}

static void testOlderMixer()
{
    struct Case { const char* name; bool saw, pulse; double sub, want; };
    for (int model : { 0, 1 })
        for (const auto& c : { Case { "saw", true, false, 0, 0.57 }, { "pulse", false, true, 0, 0.57 }, { "sub", false, false, 1, model == 0 ? 0.64 : 0.58 } })
        {
            SynthParams p;
            p.model = model; p.saw = c.saw; p.pulse = c.pulse; p.sub = c.sub; p.cutoff = 1.0;
            auto s = fresh (p);
            s.noteOn (48);
            run (s, 0.05, [] (double, double) { return 0.0; });
            const double got = span (run (s, 0.1, [&] (double, double) { return s.filterIn (0); }));
            std::cout << "model " << model << " " << c.name << ": " << got << " V p-p (" << c.want << ")\n";
            CHECK (std::abs (got / c.want - 1.0) < 0.06);
        }
}

static void testOlderCutoff()
{
    // The factory's trims: 248 and 992 Hz, 4 V p-p behind the amplifier for the filter's own tone and for a pulse.
    struct Case { int model; double slider; int range, note; double want, within; };
    for (const auto& c : { Case { 0, 0.5, 0, 36, 248.0, 10.0 }, { 0, 0.5, 0, 60, 992.0, 10.0 }, { 1, 0.3, 1, 60, 248.0, 10.0 }, { 1, 0.3, 1, 84, 992.0, 10.0 } })
    {
        SynthParams p;
        p.model = c.model; p.saw = false; p.cutoff = c.slider; p.range = c.range; p.resonance = 1.0; p.keyToCutoff = 1.0;
        auto s = fresh (p);
        s.noteOn (c.note);
        run (s, 1.5, [] (double, double) { return 0.0; });
        const auto x = run (s, 0.5, [&] (double, double) { return s.voiceOut (0); });
        std::cout << "model " << c.model << " sings at " << pitch (x) << " Hz (" << c.want << "), " << span (x) << " V p-p (4)\n";
        CHECK (std::abs (cents (pitch (x), c.want)) < c.within);
        CHECK (std::abs (span (x) - 4.0) < 0.1);
    }
    for (int model : { 0, 1 })
    {
        SynthParams p;
        p.model = model; p.saw = false; p.pulse = true; p.cutoff = 1.0;
        auto s = fresh (p);
        s.noteOn (72);
        run (s, 1.0, [] (double, double) { return 0.0; });   // a new note's offset takes half a second to drain
        const double got = span (run (s, 0.1, [&] (double, double) { return s.voiceOut (0); }));
        std::cout << "model " << model << " pulse behind the amplifier: " << got << " V p-p (4)\n";
        CHECK (std::abs (got - 4.0) < 0.1);
    }
}

static void testRecordedCutoff()
{
    // What the running filter does to a saw at 54.9 Hz, against the same note recorded with the filter open and at two
    // slider positions (its harmonics there fit this filter within 0.1 dB, at 1247 and 15747 Hz).
    for (auto [slider, hz] : { std::pair { 0.5, 1247.0 }, { 0.75, 15747.0 } })
    {
        const auto& k = older[1];
        const double ours = k.cutoffAt * std::exp2 ((slider - k.slider) * k.octaves);
        std::cout << "slider " << slider << ": " << ours << " Hz (recorded " << hz << ")\n";
        CHECK (std::abs (std::log2 (ours / hz)) < 0.5);   // the sliders were set by hand: a third of a division
    }
    // Key follow all the way up: two octaves of keys are two octaves of cutoff, about C4 (recorded: 423, 1025 without, 1705 Hz).
    SynthParams p;
    p.model = 1; p.saw = false; p.cutoff = 0.4; p.resonance = 1.0;
    double sung[3];
    for (int i = 0; i < 3; ++i)
    {
        p.keyToCutoff = i == 1 ? 0.0 : 1.0;
        auto s = fresh (p);
        s.noteOn (i == 0 ? 45 : 69);
        run (s, 1.0, [] (double, double) { return 0.0; });
        sung[i] = pitch (run (s, 0.3, [&] (double, double) { return s.voiceOut (0); }));
    }
    std::cout << "key follow: " << std::log2 (sung[1] / sung[0]) << " octaves down at A2 (recorded 1.28), " << std::log2 (sung[2] / sung[1]) << " up at A4 (0.73)\n";
    CHECK (std::abs (std::log2 (sung[1] / sung[0]) - 1.28) < 0.06);
    CHECK (std::abs (std::log2 (sung[2] / sung[1]) - 0.73) < 0.06);
}

static void testOlderHpf()
{
    // Corner frequencies from two tones either side: recorded 255, 557 and 1337 Hz for the three positions.
    for (auto [position, printed, recorded] : { std::tuple { 1, 235.0, 255.0 }, { 2, 517.0, 557.0 }, { 3, 1100.0, 1337.0 } })
    {
        SynthParams p;
        p.model = 1; p.cutoff = 1.0; p.level = 0.0;
        const double flat = steadyTone (p, 57, 220.0);
        p.hpf = position;
        const double got = steadyTone (p, 57, 220.0), corner = 220.0 * std::sqrt (flat * flat / (got * got) - 1.0);
        std::cout << "high-pass " << position << ": " << corner << " Hz (parts " << printed << ", recorded " << recorded << ")\n";
        CHECK (std::abs (corner / printed - 1.0) < 0.03);
        CHECK (std::abs (corner / recorded - 1.0) < 0.2);
    }
    for (auto [slider, want] : { std::pair { 0.25, 639.0 }, { 0.5, 1190.0 }, { 1.0, 3070.0 } })   // the oldest one's slider, worked out from its parts
    {
        SynthParams p;
        p.model = 0; p.cutoff = 1.0;
        const double flat = steadyTone (p, 57, 220.0);
        p.hpf = 3.0 * slider;
        const double got = steadyTone (p, 57, 220.0), corner = 220.0 * std::sqrt (flat * flat / (got * got) - 1.0);
        std::cout << "sliding high-pass at " << slider << ": " << corner << " Hz (" << want << ")\n";
        CHECK (std::abs (corner / want - 1.0) < 0.06);
    }
}

static void testOlderEnvelope()
{
    // Against a recorded Juno-60, all of it behind the voice's amplifier and by the tone's fundamental, 440 Hz. The
    // sliders were set by hand, so a time may be a third off; the shape may not.
    const double step = 2.0 / 440.0;
    const auto level = [&] (Synth& s)   // two whole periods, unweighted: that is deaf to the thump a note begins with
    {
        std::complex<double> sum;
        const auto x = run (s, step, [&] (double, double) { return s.voiceOut (0); });
        for (size_t i = 0; i < x.size(); ++i)
            sum += x[i] * std::polar (1.0, -2.0 * M_PI * 440.0 * (double) i / rate);
        return 2.0 * std::abs (sum) / (double) x.size();
    };
    for (auto [slider, half, most] : { std::tuple { 0.25, 0.008, 0.017 }, { 0.5, 0.050, 0.105 }, { 0.75, 0.158, 0.325 }, { 1.0, 0.802, 1.632 } })
    {
        SynthParams p;
        p.model = 1; p.cutoff = 1.0;
        auto held = fresh (p);
        held.noteOn (69);
        run (held, 0.5, [] (double, double) { return 0.0; });
        const double full = level (held);
        p.attack = slider;
        auto s = fresh (p);
        s.noteOn (69);
        double t = 0.0, from = -1.0, at50 = 0.0, at90 = 0.0;
        for (; at90 <= 0.0 && t < 6.0; t += step)
        {
            const double now = level (s) / full;
            if (from < 0.0 && now > 0.02) from = t;
            if (at50 <= 0.0 && now > 0.5) at50 = t - from;
            if (now > 0.9) at90 = t - from;
        }
        std::cout << "attack at " << slider << ": half way after " << at50 << " s, 90 % after " << at90 << " (recorded " << half << " and " << most << ")\n";
        CHECK (std::abs (at50 - half) < 0.33 * half + step);
        CHECK (std::abs (at90 - most) < 0.33 * most + step);
        if (slider == 1.0)
            CHECK (std::abs (at90 / at50 / (most / half) - 1.0) < 0.04);
    }
    for (bool release : { false, true })
        for (auto [slider, first, second, third] : release ? std::vector { std::tuple { 0.25, 0.020, 0.064, 0.104 }, { 0.5, 0.190, 0.643, 1.037 }, { 0.75, 0.623, 2.128, 3.441 }, { 1.0, 3.298, 11.305, 18.325 } }
                                                           : std::vector { std::tuple { 0.25, 0.021, 0.066, 0.106 }, { 0.5, 0.190, 0.650, 1.070 }, { 0.75, 0.829, 2.911, 4.813 }, { 1.0, 3.245, 11.441, 18.976 } })
        {
            SynthParams p;
            p.model = 1; p.cutoff = 1.0;
            (release ? p.release : p.decay) = slider;
            p.sustain = release ? 1.0 : 0.0;
            auto s = fresh (p);
            s.noteOn (69);
            if (release)
            {
                run (s, 0.5, [] (double, double) { return 0.0; });
                s.noteOff (69);
            }
            const double start = std::max (level (s), level (s));   // the attack is over within the first
            double t = 1.5 * step, at[3] {};
            for (; at[2] <= 0.0 && t < 30.0; t += step)
            {
                const double now = level (s) / start;
                if (at[0] <= 0.0 && now < 0.5012) at[0] = t;
                if (at[1] <= 0.0 && now < 0.1) at[1] = t;
                if (now < 0.01) at[2] = t;
            }
            std::cout << (release ? "release" : "decay") << " at " << slider << ": -6, -20 and -40 dB after " << at[0] << ", " << at[1] << ", " << at[2]
                      << " s (recorded " << first << ", " << second << ", " << third << ")\n";
            CHECK (std::abs (std::log (at[1] / second)) < 0.36);
            if (slider >= 0.75)   // below that the steps of this measurement show
            {
                CHECK (std::abs (at[2] / at[1] / (third / second) - 1.0) < 0.05);
                CHECK (std::abs (at[1] / at[0] / (second / first) - 1.0) < 0.13);   // the real one is a little quicker over its first 6 dB
            }
        }
}

static void testOlderLfo()
{
    for (auto [slider, recorded] : { std::pair { 1.0, 22.3 }, { 0.5, 3.41 } })
    {
        SynthParams p;
        p.model = 1; p.lfoRate = slider;
        auto s = fresh (p);
        CHECK (std::abs (pitch (run (s, 3.0, [&] (double, double) { return s.lfo(); })) / recorded - 1.0) < 0.05);
    }
    // Vibrato swings the one clock: smooth, not in steps, and as deep as the parts give.
    for (auto [model, want] : { std::pair { 0, 150.0 }, { 1, 280.0 } })
    {
        SynthParams p;
        p.model = model; p.pitchLfo = 1.0; p.lfoRate = 0.3;
        auto s = fresh (p);
        s.noteOn (81);
        double lo = 1e9, hi = 0.0;
        for (int i = 0; i < 200; ++i)
        {
            const double f = pitch (run (s, 0.01, [&] (double, double) { return s.filterIn (0); }));
            lo = std::min (lo, f); hi = std::max (hi, f);
        }
        std::cout << "model " << model << " vibrato " << 0.5 * cents (hi, lo) << " cents either way (" << want << ")\n";
        CHECK (std::abs (0.5 * cents (hi, lo) / want - 1.0) < 0.06);
    }
}

static void testOlderWidth()
{
    // The envelope moves the width, each voice its own.
    SynthParams p;
    p.model = 1; p.saw = false; p.pulse = true; p.pwm = 1.0; p.pwmSource = 2; p.sustain = 1.0;
    for (double sustain : { 0.0, 1.0 })
    {
        p.sustain = sustain; p.decay = 0.0; p.gate = true;
        auto s = fresh (p);
        s.noteOn (48);
        run (s, 0.3, [] (double, double) { return 0.0; });
        const auto x = run (s, 0.2, [&] (double, double) { return s.filterIn (0); });
        const auto [lo, hi] = std::minmax_element (x.begin(), x.end());
        double low = 0.0;
        for (double v : x) low += v < 0.5 * (*lo + *hi) ? 1.0 / (double) x.size() : 0.0;
        const double wide = std::max (low, 1.0 - low);
        std::cout << "width from an envelope resting at " << sustain << ": " << 100 * wide << " %\n";
        CHECK (std::abs (wide - (sustain > 0.5 ? 0.94 : 0.5)) < 0.015);
    }
}

static void testOlderChorus()
{
    // Where the delay lines stand on a recorded Juno-60, in ms: fitted to a saw's harmonics, less the 0.13 ms that the
    // same fit reads too much on this model. Each line has a clock of its own, and they are not quite alike.
    struct { int chorus; double low[2], high[2]; } const recorded[] = { { 1, { 1.47, 1.47 }, { 5.09, 5.31 } }, { 2, { 1.46, 1.46 }, { 5.10, 5.31 } }, { 3, { 3.13, 3.20 }, { 3.50, 3.59 } } };
    for (const auto& [chorus, low, high] : recorded)
    {
        SynthParams p;
        p.model = 1; p.chorus = chorus;
        auto s = fresh (p);
        double least[2] { 9.0, 9.0 }, most[2] {}, l, r, side = 0.0, both = 0.0;
        s.noteOn (45);
        for (int i = 0; i < (int) (2.2 * rate); ++i)
        {
            s.process (l, r);
            for (int line = 0; line < 2; ++line)
            {
                least[line] = std::min (least[line], 1000.0 * s.chorusDelay (line));
                most[line] = std::max (most[line], 1000.0 * s.chorusDelay (line));
            }
            if (i > (int) (0.5 * rate)) { side += (l - r) * (l - r); both += (l + r) * (l + r); }
        }
        std::cout << "chorus " << chorus << ": " << least[0] << " to " << most[0] << " and " << least[1] << " to " << most[1] << " ms (recorded " << low[0] << " to " << high[0] << ", " << low[1]
                  << " to " << high[1] << "); difference against sum " << 10.0 * std::log10 (side / both) << " dB\n";
        for (int line = 0; line < 2; ++line)
        {
            CHECK (std::abs (least[line] - low[line]) < 0.06);
            CHECK (std::abs (most[line] - high[line]) < 0.06);
        }
        if (chorus == 3)
            CHECK (std::abs ((least[1] + most[1] - least[0] - most[0]) / 2.0 - 0.08) < 0.04);   // how far apart they stand
        if (chorus == 3)
            CHECK (std::abs (10.0 * std::log10 (side / both) + 18.7) < 3.0);   // nearly one sound on both sides, but not quite: recorded -18.7
    }
}

static void testOlderRest()
{
    // The seventh key takes the voice whose key came first; voices go round in turn.
    SynthParams p;
    p.model = 1;
    auto s = fresh (p);
    for (int n = 60; n < 67; ++n) s.noteOn (n);
    CHECK (s.noteOf (0) == 66 && s.noteOf (1) == 61);
    s.noteOff (60);
    CHECK (s.gated (0));                         // that key's voice plays another note by now
    auto t = fresh (p);
    for (int i = 0; i < 3; ++i) { t.noteOn (60); t.noteOff (60); }
    CHECK (t.noteOf (0) == 60 && t.noteOf (1) == 60 && t.noteOf (2) == 60 && t.noteOf (3) == -1);
    // The third chorus position is one shallow fast sweep, both sides alike; the first is opposite.
    for (int chorus : { 1, 3 })
    {
        p.chorus = chorus;
        auto q = fresh (p);
        double most = 0.0, apart = 0.0, l, r;
        for (int i = 0; i < 3 * (int) rate; ++i)
        {
            q.process (l, r);
            apart = std::max (apart, std::abs (q.chorusDelay (0) - q.chorusDelay (1)));
            most = std::max (most, q.chorusDelay (0));
        }
        std::cout << "chorus " << chorus << ": lines up to " << 1000 * apart << " ms apart, delay up to " << 1000 * most << " ms\n";
        CHECK (chorus == 1 ? apart > 3.0e-3 : apart < 0.25e-3);
    }
    // A voice whose key is long up runs on unheard, on all three: the next note must not begin with a stopped oscillator
    // or a filter that has to settle or start singing first.
    for (int model = 0; model < 3; ++model)
    {
        SynthParams d;
        d.model = model; d.cutoff = 0.6; d.resonance = 1.0; d.release = 0.0;
        auto q = fresh (d);
        q.noteOn (57);
        run (q, 0.2, [] (double, double) { return 0.0; });
        q.noteOff (57);
        run (q, 0.2, [] (double, double) { return 0.0; });
        CHECK (span (run (q, 0.02, [&] (double, double) { return q.filterIn (0); })) > 0.1);
        CHECK (span (run (q, 0.02, [&] (double, double) { return q.filterOut (0); })) > 1.0);
        CHECK (span (run (q, 0.02, [&] (double, double) { return q.voiceOut (0); })) < 1.0e-3);
    }
    // The three are about as loud as each other with the same settings.
    double level[3];
    for (int model = 0; model < 3; ++model)
    {
        SynthParams d;
        d.model = model; d.cutoff = 1.0; d.hpf = model == 2 ? 1 : 0;   // flat on each
        level[model] = dB (steadyTone (d, 57, 220.0));
    }
    std::cout << "one key: " << level[0] << ", " << level[1] << ", " << level[2] << " dBFS\n";
    CHECK (std::abs (level[0] - level[2]) < 1.0 && std::abs (level[1] - level[2]) < 1.0);
}

// ---- The mono instrument -------------------------------------------------------------------------------------------
// An ngspice table from spice/ref: a header line, then rows of numbers.
static std::vector<std::vector<double>> reference (const char* name)
{
    std::ifstream file (std::string (ANTIPHASE_SPICE_REF) + "/" + name);
    std::vector<std::vector<double>> rows;
    std::string line;
    std::getline (file, line);
    while (std::getline (file, line))
    {
        std::istringstream in (line);
        rows.emplace_back();
        for (double v; in >> v;)
            rows.back().push_back (v);
    }
    return rows;
}

// The amplifier under its loudness contour, against the board transistor by transistor.
static void testLoudness()
{
    const auto sweep = reference ("vca_contour.txt");
    CHECK (sweep.size() == 59);
    double worstTail = 0.0, worstRest = 0.0;
    for (const auto& r : sweep)
    {
        if (r[0] > 5.0)   // more than the contour ever gives: the transistor behind it goes deeper into saturation
            continue;
        worstTail = std::max (worstTail, std::abs (Loudness::tail (r[0]) - r[1]));
        worstRest = std::max (worstRest, std::abs (680.0 * Loudness::amps (r[0], 0.0) - r[4]));
    }
    std::cout << "first pair's current: worst " << 1.0e6 * worstTail << " uA of 556, output at rest " << 1000.0 * worstRest << " mV of 231\n";
    CHECK (worstTail < 4.0e-6);
    CHECK (worstRest < 0.010);
    for (auto [file, contour] : { std::pair { "vca_curve_0.9.txt", 0.9 }, { "vca_curve_1.5.txt", 1.5 }, { "vca_curve_2.5.txt", 2.5 }, { "vca_curve_3.5.txt", 3.5 } })
    {
        const auto curve = reference (file);
        CHECK (curve.size() == 121);
        double worst = 0.0;
        for (const auto& r : curve)
            worst = std::max (worst, std::abs (Loudness::amps (contour, r[0]) - r[1]));
        std::cout << "contour " << contour << " V: worst " << 1.0e6 * worst << " uA of 10 mA\n";
        CHECK (worst < 100.0e-6);
    }
    // Open it is the amplifier the overload loop has; shut, nothing of the signal is left.
    CHECK (std::abs (Loudness::amps (5.0, 0.01) - Overload::amplifierAmps (0.01)) < 50.0e-6);
    CHECK (std::abs (Loudness::amps (0.0, 0.03) - Loudness::amps (0.0, -0.03)) < 1.0e-7);
}

// Its panel as the factory sets it for its checks: one oscillator, everything open, a key held at full loudness.
static SynthParams bench()
{
    SynthParams p;
    p.model = 3;
    p.oscWave[0] = 0;
    p.osc1Level = 0.7;
    p.osc2Level = p.osc3Level = p.monoNoise = p.feedback = 0.0;
    p.monoCutoff = 5.0;
    p.emphasis = p.contourAmount = p.glide = 0.0;
    p.loudAttack = p.loudDecay = p.filterAttack = p.filterDecay = 0.0;
    p.loudSustain = p.filterSustain = 1.0;
    return p;
}

static Mono ready (const SynthParams& p, int note = 69)
{
    Mono m;
    m.setParams (p);
    m.prepare (rate);
    if (note >= 0) m.noteOn (note);
    return m;
}

template <typename F> static std::vector<double> run (Mono& m, double seconds, F probe)
{
    std::vector<double> out;
    for (int i = 0; i < (int) (seconds * rate); ++i)
    {
        double l, r;
        m.process (l, r);
        out.push_back (probe());
    }
    return out;
}

static double rms (const std::vector<double>& x)
{
    double mean = 0.0, sum = 0.0;
    for (double v : x) mean += v / (double) x.size();
    for (double v : x) sum += (v - mean) * (v - mean);
    return std::sqrt (sum / (double) x.size());
}

static void testMonoPitch()
{
    // The six ranges: octaves, and 4.75 of them down to LO (the divider's 4.75 k against 1 k each).
    const double at[] = { 440.0 * std::exp2 (-6.75), 110.0, 220.0, 440.0, 880.0, 1760.0 };
    for (int range = 0; range < 6; ++range)
    {
        auto p = bench();
        p.oscRange[0] = range;
        auto m = ready (p);
        run (m, 0.01, [] { return 0.0; });
        CHECK (std::abs (cents (m.oscillatorHz (0), at[range])) < 4.0);
    }
    // The factory's spans, end to end: 14 to 17 semitones for the second and third oscillator's own knobs.
    auto p = bench();
    double hz[2][2];
    for (int end : { 0, 1 })
    {
        p.osc2Tune = p.osc3Tune = end ? 7.5 : -7.5;
        auto m = ready (p);
        run (m, 0.01, [] { return 0.0; });
        hz[0][end] = m.oscillatorHz (1), hz[1][end] = m.oscillatorHz (2);
    }
    for (auto& h : hz)
        CHECK (cents (h[1], h[0]) > 1400.0 && cents (h[1], h[0]) < 1700.0);
    // Osc. 3 off the keyboard: at LO two to five seconds between its clicks, and its top overlaps the bottom of 32'.
    p.osc3Control = false;
    double low[2][2];
    for (int range : { 0, 1 })
        for (int end : { 0, 1 })
        {
            p.oscRange[2] = range;
            p.osc3Tune = end ? 7.5 : -7.5;
            auto m = ready (p, 69 + 7 * end);
            run (m, 0.01, [] { return 0.0; });
            low[range][end] = m.oscillatorHz (2);
        }
    std::cout << "osc. 3 free: LO " << low[0][0] << " to " << low[0][1] << " Hz, 32' from " << low[1][0] << "\n";
    CHECK (low[0][0] > 0.2 && low[0][0] < 0.5);
    CHECK (low[0][1] > low[1][0]);
    // What is heard has that pitch, up to the top.
    for (int range : { 3, 5 })
    {
        p = bench();
        p.oscRange[0] = range;
        p.oscWave[0] = 2;
        auto m = ready (p, 93);
        run (m, 0.3, [] { return 0.0; });
        const double heard = pitch (run (m, 0.3, [&] { return m.high(); }));
        CHECK (std::abs (cents (heard, 1760.0 * (range == 5 ? 4.0 : 1.0))) < 4.0);
    }
    // Two oscillators set alike are never quite: each wanders on its own, within what the maker states (0.25 %).
    p = bench();
    auto m = ready (p);
    double most = 0.0, apart = 0.0;
    for (int i = 0; i < 600; ++i)
    {
        run (m, 0.05, [] { return 0.0; });
        for (int k = 0; k < 3; ++k) most = std::max (most, std::abs (cents (m.oscillatorHz (k), 440.0)));
        apart = std::max (apart, std::abs (cents (m.oscillatorHz (0), m.oscillatorHz (1))));
    }
    std::cout << "in 30 s: off by up to " << most << " cents, two apart by " << apart << "\n";
    CHECK (most < 4.33 && apart > 0.3);
}

// The waves behind the mixer, one at a time.
static void testMonoWaves()
{
    const double hz = 110.0;
    double level[8], straight = 0.0, plain[8] = {};
    for (int wave = 0; wave < 8; ++wave)
    {
        auto p = bench();
        const bool third = wave == 6;   // its second position is a ramp the other way
        p.osc1Level = third ? 0.0 : 1.0;
        p.osc3Level = third ? 1.0 : 0.0;
        p.oscWave[0] = third ? 0 : wave == 7 ? 6 : wave;
        p.oscWave[2] = 1;
        auto m = ready (p, 45);
        run (m, 0.05, [] { return 0.0; });
        const auto x = run (m, 0.5, [&] { return m.mixer(); });
        level[wave] = rms (x);
        double low = 0.0;
        const double middle = 0.5 * (*std::max_element (x.begin(), x.end()) + *std::min_element (x.begin(), x.end()));
        for (double v : x) low += (v < middle) / (double) x.size();
        const double h1 = tone (x, hz), h2 = dB (tone (x, 2 * hz) / h1), h3 = dB (tone (x, 3 * hz) / h1), h5 = dB (tone (x, 5 * hz) / h1);
        std::cout << "wave " << wave << ": " << level[wave] << " V rms, " << span (x) << " V p-p, h2 " << h2 << " h3 " << h3 << " h5 " << h5 << " dB, low " << 100.0 * low << " %\n";
        if (wave == 0) { CHECK (h2 < -35.0 && std::abs (h3 + 19.1) < 1.0); }
        if (wave == 1) { CHECK (std::abs (h2 + 22.8) < 2.0 && std::abs (h3 + 17.9) < 1.5); }
        if (wave == 2 || third) { CHECK (std::abs (h2 + 6.0) < 0.2 && std::abs (h5 + 14.0) < 0.2); }
        if (wave == 3) CHECK (std::abs (low - 0.486) < 0.01);
        if (wave == 4) CHECK (std::abs (low - 0.275) < 0.015);
        if (wave == 5) CHECK (std::abs (low - 0.135) < 0.015);
        // The bent saw, as recorded: its overtones against its first, each beside a straight saw's.
        if (wave == 7)
        {
            const double recorded[8] = { -1.76, -2.52, -2.95, -3.10, -3.34, -3.31, -3.02, -2.92 };
            for (int k = 2; k < 10; ++k)
                CHECK (std::abs (dB (tone (x, k * hz) / h1 / plain[k - 2]) - recorded[k - 2]) < 0.35);
            CHECK (std::abs (dB (span (x) / straight)) < 0.1);
        }
        if (wave == 2)
        {
            straight = span (x);
            for (int k = 2; k < 10; ++k) plain[k - 2] = tone (x, k * hz) / h1;
        }
        // Which way the ramps go: down on the first two, up on the third.
        if (wave == 2 || third)
        {
            int up = 0, down = 0;
            for (size_t i = 1; i < x.size(); ++i) (x[i] > x[i - 1] ? up : down)++;
            CHECK (third ? up > 10 * down : down > 10 * up);
        }
    }
    CHECK (std::abs (dB (level[3] / level[2]) - 4.3) < 0.7);   // 4.0 dB on a recorded instrument
    CHECK (std::abs (dB (level[0] / level[2]) - 0.0) < 0.6);   // -0.2 there

    // Folded overtones: those that this rate throws back below 20 kHz lie well under the note, for a high ramp and a pulse.
    for (int wave : { 0, 2, 5, 6 })
    {
        auto p = bench();
        p.oscWave[0] = wave;
        p.oscRange[0] = 5;
        auto m = ready (p, 84);
        run (m, 0.05, [] { return 0.0; });
        const auto x = run (m, 0.2, [&] { return m.mixer(); });
        const double f = m.oscillatorHz (0), h1 = tone (x, f);
        double worst = -200.0;
        for (int k = 1; k < 100; ++k)
        {
            const double folded = std::abs (k * f - rate * std::round (k * f / rate));
            if (k * f > 0.5 * rate && folded < 20.0e3)
                worst = std::max (worst, dB (tone (x, folded) / h1));
        }
        std::cout << "wave " << wave << " at " << f << " Hz: folded overtones " << worst << " dB\n";
        CHECK (worst < -60.0);
    }
}

static void testMonoMixer()
{
    // The knob is loaded by what it feeds: 0.421 of full in the middle, and a second source takes 0.12 dB off the first.
    double at[3];
    int i = 0;
    for (double knob : { 1.0, 0.5, 0.7 })
    {
        auto p = bench();
        p.osc1Level = knob;
        auto m = ready (p, 45);
        at[i++] = rms (run (m, 0.5, [&] { return m.mixer(); }));
    }
    std::cout << "knob at 5: " << at[1] / at[0] << ", at 7: " << at[2] / at[0] << "\n";
    CHECK (std::abs (at[1] / at[0] - 0.421) < 0.004 && std::abs (at[2] / at[0] - 0.605) < 0.004);

    // The factory's level: each oscillator's triangle, 1 +- 3 dB at the HIGH output; the LOW one 30 dB down.
    auto p = bench();
    auto m = ready (p);
    run (m, 0.5, [] { return 0.0; });
    const double out = dB (rms (run (m, 0.3, [&] { return m.high(); })) / 0.775);
    std::cout << "triangle at 7: " << out << " dB\n";
    CHECK (std::abs (out - 1.0) < 3.0);

    // White and pink, -5 +- 3 dB both. On a meter that ends at 20 kHz: ASSUMED, the manual names none.
    for (bool pink : { false, true })
    {
        p = bench();
        p.osc1Level = 0.0;
        p.monoNoise = 0.7;
        p.pink = pink;
        auto n = ready (p);
        run (n, 0.5, [] { return 0.0; });
        double meter = 0.0;
        const auto x = run (n, 2.0, [&] { return meter += (1.0 - std::exp (-2.0 * M_PI * 20.0e3 / rate)) * (n.high() - meter); });
        std::cout << (pink ? "pink: " : "white: ") << dB (rms (x) / 0.775) << " dB\n";
        CHECK (std::abs (dB (rms (x) / 0.775) + 5.0) < 3.0);
    }
    // Nothing on: silence.
    p = bench();
    p.osc1Level = 0.0;
    auto quiet = ready (p);
    run (quiet, 1.0, [] { return 0.0; });
    CHECK (dB (rms (run (quiet, 0.3, [&] { return quiet.high(); })) / 0.775) < -60.0);
}

static void testMonoKeys()
{
    auto p = bench();
    p.loudSustain = 0.0;
    p.loudDecay = 0.5;
    auto m = ready (p, -1);
    const auto after = [&] (double t) { run (m, t, [] { return 0.0; }); return m.oscillatorHz (0); };
    const auto near = [] (double hz, int note) { return std::abs (cents (hz, 440.0 * std::exp2 ((note - 69) / 12.0))) < 5.0; };
    m.noteOn (60);
    CHECK (near (after (0.05), 60));
    m.noteOn (67);
    CHECK (near (after (0.05), 60));    // the lowest key wins
    m.noteOn (55);
    CHECK (near (after (0.05), 55));
    const double falling = m.loudness();
    m.noteOff (55);
    CHECK (near (after (0.05), 60));    // back up, and
    CHECK (m.loudness() < falling);     // no contour starts again while any key is down
    m.noteOff (60);
    CHECK (near (after (0.05), 67));
    m.noteOff (67);
    CHECK (near (after (0.5), 67));     // held after the last
    CHECK (m.loudness() < 0.1);
    m.noteOn (72);
    after (0.01);
    CHECK (m.loudness() > 4.0);

    // The pedal keeps the contours open, not the pitch.
    m.setHold (true);
    m.noteOff (72);
    after (0.02);
    CHECK (m.gated());
    m.setHold (false);
    after (0.2);
    CHECK (! m.gated() && m.loudness() < 0.1);

    // Bend and tune.
    p = bench();
    p.bendSemitones = 7.0;
    p.tuneCents = 30.0;
    auto n = ready (p);
    n.setBend (1.0);
    run (n, 0.05, [] { return 0.0; });
    CHECK (std::abs (cents (n.oscillatorHz (0), 440.0) - 730.0) < 4.0);
}

static void testMonoGlide()
{
    auto p = bench();
    p.glide = 1.0;
    // An octave with the knob right up: 0.59 s up, 1.19 s down, nearly straight, and it stops where it should.
    for (bool up : { true, false })
    {
        auto m = ready (p, up ? 53 : 65);
        run (m, 8.0, [] { return 0.0; });
        m.noteOff (up ? 53 : 65);
        m.noteOn (up ? 65 : 53);
        const double from = m.oscillatorHz (0), to = from * (up ? 2.0 : 0.5);
        double half = 0.0, all = 0.0;
        for (double t = 0.0; t < 3.0 && all == 0.0; t += 0.002)
        {
            run (m, 0.002, [] { return 0.0; });
            const double gone = std::log2 (m.oscillatorHz (0) / from) / std::log2 (to / from);
            if (gone > 0.5 && half == 0.0) half = t;
            if (gone > 0.996) all = t;
        }
        std::cout << (up ? "up " : "down ") << all << " s, half way after " << half << "\n";
        CHECK (std::abs (all / (up ? 0.59 : 1.19) - 1.0) < 0.05);
        CHECK (half / all > 0.45 && half / all < 0.52);
    }
    // Let go on the way, it stays where it is.
    auto m = ready (p, 53);
    run (m, 8.0, [] { return 0.0; });
    m.noteOn (41);
    run (m, 0.5, [] { return 0.0; });
    m.noteOff (41), m.noteOff (53);
    run (m, 0.01, [] { return 0.0; });
    const double there = m.oscillatorHz (0);
    run (m, 1.0, [] { return 0.0; });
    CHECK (std::abs (cents (m.oscillatorHz (0), there)) < 3.0 && there > 90.0 && there < 170.0);
    // Right down it is at once, and any key is reached, also those the instrument does not have.
    p.glide = 0.0;
    for (int note : { 0, 127, 24 })
    {
        auto n = ready (p, note);
        run (n, 0.05, [] { return 0.0; });
        CHECK (std::abs (cents (n.oscillatorHz (0), 440.0 * std::exp2 ((note - 69) / 12.0))) < 5.0);
    }
}

static void testMonoContours()
{
    struct Times { double attack[2], peak[2]; };
    const auto rise = [] (double knob)
    {
        auto p = bench();
        p.filterAttack = p.loudAttack = knob;
        p.filterSustain = p.loudSustain = 0.0;
        p.filterDecay = p.loudDecay = 1.0;
        auto m = ready (p, -1);
        run (m, 0.05, [] { return 0.0; });
        m.noteOn (60);
        Times t {};
        for (int i = 0; i < (int) (13.0 * rate); ++i)
        {
            double l, r;
            m.process (l, r);
            const double now[2] = { m.contour(), m.loudness() };
            for (int k = 0; k < 2; ++k)
                if (now[k] > t.peak[k]) t.peak[k] = now[k], t.attack[k] = i / rate;
            if (t.peak[0] > 4.0 && t.peak[1] > 5.0 && now[0] < t.peak[0] - 0.001 && now[1] < t.peak[1] - 0.001) break;
        }
        return t;
    };
    // From nothing to the peak: 0.8 and 1.2 ms at the least, 7.4 and 11.3 s at the most (the circuit, simulated).
    const auto quick = rise (0.0), slow = rise (1.0);
    std::cout << "attacks " << 1000.0 * quick.attack[0] << ", " << 1000.0 * quick.attack[1] << " ms to " << slow.attack[0] << ", " << slow.attack[1] << " s; peaks " << slow.peak[0] << ", " << slow.peak[1] << " V\n";
    CHECK (std::abs (quick.attack[0] / 0.8e-3 - 1.0) < 0.15 && std::abs (quick.attack[1] / 1.2e-3 - 1.0) < 0.15);
    CHECK (std::abs (slow.attack[0] / 7.4 - 1.0) < 0.05 && std::abs (slow.attack[1] / 11.3 - 1.0) < 0.05);
    CHECK (std::abs (slow.peak[0] - 4.44) < 0.05 && std::abs (slow.peak[1] - 5.23) < 0.05);

    // The sustain knobs, volts.
    const double knobs[] = { 0.0, 0.2, 0.4, 0.5, 0.6, 0.8, 1.0 }, filter[] = { 0.05, 0.72, 1.34, 1.66, 2.00, 2.78, 3.83 }, loud[] = { -0.45, 0.46, 1.30, 1.73, 2.18, 3.19, 4.47 };
    for (int i = 0; i < 7; ++i)
    {
        auto p = bench();
        p.filterSustain = p.loudSustain = knobs[i];
        auto m = ready (p);
        run (m, 0.05, [] { return 0.0; });
        CHECK (std::abs (m.contour() - filter[i]) < 0.05 && std::abs (m.loudness() - loud[i]) < 0.05);
    }

    // Key up with the decay switch off: both timing capacitors empty through one resistor. The amplifier is at half after
    // 11 ms, a tenth after 31, a hundredth after 41. With it on the decay knob's time counts, 1 s in the middle.
    for (bool on : { false, true })
    {
        auto p = bench();
        p.filterDecay = p.loudDecay = on ? 0.5 : 0.1338;   // off: 10 k, as in that simulation
        p.monoRelease = on;
        auto m = ready (p);
        run (m, 0.05, [] { return 0.0; });
        const double full = Loudness::tail (m.loudness());
        m.noteOff (69);
        double at[3] {};
        const double part[] = { 0.5, 0.1, 0.01 };
        for (int i = 0; i < (int) (4.0 * rate); ++i)
        {
            double l, r;
            m.process (l, r);
            if (i % 20 == 0)
                for (int k = 0; k < 3; ++k)
                    if (at[k] == 0.0 && Loudness::tail (m.loudness()) < part[k] * full) at[k] = i / rate;
        }
        std::cout << "release " << (on ? "on: " : "off: ") << 1000.0 * at[0] << ", " << 1000.0 * at[1] << ", " << 1000.0 * at[2] << " ms\n";
        if (on)
            CHECK (at[1] > 0.8 && at[1] < 2.0);
        else
            CHECK (std::abs (at[0] - 0.011) < 0.004 && std::abs (at[1] - 0.031) < 0.005 && std::abs (at[2] - 0.041) < 0.007);
    }

    // A short strike and a long one, whole curves against the board in ngspice (spice/contours.cir), from the moment its
    // trigger moves; the 0.3 V between them is within what its generic transistors leave open.
    for (bool on : { false, true })
    {
        const auto board = reference (on ? "contours_on.txt" : "contours_off.txt");
        CHECK (board.size() > 700);
        auto q = bench();
        q.filterAttack = q.loudAttack = q.filterDecay = q.loudDecay = 0.1338;
        q.filterSustain = q.loudSustain = 0.5;
        q.monoRelease = on;
        auto n = ready (q, -1);
        double worst[2] {}, sum[2] {};
        bool key = false;
        for (size_t i = 1; i < board.size(); ++i)
        {
            if ((board[i][5] > 5.0) != key)
                key = ! key, key ? n.noteOn (60) : n.noteOff (60);
            run (n, board[i][0] - board[i - 1][0], [] { return 0.0; });
            const double off[2] = { n.contour() - board[i][3], n.loudness() - board[i][4] };
            for (int k = 0; k < 2; ++k)
                worst[k] = std::max (worst[k], std::abs (off[k])), sum[k] += off[k] * off[k] / (double) board.size();
        }
        std::cout << "against the board, decay switch " << (on ? "on" : "off") << ": worst " << worst[0] << " and " << worst[1] << " V, rms " << std::sqrt (sum[0]) << " and " << std::sqrt (sum[1]) << "\n";
        CHECK (worst[0] < 0.3 && worst[1] < 0.3 && sum[0] < 0.0064 && sum[1] < 0.0064);
    }

    // Short strikes with a slow attack climb: the next starts from what is left.
    auto p = bench();
    p.loudAttack = 0.13;
    p.loudDecay = 0.13;
    p.monoRelease = true;
    auto m = ready (p, -1);
    run (m, 0.05, [] { return 0.0; });
    double peak[2];
    for (double& top : peak)
    {
        m.noteOn (60);
        top = span (run (m, 0.05, [&] { return std::max (0.0, m.loudness()); }));
        top = m.loudness();
        m.noteOff (60);
        run (m, 0.03, [] { return 0.0; });
    }
    CHECK (peak[1] > peak[0] + 0.3);
}

static void testMonoFilter()
{
    // The dial: singing at 440 Hz at -1.1 (the factory's trim), an octave a division.
    auto p = bench();
    p.osc1Level = 0.0;
    p.emphasis = 1.0;
    for (auto [dial, hz] : { std::pair { -1.1, 440.0 }, { 0.9, 1760.0 } })
    {
        p.monoCutoff = dial;
        auto m = ready (p, 41);
        run (m, 1.5, [] { return 0.0; });
        const auto x = run (m, 0.5, [&] { return m.high(); });
        std::cout << "sings at " << pitch (x) << " Hz, " << dB (rms (x) / 0.775) << " dB\n";
        CHECK (std::abs (pitch (x) / hz - 1.0) < 0.02);
    }
    // Its own three switches' worth of keyboard: with the first alone three octaves of keys make one, 880 +- 50 Hz.
    p.monoCutoff = -1.1;
    const double octaves[] = { 0.0, 1.0, 2.0, 3.0 };
    for (int follow = 0; follow < 4; ++follow)
    {
        p.follow = follow;
        auto low = ready (p, 45), high = ready (p, 81);
        run (low, 0.05, [] { return 0.0; });
        run (high, 0.05, [] { return 0.0; });
        CHECK (std::abs (std::log2 (high.cutoffHz() / low.cutoffHz()) - octaves[follow]) < 0.03);
    }
    // The contour: 2.13 octaves a volt, 3.83 V at sustain 10.
    p.follow = 0;
    p.monoCutoff = -5.0;
    p.contourAmount = 0.5;
    auto m = ready (p);
    run (m, 0.05, [] { return 0.0; });
    CHECK (std::abs (std::log2 (m.cutoffHz() / 440.0) + 3.9 - 0.5 * 2.13 * 3.83) < 0.1);
    // The fastest attack arrives: the filter is open a millisecond and a half after the key.
    p.contourAmount = 1.0;
    p.filterSustain = 0.0;
    p.filterDecay = 0.6;
    auto n = ready (p, -1);
    run (n, 0.05, [] { return 0.0; });
    n.noteOn (60);
    run (n, 0.0015, [] { return 0.0; });
    CHECK (std::log2 (n.cutoffHz() / 440.0) + 3.9 > 9.0);
}

static void testMonoModulation()
{
    // Oscillator 3 as a slow square on the other two, wheel right up: 13 to 23 semitones, and only upwards.
    auto p = bench();
    p.oscMod = true;
    p.filterMod = true;
    p.monoCutoff = -1.1;
    p.osc3Control = false;
    p.oscRange[2] = 0;
    p.osc3Tune = 0.0;
    p.oscWave[2] = 3;
    p.modDepth = 1.0;
    const auto swing = [] (const SynthParams& q)
    {
        auto m = ready (q);
        run (m, 0.05, [] { return 0.0; });
        double lo = 1.0e9, hi = 0.0, low = 1.0e9, high = 0.0;
        run (m, 1.5, [&] { lo = std::min (lo, m.oscillatorHz (0)), hi = std::max (hi, m.oscillatorHz (0)), low = std::min (low, m.cutoffHz()), high = std::max (high, m.cutoffHz()); return 0.0; });
        return std::array { cents (lo, 440.0) / 100.0, cents (hi, 440.0) / 100.0, low, high };
    };
    const auto square = swing (p);
    std::cout << "square: " << square[0] << " to " << square[1] << " semitones, filter " << square[2] << " to " << square[3] << " Hz\n";
    CHECK (square[1] - square[0] > 13.0 && square[1] - square[0] < 23.0 && std::abs (square[0]) < 0.6);
    CHECK (square[3] > 2400.0 && std::abs (square[2] / 440.0 - 1.0) < 0.1);
    p.oscWave[2] = 0;
    const auto triangle = swing (p);
    std::cout << "triangle: " << triangle[0] << " to " << triangle[1] << "\n";
    CHECK (std::abs (triangle[0] + 9.2) < 1.0 && std::abs (triangle[1] - 9.2) < 1.0);
    // Part of the way the amplifier runs out of pull and the triangle's lower tip goes.
    p.modDepth = 0.25;
    const auto part = swing (p);
    std::cout << "a quarter: " << part[0] << " to " << part[1] << "\n";
    CHECK (part[1] > 1.12 * -part[0] && part[1] > 1.0);
    // Wheel down, or switch off: nothing.
    p.modDepth = 0.0;
    CHECK (std::abs (swing (p)[1]) < 0.05);
    p.modDepth = 1.0;
    p.oscMod = false;
    CHECK (std::abs (swing (p)[1]) < 0.05);
    // The other end of the mix is noise: pink with the switch at white, 0.32 V rms.
    p.oscMod = true;
    p.modMix = 1.0;
    for (bool pink : { false, true })
    {
        p.pink = pink;
        auto m = ready (p);
        run (m, 0.5, [] { return 0.0; });
        const double volts = rms (run (m, 4.0, [&] { return m.modulation(); }));
        std::cout << "noise on the wheel: " << volts << " V rms\n";
        CHECK (std::abs (dB (volts / (pink ? 0.27 : 0.32))) < 2.0);
    }
}

static void testMonoFeedback()
{
    // The LOW output back into the external input: with the filter open and nothing else on it sings by itself; turned
    // down it is not there.
    auto p = bench();
    p.oscWave[0] = 2;
    std::vector<double> x[2];
    for (int i : { 0, 1 })
    {
        p.feedback = 0.8 * i;
        auto m = ready (p, 45);
        run (m, 0.3, [] { return 0.0; });
        x[i] = run (m, 0.3, [&] { return m.high(); });
    }
    std::cout << "plain " << rms (x[0]) << ", fed back " << rms (x[1]) << " V rms\n";
    CHECK (std::abs (rms (x[1]) - rms (x[0])) > 0.1 && std::isfinite (rms (x[1])) && span (x[1]) < 8.0);
}

// ---- The five-voice model ------------------------------------------------------------------------------------------
static SynthParams plain5()
{
    SynthParams p;
    p.model = 4;
    p.osc1Level = 1.0;
    p.osc2Level = p.monoNoise = p.glide = p.modMix = p.modDepth = 0.0;
    p.cutoff = 1.0;
    p.resonance = p.envToCutoff = p.keyToCutoff = 0.0;
    p.attack = p.decay = p.release = p.filterAttack = p.filterDecay = p.filterRelease = 0.0;
    p.sustain = p.filterSustain = 1.0;
    return p;
}

static Five ready5 (const SynthParams& p, int note = 69)
{
    Five s;
    s.setParams (p);
    s.prepare (rate);
    if (note >= 0) s.noteOn (note);
    return s;
}

template <typename F> static std::vector<double> run (Five& s, double seconds, F probe)
{
    std::vector<double> out;
    for (int i = 0; i < (int) (seconds * rate); ++i)
    {
        double l, r;
        s.process (l, r);
        out.push_back (probe());
    }
    return out;
}

static void testFivePitch()
{
    // Whole semitones from the knob, equal keys, five voices within the tuning routine's cent of each other.
    double worst = 0.0;
    for (const auto& [note, knob, hz] : { std::tuple { 69, 0.0, 440.0 }, { 69, -11.6, 220.0 }, { 96, -36.0, 261.626 }, { 48, 12.0, 261.626 }, { 36, -36.0, 8.1758 } })
    {
        auto p = plain5();
        p.osc1Pitch = knob;
        auto s = ready5 (p, -1);
        for (int v = 0; v < 5; ++v) s.noteOn (note + (v == 0 ? 0 : 12 * (v % 2 ? 1 : -1) * ((v + 1) / 2)));
        run (s, 0.05, [] { return 0.0; });
        worst = std::max (worst, std::abs (cents (s.oscillatorHz (0, 0), hz)));
        if (hz > 200.0)
            CHECK (std::abs (cents (pitch (run (s, 0.5, [&] { return s.oscillator (0, 0); })), hz)) < 2.0);
    }
    std::cout << "worst " << worst << " cents from the law\n";
    CHECK (worst < 1.5);

    // Oscillator 2: the fine knob goes up a semitone; off the keyboard; LO goes seven and a half octaves down and stops at 0.55 Hz.
    auto p = plain5();
    p.osc2Fine = 1.0;
    auto s = ready5 (p);
    run (s, 0.05, [] { return 0.0; });
    CHECK (std::abs (cents (s.oscillatorHz (0, 1), 440.0) - 100.0) < 1.5);
    p.osc2Fine = 0.0, p.osc2Keys = false, p.osc2Pitch = 12.0;
    s = ready5 (p);
    run (s, 0.05, [] { return 0.0; });
    CHECK (std::abs (cents (s.oscillatorHz (0, 1), 130.81)) < 2.0);
    p.osc2Low = true;
    for (const auto& [knob, hz] : { std::pair { 10.0, 23.1 }, { 7.0, 3.56 }, { 5.0, 1.02 }, { 0.0, 0.55 } })
    {
        p.osc2Pitch = -36.0 + 4.8 * knob;
        s = ready5 (p);
        run (s, 0.05, [] { return 0.0; });
        std::cout << "LO at " << knob << ": " << s.oscillatorHz (0, 1) << " Hz\n";
        CHECK (std::abs (cents (s.oscillatorHz (0, 1), hz)) < 60.0);
    }

    // The bend moves the oscillators and not the filter.
    p = plain5();
    p.bendSemitones = 7.0;
    s = ready5 (p);
    run (s, 0.05, [] { return 0.0; });
    const double cutoff = s.cutoffHz (0);
    s.setBend (1.0);
    run (s, 0.05, [] { return 0.0; });
    CHECK (std::abs (cents (s.oscillatorHz (0, 0), 440.0) - 700.0) < 1.5);
    CHECK (std::abs (cents (s.cutoffHz (0), cutoff)) < 3.0);
}

static void testFiveWaves()
{
    // What each wave sends into the filter, in microamperes: the mixer's currents by the schematic, its amplifier's bend included.
    struct Case { const char* name; int osc; bool saw, triangle, pulse; double low, high; };
    for (const auto& c : { Case { "saw 1", 0, true, false, false, 0.0, 18.7 }, { "pulse 1", 0, false, false, true, -18.9, 0.0 }, { "saw 2", 1, true, false, false, 0.0, 18.7 },
                           { "triangle 2", 1, false, true, false, -9.8, 9.8 }, { "pulse 2", 1, false, false, true, -18.9, 0.0 } })
    {
        auto p = plain5();
        p.osc1Level = c.osc == 0 ? 1.0 : 0.0, p.osc2Level = c.osc == 1 ? 1.0 : 0.0;
        p.saw = c.osc == 0 && c.saw, p.pulse = c.osc == 0 && c.pulse;
        p.osc2Saw = c.osc == 1 && c.saw, p.osc2Triangle = c.triangle, p.osc2Pulse = c.osc == 1 && c.pulse;
        auto s = ready5 (p, 45);
        run (s, 0.1, [] { return 0.0; });
        const auto x = run (s, 0.2, [&] { return 1.0e6 * s.filterIn (0); });
        const auto [lo, hi] = std::minmax_element (x.begin(), x.end());
        std::cout << c.name << ": " << *lo << " to " << *hi << " uA\n";
        CHECK (std::abs (*lo - c.low) < 0.6 && std::abs (*hi - c.high) < 0.6);
    }

    // The width knob: a tenth to nine tenths, and gone at the ends.
    for (double knob : { 0.0, 0.1, 0.5, 0.9, 1.0 })
    {
        auto p = plain5();
        p.saw = false, p.pulse = true, p.osc1Width = knob;
        auto s = ready5 (p, 45);
        run (s, 0.1, [] { return 0.0; });
        const auto x = run (s, 0.5, [&] { return s.filterIn (0); });
        const double high = (double) std::count_if (x.begin(), x.end(), [] (double v) { return v < -9.0e-6; }) / (double) x.size();
        std::cout << "width " << 10.0 * knob << ": " << 100.0 * high << " %\n";
        CHECK (std::abs (high - std::min (1.0, 1.046 * knob)) < 0.035);
    }

    // Fold-back, for the plain saw from the highest key and for a synced one: whatever is no multiple of the pitch.
    for (bool sync : { false, true })
    {
        auto p = plain5();
        p.sync = sync;
        p.osc1Pitch = sync ? 7.0 : 0.0;
        auto s = ready5 (p, 96);
        run (s, 0.05, [] { return 0.0; });
        const auto x = run (s, 0.5, [&] { return s.oscillator (0, 0); });
        const double f = s.oscillatorHz (0, sync ? 1 : 0), top = tone (x, f);
        double worst = 0.0;
        for (int k = 1; k < 200; ++k)
        {
            const double folded = std::abs (k * f - rate * std::round (k * f / rate));
            if (k * f > 0.5 * rate && folded < 20000.0 && std::abs (folded / f - std::round (folded / f)) > 0.02)
                worst = std::max (worst, tone (x, folded));
        }
        std::cout << (sync ? "synced" : "plain") << " at " << f << " Hz: fundamental " << top << ", worst fold-back under 20 kHz " << dB (worst / top) << " dB\n";
        CHECK (top > 0.01 && dB (worst / top) < -50.0);
    }
    // Synced, the first oscillator repeats with the second, whatever its own pitch.
    for (double knob : { 5.0, 12.0 })
    {
        auto p = plain5();
        p.sync = true, p.osc1Pitch = knob;
        auto s = ready5 (p, 57);
        run (s, 0.05, [] { return 0.0; });
        const auto x = run (s, 0.5, [&] { return s.oscillator (0, 0); });
        CHECK (tone (x, s.oscillatorHz (0, 1)) > 30.0 * tone (x, 1.5 * s.oscillatorHz (0, 1)));
        CHECK (std::abs (cents (s.oscillatorHz (0, 1), 220.0)) < 2.0);
    }
}

// Where nothing happens within a sample it takes a short way. A reset that never comes (at 2) makes it take the long one: the same, to the bit.
// (Through one function: inlined twice, the compiler may round the two differently.)
[[gnu::noinline]] static void stepFive (Five::Oscillator& o, double step, int wave, double width, double reset)
{
    o.next (step, wave & 1, wave & 2, wave & 4, width, reset);
}
static void testFiveShort()
{
    WhiteNoise dice;
    Five::Oscillator a, b;
    bool same = true;
    double step = 0.001, width = 0.5;
    int wave = 7;
    for (int i = 0; i < 3000000; ++i)
    {
        if (i % 1000 == 0)
            step = std::exp2 (-7.0 + 3.4 * dice()), wave = (i / 1000) % 8;
        width = std::clamp (width + 0.003 * dice(), -0.02, 1.02);
        const double reset = i % 777 == 0 ? 0.25 * (dice() + 2.0) : -1.0;
        stepFive (a, step, wave, width, reset);
        stepFive (b, step, wave, width, reset < 0.0 ? 2.0 : reset);
        // Each by itself: the compiler may sum the difference of two differences in another order, and that rounds.
        for (const double by : { a.ramp - b.ramp, a.rest - b.rest, a.phase - b.phase, a.wrapped - b.wrapped })
            same = same && ! (std::abs (by) > 0.0);
    }
    CHECK (same);
}

static void testFiveMod()
{
    const auto swing = [] (const SynthParams& p, double seconds, auto probe)
    {
        auto s = ready5 (p, 57);
        run (s, 0.1, [] { return 0.0; });
        const auto x = run (s, seconds, [&] { return probe (s); });
        const auto [lo, hi] = std::minmax_element (x.begin(), x.end());
        return std::array { *lo, *hi };
    };
    const auto octaves = [] (Five& s) { return std::log2 (s.oscillatorHz (0, 0) / 220.0); };

    // Oscillator 2 on oscillator 1's pitch, everything full: the schematic's figures, with what its amplifier really gives.
    auto p = plain5();
    p.polyOsc = 1.0, p.polyPitch = true;
    auto y = swing (p, 0.1, octaves);
    std::cout << "saw to pitch: " << y[0] << " to " << y[1] << " octaves";
    CHECK (std::abs (y[0]) < 0.05 && std::abs (y[1] - 1.10) < 0.12);
    p.osc2Saw = false, p.osc2Triangle = true;
    y = swing (p, 0.1, octaves);
    std::cout << "; triangle " << y[0] << " to " << y[1];
    CHECK (std::abs (y[0] + 0.57) < 0.08 && std::abs (y[1] - 0.57) < 0.08);
    // The filter's envelope, standing at its peak.
    p.osc2Triangle = false, p.polyOsc = 0.0, p.polyEnv = 1.0;
    y = swing (p, 0.1, octaves);
    std::cout << "; envelope " << y[0] << " to " << y[1] << "\n";
    CHECK (std::abs (y[1] - 2.66) < 0.25 && y[1] - y[0] < 0.01);
    // The factory's test: with nothing sent, no switch moves the pitch or the cutoff.
    p.polyEnv = 0.0, p.polyWidth = p.polyFilter = true, p.wheelPitch = p.wheelWidth = 3, p.filterMod = true;
    y = swing (p, 0.1, octaves);
    CHECK (std::max (std::abs (y[0]), std::abs (y[1])) < 1.5 / 1200.0);

    // It narrows the pulse, where the wheel widens it.
    const auto width = [] (Five& s) { return s.widthOf (0, 0); };
    p = plain5();
    p.polyEnv = 0.2, p.polyWidth = true;
    CHECK (swing (p, 0.05, width)[1] < 0.45);
    p = plain5();
    p.lfoTriangle = false, p.lfoSaw = true, p.modDepth = 0.5, p.wheelWidth = 1, p.lfoRate = 0.7;
    y = swing (p, 1.0, width);
    CHECK (y[0] > 0.48 && y[1] > 0.7);

    // The LFO: 0.049 to 33 Hz; its triangle swings either way, its square and saw only up.
    p = plain5();
    p.lfoRate = 0.8;
    p.modDepth = 1.0;
    p.wheelPitch = 1;
    y = swing (p, 1.0, octaves);
    std::cout << "LFO triangle: " << y[0] << " to " << y[1] << " octaves\n";
    CHECK (std::abs (y[0] + y[1]) < 0.06 && y[1] > 0.9 && y[1] < 1.3);
    p.lfoTriangle = false, p.lfoSquare = true;
    y = swing (p, 1.0, octaves);
    CHECK (std::abs (y[0]) < 0.05 && y[1] > 1.8);
    CHECK (std::abs (std::log2 (swing (p, 1.0, [] (Five& s) { return s.oscillatorHz (0, 1); })[1] / 220.0)) < 0.01);   // sent to 1 only
    for (const auto& [knob, hz] : { std::pair { 1.0, 33.0 }, { 0.6, 2.4 } })
    {
        p.lfoRate = knob;
        auto s = ready5 (p);
        const auto x = run (s, 4.0, [&] { return s.modulation() - 1.0; });
        int rises = 0;
        for (size_t i = 1; i < x.size(); ++i) rises += x[i - 1] < 0.0 && x[i] >= 0.0;
        std::cout << "LFO at " << 10.0 * knob << ": " << rises / 4.0 << " Hz\n";
        CHECK (std::abs (rises / 4.0 / hz - 1.0) < 0.12);
    }
    // And noise at the mix's other end.
    p.modMix = 1.0;
    auto s = ready5 (p);
    const double volts = rms (run (s, 3.0, [&] { return s.modulation(); }));
    std::cout << "noise: " << volts << " V rms\n";
    CHECK (volts > 0.5 && volts < 4.0);
}

static void testFiveFilter()
{
    // The factory's tuning: CUTOFF at 2.000 V, RESONANCE 10, key A3 sings at 440 Hz and A4 at 880; at 4 with no key, 131 Hz.
    auto p = plain5();
    p.osc1Level = 0.0, p.resonance = 1.0, p.keyToCutoff = 1.0, p.cutoff = 0.2;
    for (const auto& [note, hz] : { std::pair { 81, 440.0 }, { 93, 880.0 } })
        for (int v = 0; v < 5; ++v)
        {
            auto s = ready5 (p, -1);
            for (int i = 0; i <= v; ++i) s.noteOn (i == v ? note : 40 + i);
            run (s, 0.5, [] { return 0.0; });
            const double sung = pitch (run (s, 0.5, [&] { return s.filterOut (v); }));
            if (note == 81) std::cout << "voice " << v + 1 << ": " << cents (sung, hz) << " cents  ";
            CHECK (std::abs (cents (sung, hz)) < 30.0);
        }
    std::cout << "\n";
    p.keyToCutoff = 0.0, p.cutoff = 0.4;
    auto s = ready5 (p);
    run (s, 0.1, [] { return 0.0; });
    CHECK (std::abs (cents (s.cutoffHz (0), 131.0)) < 40.0);

    // Every voice starts to sing between 7 and 9.5, within a mark and a half of the others.
    double first = 11.0, last = 0.0;
    p.cutoff = 0.6;
    for (int v = 0; v < 5; ++v)
        for (double knob = 7.0; knob <= 9.6; knob += 0.25)
        {
            p.resonance = 0.1 * knob;
            s = ready5 (p, -1);
            for (int i = 0; i <= v; ++i) s.noteOn (60 + i);
            run (s, 0.6, [] { return 0.0; });
            if (span (run (s, 0.05, [&] { return s.filterOut (v); })) > 0.05)
            {
                first = std::min (first, knob), last = std::max (last, knob);
                break;
            }
            CHECK (knob < 9.5);
        }
    std::cout << "they sing from " << first << " to " << last << "\n";
    CHECK (last > 0.0 && last - first <= 1.5);

    // Seven octaves and more of envelope at 10, none where the envelope is at rest.
    p = plain5();
    p.cutoff = 0.1;
    s = ready5 (p);
    run (s, 0.1, [] { return 0.0; });
    const double shut = s.cutoffHz (0);
    p.envToCutoff = 1.0;
    s = ready5 (p);
    run (s, 0.1, [] { return 0.0; });
    std::cout << "envelope: " << std::log2 (s.cutoffHz (0) / shut) << " octaves\n";
    CHECK (std::abs (std::log2 (s.cutoffHz (0) / shut) - 7.4) < 0.5);
    s.noteOff (69);
    run (s, 0.3, [] { return 0.0; });
    CHECK (std::abs (cents (s.cutoffHz (0), shut)) < 5.0);
}

static void testFiveEnvelopes()
{
    // The manual: about a second at 6, more than 20 at 10; a reviewer's bench: 1 ms, 9 ms, 25 s, 50 s and 40 s at the ends.
    const auto times = [] (double knob)
    {
        auto p = plain5();
        p.attack = p.decay = p.release = p.filterRelease = knob;
        p.sustain = 0.0;
        auto s = ready5 (p);
        double up = 0.0, down = 0.0;
        double l, r;
        while (s.envelope (0) < 4.95 && up < 40.0) s.process (l, r), up += 1.0 / rate;
        while (s.envelope (0) > 0.25 && down < 80.0) s.process (l, r), down += 1.0 / rate;
        return std::array { up, down };
    };
    for (const auto& [knob, up, down, factor] : { std::tuple { 0.0, 1.0e-3, 9.0e-3, 1.6 }, { 0.6, 1.0, 1.0, 1.8 }, { 1.0, 25.0, 50.0, 1.35 } })
    {
        const auto t = times (knob);
        std::cout << "at " << 10.0 * knob << ": up in " << t[0] << " s, down in " << t[1] << " s\n";
        CHECK (t[0] > up / factor && t[0] < up * factor && t[1] > down / factor && t[1] < down * factor);
    }

    // Struck again it goes on from where it is. The amplifier is shut below 0.6 V, so a sustain of 1 is silent.
    auto p = plain5();
    p.attack = 0.5, p.release = 0.5;
    auto s = ready5 (p);
    run (s, 0.6, [] { return 0.0; });
    s.noteOff (69);
    run (s, 0.1, [] { return 0.0; });
    const double left = s.envelope (0);
    s.noteOn (69);
    double l, r;
    s.process (l, r);
    CHECK (left > 1.0 && left < 4.5 && std::abs (s.envelope (0) - left) < 0.05);
    p = plain5();
    p.sustain = 0.1;
    s = ready5 (p);
    run (s, 0.3, [] { return 0.0; });
    CHECK (span (run (s, 0.1, [&] { return s.voiceOut (0); })) < 0.12);
}

static void testFiveKeys()
{
    auto s = ready5 (plain5(), -1);
    const auto step = [&] { run (s, 0.01, [] { return 0.0; }); };
    for (int i = 0; i < 5; ++i) s.noteOn (60 + i);
    step();
    for (int i = 0; i < 5; ++i) CHECK (s.noteOf (i) == 60 + i && s.gated (i));
    // A sixth takes the one used longest ago; a key that comes back gets its own voice again.
    s.noteOn (70);
    CHECK (s.noteOf (0) == 70);
    s.noteOff (63), s.noteOff (62);
    step();
    s.noteOn (63);
    CHECK (s.noteOf (3) == 63 && s.gated (3) && ! s.gated (2));
    s.noteOn (72);
    CHECK (s.noteOf (2) == 72);
    s.setHold (true);
    s.noteOff (72);
    CHECK (s.gated (2));
    s.setHold (false);
    CHECK (! s.gated (2));

    // Unison: all five on the lowest key, struck again only when none was down.
    auto p = plain5();
    p.unison = true;
    p.attack = 0.5;
    s = ready5 (p, 60);
    run (s, 1.0, [] { return 0.0; });
    for (int i = 0; i < 5; ++i) CHECK (s.gated (i) && std::abs (cents (s.oscillatorHz (i, 0), 261.626)) < 2.5);
    s.noteOn (72);
    step();
    CHECK (std::abs (cents (s.oscillatorHz (0, 0), 261.626)) < 2.5);
    s.noteOn (48);
    step();
    CHECK (std::abs (cents (s.oscillatorHz (0, 0), 130.813)) < 2.5 && s.envelope (0) > 4.5);
    s.noteOff (48);
    step();
    CHECK (std::abs (cents (s.oscillatorHz (0, 0), 261.626)) < 2.5);
    // Switched off with keys down: nothing hangs.
    p.unison = false;
    s.setParams (p);
    for (int n : { 60, 72 }) s.noteOff (n);
    step();
    for (int i = 0; i < 5; ++i) CHECK (! s.gated (i));

    // Glide at 10: at least 5 seconds for five octaves; at 0 there is none to hear.
    p = plain5();
    p.unison = true;
    for (const auto& [knob, least, most] : { std::tuple { 1.0, 5.0, 30.0 }, { 0.6, 0.3, 0.7 }, { 0.0, 0.0, 0.01 } })
    {
        p.glide = knob;
        s = ready5 (p, 36);
        run (s, 0.1, [] { return 0.0; });
        s.noteOff (36);
        s.noteOn (96);
        double took = 0.0, l, r;
        while (cents (s.oscillatorHz (0, 0), 2093.0) < -100.0 && took < 60.0) s.process (l, r), took += 1.0 / rate;
        std::cout << "glide " << 10.0 * knob << ": " << took << " s\n";
        CHECK (took >= least && took <= most);
    }
}

static void testFiveOutput()
{
    // One key as loud as one of the newest model's with the same wave and an open filter; five voices do not beat in step.
    auto p = plain5();
    p.osc1Level = 0.7;   // where the plugin has it at first
    auto s = ready5 (p, 57);
    double l = 0.0, r = 0.0;
    std::vector<double> mine, other;
    run (s, 0.5, [] { return 0.0; });
    for (int i = 0; i < (int) rate; ++i) s.process (l, r), mine.push_back (l);
    CHECK (std::abs (l - r) <= 0.0);
    SynthParams q;
    q.cutoff = 1.0;
    q.hpf = 1.0;   // flat: 0 is its bass boost
    auto t = fresh (q);
    t.noteOn (57);
    run (t, 0.5, [] (double, double) { return 0.0; });
    other = run (t, 1.0, [] (double x, double) { return x; });
    std::cout << "against the newest: " << dB (rms (mine) / rms (other)) << " dB\n";
    CHECK (std::abs (dB (rms (mine) / rms (other))) < 1.0);

    // Everything full, both ways of everything, keys at random: finite and bounded.
    p.osc1Level = p.osc2Level = p.monoNoise = p.resonance = p.envToCutoff = p.polyEnv = p.polyOsc = p.modDepth = 1.0;
    p.pulse = p.osc2Triangle = p.osc2Pulse = p.sync = p.polyPitch = p.polyWidth = p.polyFilter = p.lfoSaw = p.lfoSquare = p.filterMod = true;
    p.wheelPitch = p.wheelWidth = 3;
    p.modMix = 0.5, p.osc1Pitch = 12.0;
    WhiteNoise dice;
    s = ready5 (p, -1);
    double peak = 0.0;
    for (int i = 0; i < 300; ++i)
    {
        const int note = 66 + (int) (17.0 * dice());
        i % 3 == 2 ? s.noteOff (note) : s.noteOn (note);
        if (i % 40 == 0) p.unison = ! p.unison, p.osc2Low = ! p.osc2Low, s.setParams (p);
        for (double x : run (s, 0.01, [&] { return s.voiceOut (i % 5); })) peak = std::max (peak, std::abs (x));
        if (! std::isfinite (peak)) break;
    }
    std::cout << "everything full: peak " << peak << " V behind a voice\n";
    CHECK (std::isfinite (peak) && peak > 5.0 && peak < 15.0);
}

// ---- The two-filter model ------------------------------------------------------------------------------------------
static SynthParams plain6()   // the maker's "normal setting", one oscillator
{
    SynthParams p;
    p.model = 5;
    p.osc1Level = 1.0;
    p.cutoff = 1.0;
    return p;
}

static Semi ready6 (const SynthParams& p, int note = 48)
{
    Semi s;
    s.setParams (p);
    s.prepare (rate);
    if (note >= 0) s.noteOn (note);
    return s;
}

template <typename F> static std::vector<double> run (Semi& s, double seconds, F probe)
{
    std::vector<double> out;
    double l, r;
    for (int i = 0; i < (int) (seconds * rate); ++i)
        s.process (l, r), out.push_back (probe());
    return out;
}

static void testSemiPitch()
{
    // The lowest C at 8' is the C below middle C, and every scale is an octave from the next. Up to 4186 Hz at 2'.
    auto p = plain6();
    for (int i = 0; i < 4; ++i)
    {
        p.osc1Feet = p.osc2Feet = i;
        auto s = ready6 (p);
        run (s, 0.02, [] { return 0.0; });
        CHECK (std::abs (cents (s.oscillatorHz (0), 130.81 * std::exp2 (i - 2))) < 2.0);   // the factory's own tolerance
        CHECK (std::abs (cents (s.oscillatorHz (1), 130.81 * std::exp2 (i - 1))) < 2.0);
        s = ready6 (p, 84);
        run (s, 0.02, [] { return 0.0; });
        if (i == 3) CHECK (std::abs (cents (s.oscillatorHz (1), 4186.0)) < 2.0);
    }
    p = plain6();
    p.osc2Interval = 7.0;
    auto s = ready6 (p, 69);
    run (s, 0.3, [] { return 0.0; });
    CHECK (std::abs (cents (pitch (run (s, 0.5, [&] { return s.mixer(); })), 440.0)) < 2.0);
    CHECK (std::abs (cents (s.oscillatorHz (1), 440.0) - 700.0) < 2.5);

    // The highest key wins, and the next lower one comes back. Nothing starts again while one is down.
    s = ready6 (plain6(), 60);
    const auto now = [&] { run (s, 0.05, [] { return 0.0; }); return 12.0 * std::log2 (s.oscillatorHz (0) / 440.0) + 69.0; };
    CHECK (std::abs (now() - 60.0) < 0.03);
    s.noteOn (55);
    CHECK (std::abs (now() - 60.0) < 0.03);
    s.noteOn (67);
    CHECK (std::abs (now() - 67.0) < 0.03);
    s.noteOff (67);
    CHECK (std::abs (now() - 60.0) < 0.03);

    // Portamento: a capacitor that holds hertz, 0.44 s at 10, and that stays where it is when the key goes up.
    p = plain6();
    p.glide = 1.0;
    s = ready6 (p, 57);
    run (s, 8.0, [] { return 0.0; });
    s.noteOff (57);
    s.noteOn (69);
    run (s, 0.44, [] { return 0.0; });
    const double part = (s.oscillatorHz (0) - 220.0) / 220.0;
    std::cout << "portamento at 10: after 0.44 s " << part << " of the way in hertz\n";
    CHECK (std::abs (part - (1.0 - std::exp (-1.0))) < 0.01);
    s.noteOff (69);
    const double left = s.oscillatorHz (0);
    run (s, 0.5, [] { return 0.0; });
    CHECK (std::abs (cents (s.oscillatorHz (0), left)) < 0.1);
}

static void testSemiWaves()
{
    // Volts behind the mixer, its knob right up: the figures worked out from the drawing.
    const auto wave = [] (int which, int form, double width = 0.0, int note = 60)
    {
        auto p = plain6();
        p.osc1Level = which == 0 ? 1.0 : 0.0, p.osc2Level = which == 1 ? 1.0 : 0.0;
        (which == 0 ? p.osc1Form : p.osc2Form) = form;
        p.pulseWidth = width;
        auto s = ready6 (p, note);
        run (s, 0.05, [] { return 0.0; });
        return run (s, 0.5, [&] { return s.mixer(); });
    };
    const double hz = 440.0 * std::exp2 (-9.0 / 12.0 + semi::strayCents[0] / 1200.0);
    for (const auto& [which, form, volts] : { std::tuple { 0, 0, 1.92 }, { 0, 1, 2.0 }, { 0, 2, 1.53 }, { 1, 0, 2.0 }, { 1, 1, 1.53 }, { 1, 2, 1.53 }, { 1, 3, 1.21 } })
    {
        const double got = span (wave (which, form));
        std::cout << "oscillator " << which + 1 << ", wave " << form << ": " << got << " V p-p; from the drawing " << volts << "\n";
        CHECK (std::abs (got / volts - 1.0) < 0.06);
    }
    const auto noise = wave (0, 3);
    std::cout << "noise " << rms (noise) << " V rms\n";
    CHECK (std::abs (rms (noise) / 0.74 - 1.0) < 0.05);

    // The saw rises here, the mixer having turned it over: a sixth of a period after its drop it is still under its middle.
    const auto saw = wave (0, 1);
    size_t drop = 1000;
    while (saw[drop] - saw[drop - 1] > -0.5) ++drop;
    CHECK (saw[drop + 200] < saw[drop + 400] && saw[drop + 100] < -0.5);
    for (int n = 2; n <= 6; ++n)
        CHECK (std::abs (dB (tone (saw, n * hz) / tone (saw, hz)) + 20.0 * std::log10 (n)) < 0.2);
    // The triangle is flat where its two diodes let go: against ngspice's run of it.
    const auto triangle = wave (0, 0);
    std::cout << "triangle's harmonics: " << dB (tone (triangle, 2 * hz) / tone (triangle, hz)) << ", " << dB (tone (triangle, 3 * hz) / tone (triangle, hz)) << " dB; ngspice -28, -21.1\n";
    CHECK (std::abs (dB (tone (triangle, 2 * hz) / tone (triangle, hz)) + 28.0) < 2.5);
    CHECK (std::abs (dB (tone (triangle, 3 * hz) / tone (triangle, hz)) + 21.1) < 1.5);

    // The width: square at 0, narrower up the knob, nothing left at 10. (The mixer has turned the narrow low part up.)
    const auto up = [&] (const std::vector<double>& x) { const auto [a, b] = std::minmax_element (x.begin(), x.end()); double n = 0; for (double v : x) n += v > 0.5 * (*a + *b); return n / (double) x.size(); };
    std::cout << "pulse width at 0, 4, 7: " << up (wave (0, 2, 0.0)) << ", " << up (wave (0, 2, 0.4)) << ", " << up (wave (0, 2, 0.7)) << "; narrow pulse " << up (wave (1, 2)) << "\n";
    CHECK (std::abs (up (wave (0, 2, 0.0)) - 0.5) < 0.005);
    CHECK (std::abs (up (wave (0, 2, 0.4)) - 0.265) < 0.01);
    CHECK (std::abs (up (wave (0, 2, 0.7)) - 0.09) < 0.01);
    CHECK (std::abs (up (wave (1, 2)) - 0.046) < 0.01);
    CHECK (rms (wave (0, 2, 1.0)) < 0.7 && span (wave (0, 2, 1.0)) < 1.0e-9);

    // RING: high when the two pulses differ, whatever the first oscillator is set to sound. An octave apart and both
    // square it is a pulse of its own; and the width of the first counts.
    auto p = plain6();
    p.osc1Level = 0.0, p.osc2Level = 1.0, p.osc2Form = 3, p.osc2Interval = 5.0;
    std::vector<double> rings[3];
    for (int form : { 0, 1, 2 })
    {
        p.osc1Form = form;
        auto s = ready6 (p, 60);
        rings[form] = run (s, 0.2, [&] { return s.mixer(); });
    }
    CHECK (rings[0] == rings[1] && rings[1] == rings[2]);
    const double second = hz * std::exp2 (5.0 / 12.0 + (semi::strayCents[1] - semi::strayCents[0]) / 1200.0);
    auto s = ready6 (p, 60);
    run (s, 0.05, [] { return 0.0; });
    const auto ring = run (s, 2.0, [&] { return s.mixer(); });
    std::cout << "ring: sum and difference " << dB (tone (ring, second + hz)) << " and " << dB (tone (ring, second - hz)) << " dB, the two themselves " << dB (tone (ring, hz)) << ", " << dB (tone (ring, second)) << "\n";
    CHECK (tone (ring, second + hz) > 10.0 * tone (ring, hz) && tone (ring, second - hz) > 10.0 * tone (ring, second));

    // The level knobs: in the middle 17 dB down for the pulse, and 14 for the saw, whose 100 k hide part of the pot.
    p = plain6();
    p.osc1Level = 0.5;
    s = ready6 (p, 60);
    CHECK (std::abs (dB (span (run (s, 0.1, [&] { return s.mixer(); })) / span (saw)) + 14.1) < 0.3);
    p.osc1Form = 2;
    s = ready6 (p, 60);
    CHECK (std::abs (dB (span (run (s, 0.1, [&] { return s.mixer(); })) / span (wave (0, 2))) + 17.0) < 0.3);

    // Nothing that is no harmonic, even high up: under what the note itself has.
    for (const auto& [which, form] : { std::pair { 0, 0 }, { 0, 1 }, { 0, 2 }, { 1, 2 }, { 1, 3 } })
    {
        p = plain6();
        p.osc1Level = which == 0 ? 1.0 : 0.0, p.osc2Level = which == 1 ? 1.0 : 0.0;
        p.osc1Form = which == 0 ? form : 2, p.osc2Form = form;
        s = ready6 (p, 96);
        run (s, 0.05, [] { return 0.0; });
        const auto x = run (s, 0.5, [&] { return s.mixer(); });
        const double f = s.oscillatorHz (which), loud = tone (x, f * (form == 3 ? 2 : 1));
        double worst = 0.0;
        for (double at = 0.5; at < 9.0; at += 1.0)
            worst = std::max (worst, tone (x, at * f + 37.0));
        std::cout << "oscillator " << which + 1 << ", wave " << form << " at " << f << " Hz: between its harmonics " << dB (worst / loud) << " dB\n";
        CHECK (dB (worst / loud) < -60.0);
    }
}

static void testSemiContours()
{
    // The second envelope, in volts. The peak is a little over the highest sustain, so there is a blip at the top.
    auto p = plain6();
    p.sustain = 1.0;
    p.attack = p.decay = p.release = p.hold = 0.5;
    const auto timeTo = [] (Semi& s, auto reached, double most) { double l, r; int n = 0; while (! reached() && n < most * rate) s.process (l, r), ++n; return n / rate; };
    const auto near = [] (const char* what, double got, double wanted, double part) { std::cout << what << ": " << got << ", from the drawing " << wanted << "\n"; CHECK (std::abs (got / wanted - 1.0) < part); };
    auto s = ready6 (p);
    double top = 0.0;
    const double up = timeTo (s, [&] { const bool falling = s.contour() < top; top = std::max (top, s.contour()); return falling; }, 20.0);
    near ("attack at 5, seconds to the peak", up, 1.9, 0.03);
    near ("its peak, volts", top, 5.42, 0.005);
    run (s, 8.0, [] { return 0.0; });
    near ("sustain at 10, volts", s.contour(), 4.96, 0.005);
    CHECK (std::abs (s.toFilters()) < 0.01);   // the filters get what is over the sustain
    s.noteOff (48);
    const double held = timeTo (s, [&] { return s.contour() < 4.9; }, 20.0);
    near ("hold at 5, seconds", held, 2.4, 0.04);
    const double from = s.contour();
    near ("release at 5, seconds to 1/e", timeTo (s, [&] { return s.contour() < from / M_E; }, 20.0), 1.02, 0.03);
    run (s, 8.0, [] { return 0.0; });
    CHECK (s.contour() < 0.01 && std::abs (s.toFilters() + 4.96) < 0.02);   // and at rest that much below
    p.attack = p.hold = 0.0, p.sustain = 0.0, p.decay = 1.0;
    s = ready6 (p);
    run (s, 0.01, [] { return 0.0; });
    const double begin = s.contour();
    near ("decay at 10, seconds to 1/e", timeTo (s, [&] { return s.contour() < begin / M_E; }, 20.0), 6.8, 0.03);
    // Another key while one is down starts nothing; after a gap it does, from where things are.
    const double was = s.contour();
    s.noteOn (72);
    run (s, 0.02, [] { return 0.0; });
    CHECK (s.contour() <= was);
    s.noteOff (72), s.noteOff (48), s.noteOn (50);
    run (s, 0.02, [] { return 0.0; });
    CHECK (s.contour() > 5.2);

    // The first one: a delay, up as long as the key is down, and down. A key let go in the delay does nothing.
    p = plain6();
    p.pitchDelay = p.pitchAttack = p.pitchRelease = 0.5;
    s = ready6 (p);
    near ("delay at 5, seconds", timeTo (s, [&] { return s.pitchContour() > 0.0; }, 20.0), 1.66, 0.02);
    near ("attack at 5, seconds to 63 %", timeTo (s, [&] { return s.pitchContour() > 1.0 - 1.0 / M_E; }, 20.0), 0.99, 0.02);
    run (s, 6.0, [] { return 0.0; });
    CHECK (s.pitchContour() > 0.99);
    s.noteOff (48);
    near ("release at 5, seconds to 1/e", timeTo (s, [&] { return s.pitchContour() < 1.0 / M_E; }, 20.0), 0.99, 0.02);
    s = ready6 (p);
    run (s, 1.0, [] { return 0.0; });
    s.noteOff (48);
    run (s, 1.5, [&] { CHECK (s.pitchContour() <= 0.0); return 0.0; });
    p.pitchDelay = 1.0;
    s = ready6 (p);
    near ("delay at 10, seconds", timeTo (s, [&] { return s.pitchContour() > 0.0; }, 20.0), 12.1, 0.02);
}

static void testSemiFilters()
{
    // The factory's check: both cutoffs at 5, a peak at 10, no oscillator, and the counter has to say 500 Hz.
    for (bool high : { false, true })
    {
        auto p = plain6();
        p.osc1Level = 0.0;
        p.sustain = 1.0;
        (high ? p.hpCutoff : p.cutoff) = 0.5;
        (high ? p.hpResonance : p.resonance) = 1.0;
        auto s = ready6 (p);
        run (s, 2.0, [] { return 0.0; });
        const double hz = pitch (run (s, 0.5, [&] { return s.amplified(); }));
        std::cout << (high ? "high" : "low") << "-pass sings at " << hz << " Hz, the factory's 500\n";
        CHECK (std::abs (cents (hz, 500.0)) < 20.0);
    }
    // The knob's ends, and that neither goes under some 20 Hz however far it is pushed down.
    auto p = plain6();
    p.cutoff = 0.0, p.hpCutoff = 1.0;
    p.sustain = 1.0, p.envToCutoff = 1.0;
    auto s = ready6 (p, -1);
    run (s, 0.1, [] { return 0.0; });
    std::cout << "low-pass at 0 and pushed down: " << s.cutoffHz (false) << " Hz; high-pass at 10: " << s.cutoffHz (true) << "\n";
    CHECK (s.cutoffHz (false) > 18.0 && s.cutoffHz (false) < 25.0 && s.cutoffHz (true) > 20000.0);
    // Both envelope knobs right up: 2.37 octaves a volt, 5.42 V at the peak with no sustain, 3 % lost in its own 1 k.
    p = plain6();
    p.osc1Level = 0.0, p.sustain = 0.0, p.decay = 0.4;
    p.cutoff = p.hpCutoff = 0.0;
    p.envToCutoff = p.envToHp = 1.0;
    for (bool high : { false, true })
    {
        s = ready6 (p, -1);
        run (s, 0.05, [] { return 0.0; });
        const double before = s.cutoffHz (high);
        s.noteOn (60);
        double most = 0.0;
        run (s, 0.05, [&] { most = std::max (most, s.cutoffHz (high)); return 0.0; });
        const double octaves = std::log2 ((most - 21.0) / (before - 21.0));
        std::cout << "envelope at 10 moves it by " << octaves << " octaves, from the drawing " << 0.97 * 2.37 * 5.42 << "\n";
        CHECK (std::abs (octaves / (0.97 * 2.37 * 5.42) - 1.0) < 0.03);
    }
    // Low-pass 12 dB an octave, high-pass 6, well away from the corner: with the noise as the source.
    for (bool high : { false, true })
    {
        std::vector<double> power[2];
        for (bool on : { false, true })
        {
            p = plain6();
            p.osc1Level = 0.3;
            p.sustain = 1.0;
            if (on) (high ? p.hpCutoff : p.cutoff) = high ? 0.7 : 0.35;
            s = ready6 (p, 96);   // 2093 Hz and its harmonics
            run (s, 0.5, [] { return 0.0; });
            auto low = p;
            low.osc1Feet = 0;
            auto t = ready6 (low, high ? 60 : 96);
            run (t, 0.5, [] { return 0.0; });
            const auto x = run (t, 1.0, [&] { return t.filtered(); });
            const double f = t.oscillatorHz (0);
            for (int n : { high ? 1 : 4, high ? 2 : 8 }) power[on].push_back (tone (x, n * f));
        }
        const double slope = dB (power[1][1] / power[0][1]) - dB (power[1][0] / power[0][0]);
        std::cout << (high ? "high" : "low") << "-pass: " << slope << " dB in an octave\n";
        CHECK (std::abs (slope - (high ? 6.0 : -12.0)) < 1.2);
    }
}

static void testSemiAmplifier()
{
    // Against ngspice, which has the two transistors: volts out for volts at the filter's output, at four envelope levels.
    for (const char* volts : { "0.6", "1", "2", "5.42" })
    {
        std::ifstream in (std::string (ANTIPHASE_SPICE_REF) + "/semi_amp_" + volts + ".txt");
        std::string line;
        std::getline (in, line);
        SemiAmp a;
        double worst = 0.0, most = 0.0, x = 0.0, y = 0.0;
        int rows = 0;
        while (in >> x >> y)
            worst = std::max (worst, std::abs (-a.settled (x, std::atof (volts)) - y)), most = std::max (most, std::abs (y)), ++rows;
        std::cout << "amplifier at " << volts << " V vs ngspice: within " << worst << " of " << most << " V\n";
        CHECK (rows == 81);
        CHECK (worst < 0.02 * most + 0.002);
    }
    // Its feedback lifts what is low by 6 dB; and nothing gets through with the envelope at rest.
    SemiAmp a;
    a.prepare (rate);
    std::vector<double> slow, fast, shut;
    for (int i = 0; i < (int) (2 * rate); ++i)
    {
        const double y = a.process (0.05 * std::sin (2.0 * M_PI * 50.0 * i / rate) + 0.05 * std::sin (2.0 * M_PI * 4000.0 * i / rate), 5.0);
        if (i >= (int) rate) slow.push_back (y);
    }
    std::cout << "50 Hz over 4 kHz: " << dB (tone (slow, 50.0) / tone (slow, 4000.0)) << " dB\n";
    CHECK (std::abs (dB (tone (slow, 50.0) / tone (slow, 4000.0)) - 5.6) < 0.4);
    for (int i = 0; i < (int) rate; ++i)
        shut.push_back (a.process (std::sin (2.0 * M_PI * 1000.0 * i / rate), i < (int) (0.5 * rate) ? 0.3 : 0.0));
    CHECK (rms (std::vector<double> (shut.begin() + (int) (0.8 * rate), shut.end())) < 1.0e-4);
}

static void testSemiModulation()
{
    // The slow oscillator: 0.1 to 20 Hz, evenly up the knob, and its lean from falling through even to rising.
    for (const auto& [knob, hz] : { std::pair { 0.0, 0.096 }, { 0.5, 10.1 }, { 1.0, 20.1 } })
    {
        auto p = plain6();
        p.lfoRate = knob;
        auto s = ready6 (p);
        const auto x = run (s, knob > 0.0 ? 2.0 : 25.0, [&] { return s.slow(); });
        CHECK (std::abs (pitch (x) / hz - 1.0) < 0.02);
        CHECK (std::abs (span (x) - 5.4) < 0.02);
    }
    for (double lean : { 0.0, 0.5, 1.0 })
    {
        auto p = plain6();
        p.lfoShape = lean;
        auto s = ready6 (p);
        const auto x = run (s, 4.0, [&] { return s.slow(); });
        double rising = 0.0;
        for (size_t i = 1; i < x.size(); ++i) rising += x[i] > x[i - 1];
        CHECK (std::abs (rising / (double) x.size() - (0.01 + 0.98 * lean)) < 0.02);
    }
    // To the pitch: 38 semitones either way with the knob right up, 5 in the middle. The wheel alone: two.
    const auto swing = [] (double knob, double wheel)
    {
        auto p = plain6();
        p.pitchLfo = knob;
        auto s = ready6 (p, 69);
        s.setWheel (wheel);
        double most = 0.0;
        run (s, 1.0, [&] { most = std::max (most, 12.0 * std::log2 (s.oscillatorHz (0) / 440.0)); return 0.0; });
        return most;
    };
    std::cout << "slow oscillator to pitch: " << swing (1.0, 0.0) << ", " << swing (0.5, 0.0) << ", the wheel " << swing (0.0, 1.0) << " semitones\n";
    CHECK (std::abs (swing (1.0, 0.0) - 38.2) < 0.5);
    CHECK (std::abs (swing (0.5, 0.0) - 5.1) < 0.2);
    CHECK (std::abs (swing (0.0, 1.0) - 2.0) < 0.1);
    // The first envelope pulls the pitch down from the key, 5.8 octaves at 10, and lets it up to the key.
    auto p = plain6();
    p.pitchEnv = 1.0;
    p.pitchDelay = 0.2;
    auto s = ready6 (p, 69);
    run (s, 0.01, [] { return 0.0; });
    std::cout << "first envelope at 10 starts " << std::log2 (s.oscillatorHz (0) / 440.0) << " octaves from the key\n";
    CHECK (std::abs (std::log2 (s.oscillatorHz (0) / 440.0) + 5.83) < 0.1);
    run (s, 3.0, [] { return 0.0; });
    CHECK (std::abs (cents (s.oscillatorHz (0), 440.0)) < 3.0);
}

static void testSemiKick()
{
    // Both filters singing and no oscillator: what recordings of such drums have in common is that the pitch, in octaves,
    // falls along with the loudness, both by the one envelope.
    auto p = plain6();
    p.osc1Level = 0.0;
    p.hpCutoff = 0.1, p.cutoff = 0.25, p.resonance = 0.95;
    p.envToCutoff = 0.55;
    p.sustain = 0.0, p.decay = 0.18, p.release = 0.18;
    auto s = ready6 (p, -1);
    run (s, 1.0, [] { return 0.0; });
    s.noteOn (60);
    std::vector<double> octaves, loud;
    double peak = 0.0, last = -1.0, before = 0.0;
    int i = 0;
    run (s, 0.4, [&]
    {
        const double x = s.amplified();
        ++i, peak = std::max (peak, std::abs (x));
        if (before < 0.0 && x >= 0.0)
        {
            if (last > 0.0 && i > 0.02 * rate) octaves.push_back (std::log2 (rate / (i - last))), loud.push_back (peak);
            last = i, peak = 0.0;
        }
        before = x;
        return 0.0;
    });
    CHECK (octaves.size() > 10);
    // A straight line through the two, down to a fifth of the loudest.
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, worst = 0;
    const auto each = [&] (auto f) { for (size_t k = 0; k < loud.size(); ++k) if (loud[k] > 0.2 * loud[0]) f (loud[k] / loud[0], octaves[k]); };
    each ([&] (double x, double y) { n += 1, sx += x, sy += y, sxx += x * x, sxy += x * y; });
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), at = (sy - slope * sx) / n;
    each ([&] (double x, double y) { worst = std::max (worst, std::abs (y - at - slope * x)); });
    std::cout << "a drum from the filter: " << octaves.front() - octaves.back() << " octaves down to " << std::exp2 (octaves.back()) << " Hz, along the loudness within " << 1200.0 * worst << " cents over " << n << " cycles\n";
    CHECK (n > 8 && slope > 0.5);
    CHECK (worst < 0.12);
}

static void testSemiOutput()
{
    // One key as loud as one of the newest model's with the same wave and open filters.
    auto p = plain6();
    p.osc1Level = 0.7;
    auto s = ready6 (p, 57);
    double l = 0.0, r = 0.0;
    std::vector<double> mine, other;
    run (s, 0.5, [] { return 0.0; });
    for (int i = 0; i < (int) rate; ++i) s.process (l, r), mine.push_back (l);
    CHECK (std::abs (l - r) <= 0.0);
    SynthParams q;
    q.cutoff = 1.0, q.hpf = 1.0;
    auto t = fresh (q);
    t.noteOn (57);
    run (t, 0.5, [] (double, double) { return 0.0; });
    other = run (t, 1.0, [] (double x, double) { return x; });
    std::cout << "against the newest: " << dB (rms (mine) / rms (other)) << " dB\n";
    CHECK (std::abs (dB (rms (mine) / rms (other))) < 1.0);

    // Everything full and thrown about, keys at random: finite and bounded.
    WhiteNoise dice;
    const auto any = [&] { return std::clamp (0.5 + 0.35 * dice(), 0.0, 1.0); };
    s = ready6 (p, -1);
    double peak = 0.0;
    for (int i = 0; i < 400; ++i)
    {
        const int note = 66 + (int) (17.0 * dice());
        i % 3 == 2 ? s.noteOff (note) : s.noteOn (note);
        for (double* x : { &p.osc1Level, &p.osc2Level, &p.resonance, &p.hpResonance, &p.cutoff, &p.hpCutoff, &p.envToCutoff, &p.envToHp, &p.lfoToCutoff, &p.lfoToHp, &p.pitchLfo, &p.pitchEnv,
                           &p.lfoRate, &p.lfoShape, &p.pulseWidth, &p.hold, &p.attack, &p.decay, &p.sustain, &p.release })
            *x = i % 2 == 0 ? any() : *x;
        p.osc1Form = i % 4, p.osc2Form = (i / 4) % 4, p.osc1Feet = (i / 7) % 4, p.osc2Feet = (i / 5) % 4;
        s.setParams (p);
        for (double x : run (s, 0.01, [&] { return s.amplified(); })) peak = std::max (peak, std::abs (x));
        if (! std::isfinite (peak)) break;
    }
    std::cout << "everything thrown about: peak " << peak << " V behind the amplifier\n";
    CHECK (std::isfinite (peak) && peak > 1.0 && peak < 14.0);
}

// The strength of each tone in `x`, whose length is a whole number of rounds: bin 0 is what stands still.
static std::vector<double> tones (const std::vector<double>& x, size_t upTo)
{
    std::vector<double> y;
    for (size_t k = 0; k <= upTo; ++k)
    {
        const double a = 2.0 * 3.14159265358979323846 * (double) k / (double) x.size(), turn = 2.0 * std::cos (a);
        double s = 0.0, was = 0.0;
        for (double v : x) { const double next = v + turn * s - was; was = s, s = next; }
        y.push_back (2.0 * std::sqrt (std::max (0.0, s * s + was * was - turn * s * was)) / (double) x.size());
    }
    return y;
}

// The folding oscillator against its circuit: what it does to a voltage, its limiter and TIMBRE against ngspice, what its knobs do.
static void testFold()
{
    // The five cells from their resistors: an inverting stage on 6 V, 100 k back, and nothing out of it until it has come to the end.
    struct Cell { double in, out, way; };
    static constexpr Cell cells[5] { { 10e3, 100e3, 1 }, { 49.9e3, 43.2e3, 1 }, { 91e3, 56e3, 1 }, { 30e3, 68e3, -1 }, { 68e3, 33e3, -1 } };
    const auto circuit = [] (double v)
    {
        double amps = -v / 240e3;
        for (const auto& c : cells)
        {
            const double end = v > 0.0 ? -6.0 : 6.0, node = (v / c.in + end / 100e3) / (1.0 / c.in + 1.0 / 100e3 + 1.0 / c.out);
            if (node * v > 0.0) amps += c.way * node / c.out;
        }
        return amps;
    };
    double most = 0.0, off = 0.0, steep = 0.0;
    for (int i = -9000; i <= 9000; ++i)
    {
        const double v = 0.001 * i + 0.00037;
        most = std::max (most, std::abs (circuit (v))), off = std::max (off, std::abs (FoldOscillator::folded (v) - circuit (v)));
        steep = std::max (steep, std::abs ((FoldOscillator::area (v + 1.0e-4) - FoldOscillator::area (v)) / 1.0e-4 - 0.5 * (circuit (v) + circuit (v + 1.0e-4))));
    }
    std::printf ("folder: %.3f uA at most, off by %.1e of it, its area by %.1e\n", 1.0e6 * most, off / most, steep / most);
    CHECK (off < 1.0e-3 * most && steep < 1.0e-3 * most);
    std::vector<double> corners;
    for (int i = 1; i < 9000; ++i)
    {
        const auto f = [&] (int n) { return FoldOscillator::folded (0.001 * (i + n)); };
        if (std::abs (f (1) - 2.0 * f (0) + f (-1)) > 1.0e-10 && (corners.empty() || 0.001 * i - corners.back() > 0.01)) corners.push_back (0.001 * i);
    }
    CHECK (corners.size() == 5);
    for (size_t i = 0; i < std::min<size_t> (5, corners.size()); ++i) CHECK (std::abs (corners[i] - std::array { 0.60, 1.80, 2.994, 4.08, 5.46 }[i]) < 0.01);

    // ngspice's run of the circuit (spice/fold.cir): how high a steady current comes out of the limiter, and what the folder is given over TIMBRE.
    std::ifstream file (std::string (ANTIPHASE_SPICE_REF) + "/fold.txt");
    int rows = 0;
    for (std::string line; std::getline (file, line);)
    {
        if (line[0] == '*') continue;
        std::istringstream in (line);
        double which, x, y, volts;
        in >> which >> x >> y >> volts;
        ++rows;
        if (which == 0.0)
        {
            FoldOscillator o;
            double peak = 0.0;
            for (int i = 0; i < 20000; ++i) { const double v = o.stop (y * 1.0e-6 * std::sin (6.283185307179586 * x * i / rate), 1.0 / rate); if (i > 10000) peak = std::max (peak, std::abs (v)); }
            if (std::abs (peak / volts - 1.0) > 0.02) std::printf ("limiter at %.0f Hz, %.0f uA: %.3f V, not %.3f\n", x, y, peak, volts);
            CHECK (std::abs (peak / volts - 1.0) < 0.02);
        }
        else
        {
            const double here = which == 1.0 ? FoldOscillator::drive (x) : FoldOscillator::shift (x, 0.0);
            std::printf ("TIMBRE %.2f, %s: %.3f V, ngspice %.3f\n", x, which == 1.0 ? "drive" : "offset", here, volts);
            CHECK (std::abs (here - volts) < 0.08);
        }
    }
    CHECK (rows == 21);

    // SYMMETRY in the folder by itself: even ones at one end, odd ones only at the other.
    for (double symmetry : { 0.0, 1.0 })
    {
        std::vector<double> x;
        for (int i = 0; i < 8192; ++i) x.push_back (FoldOscillator::folded (FoldOscillator::drive (0.5) * std::sin (6.283185307179586 * i / 8192.0) + FoldOscillator::shift (0.5, symmetry)));
        const auto h = tones (x, 40);
        double even = 0.0, odd = 0.0;
        for (size_t k = 1; k <= 40; ++k) (k % 2 == 0 ? even : odd) = std::max (k % 2 == 0 ? even : odd, h[k]);
        std::printf ("folder, SYMMETRY %.0f: odd ones %.1f dB against the even ones\n", symmetry, dB (odd / even));
        CHECK (symmetry < 0.5 ? dB (odd / even) < -20.0 : dB (odd / even) > 80.0);
    }

    // What stands still in the folded current never gets to the limiter, from the first round on. So high that the limiter rests.
    for (double symmetry : { 0.0, 0.4 }) for (double timbre : { 0.2, 0.5, 0.9 })
    {
        FoldOscillator o;
        double sum = 0.0, peak = 0.0;
        for (int i = 0; i < 20 * 48; ++i) { o.next (0, 1.0 / 48.0, 1.0 / rate, timbre, symmetry, 1.0); if (i >= 10 * 48) sum += o.folder / 480.0, peak = std::max (peak, std::abs (o.folder)); }
        if (std::abs (sum) > 0.1 * peak) std::printf ("TIMBRE %.1f, SYMMETRY %.1f: %.2f V of %.2f stand still\n", timbre, symmetry, sum, peak);
        CHECK (std::abs (sum) < 0.1 * peak);
    }

    // The whole wave: ten rounds of it once it has settled.
    const auto wave = [] (int which, double hz, double timbre, double symmetry, double order)
    {
        FoldOscillator o;
        std::vector<double> x;
        const int round = (int) std::lround (rate / hz);
        for (int i = 0; i < 60 * round; ++i) { const double y = o.next (which, 1.0 / round, 1.0 / rate, timbre, symmetry, order); if (i >= 50 * round) x.push_back (y); }
        return x;
    };
    const auto rest = [] (const std::vector<double>& x) { const auto h = tones (x, 400); double all = 0.0; for (size_t k = 20; k <= 400; k += 10) all += h[k] * h[k]; return dB (std::sqrt (all) / h[10]); };   // over the note itself
    CHECK (rest (wave (1, 200.0, 0.5, 0.5, 0.5)) < -100.0);
    for (double order : { 0.0, 0.5, 1.0 }) for (double symmetry : { 0.0, 1.0 })
    {
        const double quiet = rest (wave (0, 200.0, 0.0, symmetry, order)), full = rest (wave (0, 200.0, 1.0, symmetry, order));
        std::printf ("ORDER %.1f, SYMMETRY %.0f: what is not the note %.1f dB, TIMBRE right up %+.1f dB\n", order, symmetry, quiet, full);
        CHECK (quiet < -30.0 && full > -3.0);
    }
    // TIMBRE down: both ways the plain sine, in step and as high as each other, whatever the note.
    for (double hz : { 100.0, 1000.0, 4000.0 })
    {
        const auto a = wave (0, hz, 0.0, 0.5, 0.0), b = wave (0, hz, 0.0, 0.5, 1.0);
        double far = 0.0, high = 0.0;
        for (size_t i = 0; i < a.size(); ++i) far = std::max (far, std::abs (a[i] - b[i])), high = std::max (high, std::abs (a[i]));
        std::printf ("TIMBRE 0 at %.0f Hz: %.3f high, the two ways %.3f apart\n", hz, high, far);
        CHECK (far < 0.2 * high);   // the folder's amplifier rolls off at 10 kHz and turns the top of it a little
    }
    // ORDER goes from the lower tones to the higher ones, in low notes: the folder's own low-pass is at 1.33 kHz. TIMBRE brings more.
    const auto weight = [&] (double timbre, double symmetry, double order) { const auto h = tones (wave (0, 100.0, timbre, symmetry, order), 160); double up = 0.0, all = 0.0; for (size_t k = 10; k <= 160; k += 10) up += h[k] * h[k] * (double) k / 10.0, all += h[k] * h[k]; return up / all; };
    for (double symmetry : { 0.0, 0.5, 1.0 }) CHECK (weight (1.0, symmetry, 1.0) > 1.3 * weight (1.0, symmetry, 0.0) && weight (1.0, symmetry, 1.0) > weight (0.5, symmetry, 1.0) && weight (0.5, symmetry, 1.0) > weight (0.1, symmetry, 1.0));
    // ORDER's pair of transistors is through over the middle 82 % of the knob.
    const auto same = [&] (double a, double b) { return wave (0, 200.0, 0.7, 0.5, a) == wave (0, 200.0, 0.7, 0.5, b); };
    CHECK (same (0.0, 0.09) && same (0.91, 1.0) && ! same (0.0, 0.11) && ! same (0.89, 1.0));
    // The low way: the plain sine while the lamp is dark, for a sixth of TIMBRE. Right up, with SYMMETRY right up, its lowest point is
    // the triangle's tip worked out by hand from the drawn resistors: the ramp at -3.26 V, 344 uS, 88 % of it let in, -1.90 V mixed, 12/22 more.
    const auto lowest = [] (double timbre) { FoldOscillator o; double least = 0.0; for (int i = 0; i < 30000; ++i) o.next (0, 20.0 / rate, 1.0 / rate, timbre, 1.0, 0.0), least = std::min (least, o.low); return least; };
    std::printf ("the low way, lowest: %.3f V dark, %.3f just lit, %.3f right up\n", lowest (0.165), lowest (0.3), lowest (1.0));
    CHECK (std::abs (lowest (0.165) + 2.04) < 1.0e-3 && std::abs (lowest (0.3) + 2.04) > 0.02 && std::abs (lowest (1.0) / -4.048 - 1.0) < 0.01);

    // Anything at every sample.
    WhiteNoise dice;
    const auto any = [&] { return std::clamp (0.5 + 0.35 * dice(), 0.0, 1.0); };
    FoldOscillator o;
    double peak = 0.0;
    for (int i = 0; i < 400000; ++i)
    {
        const double turn = any(), seconds = any();
        if (i % 1000 == 0 && any() > 0.5) o.rest();
        const double y = o.next (i / 50000 % 3, i % 20000 < 10000 ? 1.0e-9 + 0.45 * turn * turn * turn : 1.0e-9, 1.0 / (seconds < 0.5 ? 176400.0 : 768000.0), any(), any(), any());
        peak = std::isfinite (y) ? std::max (peak, std::abs (y)) : 1.0e9;
    }
    std::printf ("everything at random: %.2f at most\n", peak);
    CHECK (peak < 2.5);
}

// Tones that are not in the note, under 20 kHz, against the note's own.
static void testFalse()
{
    const auto loudest = [] (int which, double hz, double timbre, double symmetry, double order, bool folderOnly)
    {
        const size_t n = 16384;
        size_t k = (size_t) std::lround (hz / rate * (double) n);
        k += k % 2 == 0;
        FoldOscillator o;
        std::vector<double> x;
        for (size_t i = 0; i < 25 * n; ++i) { const double y = o.next (which, (double) k / (double) n, 1.0 / rate, timbre, symmetry, order); if (i >= 24 * n)   // its capacitor takes two seconds to come to rest
                x.push_back (folderOnly ? o.folder : y); }
        const auto h = tones (x, (size_t) (20000.0 / rate * (double) n));
        double own = 0.0, wrong = 0.0;
        for (size_t i = 1; i < h.size(); ++i) if (i % k == 0) own += h[i] * h[i]; else wrong = std::max (wrong, h[i]);
        return dB (wrong / std::sqrt (own));
    };
    struct Note { double hz, folder, all; };
    for (auto [hz, folder, all] : { Note { 523.0, -102.0, -86.0 }, { 2093.0, -81.0, -69.0 }, { 4186.0, -72.0, -54.0 } })
    {
        double a = -999.0;
        for (double symmetry : { 0.0, 0.5, 1.0 }) a = std::max (a, loudest (0, hz, 1.0, symmetry, 1.0, true));
        const double low = loudest (0, hz, 1.0, 0.0, 0.0, false), odd = loudest (0, hz, 1.0, 1.0, 0.0, false), square = loudest (2, hz, 0.0, 0.0, 0.0, false);
        std::printf ("%.0f Hz: false tones in the folder %.1f dB, low path %.1f and %.1f, square %.1f\n", hz, a, low, odd, square);
        CHECK (a < folder);
        CHECK (std::max ({ low, odd, square }) < all);
    }
}

// The gate, one of it and two side by side: the light against the vactrol's data sheet, points read off its chart in milliseconds and ohms.
static void testGateLight()
{
    struct Point { double ms, ohms; };
    const auto run = [] (const char* what, double from, double to, double slower, const std::vector<Point>& points)
    {
        LowpassGate<double> g { true };
        g.prepare (rate);
        g.reset (1000.0 / from);
        double t = 0.0, worst = 0.0;
        for (auto [ms, ohms] : points)
        {
            while (t < ms / (to > from ? slower : 1.0)) g.follow (1000.0 / to, slower), t += 1000.0 / rate;
            worst = std::max (worst, std::abs (std::log2 (1000.0 / g.light / ohms)));
        }
        std::printf ("%s: off by %.2f octaves at most\n", what, worst);
        CHECK (worst < 0.55);
    };
    const std::vector<Point> bright { { 5, 8e3 }, { 10, 20e3 }, { 15, 50e3 }, { 20, 95e3 }, { 30, 190e3 }, { 40, 285e3 }, { 60, 460e3 }, { 80, 640e3 }, { 100, 880e3 } };
    run ("dark after 40 mA", 1.0e3, 1.0e9, 1.0, bright);
    run ("the same, ten times slower", 1.0e3, 1.0e9, 0.1, bright);
    run ("dark after 10 mA", 3.0e3, 1.0e9, 1.0, { { 5, 17e3 }, { 10, 45e3 }, { 15, 90e3 }, { 20, 135e3 }, { 30, 250e3 }, { 40, 350e3 }, { 60, 540e3 }, { 80, 700e3 }, { 98, 1e6 } });
    run ("lit with 40 mA", 200e3, 1.05e3, 1.0, { { 0.5, 17e3 }, { 1, 7e3 }, { 2, 2.9e3 }, { 3, 1.75e3 }, { 4, 1.33e3 }, { 6, 1.05e3 }, { 8, 1e3 } });
    run ("lit with 10 mA", 1.0e6, 2.96e3, 0.1, { { 0.25, 250e3 }, { 1, 48e3 }, { 2, 19e3 }, { 3, 10.5e3 }, { 4, 7e3 }, { 6, 3.9e3 }, { 8, 3e3 }, { 10, 2.6e3 } });
}

// And its circuit, the light held still, worked out with complex numbers.
static void testGateCircuit()
{
    for (bool both : { false, true })
    {
        double off = 0.0;
        for (double ohms : { 1.0e3, 4.7e3, 33.0e3, 200.0e3 })
            for (double hz : { 20.0, 440.0, 1000.0, 2500.0, 5000.0 })
            {
                const std::complex<double> s { 0.0, 2.0 * M_PI * hz };
                const double g = 1.0 / ohms;
                const auto end = s * 910e-12 + 1.0 / 4.7e6 + (both ? 1.0 / 10e3 : 0.0), middle = (g + end) / g;
                const double want = dB (std::abs ((both ? 2.0 : 1.0) * g / ((2.0 * g + s * (220e-12 + 4.7e-9)) * middle - (g + s * 4.7e-9))));
                LowpassGate<Pair> two { both };   // the second side with half the light, to be told apart
                LowpassGate<double> one { both };
                two.prepare (rate), one.prepare (rate);
                two.reset (Pair { 1000.0 * g, 500.0 * g }), one.reset (1000.0 * g);
                std::complex<double> in, out;
                const int n = (int) std::lround (0.1 * rate);
                bool same = true;
                for (int i = 0; i < 4 * n; ++i)
                {
                    const double x = std::sin (2.0 * M_PI * hz * i / rate), y = one.process (x);
                    same = same && std::abs (y - two.process (Pair { x, x })[0]) < 1.0e-12;
                    if (i < 3 * n) continue;
                    const auto turn = std::polar (1.0, -2.0 * M_PI * hz * i / rate);
                    in += x * turn, out += y * turn;
                }
                CHECK (same);
                if (want > -60.0) off = std::max (off, std::abs (dB (std::abs (out / in)) - want));
            }
        std::printf ("%s: within %.3f dB of its formula up to 5 kHz\n", both ? "gate" : "low-pass", off);
        CHECK (off < 0.1);
    }
}

// ---- The instrument with the folder and the gate (Gated.h) ----

static std::vector<double> heard (Gated& s, double seconds) { std::vector<double> out; for (int i = 0; i < (int) (seconds * rate); ++i) { double l, r; s.process (l, r); out.push_back (l); } return out; }
static double rmsOf (const std::vector<double>& x, double from, double to) { double sum = 0.0; for (auto i = (size_t) (from * rate); i < (size_t) (to * rate); ++i) sum += x[i] * x[i]; return std::sqrt (sum / ((to - from) * rate)); }
// Open, as a low-pass, the key for an amplifier: the oscillator as it is.
static SynthParams open7()
{
    SynthParams p;
    p.model = 6, p.cutoff = 1.0, p.lowpassOnly = true, p.attack = 0.0, p.sustain = 1.0, p.release = 0.0, p.foldWave = 1;
    return p;
}
static Gated ready7 (const SynthParams& p, int note) { Gated s; s.setParams (p); s.prepare (rate); if (note >= 0) s.noteOn (note); return s; }

// What INDEX does to level, timbre and pitch against ngspice's run of the three circuits (spice/modulator.cir).
static void testIndexCircuits()
{
    std::ifstream file (std::string (ANTIPHASE_SPICE_REF) + "/modulator.txt");
    int rows = 0;
    double off[3] {};
    for (std::string line; std::getline (file, line);)
    {
        if (line[0] == '*') continue;
        std::istringstream in (line);
        double kilohms, volts, level, held, amps;
        in >> kilohms >> volts >> level >> held >> amps;
        const gated::Index index { 1.0 / kilohms };
        ++rows;
        off[0] = std::max (off[0], std::abs (index.level (volts) - level / (-33.0 / 82.0)));
        off[1] = std::max (off[1], std::abs (index.timbre (0.5, volts) - (1.0 - held / 5.5)));
        off[2] = std::max (off[2], std::abs (index.pitch() / (amps / 43.3) - 1.0));
    }
    std::cout << "the index against ngspice, " << rows << " points: level off by " << off[0] << ", timbre by " << off[1] << ", pitch by " << 100.0 * off[2] << " %\n";
    CHECK (rows == 25);
    CHECK (off[0] < 0.005 && off[1] < 0.005 && off[2] < 0.005);

    // Right up the sound swings evenly through nought and out on the other side: nothing is left of it as it was.
    const gated::Index full = gated::indexAt (1.0), none = gated::indexAt (0.0);
    CHECK (std::abs (full.level (0.0) + full.level (5.0)) < 0.02 && full.level (5.0) > 2.9 && full.level (5.0) < 3.1);
    CHECK (std::abs (none.level (0.0) - 1.0) < 1.0e-9 && std::abs (none.timbre (0.3, 5.0) - 0.3) < 1.0e-9 && std::abs (none.pitch()) < 1.0e-9);   // and right down there is nothing
}

// The second oscillator: its range, its three waves, and how clean they are.
static void testModulator()
{
    auto p = open7();
    p.modKeys = false;
    for (bool low : { false, true })
        for (double turn : { -48.0, 0.0, 48.0 })
        {
            p.modLow = low, p.modPitch = turn;
            auto s = ready7 (p, 60);
            heard (s, 0.01);
            const double wanted = 440.0 * std::exp2 (turn / 12.0 - (low ? 6.5 : 0.0));   // 27.5 Hz to 7.04 kHz, and six octaves and a tritone below
            CHECK (std::abs (cents (s.modulatorHz (0), wanted)) < 1.5);
        }
    for (int wave = 0; wave < 3; ++wave)
    {
        gated::Modulator m;
        std::vector<double> x;
        const double hz = 3000.0 + 1.0 / 3.0;
        for (int i = 0; i < (int) rate; ++i) { const double y = m.next (wave, hz / rate); if (i > 1000) x.push_back (y); }
        const auto [lo, hi] = std::minmax_element (x.begin(), x.end());
        double mean = 0.0, off = 0.0, stray = 0.0;
        for (double y : x) mean += y / (double) x.size();
        const double one = tone (x, hz);
        for (int k = 2; k <= 7; ++k)
        {
            const double odd = k % 2, want = wave == 0 ? odd / (k * k) : wave == 1 ? odd / k : 1.0 / k, got = tone (x, k * hz) / one;
            off = std::max (off, want > 0.0 ? std::abs (dB (got / want)) : got > 1.0e-3 ? 99.0 : 0.0);
        }
        for (double f = 550.0; f < 20000.0; f += 511.0)   // nowhere near its harmonics
            if (std::abs (f / hz - std::round (f / hz)) > 0.1) stray = std::max (stray, tone (x, f) / one);
        std::cout << "second oscillator, wave " << wave << ": " << *lo << " to " << *hi << ", middle " << mean << ", harmonics within " << off << " dB, between them " << dB (stray) << " dB\n";
        CHECK (*lo > -0.02 && *hi < 1.02 && *lo < 0.02 && *hi > 0.98 && std::abs (mean - 0.5) < 0.002);
        CHECK (off < 0.4 && dB (stray) < -100.0);
    }
    // The saw falls slowly and jumps up.
    gated::Modulator m;
    double was = m.next (2, 0.001);
    int ups = 0;
    for (int i = 0; i < 10000; ++i) { const double y = m.next (2, 0.001); ups += y > was; was = y; }
    CHECK (ups > 5 && ups < 50);
}

// LOCK: up to half a semitone from a unison, or from a half or a third of the first one's pitch, the second follows it in every
// voice, and nothing beats any more.
static void testLock()
{
    struct { double semitones, ratio; } const parts[] { { 0.0, 1.0 }, { -12.0, 1.0 / 2.0 }, { -19.02, 1.0 / 3.0 } };
    for (const auto& part : parts)
        for (double out : { -50.0, -25.0, 25.0, 50.0 })
        {
            double off[2] { 0.0, 1.0e9 };   // with LOCK the worst voice, without it the best
            for (bool lock : { false, true })
            {
                auto p = open7();
                p.modPitch = part.semitones + out / 100.0, p.lock = lock;
                auto s = ready7 (p, -1);
                for (int note : { 45, 50, 57, 61, 69, 76 }) s.noteOn (note);
                heard (s, 1.5);   // the last of the early and late turns, a tenth less every time, is gone
                int turns[6] {};
                double first[6], last[6] {}, was[6];
                for (int v = 0; v < 6; ++v) first[v] = -1.0, was[v] = s.modulatorVolts (v);
                for (int i = 0; i < (int) rate; ++i)
                {
                    double l, r;
                    s.process (l, r);
                    for (int v = 0; v < 6; ++v)
                    {
                        const double now = s.modulatorVolts (v);
                        if (was[v] < 2.5 && now >= 2.5) { last[v] = i - (now - 2.5) / (now - was[v]); if (first[v] < 0.0) first[v] = last[v]; else ++turns[v]; }
                        was[v] = now;
                    }
                }
                for (int v = 0; v < 6; ++v)
                {
                    const double cent = std::abs (cents (turns[v] * rate / (last[v] - first[v]), s.oscillatorHz (v) * part.ratio));
                    if (lock) off[0] = std::max (off[0], cent); else off[1] = std::min (off[1], cent);
                }
            }
            std::printf ("lock, %.0f semitones and %+.0f cents: every voice within %.5f cents of the exact ratio, %.1f off without\n", part.semitones, out, off[0], off[1]);
            CHECK (off[0] < 0.02 && off[1] > 15.0);
        }
}

// FM changes the frequency itself, evenly both ways: the note stays where it is.
static void testIndexPitch()
{
    for (int wave = 0; wave < 3; ++wave)
        for (double depth : { 0.1, 0.4 })
        {
            auto p = open7();
            p.modKeys = false, p.modPitch = -27.0, p.modWave = wave, p.indexPitch = true, p.indexTimbre = false;
            double lo = 0.0, hi = 1.0;
            for (int i = 0; i < 40; ++i) (gated::indexAt (0.5 * (lo + hi)).pitch() < depth ? lo : hi) = 0.5 * (lo + hi);
            p.index = lo;
            auto s = ready7 (p, 69);
            heard (s, 0.1);
            double turned = 0.0, was = s.phaseOf (0);
            const double hz = s.oscillatorHz (0);
            // whole rounds of the second one: 27 semitones under 440 Hz
            const int n = (int) std::lround (rate * 200.0 / s.modulatorHz (0));
            for (int i = 0; i < n; ++i) { double l, r; s.process (l, r); const double now = s.phaseOf (0); turned += now - was + (now < was ? 1.0 : 0.0); was = now; }
            const double off = cents (turned * rate / n, hz);
            std::printf ("FM by wave %d, %.0f %% either way: %.2f cents off\n", wave, 100.0 * depth, off);
            CHECK (std::abs (off) < 5.0);
        }
    // Right up it would have to run backwards. It stops instead, as the circuit does, and the note goes up.
    for (int wave = 0; wave < 3; ++wave)
    {
        auto p = open7();
        p.modPitch = 7.0, p.modWave = wave, p.index = 1.0, p.indexPitch = true, p.indexTimbre = false;
        auto s = ready7 (p, 57);
        heard (s, 0.1);
        double turned = 0.0, was = s.phaseOf (0);
        for (int i = 0; i < (int) (2.0 * rate); ++i) { double l, r; s.process (l, r); const double now = s.phaseOf (0); turned += now - was + (now < was ? 1.0 : 0.0); was = now; }
        const double up = cents (turned / 2.0, s.oscillatorHz (0));
        std::printf ("INDEX right up, wave %d: the note %.0f cents up\n", wave, up);
        CHECK (up > 20.0 && up < (wave == 1 ? 400.0 : 100.0));
    }
}

// A pluck: the envelope strikes the lamp, the gate opens all but fully and closes by itself, later with FALL up; and then there is silence.
static void testPluck()
{
    for (bool lowpass : { false, true })
    {
        auto p = open7();
        p.lowpassOnly = lowpass;
        auto held = ready7 (p, 60);
        const double whole = rmsOf (heard (held, 0.5), 0.3, 0.5);
        p.cutoff = 0.0, p.envToCutoff = 1.0, p.sustain = 0.0, p.decay = 0.05;
        double most[2], late[2];
        for (int fall = 0; fall < 2; ++fall)
        {
            p.resonance = fall;
            auto s = ready7 (p, 60);
            const auto x = heard (s, 1.0);
            most[fall] = 0.0;
            for (double at = 0.0; at < 0.05; at += 0.001) most[fall] = std::max (most[fall], rmsOf (x, at, at + 1.0 / 130.8));
            late[fall] = rmsOf (x, 0.28, 0.3);
            s.noteOff (60);
            heard (s, 12.0);
            CHECK (! s.sounding (0));
            CHECK (rmsOf (heard (s, 0.1), 0.0, 0.1) <= 0.0);
        }
        std::cout << (lowpass ? "low-pass" : "gate") << ", struck: " << dB (most[0] / whole) << " dB against open, 0.3 s later " << dB (late[0] / whole) << ", with FALL up " << dB (late[1] / whole) << "\n";
        CHECK (dB (most[0] / whole) > -3.0 && dB (most[0] / whole) < 1.0);
        CHECK (dB (late[0] / whole) < -30.0);
        if (! lowpass) CHECK (late[1] > 2.0 * late[0]);
    }
    // In the gate OPEN is how loud a held key stays; let go, it closes.
    auto p = open7();
    p.lowpassOnly = false, p.cutoff = 0.5, p.sustain = 0.0, p.decay = 0.1, p.release = 0.2;
    auto s = ready7 (p, 60);
    heard (s, 1.0);
    const double stays = rmsOf (heard (s, 0.2), 0.0, 0.2);
    s.noteOff (60);
    heard (s, 1.0);
    const double gone = rmsOf (heard (s, 0.2), 0.0, 0.2);
    CHECK (stays > 1.0e-3 && dB (gone / stays) < -40.0);
}

// Six keys, each its own voice; the seventh takes the one struck first. Hold, bend, tune, glide, range, and the wheel for INDEX.
static void testGatedKeys()
{
    auto p = open7();
    p.cutoff = 1.0;
    auto s = ready7 (p, -1);
    CHECK (rmsOf (heard (s, 0.05), 0.0, 0.05) <= 0.0);   // nothing without a key
    for (int i = 0; i < 6; ++i) s.noteOn (48 + 5 * i), heard (s, 0.005);
    for (int i = 0; i < 6; ++i)
    {
        int there = 0;
        for (int v = 0; v < 6; ++v) there += s.gated (v) && s.noteOf (v) == 48 + 5 * i;
        CHECK (there == 1);
    }
    for (int v = 0; v < 6; ++v) CHECK (std::abs (cents (s.oscillatorHz (v), 440.0 * std::exp2 ((s.noteOf (v) - 69) / 12.0))) < 1.0);
    s.noteOn (90);
    bool first = false, last = false;
    for (int v = 0; v < 6; ++v) first |= s.noteOf (v) == 48, last |= s.noteOf (v) == 90;
    CHECK (! first && last);
    s.setHold (true);
    for (int note = 0; note < 128; ++note) s.noteOff (note);
    heard (s, 0.2);
    CHECK (s.gated (0) && s.gated (5));
    s.setHold (false);
    heard (s, 0.5);
    for (int v = 0; v < 6; ++v) CHECK (! s.gated (v) && ! s.sounding (v));

    p.bendSemitones = 2.0, p.tuneCents = 10.0, p.osc1Feet = 1;
    s = ready7 (p, 69);
    s.setBend (1.0);
    heard (s, 0.05);
    CHECK (std::abs (cents (s.oscillatorHz (0), 220.0) - 210.0) < 1.0);

    p = open7();
    p.glide = 0.5;
    s = ready7 (p, 57);
    heard (s, 0.01);
    CHECK (std::abs (cents (s.oscillatorHz (0), 220.0)) < 1.0);   // the first key has nowhere to come from
    s.noteOn (69);
    heard (s, 0.02);
    const double under = cents (s.oscillatorHz (1), 440.0);
    heard (s, 3.0);
    CHECK (under < -100.0 && std::abs (cents (s.oscillatorHz (1), 440.0)) < 1.5);

    p = open7();
    p.indexPitch = true, p.indexTimbre = false;
    auto still = ready7 (p, 60), moved = ready7 (p, 60);
    moved.setWheel (0.7);
    const auto a = heard (still, 0.2), b = heard (moved, 0.2);
    double apart = 0.0;
    for (size_t i = 0; i < a.size(); ++i) apart = std::max (apart, std::abs (a[i] - b[i]));
    CHECK (apart > 0.05);
    p.index = 0.7;
    auto turned = ready7 (p, 60);
    CHECK (heard (turned, 0.2) == b);

    // KEYS: two octaves up the gate stands two octaves further open.
    p = open7();
    p.cutoff = 0.4, p.keyToCutoff = 1.0;
    s = ready7 (p, 60), turned = ready7 (p, 84);
    heard (s, 0.3), heard (turned, 0.3);
    CHECK (std::abs (std::log2 (turned.light (0) / s.light (0)) - 2.0) < 0.02);
}

static double sharpest (const std::vector<double>& x, size_t from, size_t to) { double most = 0.0; for (size_t i = from; i < to; ++i) most = std::max (most, std::abs (x[i] - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3])); return most; }

// What a player hears at the edges: nothing stands still on the output, nothing clicks, the first stroke is like the next, and a
// release is heard out.
static void testGatedEdges()
{
    // Two waves of one pitch multiplied have a steady part. It stays inside.
    for (bool lowpass : { false, true })
    {
        auto p = open7();
        p.lowpassOnly = lowpass, p.index = 1.0, p.indexLevel = true, p.indexTimbre = false, p.lock = true;
        auto s = ready7 (p, -1);
        for (int note : { 48, 52, 55, 60, 64, 67 }) s.noteOn (note);
        heard (s, 0.5);
        const auto x = heard (s, 1.0);
        double mean = 0.0;
        for (double y : x) mean += y / (double) x.size();
        std::cout << "a locked ring modulator, six keys: " << mean << " stands still, " << rmsOf (x, 0.0, 1.0) << " rms\n";
        CHECK (std::abs (mean) < 0.003 && rmsOf (x, 0.0, 1.0) > 0.05);
    }

    // TO LEVEL goes the way the circuit does: loud and upright while the wave is down, upside down while it is up.
    {
        auto p = open7();
        p.index = 1.0, p.indexTimbre = false, p.modLow = true, p.modKeys = false, p.modPitch = -48.0, p.modWave = 1;
        auto plain = ready7 (p, 69);
        p.indexLevel = true;
        auto turned = ready7 (p, 69);
        double wrong = 0.0;
        int ups = 0, downs = 0;
        for (int i = 0; i < (int) (4.0 * rate); ++i)
        {
            static int since = 0;
            double a, b, r;
            const double was = turned.modulatorVolts (0);
            plain.process (a, r), turned.process (b, r);
            since = std::abs (turned.modulatorVolts (0) - was) > 1.0e-9 ? 0 : since + 1;
            if (since > (int) (0.5 * rate) && std::abs (a) > 0.01)
                wrong = std::max (wrong, std::abs (b / a - gated::indexAt (1.0).level (was))), ++(was > 2.5 ? ups : downs);
        }
        std::cout << "TO LEVEL by a slow square: off by " << wrong << " of 3\n";
        CHECK (ups > 1000 && downs > 1000 && wrong < 0.05);
    }

    // Changing MODE under a note, striking again and taking a voice: no sharper than the tone is anyway.
    for (bool to : { false, true })
    {
        auto p = open7();
        p.cutoff = 0.6, p.sustain = 0.5, p.decay = 0.1, p.lowpassOnly = ! to;
        auto s = ready7 (p, 45);
        auto x = heard (s, 1.0);
        for (int k = 0; k < 20; ++k)
        {
            p.lowpassOnly = k % 2 == 0 ? to : ! to;
            s.setParams (p);
            const auto more = heard (s, 0.0513);
            x.insert (x.end(), more.begin(), more.end());
        }
        const double before = sharpest (x, (size_t) (0.5 * rate), (size_t) rate), after = sharpest (x, (size_t) rate, x.size());
        double jump = 0.0, peak = 0.0;
        for (size_t i = (size_t) (0.5 * rate); i < x.size(); ++i) jump = std::max (jump, std::abs (x[i] - x[i - 1])), peak = std::max (peak, std::abs (x[i]));
        std::cout << "MODE under a note: " << dB (after / peak) << " dB against the peak, " << dB (before / peak) << " before; the largest step " << jump / peak << "\n";
        CHECK (dB (after / peak) < -50.0 && jump / peak < 0.02);
    }
    // And under one that only the gate still holds, its envelope long down: it is faded out, not cut off.
    {
        auto p = open7();
        p.cutoff = 0.0, p.envToCutoff = 1.0, p.resonance = 1.0, p.decay = 0.0, p.sustain = 0.0, p.release = 0.0, p.lowpassOnly = false;
        auto s = ready7 (p, 45);
        auto x = heard (s, 0.05);
        s.noteOff (45);
        for (int k = 0; k < 2; ++k)
        {
            const auto more = heard (s, 0.02);
            x.insert (x.end(), more.begin(), more.end());
            if (k == 0) { CHECK (s.envelope (0) <= 0.0 && s.sounding (0)); p.lowpassOnly = true; s.setParams (p); }
        }
        const auto at = (size_t) (0.07 * rate) - 100;
        double jump = 0.0, peak = 0.0;
        for (size_t i = at; i < x.size(); ++i) jump = std::max (jump, std::abs (x[i] - x[i - 1]));
        for (size_t i = at - (size_t) (0.01 * rate); i < at; ++i) peak = std::max (peak, std::abs (x[i]));
        std::cout << "MODE under a ringing gate: peak " << peak << ", the largest step " << jump / peak << " of it\n";
        CHECK (peak > 1.0e-3 && jump / peak < 0.03);
    }
    for (bool steal : { false, true })
    {
        auto p = open7();
        p.sustain = 0.7, p.decay = 0.2, p.release = 0.4;
        auto s = ready7 (p, 45);
        std::vector<double> x = heard (s, 0.3);
        const double peak = 7.0 * 0.1;
        double most = 0.0;
        for (int k = 0; k < 24; ++k)
        {
            if (steal) s.noteOn (40 + k);
            else if (k % 2 == 0) s.noteOff (45);
            else s.noteOn (45);
            const auto more = heard (s, 0.0371);
            x.insert (x.end(), more.begin(), more.end());
        }
        most = sharpest (x, (size_t) (0.1 * rate), x.size());
        std::cout << (steal ? "voices taken" : "struck again") << ": " << dB (most / peak) << " dB\n";
        CHECK (dB (most / peak) < -50.0);
    }

    // The gate of the low-pass has stood at OPEN for long when a key comes: the first stroke is as quick as the next.
    {
        auto p = open7();
        p.cutoff = 0.3, p.release = 0.3;
        auto s = ready7 (p, 69);
        const double first = rmsOf (heard (s, 0.015), 0.0, 0.015);
        heard (s, 0.3);
        s.noteOff (69);
        heard (s, 0.02);
        s.noteOn (69);
        const double again = rmsOf (heard (s, 0.015), 0.0, 0.015);
        std::cout << "LOW-P, the first stroke against the next: " << dB (first / again) << " dB\n";
        CHECK (std::abs (dB (first / again)) < 3.0);
    }

    // No voice is put to sleep that can still be heard.
    for (bool lowpass : { false, true })
    {
        auto p = open7();
        p.lowpassOnly = lowpass, p.release = 0.5;
        auto s = ready7 (p, 57);
        const double held = rmsOf (heard (s, 0.3), 0.1, 0.3);
        s.noteOff (57);
        double last = 1.0, seconds = 0.0;
        while (s.sounding (0) && seconds < 40.0) last = rmsOf (heard (s, 0.02), 0.0, 0.02), seconds += 0.02;
        std::cout << "let go, it sleeps after " << seconds << " s, " << dB (last / held) << " dB down\n";
        CHECK (seconds > 0.3 && seconds < 30.0 && dB (last / held) < -60.0);
    }
}

// As loud as the others, and nothing it can be set to gets out of hand.
static void testGatedLevel()
{
    SynthParams q;
    q.cutoff = 1.0, q.hpf = 1.0;
    auto t = fresh (q);
    t.noteOn (57);
    run (t, 0.5, [] (double, double) { return 0.0; });
    const auto other = run (t, 1.0, [] (double x, double) { return x; });
    auto p = open7();
    p.foldWave = 0, p.timbre = 0.5, p.symmetry = 0.5, p.order = 0.5;
    auto s = ready7 (p, 57);
    heard (s, 0.5);
    const double mine = rmsOf (heard (s, 1.0), 0.0, 1.0);
    std::cout << "the folder against the newest's saw: " << dB (mine / rmsOf (other, 0.0, 1.0)) << " dB\n";
    CHECK (std::abs (dB (mine / rmsOf (other, 0.0, 1.0))) < 1.0);

    WhiteNoise dice;
    const auto any = [&] { return std::clamp (0.5 + 0.35 * dice(), 0.0, 1.0); };
    s = ready7 (p, -1);
    double peak = 0.0;
    for (int i = 0; i < 400; ++i)
    {
        const int note = 66 + (int) (17.0 * dice());
        i % 3 == 2 ? s.noteOff (note) : s.noteOn (note);
        for (double* x : { &p.timbre, &p.symmetry, &p.order, &p.timbreEnv, &p.index, &p.cutoff, &p.resonance, &p.envToCutoff, &p.keyToCutoff, &p.glide, &p.attack, &p.decay, &p.sustain, &p.release })
            *x = i % 2 == 0 ? any() : *x;
        p.modPitch = 96.0 * any() - 48.0;
        p.foldWave = i % 3, p.modWave = (i / 3) % 3, p.osc1Feet = (i / 7) % 4;
        p.modLow = i & 8, p.modKeys = i & 16, p.lock = i & 2, p.indexPitch = i & 1, p.indexTimbre = i & 4, p.indexLevel = i & 32, p.lowpassOnly = i & 64;
        s.setParams (p);
        for (double x : heard (s, 0.01)) peak = std::isfinite (x) ? std::max (peak, std::abs (x)) : 1.0e9;
    }
    std::cout << "everything thrown about: peak " << peak << " of full scale\n";
    CHECK (peak > 0.05 && peak < 6.0 * std::pow (10.0, 0.5));
}

int main (int argc, char** argv)
{
    const std::pair<const char*, void (*)()> all[] = { { "index", testIndexCircuits }, { "modulator", testModulator }, { "lock", testLock }, { "indexpitch", testIndexPitch }, { "pluck", testPluck }, { "gatedkeys", testGatedKeys }, { "gatedlevel", testGatedLevel }, { "gatededges", testGatedEdges }, { "fold", testFold }, { "foldfalse", testFalse }, { "gatelight", testGateLight }, { "gatecircuit", testGateCircuit }, { "pitch", testPitch }, { "mixer", testMixer }, { "width", testPulseWidth }, { "alias", testAliasing },
        { "cutoff", testCutoff }, { "envelope", testEnvelope }, { "lfo", testLfo }, { "assignment", testAssignment }, { "output", testOutput },
        { "oldmixer", testOlderMixer }, { "oldcutoff", testOlderCutoff }, { "recorded", testRecordedCutoff }, { "oldhpf", testOlderHpf }, { "oldenvelope", testOlderEnvelope }, { "oldlfo", testOlderLfo }, { "oldwidth", testOlderWidth }, { "oldchorus", testOlderChorus }, { "oldrest", testOlderRest }, { "loudness", testLoudness },
        { "monopitch", testMonoPitch }, { "monowaves", testMonoWaves }, { "monomixer", testMonoMixer }, { "monokeys", testMonoKeys }, { "monoglide", testMonoGlide }, { "monocontours", testMonoContours }, { "monofilter", testMonoFilter }, { "monomod", testMonoModulation }, { "monofeedback", testMonoFeedback },
        { "fivepitch", testFivePitch }, { "fivewaves", testFiveWaves }, { "fiveshort", testFiveShort }, { "fivemod", testFiveMod }, { "fivefilter", testFiveFilter }, { "fiveenvelopes", testFiveEnvelopes }, { "fivekeys", testFiveKeys }, { "fiveoutput", testFiveOutput },
        { "semipitch", testSemiPitch }, { "semiwaves", testSemiWaves }, { "semicontours", testSemiContours }, { "semifilters", testSemiFilters }, { "semiamplifier", testSemiAmplifier }, { "semimod", testSemiModulation }, { "semikick", testSemiKick }, { "semioutput", testSemiOutput } };
    int ran = 0;
    for (auto [name, test] : all)
        if (argc < 2 || std::string (argv[1]) == name)
            test(), ++ran;
    CHECK (ran > 0);   // no part of that name
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "FAILED") << std::endl;
    return failures != 0;
}
