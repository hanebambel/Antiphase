// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Ladder.h"
#include "Loudness.h"
#include "Synth.h"

namespace antiphase
{
// The ladder instrument: three oscillators, noise and its own output through one mixer, the ladder, and an amplifier,
// played one key at a time. The filter, the amplifier and the external input are the effect's (Ladder.h, Overload.h);
// what is new is here. Late boards, serial numbers from 10175. The figures are from the
// service manual unless their line says otherwise; the tags mean what they mean in Circuit.h.
namespace mono
{
inline constexpr double lowestKeyHz = 87.3071;       // PRINTED  the lowest F at 8'
inline constexpr int lowestKey = 41;
inline constexpr double ranges[6] = { -6.75, -2.0, -1.0, 0.0, 1.0, 2.0 };   // PRINTED  a divider of 1 k each, 4.75 k down to LO
inline constexpr double freeOctaves = 1.585, freeSpan = 2.64;   // DERIVED  oscillator 3 off the keyboard: where it stands over that F, and how far its knob goes either way
inline constexpr double wanderCents = 0.8, wanderSeconds = 5.0;   // ASSUMED  each oscillator's own; PRINTED is only "better than 0.25 %", 4 cents

// A wave is two straight pieces over a period: from a to b up to the bend, from c to d after it, in volts, and the ohms
// it comes through. Pitches start at the core's reset. One is bent: `bow` times what `bowed` gives is added.
struct Wave { double a, b, c, d, bend, ohms, bow = 0.0; };
// BORROWED  how far a recorded saw is off a straight line over its period, which it starts at -0.9014 and ends at 0.9614.
// Not this instrument's, whose saw is straight, but a much later one's by the same maker: fitted to the curve in figure 1 of
// Pekonen and others, "Discrete-time modelling of the Moog sawtooth oscillator waveform", EURASIP J. Adv. Signal Process. 2011, 785103.
inline constexpr double bow[4] = { -5.3059, 19.495, -21.5477, 9.2137 }, bowStart = 0.9014, bowEnd = 0.9614;
inline constexpr double bowed (double x) { return x * (1.0 - x) * (bow[0] + x * (bow[1] + x * (bow[2] + x * bow[3]))); }
inline constexpr double bowCorner = 2.0 * bow[0] + bow[1] + bow[2] + bow[3];   // its slope after the reset less that before
inline constexpr double tip = 0.18;                  // DERIVED  the triangle's step at the reset, volts of its 3.5
inline constexpr double turn = 0.515;                // DERIVED  where the triangle turns
inline constexpr Wave triangle { 1.75, -1.75, -1.75, 1.75 - tip, turn, 0.0 };   // PRINTED  level (its resistors would give 1 dB more)
inline constexpr Wave saw { 1.75, 0.0, 0.0, -1.75, 0.5, 700.0 };                 // PRINTED  level; it falls
inline constexpr double sawAtTurn = 1.75 * (1.0 - 2.0 * turn), t = 0.827, s = 0.173;   // DERIVED  10 k from the triangle, 47 k from the saw
inline constexpr Wave waves[8] = {
    triangle,
    { t * triangle.a + s * saw.a, t * triangle.b + s * sawAtTurn, t * triangle.c + s * sawAtTurn, t * triangle.d + s * saw.d, turn, 8.3e3 },
    saw,
    { 0.0, 0.0, -3.46, -3.46, 1.0 - 0.486, 1.77e3 },   // DERIVED  levels and widths, all three: high from the reset, then low
    { 0.0, 0.0, -3.46, -3.46, 1.0 - 0.275, 1.77e3 },
    { 0.0, 0.0, -3.46, -3.46, 1.0 - 0.135, 1.77e3 },
    { -1.99, 0.11, 0.11, 2.21, 0.5, 5.5e3 },           // DERIVED  the third's rising ramp
    { saw.a * bowStart, 0.5 * saw.a * (bowStart - bowEnd), 0.5 * saw.a * (bowStart - bowEnd), saw.d * bowEnd, 0.5, saw.ohms, saw.d },   // the bent saw: it falls too, as high as the other
};
inline constexpr int position (int oscillator, int knob) { return knob == 6 ? 7 : oscillator == 2 && knob == 1 ? 6 : knob; }   // where a knob's wave stands above
inline constexpr double glitchSeconds = 5.0e-6;      // PRINTED  10 k and 500 pF behind the triangle

inline constexpr double mixPot = 25.0e3, oscOhms = 33.0e3, noiseOhms = 11.0e3;   // PRINTED
inline constexpr double noiseDensity = 2.64e-3;      // DERIVED  volts per root hertz: 0.436 V rms where the maker sets -5 dB
inline constexpr double noiseTopHz = 18.5e3;         // DERIVED
inline constexpr double whiteCap = 0.15e-6;          // PRINTED  C18
inline constexpr double pinkGain = 16.8, redGain = 2.07, redHz = 106.0;   // DERIVED  from the levels and parts of the two filters

inline constexpr double contourCap = 10.0e-6;        // PRINTED  +50 / -10 %
inline constexpr double timePot = 1.0e6;             // PRINTED  "Audio"
inline constexpr double taper = 81.0;                // ASSUMED  10 % of the track at half way, as for the effect's pots
inline constexpr double aim = 9.2, rest = 0.46, restSlow = 0.70;   // DERIVED  volts on that capacitor: where an attack heads, where a release ends (decay switch off, on)
inline constexpr double octavesPerVolt = 100.0 / 47.0, modOctavesPerVolt = 100.0 / 33.0;   // PRINTED  resistors into the cutoff
}

// Volts throughout, at 176.4 kHz or more.
struct Mono
{
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        ladder.prepare (rate);
        input.prepare (rate);
        Loudness::amps (0.0, 0.0);   // builds its table here, not on the audio thread
        glitch = coef (mono::glitchSeconds);
        noiseTop = coef (1.0 / (2.0 * pi * mono::noiseTopHz));
        redCoef = coef (1.0 / (2.0 * pi * mono::redHz));
        setParams (params);
        reset();
    }

    void reset()
    {
        ladder.reset();
        input.reset();
        std::fill (std::begin (down), std::end (down), false);
        held = gate = pedal = false;
        for (auto* c : { &filter, &loud })
            c->volts = mono::rest, c->rising = false;
        for (int i = 0; i < 3; ++i)
        {
            osc[i].phase = 0.37 * i + 0.11;   // they never start together: nothing resets them, a key least of all
            osc[i].wander = random();
        }
        hiss = whiteBlock = pinkA = pinkB = redA = redB = inCap = bus = lastHigh = 0.0;
        outCap = circuit::overloadR29 * Loudness::amps (loudness(), 0.0);
    }

    void setParams (const SynthParams& p)
    {
        using namespace mono;
        params = p;
        volume = fullScale * std::pow (10.0, p.volumeDb / 20.0);
        const auto track = [] (double x) { return (std::pow (taper, x) - 1.0) / (taper - 1.0); };
        glideCoef = coef ((5.0e6 * track (p.glide) + 500.0) * 1.0e-6);   // PRINTED  5 M and 1 uF

        const auto set = [&] (Contour& c, double attack, double decay, double base)
        {
            c.up = coef ((100.0 + timePot * track (attack)) * contourCap);
            c.fall = coef ((90.0 + timePot * track (decay)) * contourCap);
            c.sustain = std::max (base + 0.64, c.floor);
        };
        // The sustain pots: 5 k through 4.7 k into the divider that each contour has. PRINTED parts.
        const auto ohms = [] (double x) { return 4.7e3 + 5.0e3 * x * (1.0 - x); };
        const double f = ohms (p.filterSustain), l = ohms (p.loudSustain);
        set (filter, p.filterAttack, p.filterDecay, (10.0 * p.filterSustain / f - 10.0 / 150.0e3) / (1.0 / f + 1.0 / 3.0e3 + 1.0 / 150.0e3));
        set (loud, p.loudAttack, p.loudDecay, 10.0 * p.loudSustain / l / (1.0 / l + 1.0 / 4.7e3));

        // The mixer. Each knob is a 25 k track between its source and ground, its wiper through 33 k (the noise: 11 k) on
        // the bus; what the filter's input sees is one voltage behind one resistance. Off, a channel is not on the bus.
        double siemens = 0.0, feed[5];
        const auto channel = [&] (double x, double sourceOhms, double seriesOhms)
        {
            if (x <= 0.0)
                return 0.0;
            const double under = x * mixPot, over = sourceOhms + mixPot - under;
            const double g = 1.0 / (seriesOhms + under * over / (under + over));
            siemens += g;
            return g * under / (under + over);
        };
        // The third oscillator also feeds the modulation mix, whose knob has its wiper on ground.
        const double third = (1.0 - p.modMix) * mixPot, noises = p.modMix * mixPot;
        const double thirdNode = third * 43.0e3 / (third + 43.0e3), noiseNode = noises * 43.0e3 / (noises + 43.0e3);   // PRINTED  43 k into the amplifier
        const double loadOhms = 24.0e3 + thirdNode, own = wave (2).ohms, share = loadOhms / (loadOhms + own);
        const double knob = p.osc3Level * mixPot, tail = oscOhms + circuit::ladderRin;   // and its own mixer knob loads it as well, on or off
        const double potOhms = mixPot - knob + knob * tail / (knob + tail), left = potOhms * loadOhms / (potOhms + loadOhms);
        feed[0] = channel (p.osc1Level, wave (0).ohms, oscOhms);
        feed[1] = channel (p.osc2Level, wave (1).ohms, oscOhms);
        feed[2] = share * channel (p.osc3Level, own * share, oscOhms);
        feed[3] = channel (p.monoNoise, p.pink ? 27.3e3 : 430.0, noiseOhms);
        feed[4] = 0.0;
        if (p.feedback > 0.0)
            siemens += feed[4] = 1.0 / circuit::ladderRmix;
        for (int i = 0; i < 5; ++i)
            gains[i] = siemens > 0.0 ? feed[i] / siemens : 0.0;
        mixOhms = siemens > 0.0 ? 1.0 / siemens : 1.0e9;
        ladder.setMixOhms (mixOhms);
        ladder.setResonance (p.emphasis);
        input.setAmount (p.feedback);
        // White comes through 0.15 uF, so the knob moves its lower end.
        const double under = p.monoNoise * mixPot, wiper = noiseOhms + circuit::ladderRin;
        whiteLow = coef ((mixPot - under + under * wiper / (under + wiper)) * whiteCap);

        // Modulation: each end of the mix through 24 k onto its half of the track, both into an amplifier of 91 k over 43 k,
        // then 1 k and the wheel as a resistor to ground: 1.2 k with the wheel right up (PRINTED).
        thirdMod = -91.0 / 43.0 * left / (left + own) * thirdNode / loadOhms;
        noiseMod = -91.0 / 43.0 * noiseNode / (24.0e3 + noiseNode);
    }

    void noteOn (int note) { down[std::clamp (note, 0, 127)] = true; keysMoved(); }
    void noteOff (int note) { down[std::clamp (note, 0, 127)] = false; keysMoved(); }
    void setHold (bool on) { pedal = on; keysMoved(); }   // not the instrument's: it keeps the contours open
    void setBend (double amount) { bend = amount; }
    void setWheel (double amount) { wheel = amount; }

    void process (double& left, double& right)
    {
        using namespace mono;
        // The key's voltage, 1.017 V an octave from the lowest F. The glide is no exponential approach: an amplifier runs a
        // capacitor towards one of its limits and stops when it gets there. With no key down it stays where it is.
        if (held)
        {
            const double target = 1.10 * 1.017 * key - 1.35;   // DERIVED, as the two limits
            const double limit = target > glideVolts ? std::max (9.89, target + 1.0) : std::min (-4.45, target - 1.0);
            const double next = glideVolts + glideCoef * (limit - glideVolts);
            glideVolts = (target > glideVolts) == (target > next) ? next : target;
        }
        const double octaves = (glideVolts + 1.35) / (1.10 * 1.017);

        // Modulation, from what the third oscillator and the noise were a sample ago. The amplifier has 10 k to pull down
        // with, and a wheel only part of the way up takes some of that.
        const double depth = std::max (wheel, params.modDepth);
        if (depth > 0.0)
        {
            const double r = 1.0 / (1.0 / (1.2 * depth) + (params.oscMod ? 0.01 : 0.0) + (params.filterMod ? 1.0 / 35.0 : 0.0));   // kilohms
            const double amp = thirdMod * osc[2].out + noiseMod * (params.pink ? redGain * redB : pink);
            bus = std::max (amp, -10.0 * (1.0 + r) / (11.0 + r)) * r / (1.0 + r);
        }
        else
            bus = 0.0;

        if (--untilWander <= 0)
        {
            untilWander = (int) (0.005 * rate);
            for (auto& o : osc)
                o.wander += -0.005 / wanderSeconds * o.wander + std::sqrt (2.0 * 0.005 / wanderSeconds) * random();
        }

        const double common = octaves + bend * params.bendSemitones / 12.0 + params.tuneCents / 1200.0 + (params.oscMod ? bus : 0.0);
        double sum = 0.0;
        for (int i = 0; i < 3; ++i)
        {
            double at = ranges[params.oscRange[i]] + wanderCents / 1200.0 * osc[i].wander;
            if (i == 2 && ! params.osc3Control)
                at += freeOctaves + freeSpan * params.osc3Tune / 7.5;
            else
                at += common + (i == 0 ? 0.0 : i == 1 ? params.osc2Tune : params.osc3Tune) / 12.0;
            osc[i].hz = lowestKeyHz * std::exp2 (at);
            sum += gains[i] * osc[i].next (wave (i), std::min (osc[i].hz / rate, 0.45), params.oscWave[i] < 2 && ! (i == 2 && params.oscWave[i] == 1) ? glitch : 1.0);
        }

        hiss += noiseTop * (noiseDensity * std::sqrt (0.5 * rate) * noise() - hiss);
        whiteBlock += whiteLow * (hiss - whiteBlock);
        // The pink filter: 10 k, then 3.3 k with 0.12 uF and 220 ohms with 33 nF. PRINTED parts.
        const double node = (hiss / 10.0e3 + pinkA / 3.3e3 + pinkB / 220.0) / (1.0 / 10.0e3 + 1.0 / 3.3e3 + 1.0 / 220.0);
        pinkA += (node - pinkA) / (3.3e3 * 0.12e-6 * rate);
        pinkB += (node - pinkB) / (220.0 * 0.033e-6 * rate);
        pink = pinkGain * node;
        redA += redCoef * (pink - redA);
        redB += redCoef * (redA - redB);
        sum += gains[3] * (params.pink ? pink : hiss - whiteBlock);
        if (params.feedback > 0.0)
            sum += gains[4] * input.preamp (lastHigh * circuit::overloadRshunt / Overload::jacks);
        source = sum;

        contours();
        cutoff = 440.0 * std::exp2 (params.monoCutoff + 1.1 + params.follow / 3.0 * octaves
                                    + octavesPerVolt * params.contourAmount * contour() + (params.filterMod ? modOctavesPerVolt * bus : 0.0));
        ladder.moveCutoffHz (std::clamp (cutoff, 1.0, 1.0e6));
        const double filtered = ladder.process (source);

        // The amplifier and the way out, as in Overload.h, with the contour moving.
        using namespace circuit;
        const double signal = (filtered - inCap) * overloadR34 / (overloadR2 + overloadR34);
        inCap += (filtered - inCap) / ((overloadR2 + overloadR34) * overloadC6 * rate);
        const double amps = Loudness::amps (loudness(), signal);
        const double behind = (amps + outCap / Overload::panelOhms) / (1.0 / overloadR29 + 1.0 / Overload::panelOhms) - outCap;
        outCap += behind / (Overload::panelOhms * overloadC2 * rate);
        lastHigh = behind * Overload::mainOhms / (overloadR75 + Overload::mainOhms);
        left = right = volume * lastHigh;
    }

    bool gated() const { return gate; }
    double oscillatorHz (int i) const { return osc[i].hz; }
    double mixer() const { return source * circuit::ladderRin / (mixOhms + circuit::ladderRin); }   // volts at the filter's first transistor
    double modulation() const { return bus; }                                 // volts behind the wheel
    double contour() const { return filter.volts - 0.53; }                    // the two contours behind their followers
    double loudness() const { return loud.volts - 1.14; }
    double cutoffHz() const { return cutoff; }
    double high() const { return lastHigh; }                                  // volts at the HIGH output, its volume full

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr double fullScale = 0.0537;   // ASSUMED  one oscillator as loud as the other models' one

public:
    struct Oscillator
    {
        double phase = 0.0, hz = 0.0, wander = 0.0, out = 0.0, pending = 0.0, smooth = 0.0;

        // One sample. Every jump and every bend of the wave falls between samples and is spread over two (polyBLEP and its
        // integral), which makes the whole one sample late.
        double next (const mono::Wave& w, double step, double soft)
        {
            double early = 0.0, late = 0.0;
            const auto corner = [&] (double since, double jump, double slope)   // `slope`: by how much a sample's rise changes
            {
                const double x = 1.0 - since;
                early += 0.5 * jump * since * since + slope * since * since * since / 6.0;
                late += -0.5 * jump * x * x + slope * x * x * x / 6.0;
            };
            const double first = (w.b - w.a) / w.bend, second = (w.d - w.c) / (1.0 - w.bend);
            double to = phase + step;
            if (phase < w.bend && to >= w.bend)
                corner ((to - w.bend) / step, w.c - w.b, (second - first) * step);
            if (to >= 1.0)
            {
                to -= 1.0;
                corner (to / step, w.a - w.d, (first - second + w.bow * mono::bowCorner) * step);
                if (to >= w.bend)
                    corner ((to - w.bend) / step, w.c - w.b, (second - first) * step);
            }
            phase = to;
            const double raw = pending + early;
            pending = (to < w.bend ? w.a + first * to : w.c + second * (to - w.bend)) + late;
            if (w.bow != 0.0)
                pending += w.bow * mono::bowed (to);
            smooth += soft * (raw - smooth);
            return out = smooth;
        }
    };

private:
    struct Contour
    {
        double trip, floor;                       // volts on its capacitor where the attack ends, and that no sustain goes under. DERIVED
        double volts = mono::rest, up = 0.0, fall = 0.0, sustain = 0.0;
        bool rising = false;
    };

    const mono::Wave& wave (int i) const { return mono::waves[mono::position (i, params.oscWave[i])]; }
    double coef (double seconds) const { return 1.0 - std::exp (-1.0 / (seconds * rate)); }
    double random() { return dice(); }

    void keysMoved()
    {
        // The lowest key wins. The contours start only when there was none down before.
        held = false;
        for (int note = 127; note >= 0; --note)
            if (down[note])
                held = true, key = (note - mono::lowestKey) / 12.0;
        const bool was = gate;
        gate = held || (pedal && was);
        if (gate != was)
            filter.rising = loud.rising = gate;
        // ponytail: the instrument also swallows gaps under some 11 ms between two keys; here any gap starts them again
    }

    void contours()
    {
        for (auto* c : { &filter, &loud })
        {
            if (c->rising)
            {
                c->volts += c->up * (mono::aim - c->volts);
                if (c->volts >= c->trip)
                    c->volts = c->trip, c->rising = false;
            }
            else
                c->volts += c->fall * ((gate ? c->sustain : params.monoRelease ? mono::restSlow : mono::rest) - c->volts);
        }
        if (! gate && ! params.monoRelease)
        {
            // Both capacitors through a diode each into one 1.5 k (PRINTED): the higher one goes first.
            const double amps = std::max (0.0, std::max (filter.volts, loud.volts) - mono::rest) / 1.5e3;
            const double first = 1.0 / (1.0 + std::exp ((loud.volts - filter.volts) / 0.05));
            filter.volts -= first * amps / (mono::contourCap * rate);
            loud.volts -= (1.0 - first) * amps / (mono::contourCap * rate);
        }
    }

    double rate = 192000.0;
    SynthParams params;
    Ladder ladder;
    Overload input;                               // its external input; only the second half runs
    Oscillator osc[3];
    Contour filter { 4.97, 0.55 }, loud { 6.37, 0.67 };
    WhiteNoise noise, dice { 0x1234567u };
    bool down[128] {}, held = false, gate = false, pedal = false;
    double key = 1.0, glideVolts = 1.10 * 1.017 - 1.35, bend = 0.0, wheel = 0.0;
    double gains[5] {}, mixOhms = 1.0e9, thirdMod = 0.0, noiseMod = 0.0, volume = fullScale;
    double glideCoef = 1.0, glitch = 1.0, noiseTop = 1.0, redCoef = 1.0, whiteLow = 0.0;
    double hiss = 0.0, whiteBlock = 0.0, pinkA = 0.0, pinkB = 0.0, pink = 0.0, redA = 0.0, redB = 0.0;
    double bus = 0.0, source = 0.0, cutoff = 0.0, inCap = 0.0, outCap = 0.0, lastHigh = 0.0;
    int untilWander = 0;
};
}
