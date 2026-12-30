// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Chorus.h"
#include "Compressor.h"
#include "Current.h"
#include "Delay.h"
#include "Filter.h"
#include "Hpf.h"
#include "Ladder.h"
#include "Limiter.h"
#include "Overdrive.h"
#include "Saturation.h"
#include "TwoPole.h"
#include <array>

namespace antiphase
{
struct Params
{
    double driveDb = 0.0, cutoffHz = 40000.0, resonance = 0.0;
    int hpf = 1, chorus = 0;   // switch position 0..3; chorus 0 off, 1 I, 2 II, 3 both
    double noiseDb = 0.0, outputDb = 0.0;
    bool apart = false;   // left and right as two units inside their tolerances, not one twice
    int filter = 0;       // which low-pass: 0 the first, 1 the ladder, 2 the one that takes currents, 3 the two-pole
    bool delay = false;
    double delayMs = 300.0, repeats = 0.3, levelDb = -6.0;   // repeats 0..1; level: the first echo against the dry signal
    int order = 0;        // which of the six orders the filter, the chorus and the delay stand in
    bool filterOn = true; // the filter block as a whole (drive, low-pass, high-pass switch); off is a wire
    double overload = 0.0; // the ladder's instrument patched back into itself, 0 to 1 of the input's volume; 0 is unplugged
    bool overdrive = false;   // the overdrive pedal's effect switch; off is a wire
    double overdriveGain = 0.5, overdriveTone = 0.5, overdriveVolume = 1.0;   // its three knobs, 0 to 1 of their rotation
    bool overdriveHard = false;   // one stage with diodes round it, or two in a row that stop at their supply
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
    int compressorPlace = 5;   // where it stands among all six: 0 in front, 5 behind
};

// The whole signal path at the circuit's own rate: six blocks in any order, then the output level. The filter
// block is drive, one of four low-passes and an HPF switch per side; the chorus runs across both sides; the delay
// is an echo per side, the overdrive a pedal per side and the saturation a curve per side, and the compressor turns both sides down together. Behind the output level the
// clipper cuts here, at the high rate; the limiter comes behind the way down (PluginProcessor.cpp). Samples go in and come out at digital full scale;
// between the blocks they are volts.
struct Engine
{
    void prepare (double internalRate)
    {
        rate = internalRate;
        for (auto& side : sides)
        {
            side.lowPass.prepare (internalRate);
            side.ladder.prepare (internalRate);
            side.current.prepare (internalRate);
            side.twoPole.prepare (internalRate);
            side.hpf.prepare (internalRate);
            side.overdrive.prepare (internalRate);
            side.saturation.prepare (internalRate);
        }
        chorus.prepare (internalRate);
        second.prepare (internalRate);
        second.noiseSeed = 0x1F123BB5u;
        delay.prepare (internalRate);
        compressor.prepare (internalRate);
        // The ladder's board is another instrument's: no wiring joins it to the switch stage that follows. Its
        // output is scaled so that a quiet tone through the open filter keeps its level, as with the first filter.
        ladderOut = circuit::fullScaleVolts / (circuit::ladderSourceVolts * std::abs (Ladder::response (1000.0, 40000.0, 0.0)));
        // The third one's too; a full-scale sample is one of its oscillators at the mixer's amplifier, which is what Drive runs into.
        currentOut = circuit::fullScaleVolts / (current::mixerShare * current::mixerAmps * 0.5 * current::sawVolts / current::twoVt * std::abs (Current::response (1000.0, 40000.0, 0.0)));
        // And the fourth's. It turns the signal over, as the mixer in front of it does: one makes up for the other.
        // ponytail: its instrument has a high-pass of the same make in front; here the high-pass switch does that work.
        twoPoleOut = -circuit::fullScaleVolts / (twopole::sourceVolts * std::abs (TwoPole::response (false, 1000.0, 40000.0, 0.0)));
        makeup = std::pow (10.0, circuit::odMakeupDb / 20.0);
        hearCoef = 1.0 - std::exp (-1.0 / (0.4 * internalRate));
        matchCoef = 1.0 - std::exp (-1.0 / (0.03 * internalRate));
        gainCoef = 1.0 - std::exp (-1.0 / (0.005 * internalRate));   // not in the circuit: keeps the two level controls from zipping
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
            side.hpf.reset();
            side.overdrive.reset();
            side.saturation.reset();
        }
        chorus.reset();
        second.reset();
        delay.reset();
        compressor.reset();
        drive = driveTarget;
        output = outputTarget;
        match = 1.0;
        startMatching();
    }

    void setParams (const Params& p)
    {
        driveTarget = std::pow (10.0, p.driveDb / 20.0);
        outputTarget = std::pow (10.0, p.outputDb / 20.0);
        clipAt = p.limiter == 2 ? std::pow (10.0, p.ceilingDb / 20.0) : 0.0;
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
            if (p.filter != filter || (p.filterOn && ! filterOn))   // what is switched in starts from rest, not from wherever it was left
            {
                side.lowPass.reset();
                side.ladder.reset();
                side.current.reset();
                side.twoPole.reset();
            }
            if (p.filterOn && ! filterOn)
                side.hpf.reset();
            if (p.hpf != side.hpf.position || p.apart != apart)
            {
                side.hpf.capacitors = 1.0 - lean * circuit::apartCapacitors;
                side.hpf.setPosition (p.hpf);
            }
            if (p.apart != apart)   // another unit of the pedal: built again around its own capacitors
            {
                side.overdrive.capacitors = 1.0 - lean * circuit::apartCapacitors;
                if (rate > 0.0)
                    side.overdrive.prepare (rate);
            }
            if (p.overdrive && ! overdriveOn)   // switched on: from rest
                side.overdrive.reset();
            side.overdrive.setGain (p.overdriveGain);
            side.overdrive.setTone (p.overdriveTone);
            side.overdrive.setVolume (p.overdriveVolume);
            side.overdrive.setHard (p.overdriveHard);
            side.saturation.set (p.saturationInputDb, p.saturationAmount, p.saturationCurve, p.saturationOutputDb, p.saturationClip, p.saturationBands);
            if (p.saturation && ! saturationOn)
                side.saturation.reset();
        }
        saturationOn = p.saturation;
        overdriveOn = p.overdrive;
        if (p.autoGain && ! autoGain)
            startMatching();
        autoGain = p.autoGain;
        blocks = chain (std::clamp (p.order, 0, 5), std::clamp (p.place, 0, 3), std::clamp (p.saturationPlace, 0, 4), std::clamp (p.compressorPlace, 0, 5));
        apart = p.apart;
        filter = p.filter;
        filterOn = p.filterOn;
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
        if (p.delay && ! delayOn)   // switched on: it starts from rest, without what was in its line when it went off
            delay.reset();
        delayOn = p.delay;
        if (p.compressor && ! compressorOn)
            compressor.reset();
        compressorOn = p.compressor;
        compressor.set ({ p.compressorThresholdDb + comp::fullScaleDbu, p.compressorRatio, p.compressorAttackMs, p.compressorReleaseMs, p.compressorOutputDb,
                          p.compressorRms, p.compressorSoft });
        delay.setTime (1.0e-3 * p.delayMs, p.apart);
        delay.setRepeats (p.repeats);
        delay.setLevelDb (p.levelDb);
        delay.setNoiseDb (p.noiseDb);
    }

    void process (float* left, float* right, int count)
    {
        using namespace circuit;
        // Volts at the filter's input for a full-scale sample: its pass band multiplies by 68 k / 10 k.
        const double toVolts = fullScaleVolts * vcfRin / vcfRf;
        float* io[2] = { left, right };
        bool finite = true;
        for (int i = 0; i < count; ++i)
        {
            drive += gainCoef * (driveTarget - drive);
            output += gainCoef * (outputTarget - output);
            double v[2] = { (double) io[0][i], (double) io[1][i] };
            const double came = std::min (v[0] * v[0] + v[1] * v[1], 32.0);   // a glitch must not be remembered for a minute
            bool volts = false;   // the filter block takes full-scale samples and gives volts; the other two are volts both ways
            for (int block : blocks)
            {
                if (block == 3)
                {
                    if (! overdriveOn)   // a wire: the pedal's own effect switch
                        continue;
                    // A full-scale sample is odFullScaleVolts at the pedal's INPUT, whichever side of the filter it
                    // stands on, and no more arrives there than whatever drives a pedal could give.
                    const double scale = (volts ? fullScaleVolts : 1.0) / odFullScaleVolts;
                    // What is not a number goes on to the end, where everything starts over: the pedal's input stage
                    // would take it for a signal that shuts it, and stay shut.
                    for (int ch = 0; ch < 2; ++ch)
                        if (std::isfinite (v[ch]))
                            v[ch] = scale * makeup * sides[ch].overdrive.process (std::clamp (v[ch] / scale, -odInputLimit, odInputLimit));
                    continue;
                }
                if (block == 4)
                {
                    if (saturationOn)   // it knows no volts: full scale is where its curve ends, on either side of the filter
                        for (int ch = 0; ch < 2; ++ch)
                            v[ch] = (volts ? fullScaleVolts : 1.0) * sides[ch].saturation.process (volts ? v[ch] / fullScaleVolts : v[ch]);
                    continue;
                }
                if (block == 5)
                {
                    if (compressorOn)
                    {
                        const double scale = comp::fullScaleVolts / (volts ? fullScaleVolts : 1.0);
                        double l = scale * v[0], r = scale * v[1];
                        compressor.process (l, r);
                        v[0] = l / scale;
                        v[1] = r / scale;
                    }
                    continue;
                }
                if (block == 0)
                {
                    if (! filterOn)   // a wire
                        continue;
                    for (int ch = 0; ch < 2; ++ch)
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
                        const double in = filter == 1 ? std::clamp (x * ladderSourceVolts * drive, -ladderSupply, ladderSupply)
                                                      : std::clamp (x * toVolts * drive, -supplyVolts, supplyVolts);
                        v[ch] = sides[ch].hpf.process (filter == 1 ? ladderOut * sides[ch].ladder.process (in) : sides[ch].lowPass.process (in));
                    }
                    volts = true;
                    continue;
                }
                if (! volts)
                {
                    // As at the filter's input: what drives these two runs off the same supplies. A sample a million
                    // million times full scale would otherwise ring in their networks for a second and hold the
                    // delay's input capacitor for longer.
                    v[0] = std::clamp (v[0] * fullScaleVolts, -supplyVolts, supplyVolts);
                    v[1] = std::clamp (v[1] * fullScaleVolts, -supplyVolts, supplyVolts);
                    volts = true;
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
                else if (delayOn)   // off is a wire: the unit's effect-cancel switch
                    delay.process (v[0], v[1]);
            }
            matchLevels (came, (v[0] * v[0] + v[1] * v[1]) / (fullScaleVolts * fullScaleVolts));
            for (int ch = 0; ch < 2; ++ch)
            {
                double out = v[ch] * match * output / fullScaleVolts;
                if (clipAt > 0.0 && std::abs (out) > clipAt)
                {
                    cut = std::min (cut, clipAt / std::abs (out));
                    out = std::copysign (clipAt, out);
                }
                io[ch][i] = (float) out;
                finite = finite && std::isfinite (io[ch][i]);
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

    double takeCompressionDb() { return compressorOn ? compressor.takeReductionDb() : 0.0; }   // the most it turned down since last asked

    double cut = 1.0;   // the most the clipper took off, as a gain, since somebody last set this to 1

    // 0 the filter block, 1 the chorus, 2 the delay.
    static constexpr int orders[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };

    // The six blocks as the signal meets them: the three of `order`, with the overdrive (3) put in among them at
    // `place`, the saturation (4) among those four at `last` and the compressor (5) among those five at `sixth`.
    static std::array<int, 6> chain (int order, int place, int last, int sixth)
    {
        std::array<int, 6> all {};
        for (int i = 0, next = 0, four = 0, five = 0; i < 6; ++i)
            all[(size_t) i] = i == sixth ? 5 : five++ == last ? 4 : four++ == place ? 3 : orders[order][next++];
        return all;
    }

private:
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

    // As if a quiet sound had been coming through unchanged: from here the gain finds its place.
    void startMatching()
    {
        heardIn = heardOut = 1.0e-3;
        playing = 0.0;
    }

    struct Side { LowPass lowPass; Ladder ladder; Current current; TwoPole twoPole; Hpf hpf; Overdrive overdrive; Saturation saturation; };
    Side sides[2];
    Chorus chorus, second;
    Delay delay;
    Compressor compressor;
    bool delayOn = false, chorusBoth = false, overdriveOn = false, saturationOn = false, compressorOn = false;
    std::array<int, 6> blocks { 3, 0, 1, 2, 4, 5 };
    double rate = 0.0;
    double gainCoef = 1.0, drive = 1.0, driveTarget = 1.0, output = 1.0, outputTarget = 1.0, clipAt = 0.0;   // 0: no clipper
    double ladderOut = 1.0, currentOut = 1.0, twoPoleOut = 1.0, makeup = 1.0;
    double hearCoef = 1.0, matchCoef = 1.0, heardIn = 1.0, heardOut = 1.0, playing = 0.0, match = 1.0;
    bool autoGain = false;
    bool apart = false, filterOn = true;
    int filter = 0;
};
}
