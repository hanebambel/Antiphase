// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Current.h"
#include "Synth.h"

namespace antiphase
{
// The five-voice instrument: two oscillators, noise, the filter that takes currents (Current.h) and two envelopes in every
// voice, and in every voice a second way for one oscillator and an envelope to modulate the rest. Third revision, voice 1's
// drawing. The figures are worked out from the service manual's schematics unless their line says otherwise; the tags mean
// what they mean in Circuit.h.
namespace five
{
inline constexpr int lowestKey = 36;                 // PRINTED  its keyboard starts at C and gives 0 V there
inline constexpr double lowestHz = 8.1757989;        // PRINTED  that key, the knob right down
inline constexpr double lowOctaves = 7.5, lowSpan = 9.0, slowestHz = 0.55;   // DERIVED  oscillator 2 in LO, the knob's octaves there, and where the chip's converter ends
inline constexpr double dead = 0.6;                  // DERIVED  volts of ten every level knob spends on a transistor's junction
inline constexpr double pulseVolts = 13.5 * 150.33 / 200.33;   // DERIVED  against the saw's 10: a higher wave through 200 k instead of 150 k
inline constexpr double widthSpan = 1.046;           // DERIVED  the knob gives 5.23 V, all of the period is 5 V
inline constexpr double given = 0.82;                // PRINTED  data sheet: what comes out of that amplifier of what is put in, its diodes off
inline constexpr double polyOscVolts = 336.0e-6 * 30.0e3 * given, polyEnvVolts = 8.9 * 0.9;   // DERIVED  onto 30 k; the second at the envelope's peak
inline constexpr double polyPitch = 0.332, polyCutoff = 1.82, polyWidth = -1.74 / 5.0;   // DERIVED  octaves, octaves, periods per volt: it narrows the pulse
inline constexpr double envOctaves = 7.4;            // DERIVED  6.7 to 8.2
inline constexpr double summerHz = 850.0, wheelHz = 159.0;   // PRINTED parts: ahead of the cutoff; ahead of what the wheel sends to pitch and cutoff
inline constexpr double wheelPitch = 0.55, wheelCutoff = 7.5, wheelWidth = 3.5 / 5.0;   // DERIVED  the same per volt behind the wheel
inline constexpr double lfoSlowest = 0.049, lfoFastest = 33.0;   // DERIVED  (0.04 to 20 PRINTED)
inline constexpr double lfoVolts = 1.41e-3 * 9.09e3 * given, noiseVolts = 1.15e-3 * 9.09e3 * given;   // DERIVED  the two ends of the source mix, onto the wheel
inline constexpr double noiseClock = 100.0e3;        // BORROWED  the noise chip's successor's; its own data sheet was not found
inline constexpr double noiseSwing = 7.5;            // ASSUMED  the same chip's output, either side of its middle, on 15 V
inline constexpr double noiseAmps = 12.5e-6;         // DERIVED  into the filter, either way: the chip overdrives its amplifier, so it stays two levels
inline constexpr double aim = 6.5, peak = 5.0;       // PRINTED  data sheet: where an attack heads and where it ends
inline constexpr double voiceGain = 1.31, voiceLimit = 13.9;   // DERIVED  the last amplifier at the envelope's peak, and what its supply allows
inline constexpr double fullScale = 0.0301;          // ASSUMED  one oscillator as loud as the other models' one

// Knob marks against seconds, straight in between on a logarithmic scale. The envelope's time constant is PRINTED parts and the
// data sheet between 2 and 8.5. Its ends are past what the sheet covers: BORROWED from a reviewer's bench, 25 s up and 50 s down at 10, 1 ms and 9 ms at 0.
inline constexpr double rise[][2] = { { 0.0, 0.68e-3 }, { 2.0, 4.6e-3 }, { 8.5, 8.2 }, { 10.0, 17.0 } };
inline constexpr double fall[][2] = { { 0.0, 3.0e-3 }, { 2.0, 4.6e-3 }, { 8.5, 8.2 }, { 10.0, 16.7 } };
inline constexpr double slew[][2] = { { 0.0, 2400.0 }, { 2.0, 555.0 }, { 4.0, 81.0 }, { 6.0, 10.7 }, { 8.0, 1.4 }, { 10.0, 0.18 } };   // DERIVED  the glide, octaves a second

template <size_t N> double along (const double (&table)[N][2], double knob)
{
    const double x = std::clamp (10.0 * knob, 0.0, 10.0);
    size_t i = 0;
    while (i < N - 2 && x > table[i + 1][0])
        ++i;
    return table[i][1] * std::pow (table[i + 1][1] / table[i][1], (x - table[i][0]) / (table[i + 1][0] - table[i][0]));
}

inline double level (double knob) { return std::max (0.0, 10.0 * knob - dead) / (10.0 - dead); }

// What makes them five voices and not one five times. How far each may stray is PRINTED (data sheets, the tuning routine's
// 0.8 cent, the factory's tolerances); that it is these numbers inside that is ASSUMED.
struct Spread { double cents[2], cutoffCents, filterTime, loudTime, peak, width, loop; };
inline constexpr Spread spread[5] = {
    { { 0.3, -0.4 }, 4.0, 1.03, 0.98, 1.010, 1.01, 1.00 },
    { { -0.6, 0.2 }, -11.0, 0.90, 1.07, 0.985, 0.96, 0.96 },
    { { 0.7, 0.5 }, 9.0, 1.09, 0.93, 1.020, 1.04, 1.03 },
    { { -0.2, -0.7 }, -6.0, 0.95, 1.11, 0.970, 0.98, 0.98 },
    { { 0.1, 0.6 }, 13.0, 1.13, 0.96, 1.035, 1.03, 1.04 },
};
}

// Volts and amperes throughout, at 176.4 kHz or more.
struct Five
{
    static constexpr int voices = 5;

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        for (auto& v : voice)
            v.filter.prepare (rate);
        summer = coef (1.0 / (2.0 * pi * five::summerHz));
        slow = coef (1.0 / (2.0 * pi * five::wheelHz));
        setParams (params);
        reset();
    }

    void reset()
    {
        for (int i = 0; i < voices; ++i)
        {
            auto& v = voice[i];
            v.filter.reset();
            v.note = -1, v.pressed = i;
            v.key = v.gate = false;
            v.volts = 0.0;
            for (auto* c : { &v.contour, &v.loud })
                c->volts = 0.0, c->rising = false;   // their times stay
            for (auto& o : v.osc)
                o = {}, o.phase = 0.5 + 0.28 * dice();   // nothing resets them, a key least of all
            v.cutoffAt = cutoffOctaves (v, i);
        }
        std::fill (std::begin (down), std::end (down), false);
        pedal = false;
        turn = voices - 1;
        clock = voices;
        glided = bus = pink = lfo = noisePhase = 0.0;
        moved[0] = moved[1] = common();
        movedCutoff = 0.0;
    }

    void setParams (const SynthParams& p)
    {
        using namespace five;
        const bool turned = p.unison != params.unison;
        params = p;
        volume = fullScale * std::pow (10.0, p.volumeDb / 20.0);
        glideStep = along (slew, p.glide) / rate;
        lfoStep = lfoSlowest * std::pow (lfoFastest / lfoSlowest, p.lfoRate) / rate;
        for (int i = 0; i < voices; ++i)
        {
            auto& v = voice[i];
            v.filter.setResonanceSiemens (spread[i].loop * Current::siemens (p.resonance));
            const auto set = [&] (Contour& c, double time, double a, double d, double s, double r)
            {
                c.top = peak * spread[i].peak;
                c.up = coef (time * along (rise, a));
                c.down = coef (time * along (fall, d));
                c.off = coef (time * along (fall, r));
                c.sustain = s * c.top;   // ponytail: a chip whose peak is low jumps up to a full sustain; here the two agree
            };
            set (v.contour, spread[i].filterTime, p.filterAttack, p.filterDecay, p.filterSustain, p.filterRelease);
            set (v.loud, spread[i].loudTime, p.attack, p.decay, p.sustain, p.release);
        }
        if (turned)   // the keys that are down are dealt out again
        {
            for (auto& v : voice)
                v.key = v.gate = false;
            if (params.unison)
                together();
            else
                for (int note = 0; note < 128; ++note)
                    if (down[note])
                        deal (note);
        }
    }

    void noteOn (int note)
    {
        note = std::clamp (note, 0, 127);
        down[note] = true;
        params.unison ? together() : deal (note);
    }

    void noteOff (int note)
    {
        note = std::clamp (note, 0, 127);
        down[note] = false;
        if (params.unison)
            return together();
        for (auto& v : voice)
            if (v.key && v.note == note)
                v.key = false, v.gate = pedal;
    }

    void setHold (bool on)
    {
        pedal = on;
        if (params.unison)
            return together();
        if (! pedal)
            for (auto& v : voice)
                v.gate = v.key;
    }

    void setBend (double amount) { bend = amount; }
    void setWheel (double amount) { wheel = amount; }

    void process (double& left, double& right)
    {
        using namespace five;
        // One noise source for everything: a chip that throws a coin at every tick of its clock.
        noisePhase += noiseClock / rate;
        if (noisePhase >= 1.0)
            noisePhase -= std::floor (noisePhase), coin = noise() > 0.0 ? 1.0 : -1.0;
        const double hiss = coin * noiseAmps * level (params.monoNoise);

        // The wheel's modulation, one for all voices. The saw and the square go up from nothing, the triangle either way.
        lfo += lfoStep;
        if (lfo >= 1.0)
            lfo -= 1.0;
        pink += slow * (coin * noiseSwing * 100.0 / 47.0 - pink);
        const double depth = std::max (wheel, params.modDepth);
        const double waves = (params.lfoSaw ? 10.0 * lfo * 330.0 / 160.33e3 : 0.0) + (params.lfoSquare && lfo < 0.5 ? 13.5 * 330.0 / 200.33e3 : 0.0)
                             + (params.lfoTriangle ? (lfo < 0.5 ? 20.0 * lfo - 5.0 : 15.0 - 20.0 * lfo) * 330.0 / 160.33e3 : 0.0);
        bus = depth <= 0.0 ? 0.0 : depth * ((1.0 - params.modMix) * lfoVolts * std::tanh (waves / current::twoVt)
                                            + level (params.modMix) * noiseVolts * std::tanh (pink * 330.0 / 20.33e3 / current::twoVt));
        for (int i = 0; i < 2; ++i)
            moved[i] += slow * (common() + ((params.wheelPitch >> i & 1) ? wheelPitch * bus : 0.0) - moved[i]);
        movedCutoff += slow * ((params.filterMod ? wheelCutoff * bus : 0.0) - movedCutoff);

        // The glide: an amplifier that charges a capacitor as fast as its current lets it, and slows down only for the last half semitone.
        if (params.unison)
            glided += glideStep * std::tanh ((target - glided) / current::twoVt);

        const double first = current::mixerAmps * level (params.osc1Level), second = current::mixerAmps * level (params.osc2Level);
        const double polyOsc = polyOscVolts * level (params.polyOsc), polyEnv = polyEnvVolts / peak * level (params.polyEnv);
        const double knob1 = std::round (params.osc1Pitch) / 12.0 + 3.0;
        const double knob2 = (params.osc2Low ? lowSpan / 4.0 * (params.osc2Pitch / 12.0 + 3.0) - lowOctaves : std::round (params.osc2Pitch) / 12.0 + 3.0) + params.osc2Fine / 12.0;
        double sum = 0.0;
        for (int i = 0; i < voices; ++i)   // all five, always: a silent one's oscillators and filter run on
        {
            auto& v = voice[i];
            auto& [one, two] = v.osc;
            const double key = keyVolts (v);
            v.contour.next (v.gate);
            v.loud.next (v.gate);

            two.hz = std::max (slowestHz, lowestHz * std::exp2 (knob2 + (params.osc2Keys ? key : 0.0) + moved[1] + spread[i].cents[1] / 1200.0));
            two.next (std::min (two.hz / rate, 0.45), params.osc2Saw, params.osc2Triangle, params.osc2Pulse,
                      spread[i].width * widthSpan * params.osc2Width + ((params.wheelWidth & 2) ? wheelWidth * bus : 0.0), -1.0);

            // What the second oscillator and the filter's envelope send, at the oscillator's own speed.
            const double poly = std::clamp (polyOsc * std::tanh (inputVolts * (two.ramp + two.rest) / current::twoVt) + polyEnv * v.contour.volts, -13.0, 13.0);

            one.hz = std::max (slowestHz, lowestHz * std::exp2 (knob1 + key + moved[0] + spread[i].cents[0] / 1200.0 + (params.polyPitch ? polyPitch * poly : 0.0)));
            one.next (std::min (one.hz / rate, 0.45), params.saw, false, params.pulse,
                      spread[i].width * widthSpan * params.osc1Width + ((params.wheelWidth & 1) ? wheelWidth * bus : 0.0) + (params.polyWidth ? polyWidth * poly : 0.0),
                      params.sync ? two.wrapped : -1.0);

            v.cutoffAt += summer * (cutoffOctaves (v, i) + (params.polyFilter ? polyCutoff * poly : 0.0) - v.cutoffAt);
            v.cutoff = 440.0 * std::exp2 (std::clamp (v.cutoffAt, -9.0, 7.0));
            v.filter.moveCutoffHz (v.cutoff);
            v.in = current::mixer (inputVolts * one.out(), first) + current::mixer (inputVolts * two.out(), second) + hiss;
            v.out = v.filter.process (v.in);

            const double open = (v.loud.volts - dead) / vt;   // a transistor's knee, then a straight line
            v.volts = std::clamp (voiceGain * v.out * (open > 30.0 ? open : std::log1p (std::exp (open))) * vt / (peak - dead), -voiceLimit, voiceLimit);
            sum += v.volts;
        }
        left = right = volume * sum;   // ponytail: the common volume amplifier reaches its own limit with loud chords; this one does not
    }

    int noteOf (int v) const { return voice[v].note; }
    bool gated (int v) const { return voice[v].gate; }
    double oscillatorHz (int v, int i) const { return voice[v].osc[i].hz; }
    double oscillator (int v, int i) const { return voice[v].osc[i].out(); }   // volts, as if all of it came through the saw's resistor
    double widthOf (int v, int i) const { return voice[v].osc[i].width; }      // of a period
    double cutoffHz (int v) const { return voice[v].cutoff; }
    double envelope (int v) const { return voice[v].loud.volts; }
    double filterIn (int v) const { return voice[v].in; }                      // amperes
    double filterOut (int v) const { return voice[v].out; }
    double voiceOut (int v) const { return voice[v].volts; }                   // behind the voice's amplifier
    double modulation() const { return bus; }                                  // behind the wheel

private:
    static constexpr double pi = 3.14159265358979323846, vt = 0.02585;
    static constexpr double inputVolts = 330.0 / 150.33e3;   // PRINTED  150 k into 330 ohms at every amplifier's input

public:
    // Phase 0 is where the saw falls: from there it climbs from 0 to 10 V, the triangle from -5 to 5 and back, and the pulse is high until
    // the saw reaches the width. In a sample the waves can bend, fall, be reset by the other oscillator and cross the width, in
    // any order, and the width moves meanwhile. Each of those is taken where it falls between the samples and spread over two
    // (polyBLEP and its integral), which makes the whole one sample late.
    struct Oscillator
    {
        double phase = 0.0, hz = 0.0, width = 0.5, wrapped = -1.0;   // `wrapped`: how far into this sample the saw fell, or -1
        double ramp = 0.0, rest = 0.0;                               // the saw; triangle and pulse, which the mixer takes the other way up

        double out() const { return ramp - rest; }

        void next (double step, bool saw, bool triangle, bool pulse, double widthNow, double resetAt)
        {
            const double climb = saw ? 10.0 : 0.0, swing = triangle ? 20.0 : 0.0, high = pulse ? five::pulseVolts : 0.0;
            // Mostly nothing happens within a sample: no corner, no reset, the width not crossed. Then there is nothing to spread.
            // What comes within a rounding of happening is left to the long way, so that both always agree.
            constexpr double near = 1.0e-9;
            if (const double to = phase + step; resetAt < 0.0 && (phase < 0.5 ? 0.5 : 1.0) - to > near && (up ? widthNow - to : to - widthNow) > near)
            {
                phase = to, wrapped = -1.0, width = widthNow, ramp = pending[0], rest = pending[1];
                pending[0] = climb * phase;
                pending[1] = swing * (phase < 0.5 ? phase - 0.25 : 0.75 - phase) + (up ? high : 0.0);
                return;
            }
            double early[2] {}, late[2] {}, at = 0.0;
            const auto corner = [&] (int which, double jump, double slope)   // `slope`: by how much a sample's rise changes
            {
                const double since = 1.0 - at, x = at;
                early[which] += 0.5 * jump * since * since + slope * since * since * since / 6.0;
                late[which] += -0.5 * jump * x * x + slope * x * x * x / 6.0;
            };
            const auto compare = [&] (bool now)
            {
                if (now != up)
                    corner (1, now ? high : -high, 0.0);
                up = now;
            };
            const auto back = [&]
            {
                corner (0, -climb * phase, 0.0);
                const bool falling = phase >= 0.5;
                corner (1, swing * (falling ? phase - 1.0 : -phase), falling ? 2.0 * swing * step : 0.0);
                phase = 0.0;
                compare (widthAt (width, widthNow, at) > 0.0);
            };
            wrapped = -1.0;
            for (int guard = 0; guard < 12; ++guard)
            {
                enum { end, turns, falls, isReset, crosses } what = end;
                double to = 1.0;
                const double edge = phase < 0.5 ? 0.5 : 1.0, there = at + (edge - phase) / step;
                if (there < to)
                    to = there, what = phase < 0.5 ? turns : falls;
                if (resetAt >= at && resetAt < to)
                    to = resetAt, what = isReset;
                const double a = phase - widthAt (width, widthNow, at), b = phase + step * (to - at) - widthAt (width, widthNow, to);
                if (up ? b >= 0.0 : b < 0.0)
                    to = std::clamp (at + (to - at) * (std::abs (a - b) > 0.0 ? a / (a - b) : 0.0), at, to), what = crosses;
                phase += step * (to - at);
                at = to;
                if (what == end)
                    break;
                if (what == crosses)
                    compare (! up);
                else if (what == turns)
                    phase = 0.5, corner (1, 0.0, -2.0 * swing * step);
                else
                {
                    if (what == falls)
                        phase = 1.0, wrapped = at;
                    else
                        resetAt = -1.0;
                    back();
                }
            }
            width = widthNow;
            ramp = pending[0] + early[0];
            rest = pending[1] + early[1];
            pending[0] = climb * phase + late[0];
            pending[1] = swing * (phase < 0.5 ? phase - 0.25 : 0.75 - phase) + (up ? high : 0.0) + late[1];
        }

    private:
        static double widthAt (double from, double to, double x) { return from + (to - from) * x; }
        bool up = false;
        double pending[2] {};
    };

private:
    struct Contour
    {
        double volts = 0.0, top = five::peak, up = 1.0, down = 1.0, off = 1.0, sustain = 0.0;
        bool rising = false;

        void next (bool gate)
        {
            if (! gate)
                volts -= off * volts, rising = false;
            else if (! rising)
                volts += down * (sustain - volts);
            else if ((volts += up * (five::aim - volts)) >= top)
                volts = top, rising = false;
        }
    };

    struct Voice
    {
        Current filter;
        Oscillator osc[2];
        Contour contour, loud;
        int note = -1, pressed = 0;
        bool key = false, gate = false;
        double cutoffAt = 0.0, cutoff = 0.0, in = 0.0, out = 0.0, volts = 0.0;
    };

    double coef (double seconds) const { return 1.0 - std::exp (-1.0 / (seconds * rate)); }
    double common() const { return bend * params.bendSemitones / 12.0 + params.tuneCents / 1200.0; }   // the oscillators' alone: the filter does not bend
    double keyVolts (const Voice& v) const { return params.unison ? glided : (std::max (v.note, 0) - five::lowestKey) / 12.0; }

    double cutoffOctaves (const Voice& v, int i) const
    {
        using namespace five;
        return 10.0 * params.cutoff - 5.747 + spread[i].cutoffCents / 1200.0 + params.keyToCutoff * keyVolts (v)
               + envOctaves / peak * level (params.envToCutoff) * v.contour.volts + movedCutoff;
    }

    static void start (Voice& v) { v.key = v.gate = v.contour.rising = v.loud.rising = true; }

    void deal (int note) { start (voice[dealt (voice, turn, clock, note)]); }

    // Unison: all of them on the lowest key, started again only when there was none down before.
    void together()
    {
        const int lowest = (int) (std::find (std::begin (down), std::end (down), true) - down);
        const bool held = lowest < 128, was = voice[0].key;
        if (held)
            target = (lowest - five::lowestKey) / 12.0;
        for (auto& v : voice)
        {
            if (held)
                v.note = lowest;
            if (held && ! was)
                start (v);
            v.key = held;
            v.gate = held || (pedal && v.gate);
        }
    }

    double rate = 192000.0;
    SynthParams params;
    Voice voice[voices];
    WhiteNoise noise, dice { 0x2345678u };
    bool down[128] {}, pedal = false;
    int turn = voices - 1, clock = voices;
    double bend = 0.0, wheel = 0.0, target = 0.0, glided = 0.0, glideStep = 0.0;
    double volume = five::fullScale, summer = 1.0, slow = 1.0;
    double noisePhase = 0.0, coin = 1.0, pink = 0.0, lfo = 0.0, lfoStep = 0.0, bus = 0.0, moved[2] {}, movedCutoff = 0.0;
};
}
