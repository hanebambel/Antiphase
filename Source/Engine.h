// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Bands.h"
#include "Chorus.h"
#include "Compressor.h"
#include "FetCompressor.h"
#include "Current.h"
#include "Delay.h"
#include "Digital.h"
#include "Filter.h"
#include "Hpf.h"
#include "Ladder.h"
#include "Limiter.h"
#include "LowpassGate.h"
#include "Overdrive.h"
#include "Phaser.h"
#include "Saw.h"
#include "Reverb.h"
#include "Saturation.h"
#include "TwoPole.h"
#include <array>
#include <bit>
#include <cstdint>

namespace antiphase
{
struct Params
{
    double driveDb = 0.0, cutoffHz = 40000.0, resonance = 0.0;
    int hpf = 1, chorus = 0;   // switch position 0..3; chorus 0 off, 1 I, 2 II, 3 both
    double noiseDb = 0.0, outputDb = 0.0;
    bool apart = false;   // left and right as two units inside their tolerances, not one twice
    int filter = 0;       // which low-pass: 0 the first, 1 the ladder, 2 the one that takes currents, 3 the two-pole, 4 and 5 the gate, as a volume too and as a low-pass only. Its resonance is how long it takes to fade
    bool delay = false;
    double delayMs = 300.0, repeats = 0.3, levelDb = -6.0;   // repeats 0..1; level: the first echo against the dry signal
    int order = 0;        // which of the six orders the filter, the chorus and the delay stand in
    bool filterOn = true; // the filter block as a whole (drive, low-pass, high-pass switch); off is a wire
    double overload = 0.0; // the ladder's instrument patched back into itself, 0 to 1 of the input's volume; 0 is unplugged
    bool overdrive = false;   // the overdrive pedal's effect switch; off is a wire
    double overdriveGain = 0.5, overdriveTone = 0.5, overdriveVolume = 1.0;   // its three knobs, 0 to 1 of their rotation
    int overdriveMode = 0;   // 0 one stage with diodes round it, 1 two in a row that stop at their supply, 2 the other pedal
    int place = 0;         // where the overdrive stands among the other three: 0 in front of them all, 3 behind
    bool autoGain = false; // the output as loud as the input, ahead of the output level
    bool saturation = false;   // the fifth block: a curve and nothing of a circuit; off is a wire
    double saturationInputDb = 0.0, saturationAmount = 0.5, saturationCurve = 0.0, saturationOutputDb = 0.0;   // amount 0..1, curve -50..50
    bool saturationClip = true, saturationBands = false;
    int saturationPlace = 4;   // where it stands among all five: 0 in front, 4 behind
    int limiter = 0;           // the last stage of all: 0 off, 1 turns down what is over the ceiling, 2 cuts it off
    double ceilingDb = -1.0;
    bool compressor = false;   // the sixth block; off is a wire
    bool compressorRms = false, compressorSoft = false;   // what its detector follows, and its knee
    double compressorThresholdDb = -20.0;   // against a full-scale sine
    double compressorRatio = 0.6, compressorAttackMs = 1.0, compressorReleaseMs = 200.0, compressorOutputDb = 0.0;   // the ratio knob's place, 0..1; the two times as its panel prints them
    int compressorPlace = 5;   // where it stands among the first six: 0 in front, 5 behind
    bool reverb = false;       // the seventh block; off is a wire
    double reverbSeconds = 1.8, reverbLowDb = 0.0, reverbHighDb = 0.0, reverbMix = 0.3;   // mix: 0 dry, 0.5 both in full, 1 the reverb alone
    int reverbPlace = 6;       // where it stands among the first seven
    bool compressorFet = false;   // which compressor stands in the sixth block; the other's settings below, the output they share
    double fetInputDb = 0.0;
    int fetButton = 0;   // 4, 8, 12, 20 to one, all of them
    double fetAttackUs = 200.0, fetReleaseMs = 300.0;
    double overdriveMix = 1.0, compressorMix = 1.0;   // how much of the block is heard; the rest is what came to it. In no unit
    double overdriveLow = 0.5, overdriveHigh = 0.5;   // the other pedal's, in place of tone: 0 to 1 of their rotation, flat in the middle
    bool delayPcm = false;   // which delay stands in the third block; repeats and level they share
    int delayRange = 2;      // the second one's memory: 0 short, 1 middle, 2 long
    double delayTurn = 0.5;  // its time knob, 0 to 1
    bool delayHold = false;  // nothing goes into the memory any more, what is in it goes round
    bool phaser = false;     // the eighth block; off is a wire
    double phaserHz = 0.5, phaserFeedback = 0.5;   // sweeps a second; its other knob, 0 to 1 of its rotation
    int phaserPlace = 7;     // where it stands among the first eight
    bool bands = false;      // the ninth block; off is a wire
    BandSettings band;
    int bandsPlace = 8;      // where it stands among all nine
    double follow = 0.0;     // the gate only: how much light the loudness of what comes in gives, 0 none. In no circuit
};

// The whole signal path at the circuit's own rate: nine blocks in any order, then the output level. The filter
// block is drive, one of four low-passes and an HPF switch per side; the chorus runs across both sides; the delay
// is an echo per side, the overdrive a pedal per side (both worked out in one go) and the saturation a curve per side, the compressor turns both sides down together
// and the reverb is one for both; the phaser is a pedal per side whose two sweeps are one unless the channels are apart, and the bands are sixteen
// a side. Behind the output level the clipper cuts here, at the high rate; the limiter comes behind the way down (Effects.cpp). Samples go in and come out at digital full scale;
// between the blocks they are volts.
struct Engine
{
    static constexpr double fadeSeconds = 0.005;   // a block, the clipper and the limiter come in and go out over this. Not in any circuit: a wire in its place from one sample to the next is a click

    void prepare (double internalRate)
    {
        rate = internalRate;
        for (auto& side : sides)
        {
            for (auto& gate : side.gates)
                gate.prepare (internalRate);
            side.lowPass.prepare (internalRate);
            side.ladder.prepare (internalRate);
            side.current.prepare (internalRate);
            side.twoPole.prepare (internalRate);
            side.hpf.prepare (internalRate);
            side.saturation.prepare (internalRate);
        }
        chorus.prepare (internalRate);
        second.prepare (internalRate);
        second.noiseSeed = 0x1F123BB5u;
        delay.prepare (internalRate);
        digital.prepare (internalRate);
        compressor.prepare (internalRate);
        fetCompressor.prepare (internalRate);
        reverb.prepare (internalRate);
        phaser.prepare (internalRate);
        sixteen.prepare (internalRate);
        saw.prepare (internalRate);
        overdrive.prepare (internalRate);
        // The ladder's board is another instrument's: no wiring joins it to the switch stage that follows. Its
        // output is scaled so that a quiet tone through the open filter keeps its level, as with the first filter.
        ladderOut = circuit::fullScaleVolts / (circuit::ladderSourceVolts * std::abs (Ladder::response (1000.0, 40000.0, 0.0)));
        // The third one's too; a full-scale sample is one of its oscillators at the mixer's amplifier, which is what Drive runs into.
        currentOut = circuit::fullScaleVolts / (current::mixerShare * current::mixerAmps * 0.5 * current::sawVolts / current::twoVt * std::abs (Current::response (1000.0, 40000.0, 0.0)));
        // And the fourth's. It turns the signal over, as the mixer in front of it does: one makes up for the other.
        // ponytail: its instrument has a high-pass of the same make in front; here the high-pass switch does that work.
        twoPoleOut = -circuit::fullScaleVolts / (twopole::sourceVolts * std::abs (TwoPole::response (false, 1000.0, 40000.0, 0.0)));
        // The gate's: a full-scale sample is the oscillator of its own series.
        for (int kind = 0; kind < 2; ++kind)
            gateOut[kind] = circuit::fullScaleVolts / (gateVolts * std::abs (LowpassGate<double>::response (kind == 0, 1000.0, 40000.0)));
        loudFall = std::exp (-1.0 / (0.005 * internalRate));
        loudHold = (int) (0.0125 * internalRate);
        makeup = std::pow (10.0, circuit::odMakeupDb / 20.0);
        sawMakeup = std::pow (10.0, saw::makeupDb / 20.0);
        hearCoef = 1.0 - std::exp (-1.0 / (0.4 * internalRate));
        matchCoef = 1.0 - std::exp (-1.0 / (0.03 * internalRate));
        gainCoef = 1.0 - std::exp (-1.0 / (0.005 * internalRate));   // not in the circuit: keeps the two level controls from zipping
        fadeStep = 1.0 / (fadeSeconds * internalRate);
        reset();
    }

    void reset()
    {
        for (auto& side : sides)
        {
            side.lowPass.reset();
            side.ladder.reset();
            side.current.reset();
            side.twoPole.reset();
            for (auto& gate : side.gates)
                gate.reset (side.dark);
            side.hpf.reset();
            side.beside.reset();
            side.saturation.reset();
        }
        chorus.reset();
        second.reset();
        delay.reset();
        digital.reset();
        compressor.reset();
        fetCompressor.reset();
        reverb.reset();
        phaser.reset();
        sixteen.reset();
        saw.reset();
        overdrive.reset();
        loud = handing = 0.0;
        drive = driveTarget;
        overdriveMix = overdriveMixTarget;
        compressorMix = compressorMixTarget;
        output = outputTarget;
        levels = wanted;
        matched = ! apart;
        clipLevel = clipGoal;
        match = 1.0;
        startMatching();
    }

    void setParams (const Params& p)
    {
        driveTarget = std::pow (10.0, p.driveDb / 20.0);
        overdriveMixTarget = std::clamp (p.overdriveMix, 0.0, 1.0);
        compressorMixTarget = std::clamp (p.compressorMix, 0.0, 1.0);
        outputTarget = std::pow (10.0, p.outputDb / 20.0);
        clipAt = std::pow (10.0, p.ceilingDb / 20.0);
        clipGoal = p.limiter == 2 ? 1.0 : 0.0;
        // What is switched on, or put in the place of another, starts from rest, not from wherever it was left. Unless it is still on its way out.
        const auto starts = [this] (int block, bool on, bool another) { return on && (levels[(size_t) block] <= 0.0 || another); };
        const bool otherFilter = starts (0, p.filterOn, p.filter != filter), filterStarts = starts (0, p.filterOn, false);
        const bool otherPedal = starts (3, p.overdrive, (p.overdriveMode == 2) != (overdriveMode == 2));
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& side = sides[ch];
            const double lean = ! p.apart ? 0.0 : ch == 0 ? 1.0 : -1.0;   // left high, right low
            const double dial = p.cutoffHz * std::exp2 (lean * circuit::apartPitchCents / 1200.0);
            side.lowPass.setCutoffHz (dial * circuit::vcfFrequencyTrim);
            side.lowPass.setResonance (p.resonance);
            side.ladder.setCutoffHz (dial);   // its trims are inside it
            side.ladder.setResonance (p.resonance);
            side.current.setCutoffHz (dial);
            side.current.setResonance (p.resonance);
            side.twoPole.setCutoffHz (dial * twopole::tuning);
            side.twoPole.setResonance (p.resonance);
            side.ladder.setOverload (p.filter == 1 ? p.overload : 0.0);   // the other filter's instrument has no such input
            side.dark = LowpassGate<double>::lit (dial);
            if (otherFilter)
            {
                for (auto& gate : side.gates)   // the lamp has stood there for long
                    gate.reset (side.dark);
                side.lowPass.reset();
                side.ladder.reset();
                side.current.reset();
                side.twoPole.reset();
            }
            if (filterStarts)
                side.hpf.reset();
            if (p.hpf != side.hpf.position || p.apart != apart)
            {
                side.hpf.capacitors = 1.0 - lean * circuit::apartCapacitors;
                side.hpf.setPosition (p.hpf);
            }
            if (p.apart != apart)
                overdrive.capacitors[ch] = saw.capacitors[ch] = 1.0 - lean * circuit::apartCapacitors;
            if (otherPedal)
                side.beside.reset();
            // The pedals' coupling capacitors turn the phase right round about 80 Hz in SOFT, 160 in HARD and 40 in SAW: the plain dry
            // signal beside it would take up to 24 dB out of a bass note. So it is turned along, its level left alone. Fitted to
            // the model from 40 Hz to 5 kHz, over its gain and tone; at worst a blend loses 1 dB in SOFT and SAW, 5 in HARD (at 2.5 kHz).
            const double w = 2.0 * 3.141592653589793 * (p.overdriveMode == 2 ? 48.0 : p.overdriveMode == 1 ? 106.0 : 45.0);
            side.beside.set (w * w, -w, 1.0, w * w, w, 1.0, rate);
            side.saturation.set (p.saturationInputDb, p.saturationAmount, p.saturationCurve, p.saturationOutputDb, p.saturationClip, p.saturationBands);
            if (starts (4, p.saturation, false))
                side.saturation.reset();
        }
        if (p.apart != apart && rate > 0.0)   // another unit of the pedals: built again around its own capacitors
        {
            saw.prepare (rate);
            overdrive.prepare (rate);
        }
        if (otherPedal)
        {
            saw.reset();
            overdrive.reset();
        }
        overdrive.setGain (p.overdriveGain);
        overdrive.setTone (p.overdriveTone);
        overdrive.setVolume (p.overdriveVolume);
        overdrive.setHard (p.overdriveMode == 1);
        saw.set (p.overdriveGain, p.overdriveLow, p.overdriveHigh, p.overdriveVolume);
        if (p.overdrive)   // here and below: what goes out goes out as what it was
            overdriveMode = p.overdriveMode;
        if (p.autoGain && ! autoGain)
            startMatching();
        autoGain = p.autoGain;
        blocks = chain (std::clamp (p.order, 0, 5), std::clamp (p.place, 0, 3), std::clamp (p.saturationPlace, 0, 4), std::clamp (p.compressorPlace, 0, 5), std::clamp (p.reverbPlace, 0, 6), std::clamp (p.phaserPlace, 0, 7), std::clamp (p.bandsPlace, 0, 8));
        matched = ! p.apart && (matched || filterStarts);
        if (otherFilter)
        {
            loud = 0.0;
            if (! filterStarts && std::max (filter, p.filter) >= 4)   // the gate comes or goes: what the output jumps by is faded out. ponytail: the other four click, as they always have
                handing = 1.0, handed = false;
        }
        gateFollow = p.follow * p.follow * LowpassGate<double>::lit (brightest);   // squared: half way up, a full-scale sound opens it to a quarter of that
        gateSlower = std::pow (10.0, -std::clamp (p.resonance, 0.0, 1.0));
        apart = p.apart;
        if (p.filterOn)
            filter = p.filter;
        // I+II: a second pair of lines plays Chorus II beside the first pair's Chorus I. Not the instrument's
        // third mode (Circuit.h says what that is); the two slow sweeps at once, as asked for.
        const bool both = p.chorus == 3;
        chorus.setApart (p.apart);
        chorus.setMode (both ? 1 : p.chorus);
        chorus.setNoiseDb (p.noiseDb);
        if (both && ! chorusBoth && ! second.sounding())   // switched in: the second pair starts empty, unless it is still fading
            second.reset();
        chorusBoth = both;
        second.setApart (p.apart);
        second.setMode (both ? 2 : 0);
        second.setNoiseDb (p.noiseDb);
        if (starts (2, p.delay, p.delayPcm != delayPcm))   // without what was in its line when it went off
        {
            delay.reset();
            digital.reset();
        }
        if (p.delay)
            delayPcm = p.delayPcm;
        fetCompressor.set ({ p.fetInputDb, p.fetButton, p.fetAttackUs, p.fetReleaseMs, p.compressorOutputDb });
        if (starts (5, p.compressor, p.compressorFet != compressorFet))
        {
            compressor.reset();
            fetCompressor.reset();
        }
        if (p.compressor)
            compressorFet = p.compressorFet;
        compressor.set ({ p.compressorThresholdDb + comp::fullScaleDbu, p.compressorRatio, p.compressorAttackMs, p.compressorReleaseMs, p.compressorOutputDb,
                          p.compressorRms, p.compressorSoft });
        reverb.set (p.reverbSeconds, p.reverbLowDb, p.reverbHighDb, p.reverbMix);
        if (starts (6, p.reverb, false))
            reverb.reset();
        phaser.set (p.phaserHz, p.phaserFeedback, p.noiseDb, p.apart);
        if (starts (7, p.phaser, false))
            phaser.reset();
        if (p.bands)
            sixteen.set (p.band);
        if (starts (8, p.bands, false))
            sixteen.start();
        wanted = { p.filterOn ? 1.0 : 0.0, 1.0, p.delay ? 1.0 : 0.0, p.overdrive ? 1.0 : 0.0, p.saturation ? 1.0 : 0.0, p.compressor ? 1.0 : 0.0, p.reverb ? 1.0 : 0.0, p.phaser ? 1.0 : 0.0, p.bands ? 1.0 : 0.0 };
        delay.setTime (1.0e-3 * p.delayMs, p.apart);
        delay.setRepeats (p.repeats);
        delay.setLevelDb (p.levelDb);
        delay.setNoiseDb (p.noiseDb);
        digital.setTime (p.delayRange, p.delayTurn, p.delayHold, p.apart);
        digital.setRepeats (p.repeats);
        digital.setLevelDb (p.levelDb);
        digital.setNoiseDb (p.noiseDb);
    }

    void process (float* left, float* right, int count)
    {
        using namespace circuit;
        float* io[2] = { left, right };
        bool finite = true;
        // Every block has its own memory, so each can run over a short stretch before the next one takes over: its code and state
        // stay at hand, and where the signal goes is asked once a stretch and not at every sample. The same sums in the same order.
        constexpr int stretch = 64;
        for (int from = 0; from < count; from += stretch)
        {
            const int length = std::min (stretch, count - from);
            double signal[stretch][2], came[stretch];
            bool inVolts[stretch] {};   // for each sample: the filter block changes over in the middle of a stretch when it comes or goes
            for (int i = 0; i < length; ++i)
            {
                auto& v = signal[i];
                v[0] = io[0][from + i];
                v[1] = io[1][from + i];
                came[i] = std::min (v[0] * v[0] + v[1] * v[1], 32.0);   // a glitch must not be remembered for a minute
            }
            const auto run = [&] (auto which)   // the block is known where this is compiled
            {
                constexpr int block = which();
                double& level = levels[(size_t) block];
                const double goal = wanted[(size_t) block];
                const bool stays = ! (std::abs (goal - level) > 0.0);
                if (stays && level <= 0.0 && block != 0 && block != 3 && block != 5)   // a wire all along; those three have a knob that goes on turning
                {
                    if (block == 1 || block == 2)
                        for (int i = 0; i < length; ++i)
                            if (! inVolts[i])
                                intoVolts (signal[i], inVolts[i]);
                    return;
                }
                // Matched, the two filters start alike, hiss and all. As long as all they have been given was the same, one is worked
                // out for both. Looked at before the stretch, so that at the first difference both are there.
                if (block == 0 && matched)
                    for (int i = 0; i < length; ++i)
                        if (std::bit_cast<uint64_t> (signal[i][0]) != std::bit_cast<uint64_t> (signal[i][1]))
                        {
                            matched = false;
                            break;
                        }
                for (int i = 0; i < length; ++i)
                {
                    if (block == 0)
                        drive += gainCoef * (driveTarget - drive);
                    if (block == 3)
                        overdriveMix += gainCoef * (overdriveMixTarget - overdriveMix);
                    if (block == 5)
                        compressorMix += gainCoef * (compressorMixTarget - compressorMix);
                    auto& v = signal[i];
                    bool& volts = inVolts[i];
                    if (! stays)
                        level = towards (level, goal);
                    if ((block == 1 || block == 2) && ! volts)
                        intoVolts (v, volts);
                    if (level <= 0.0)   // a wire
                        continue;
                    if (level >= 1.0)
                    {
                        through (block, v, volts);
                        continue;
                    }
                    // Switched a moment ago: on its way in or out. What the delay and the reverb are fed comes and goes too, or
                    // the edge would be in their memory and come back as a click.
                    const double fed = block == 2 || block == 6 ? level : 1.0;
                    double dry[2] = { v[0], v[1] };
                    const bool were = volts;
                    for (double& x : v)
                        x *= fed;
                    through (block, v, volts);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        if (volts != were)
                            dry[ch] *= fullScaleVolts;
                        v[ch] = dry[ch] + level * (v[ch] - fed * dry[ch]);
                    }
                }
                if (block == 0 && matched)
                {
                    // the two parts that went on
                    auto& a = sides[0];
                    auto& b = sides[1];
                    if (filter >= 4) b.gates = a.gates;
                    else if (filter == 3) b.twoPole = a.twoPole;
                    else if (filter == 2) b.current = a.current;
                    else if (filter == 1) b.ladder = a.ladder;
                    else b.lowPass = a.lowPass;
                    b.hpf = a.hpf;
                }
            };
            for (int block : blocks)
                switch (block)
                {
                    case 0: run ([] { return 0; }); break;
                    case 1: run ([] { return 1; }); break;
                    case 2: run ([] { return 2; }); break;
                    case 3: run ([] { return 3; }); break;
                    case 4: run ([] { return 4; }); break;
                    case 5: run ([] { return 5; }); break;
                    case 6: run ([] { return 6; }); break;
                    case 7: run ([] { return 7; }); break;
                    default: run ([] { return 8; }); break;
                }
            for (int i = 0; i < length; ++i)
            {
                const auto& v = signal[i];
                output += gainCoef * (outputTarget - output);
                clipLevel = towards (clipLevel, clipGoal);
                matchLevels (came[i], (v[0] * v[0] + v[1] * v[1]) / (fullScaleVolts * fullScaleVolts));
                for (int ch = 0; ch < 2; ++ch)
                {
                    double out = v[ch] * match * output / fullScaleVolts;
                    if (clipLevel > 0.0 && std::abs (out) > clipAt)
                    {
                        cut = std::min (cut, clipAt / std::abs (out));
                        out = blend (out, std::copysign (clipAt, out), clipLevel);
                    }
                    io[ch][from + i] = (float) out;
                    finite = finite && std::isfinite (io[ch][from + i]);
                }
            }
        }
        if (! finite)   // should not happen; if it does, one silent block beats a stuck plugin
        {
            reset();
            std::fill (left, left + count, 0.0f);
            std::fill (right, right + count, 0.0f);
        }
    }

    // Where a delay line's clock stands right now, for the panel to show.
    // Lines 0 and 1 are the instrument's pair; 2 and 3 the second pair that I+II adds.
    double chorusDelaySeconds (int line) const { return line < 2 ? chorus.delaySeconds (line) : second.delaySeconds (line - 2); }

    double takeCompressionDb() { return wanted[5] == 0.0 ? 0.0 : compressorFet ? fetCompressor.takeReductionDb() : compressor.takeReductionDb(); }   // the most it turned down since last asked

    double phaserSweep (int side) const { return phaser.ratio[side]; }   // its cells' current against the middle of the sweep, for the panel
    double bandOpen (int side, int band) const { return sixteen.open (side, band); }   // how far a band is open, its slider left out

    double cut = 1.0;   // the most the clipper took off, as a gain, since somebody last set this to 1

    // 0 the filter block, 1 the chorus, 2 the delay.
    static constexpr int orders[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };

    // The nine blocks as the signal meets them: the three of `order`, with the overdrive (3) put in among them at
    // `place`, the saturation (4) among those four at `last`, the compressor (5) among those five at `sixth` and the
    // reverb (6) among those six at `seventh`, the phaser (7) among those seven at `eighth` and the bands (8) among those eight at `ninth`.
    static std::array<int, 9> chain (int order, int place, int last, int sixth, int seventh, int eighth, int ninth)
    {
        std::array<int, 9> all {};
        for (int i = 0, next = 0, four = 0, five = 0, six = 0, seven = 0, eight = 0; i < 9; ++i)
            all[(size_t) i] = i == ninth ? 8 : eight++ == eighth ? 7 : seven++ == seventh ? 6 : six++ == sixth ? 5 : five++ == last ? 4 : four++ == place ? 3 : orders[order][next++];
        return all;
    }

private:
    // As at the filter's input: what drives the chorus and the delay runs off the same supplies. A sample a million
    // million times full scale would otherwise ring in their networks for a second and hold the
    // delay's input capacitor for longer.
    static void intoVolts (double (&v)[2], bool& volts)
    {
        using namespace circuit;
        v[0] = std::clamp (v[0] * fullScaleVolts, -supplyVolts, supplyVolts);
        v[1] = std::clamp (v[1] * fullScaleVolts, -supplyVolts, supplyVolts);
        volts = true;
    }

    // One block of the chain, which is on. The filter block takes full-scale samples or volts and gives volts, the chorus and
    // the delay are volts both ways, the others give back what they were given.
    [[gnu::always_inline]]
    void through (int block, double (&v)[2], bool& volts)
    {
        using namespace circuit;
        // Volts at the filter's input for a full-scale sample: its pass band multiplies by 68 k / 10 k.
        const double toVolts = fullScaleVolts * vcfRin / vcfRf;
        if (block == 3)
        {
            // A full-scale sample is odFullScaleVolts at the pedal's INPUT, whichever side of the filter it
            // stands on, and no more arrives there than whatever drives a pedal could give.
            const double scale = (volts ? fullScaleVolts : 1.0) / odFullScaleVolts;
            // What is not a number goes on to the end, where everything starts over: the pedal's input stage
            // would take it for a signal that shuts it, and stay shut.
            if (! std::isfinite (v[0]) || ! std::isfinite (v[1]))
                return;
            const Pair x = within (Pair { v[0], v[1] } / scale, -odInputLimit, odInputLimit);
            const Pair wet = overdriveMode == 2 ? sawMakeup * saw.process (x) : makeup * overdrive.process (x);
            for (int ch = 0; ch < 2; ++ch)
                v[ch] = scale * blend (sides[ch].beside.process (x[ch]), wet[ch], overdriveMix);
            return;
        }
        if (block == 4)
        {
            for (int ch = 0; ch < 2; ++ch)   // it knows no volts: full scale is where its curve ends, on either side of the filter
                v[ch] = (volts ? fullScaleVolts : 1.0) * sides[ch].saturation.process (volts ? v[ch] / fullScaleVolts : v[ch]);
            return;
        }
        if (block == 5)
        {
            const double scale = (compressorFet ? fet::fullScaleVolts : comp::fullScaleVolts) / (volts ? fullScaleVolts : 1.0);
            double l = scale * v[0], r = scale * v[1];
            compressorFet ? fetCompressor.process (l, r) : compressor.process (l, r);
            v[0] = blend (v[0], l / scale, compressorMix);
            v[1] = blend (v[1], r / scale, compressorMix);
            return;
        }
        if (block == 6)
        {
            if (std::isfinite (v[0]) && std::isfinite (v[1]))
            {
                const double scale = volts ? fullScaleVolts : 1.0;
                double l = v[0] / scale, r = v[1] / scale;
                reverb.process (l, r);
                v[0] = scale * l;
                v[1] = scale * r;
            }
            return;
        }
        if (block == 7)
        {
            if (std::isfinite (v[0]) && std::isfinite (v[1]))
            {
                const double scale = (volts ? fullScaleVolts : 1.0) / phase::fullScaleVolts;
                double l = v[0] / scale, r = v[1] / scale;
                phaser.process (l, r);
                v[0] = scale * l;
                v[1] = scale * r;
            }
            return;
        }
        if (block == 8)
        {
            if (std::isfinite (v[0]) && std::isfinite (v[1]))
            {
                const double scale = volts ? fullScaleVolts : 1.0;
                double l = v[0] / scale, r = v[1] / scale;
                sixteen.process (l, r);
                v[0] = scale * l;
                v[1] = scale * r;
            }
            return;
        }
        if (block == 0)
        {
            const double before[2] = { last[0], last[1] };
            double light = 0.0;
            if (filter >= 4)
            {
                // One lamp for both sides, on the louder one's peaks. Over full scale it gets no brighter.
                // A peak is held until the next one of a 40 Hz tone, then let go faster than the lamp fades: the fading is to be the lamp's.
                const double now = std::min (drive * std::max (std::abs (v[0]), std::abs (v[1])) / (volts ? fullScaleVolts : 1.0), 1.0);
                if (now >= loud)
                    loud = now, loudHeld = loudHold;
                else if (loudHeld > 0)
                    --loudHeld;
                else
                    loud = std::max (loudFall * loud, now);
                light = gateFollow * loud;
            }
            for (int ch = 0; ch < (matched ? 1 : 2); ++ch)
            {
                // Whatever drives the filter runs off the same supplies, so nothing beyond them can arrive. Without
                // this a glitch a million times full scale would charge the input capacitor for seconds.
                // The ladder's sources run off 10 V rails instead; a full-scale sample is one of its oscillators.
                const double x = volts ? v[ch] / fullScaleVolts : v[ch];
                if (filter == 2)
                {
                    v[ch] = sides[ch].hpf.process (currentOut * sides[ch].current.process (current::mixer (0.5 * current::sawVolts * drive * x)));
                    continue;
                }
                if (filter == 3)
                {
                    const double most = supplyVolts - 1.5;   // the mixer's amplifier
                    v[ch] = sides[ch].hpf.process (twoPoleOut * sides[ch].twoPole.process (std::clamp (twopole::sourceVolts * drive * x, -most, most)));
                    continue;
                }
                if (filter >= 4)
                {
                    auto& gate = sides[ch].gates[filter - 4];
                    gate.follow (std::min (sides[ch].dark + light, LowpassGate<double>::lit (brightest)), gateSlower);
                    v[ch] = sides[ch].hpf.process (gateOut[filter - 4] * gate.process (gateVolts * drive * x));
                    continue;
                }
                const double in = filter == 1 ? std::clamp (x * ladderSourceVolts * drive, -ladderSupply, ladderSupply)
                                              : std::clamp (x * toVolts * drive, -supplyVolts, supplyVolts);
                v[ch] = sides[ch].hpf.process (filter == 1 ? ladderOut * sides[ch].ladder.process (in) : sides[ch].lowPass.process (in));
            }
            if (matched) v[1] = v[0];
            if (handing > 0.0)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (! handed)
                        gap[ch] = before[ch] - v[ch];
                    v[ch] += handing * gap[ch];
                }
                handed = true;
                handing -= fadeStep;
            }
            last[0] = v[0], last[1] = v[1];
            volts = true;
            return;
        }
        if (block == 1)
        {
            const double l = v[0], r = v[1];
            chorus.process (l, r, v[0], v[1]);
            if (second.sounding())   // its delayed copies on top of the first pair's, over the one direct signal
            {
                double l2 = 0.0, r2 = 0.0;
                second.process (l, r, l2, r2);
                v[0] += l2 - l;
                v[1] += r2 - r;
            }
        }
        else
            delayPcm ? digital.process (v[0], v[1]) : delay.process (v[0], v[1]);
    }

    // Auto Gain: one gain for both sides, from the power that came in and the power that would go out, each over
    // the last 0.4 s. Where the output grows it falls faster than it rises where the output shrinks, since a loud
    // sound soon outweighs a quiet average: most of the way in a few tenths of a second, against a second. While nothing is played it stays where it
    // is, so an echo's tail dies away as it would and a filter singing by itself is not taken for a loud answer.
    // ponytail: plain power, not loudness as the ear weighs it. K-weighting both would do that, if it is missed.
    void matchLevels (double in, double out)
    {
        if (autoGain)
        {
            playing += 80.0 * hearCoef * (in - playing);   // 5 ms
            if (playing > 2.0e-6)                            // 60 dB under full scale
            {
                heardIn += hearCoef * (in - heardIn);
                heardOut += hearCoef * (out - heardOut);
            }
        }
        const double target = autoGain ? std::clamp (std::sqrt (heardIn / heardOut), 1.0 / 16.0, 4.0) : 1.0;   // 24 dB down, 12 up
        match += matchCoef * (target - match);
    }

    double towards (double level, double goal) const { return level < goal ? std::min (goal, level + fadeStep) : std::max (goal, level - fadeStep); }

    static double blend (double dry, double wet, double part) { return part == 1.0 ? wet : dry + part * (wet - dry); }   // all of it: to the last bit

    // As if a quiet sound had been coming through unchanged: from here the gain finds its place.
    void startMatching()
    {
        heardIn = heardOut = 1.0e-3;
        playing = 0.0;
    }

    struct Side
    {
        LowPass lowPass;
        Ladder ladder;
        Current current;
        TwoPole twoPole;
        std::array<LowpassGate<double>, 2> gates { LowpassGate<double> { true }, LowpassGate<double> { false } };
        double dark = LowpassGate<double>::lit (40000.0);   // the gate's light with nothing coming in
        Hpf hpf;
        Section beside;
        Saturation saturation;
    };
    Side sides[2];
    Chorus chorus, second;
    Delay delay;
    Digital digital;
    Compressor compressor;
    FetCompressor fetCompressor;
    Reverb reverb;
    Phaser phaser;
    Bands sixteen;
    Saw saw;
    Overdrive overdrive;
    bool delayPcm = false, chorusBoth = false, compressorFet = false;
    std::array<double, 9> levels { 1.0, 1.0 }, wanted = levels;   // how much of each block is heard, 0 a wire, and where that is going. The chorus fades by itself
    double fadeStep = 1.0, clipLevel = 0.0, clipGoal = 0.0;
    std::array<int, 9> blocks { 3, 0, 1, 2, 4, 5, 6, 7, 8 };
    double rate = 0.0;
    int overdriveMode = 0;
    double overdriveMix = 1.0, overdriveMixTarget = 1.0, compressorMix = 1.0, compressorMixTarget = 1.0;
    double gainCoef = 1.0, drive = 1.0, driveTarget = 1.0, output = 1.0, outputTarget = 1.0, clipAt = 1.0;
    double ladderOut = 1.0, currentOut = 1.0, twoPoleOut = 1.0, makeup = 1.0, sawMakeup = 1.0;
    double hearCoef = 1.0, matchCoef = 1.0, heardIn = 1.0, heardOut = 1.0, playing = 0.0, match = 1.0;
    bool autoGain = false;
    bool apart = false, matched = false;   // `matched`: both sides' filters have had the same so far
    int filter = 0;
    static constexpr double gateVolts = 2.5;        // ASSUMED  what the gate's series calls a full oscillator, as Fold.h
    static constexpr double brightest = 65536.0;    // Hz. No lamp opens it further
    double gateOut[2] { 1.0, 1.0 }, gateFollow = 0.0, gateSlower = 1.0;
    double loud = 0.0, loudFall = 1.0;   // the loudness that lights the lamp. In no circuit
    int loudHold = 0, loudHeld = 0;
    double last[2] {}, gap[2] {}, handing = 0.0;    // what the filter gave last, and what is left of the step to another
    bool handed = false;
};
}
