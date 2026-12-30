// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>

namespace antiphase
{
// The compressor: a level detector that listens to what comes in, a diode for a knee, two comparators that can only pull
// down for the attack and the release, and one gain for both sides. Its two channels as if switched to stereo link.
// The tags mean what they mean in Circuit.h; here PRINTED is the factory's parts lists. How the parts are wired is
// BORROWED from a transcription of the factory's drawing: the drawing itself was not to be had.
// ponytail: no gate, no jack for another sound to listen to, and the gain cell's own distortion (0.005 %) is left out.
namespace comp
{
inline constexpr double fullScaleVolts = 8.70;              // ASSUMED  a full-scale sine is +18 dBu, the headroom its maker prints
inline constexpr double fullScaleDbu = 18.0;
inline constexpr double swing = 13.5;                       // ASSUMED  where its amplifiers end, on +-15 V
inline constexpr double perDb = 6.1e-3;                     // PRINTED  data sheets: the detector's volts, and the gain cell's
inline constexpr double zeroDbu = -21.3;                    // DERIVED  the level at which the detector says 0 V
inline constexpr double floorVolts = -0.3;                  // PRINTED  data sheet: about as low as it goes
inline constexpr double rmsSeconds = 17.43e-3, peakSeconds = 79.5e-6;   // DERIVED  22 uF or 0.1 uF, 0.026 V and the 33 uA of both channels
inline constexpr double couplingSeconds = 0.2;              // PRINTED  10 uF into 20 k
inline constexpr double summing = 20.0 / 3.0;               // PRINTED  20 k over 3 k
inline constexpr double diodeAmps = 2.52e-9, diodeVolts = 1.752 * 0.02585;   // ASSUMED  the usual figures for a 1N4148
inline constexpr double ratioPot = 1.0e3, ratioAcross = 470.0, soft = 1.0e3, ratioGain = 3.2;   // PRINTED
inline constexpr double attackFarad = 0.047e-6, attackLeast = 470.0, attackPot = 1.0e6;         // PRINTED
inline constexpr double releaseFarad = 0.47e-6, releaseLeast = 30.0e3, releasePot = 2.0e6;      // PRINTED
inline constexpr double stageFarad = 0.047e-6, stageNear = 1.5e3, stageFar = 3.148e3, stageRest = 0.2217;   // PRINTED parts, DERIVED rest
// PRINTED as 0.22 uF, twice, beside a stock number that reads 0.022. It is what makes every release at least this slow.
inline constexpr double fixedOhms = 100.0e3, fixedFarad = 0.22e-6;
inline constexpr double outFarad = 0.047e-6, outOhms = 652.6, toCell = 32.587 / outOhms;        // PRINTED parts: 620 into some 33 ohms
// What the panel prints beside its two knobs. The parts' time constants are a third to a quarter of it: it means the time
// until nothing more is seen to happen.
inline constexpr double attackMs[2] = { 0.1, 200.0 }, releaseMs[2] = { 50.0, 3000.0 };
}

// Volts at the jacks in and out.
struct Compressor
{
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        outSmoothing = coef (0.005);   // not in the circuit: keeps the output knob from zipping
        couple = coef (comp::couplingSeconds);
        outBack = 1.0 - coef (comp::outFarad * comp::outOhms);
        set (settings);
        reset();
    }

    void reset()
    {
        for (double& c : coupled)
            c = 0.0;
        square = 0.0;
        diode = c39 = c40 = p14 = 0.0;
        p2 = fixed = comp::stageRest;
        level = levelTarget;
        deepest = 0.0;
    }

    struct Settings
    {
        double thresholdDbu = 0.0;   // where half a decibel is gone with the ratio right up and the hard knee: how its maker counts
        double ratio = 1.0;          // 0 to 1 of the knob
        double attackMs = 1.0, releaseMs = 200.0;
        double outputDb = 0.0;
        bool rms = false, softKnee = false;
    };

    void set (const Settings& s)
    {
        using namespace comp;
        settings = s;
        const double a = 0.5 * perDb / (toCell * ratioGain);
        offset = summing * perDb * (s.thresholdDbu - zeroDbu) - a - diodeVolts * std::log1p (a / ratioPot / diodeAmps);
        const double up = upper (s.ratio), down = ratioPot * std::clamp (s.ratio, 0.0, 1.0);
        load = up + down;
        share = down / load;
        across = s.softKnee ? 1.0 / soft : 0.0;
        average = coef (s.rms ? rmsSeconds : peakSeconds);
        attack = coef (attackFarad * attackOhms (s.attackMs));
        release = coef (releaseFarad * releaseOhms (s.releaseMs));
        levelTarget = std::pow (10.0, s.outputDb / 20.0);
    }

    void process (double& left, double& right)
    {
        using namespace comp;
        double* side[2] = { &left, &right };
        double sum = 0.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            const double x = std::clamp (*side[ch], -swing, swing) - coupled[ch];
            coupled[ch] += couple * x;
            *side[ch] = x;
            sum += x * x;
        }
        square += average * (0.5 * sum - square);   // the shared capacitor: the mean of the two sides' squares
        const double detected = std::max (floorVolts, 10.0 * perDb * std::log10 (std::max (square, 1.0e-12) / zeroSquare));
        const double wanted = knee (offset - summing * detected);

        c39 += attack * (wanted - c39);
        c40 = std::min (c40 * (1.0 - release), c39);
        p2 += ((stageRest - p2) / (stageNear + stageFar) + (fixed - p2) / fixedOhms) / (stageFarad * rate);
        p2 = std::min (p2, settings.rms ? wanted : c40);
        fixed += (p2 - fixed) / (fixedOhms * fixedFarad * rate);
        fixed = std::min (fixed, p2 + (stageRest - p2) * stageNear / (stageNear + stageFar));   // two thirds of what is new, at once
        p14 = std::min (p14 * outBack, fixed);

        level += outSmoothing * (levelTarget - level);
        deepest = std::min (deepest, p14);
        const double gain = level * std::exp (toNepers * p14);
        for (double* x : side)
            *x = std::clamp (gain * *x, -swing, swing);
    }

    double cellVolts() const { return comp::toCell * p14; }
    // By how many decibels it has turned down at the most since this was last asked, as a negative number.
    double takeReductionDb() { return comp::toCell / comp::perDb * std::exchange (deepest, p14); }

    // The knee: volts behind the detector's summing amplifier in, volts behind the ratio's amplifier out. The amplifier pulls
    // current through the ratio pot and the diode, and in SOFT through 1 k beside the diode.
    double knee (double volts)
    {
        using namespace comp;
        const double all = -volts;
        double d = std::min (diode, all), amps = 0.0;
        for (int n = 0; n < 30; ++n)
        {
            const double e = diodeAmps * std::exp (d / diodeVolts), slope = 1.0 + load * (across + e / diodeVolts);
            amps = across * d + e - diodeAmps;
            const double by = (d + load * amps - all) / slope;
            if (n == 0 && std::abs (by) > 0.05)   // far off: from the lower of two values that lie above the answer
                d = all > 0.0 ? std::min (all, diodeVolts * std::log1p (all / (load * diodeAmps))) : all / (1.0 + load * across);
            else
                d -= by;
            if (std::abs (by) < 1.0e-7)
                break;
        }
        diode = d;
        return -ratioGain * share * (all - d);
    }

    // The ratio far over the threshold for the knob's place, 0 to 1. Right up it is a little past infinite: negative.
    static double ratioFor (double knob)
    {
        const double x = comp::ratioPot * std::clamp (knob, 0.0, 1.0);
        return 1.0 / (1.0 - comp::summing * comp::ratioGain * comp::toCell * x / (x + upper (knob)));
    }

    double offset = 0.0;   // volts from the threshold knob at the summing amplifier's output; the tests set it

private:
    static double upper (double knob)
    {
        const double r = comp::ratioPot * (1.0 - std::clamp (knob, 0.0, 1.0));
        return r * comp::ratioAcross / (r + comp::ratioAcross);
    }

    // The knob's place on the printed scale, taken as even in octaves, is its place between the least and the most its parts give.
    static double attackOhms (double ms) { return between (ms, comp::attackMs, comp::attackLeast, comp::attackPot); }
    static double releaseOhms (double ms) { return between (ms, comp::releaseMs, comp::releaseLeast, comp::releasePot); }
    static double between (double ms, const double (&printed)[2], double least, double pot)
    {
        const double place = std::log (std::clamp (ms, printed[0], printed[1]) / printed[0]) / std::log (printed[1] / printed[0]);
        return least * std::pow ((least + pot) / least, place);
    }

    double coef (double seconds) const { return 1.0 - std::exp (-1.0 / (seconds * rate)); }

    static constexpr double toNepers = comp::toCell / comp::perDb * 0.11512925464970229;
    const double zeroSquare = 0.6 * std::pow (10.0, comp::zeroDbu / 10.0);   // 0 dBu is 0.6 V squared

    double rate = 384000.0;
    Settings settings;
    double outSmoothing = 1.0, couple = 0.0, outBack = 0.0, load = 1.0, share = 0.0, across = 0.0, average = 1.0, attack = 1.0, release = 0.0;
    double level = 1.0, levelTarget = 1.0;
    double coupled[2] {}, square = 0.0, diode = 0.0, c39 = 0.0, c40 = 0.0, p2 = 0.0, fixed = 0.0, p14 = 0.0, deepest = 0.0;
};
}
