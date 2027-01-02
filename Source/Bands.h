// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include "Pair.h"
#include <algorithm>
#include <cmath>

namespace antiphase
{
// Sixteen fixed bands, each with a slider and a gate. The gates are a window that moves along the bands, and with the transfer on each
// one also follows how loud the band beside it is. Values from the unit's drawings (B2960-1 to -3). The tags mean what they mean in
// Circuit.h; here PRINTED is those sheets.
namespace bands
{
inline constexpr int count = 16;

// Fifteen bands are three band-pass stages in a row, one op-amp each. The frequency is PRINTED, each has a trimmer to put it there.
// DERIVED from the printed resistors and capacitors, with op-amps of 1 MHz as drawn: how sharp a stage is, and its gain at the top
// (spice/bands_small.cir). The 17 kHz stage's 300 k is not beyond doubt: 330 k would make the last band 0.8 dB louder.
struct Stage { double hz, q, gain; };
inline constexpr Stage stages[count - 1][3] = {
    { { 105, 9.66, 2.363 }, { 185, 10.70, 13.000 }, { 138, 4.84, 3.100 } },
    { { 210, 13.57, 2.583 }, { 295, 13.98, 8.718 }, { 245, 6.83, 1.970 } },
    { { 310, 14.74, 2.778 }, { 415, 15.85, 7.999 }, { 355, 7.40, 2.564 } },
    { { 450, 17.23, 2.727 }, { 545, 17.80, 7.499 }, { 490, 6.82, 1.333 } },
    { { 580, 18.99, 3.124 }, { 690, 18.67, 6.248 }, { 630, 9.01, 1.648 } },
    { { 730, 19.81, 3.124 }, { 870, 18.96, 5.997 }, { 790, 8.30, 1.650 } },
    { { 920, 21.15, 3.407 }, { 1080, 19.94, 5.995 }, { 1000, 7.65, 1.463 } },
    { { 1160, 22.40, 3.121 }, { 1360, 22.40, 7.487 }, { 1250, 8.76, 1.625 } },
    { { 1460, 19.15, 2.496 }, { 1730, 19.08, 7.485 }, { 1600, 7.25, 1.500 } },
    { { 1850, 20.59, 3.400 }, { 2200, 19.77, 6.570 }, { 2000, 6.67, 1.617 } },
    { { 2360, 22.00, 4.071 }, { 2880, 22.88, 8.178 }, { 2600, 8.83, 1.565 } },
    { { 3100, 15.99, 2.765 }, { 4100, 18.03, 11.279 }, { 3550, 6.94, 1.913 } },
    { { 4500, 16.05, 3.303 }, { 6100, 19.01, 11.136 }, { 5200, 6.92, 1.910 } },
    { { 6700, 17.32, 4.054 }, { 9700, 26.96, 12.740 }, { 8000, 7.38, 2.484 } },
    { { 10600, 13.84, 2.846 }, { 17000, 26.51, 13.799 }, { 13200, 5.85, 2.771 } } };
inline constexpr double hz[count] = { 50, 150, 250, 350, 500, 630, 800, 1000, 1300, 1600, 2000, 2600, 3500, 5000, 8000, 12000 };   // PRINTED on the panel, but for the first and the last, "under 100" and "over 10 k"

// The lowest band has a circuit of its own. DERIVED: the corners of the whole of it, in Hz. A zero and a pole at 7.6 Hz that make up for
// each other are left out.
inline constexpr double lowPole[4] = { 2.27, 53.05, 59.82, 186.45 }, lowZero[2] = { 330.9, 2168.7 }, lowHz = 83.70, lowQ = 2.553, lowGain = 3.158;

inline constexpr double inGain = 150.0 / 184.7;                                   // PRINTED  180 k and 4.7 k, 150 k back
inline constexpr double inHz = 1.0 / (2.0 * 3.141592653589793 * 0.18e-6 * 184.7e3);   // PRINTED  0.18 uF
inline constexpr double swing = 13.5;                                              // ASSUMED  where the op-amps stop at 15 V
inline constexpr double sumGain = 0.532;                                           // DERIVED  all sliders at 0 dB as loud as what comes in, averaged over the octaves. The drawn sliders and adders make the same within 0.2 dB
inline constexpr double leastDb = -36.0, mostDb = 6.0;                             // the top PRINTED; the bottom is off

// The follower: its two capacitors per band, and where the first one drains to.
inline constexpr double held[count] = { 1.0e-6, 0.27e-6, 0.18e-6, 0.18e-6, 0.1e-6, 0.1e-6, 0.068e-6, 0.068e-6, 0.047e-6, 0.047e-6, 0.033e-6, 0.033e-6, 0.022e-6, 0.022e-6, 0.015e-6, 0.015e-6 };   // PRINTED
inline constexpr double smoothed[count] = { 0.047e-6, 0.022e-6, 0.015e-6, 0.01e-6, 6.8e-9, 6.8e-9, 6.8e-9, 6.8e-9, 5.6e-9, 5.6e-9, 5.6e-9, 5.6e-9, 4.7e-9, 4.7e-9, 4.7e-9, 4.7e-9 };   // PRINTED
inline constexpr double chargeOhms = 1.0e3, smoothOhms = 1.0e6, drainOhms[2] = { 1.2e6, 1.0e6 };   // PRINTED  the two bands of a card differ
inline constexpr double followerGain = 4.9;                                        // PRINTED  39 k over 10 k
inline constexpr double tapOhms = 22.0e3, endOhms = 4.7e3;                         // PRINTED  between the cards' drains, and behind either end

// The window: two control voltages against two thresholds per band, half a volt from band to band.
inline constexpr double span = 1.0e6 / 114.7e3;                                    // PRINTED  10 V through 114.7 k, 100 k back
inline constexpr double rest = -0.3;                                               // PRINTED  "from about -.3 V": with the window right open
inline constexpr double edgeStart = 0.05, edge = 0.75;                             // DERIVED  from shut to open, in volts (spice/bands_window.cir)
inline constexpr double followerFull = 9.06;                                       // DERIVED  the follower's volts that open a gate as far as the window does: 33 k against what 27 k then carries
inline constexpr double eager = 4.0;                                               // not in the unit: that much more, 12 dB. Music leaves each band 20 to 30 dB under what opens a gate there, and the block has no knob for the level it is fed
}

// What the sheet calls a filter card, sixteen bands at once for both sides.
struct BandFilters
{
    void prepare (double rate)
    {
        using namespace bands;
        const double turn = 2.0 * 3.141592653589793;
        const auto section = [rate] (Section& to, double n2, double n1, double n0, double d1, double d0)   // of s, in radians a second
        {
            const double k = 2.0 * rate, over = 1.0 / (k * k + d1 * k + d0);
            to.b0 = (n2 * k * k + n1 * k + n0) * over, to.b1 = 2.0 * (n0 - n2 * k * k) * over, to.b2 = (n2 * k * k - n1 * k + n0) * over;
            to.a1 = 2.0 * (d0 - k * k) * over, to.a2 = (k * k - d1 * k + d0) * over;
        };
        const double p[4] = { turn * lowPole[0], turn * lowPole[1], turn * lowPole[2], turn * lowPole[3] }, w = turn * lowHz, z[2] = { turn * lowZero[0], turn * lowZero[1] };
        section (all[0][0], 0.0, lowGain * p[1], 0.0, p[0] + p[1], p[0] * p[1]);
        section (all[0][1], w * w / (z[0] * z[1]), w * w * (1.0 / z[0] + 1.0 / z[1]), w * w, w / lowQ, w * w);
        section (all[0][2], 0.0, 0.0, p[2] * p[3], p[2] + p[3], p[2] * p[3]);
        for (int b = 1; b < count; ++b)
            for (int k = 0; k < 3; ++k)
            {
                const auto& stage = stages[b - 1][k];
                const double at = 2.0 * rate * std::tan (0.5 * turn * stage.hz / rate);   // so that it lands there
                section (all[b][k], 0.0, -stage.gain * at / stage.q, 0.0, at / stage.q, at * at);
            }
        const double in = std::tan (0.5 * turn * inHz / rate);
        pass = inGain / (1.0 + in);
        pole = (1.0 - in) / (1.0 + in);
        reset();
    }

    void reset()
    {
        for (auto& band : all)
            for (auto& section : band)
                section.s1 = section.s2 = Pair {};
        before = high = Pair {};
    }

    [[gnu::always_inline]] void process (Pair in, Pair (&out)[bands::count])
    {
        high = pass * (before - in) + pole * high;   // turned over
        before = in;
        for (int b = 0; b < bands::count; ++b)
        {
            Pair x = high;
            for (auto& s : all[b])
            {
                const Pair y = s.b0 * x + s.s1;
                s.s1 = s.b1 * x - s.a1 * y + s.s2;
                s.s2 = s.b2 * x - s.a2 * y;
                x = y;
            }
            out[b] = x;
        }
    }

    struct Section { double b0, b1, b2, a1, a2; Pair s1, s2; };
    Section all[bands::count][3] {};
    Pair before {}, high {};
    double pass = 1.0, pole = 0.0;
};

// How loud one band is: its peaks charge a capacitor, which drains through a resistor; another one smooths that.
struct BandFollower
{
    // `decay` 0 short, 1 medium, 2 long: the line it drains to lies at -15 V, at 0, or from 0 under the lowest bands to -15 V under the highest.
    void set (int band, int decay, double rate)
    {
        using namespace bands;
        const double along = (endOhms + band / 2 * tapOhms) / (2.0 * endOhms + 7.0 * tapOhms);
        drain = decay == 2 ? 0.0 : decay == 0 ? -15.0 : -15.0 * along;
        charge = 1.0 / (rate * chargeOhms * held[band]);
        leak = 1.0 / (rate * drainOhms[band % 2] * held[band]);
        on = 1.0 / (rate * smoothOhms * held[band]);
        settle = 1.0 / (rate * smoothOhms * smoothed[band]);
    }

    [[gnu::always_inline]] void process (Pair x)
    {
        const Pair across = peak - smooth;
        peak += within (x - peak, 0.0, 1.0e3) < charge * (bands::swing - 0.6 - peak) ? within (x - peak, 0.0, 1.0e3) : charge * (bands::swing - 0.6 - peak);
        peak -= leak * (peak - drain) + on * across;
        smooth += settle * across;
    }

    Pair volts() const { return within (bands::followerGain * smooth, 0.0, bands::swing); }

    Pair peak {}, smooth {};
    double drain = 0.0, charge = 0.0, leak = 0.0, on = 0.0, settle = 0.0;
};

struct BandSettings
{
    double levelDb[bands::count] {};
    double place = 0.5, width = 1.0;   // where the window stands and how wide it is, 0 to 1 of their knobs
    int transfer = 0, decay = 1;       // 0 off, 1 each even band follows the odd one below it, 2 the other way round, 3 both; 0 short, 1 medium, 2 long
    double sweep = 0.0, speedHz = 0.2; // how far the window travels about its place, and how often. Not in the unit
    int split = 0;                     // 1 odd bands left and even ones right, as from the unit's two outputs; 2 the window the other way on the right, not in the unit
    double mix = 1.0;                  // not in the unit
};

// Bands count from 1 in these words, from 0 in the code.
// There the sliders and the gates are two ways out; here a band goes through both. There the followers add to the window; here they open what
// it lets through and never more than it, or nothing would be heard of them while it is wide. ponytail: the low-pass behind each gate (C7) is left out, 0.8 to
// 1.7 dB in the middle of a band; and so are the two treble knobs for speech.
struct Bands
{
    static constexpr double fullScaleVolts = 5.0;   // ASSUMED  a full-scale sine where a band is loudest about reaches the op-amps' ends: 8 to 15 V from band to band

    void prepare (double internalRate)
    {
        rate = internalRate;
        filters.prepare (rate);
        const double step = every / rate;
        quick = 1.0 - std::exp (-step / 0.001);    // what the gates' capacitors do, C23 and C9
        comeStep = 1.0 / (0.005 * rate);
        slow = 1.0 - std::exp (-step / 0.005);     // not in the unit: keeps sliders and switches from clicking
        for (int b = 0; b < bands::count; ++b)
            followers[b].set (b, now.decay, rate);
        set (now);
        reset();
    }

    void set (const BandSettings& s)
    {
        for (int b = 0; b < bands::count; ++b)
        {
            level[b] = s.levelDb[b] <= bands::leastDb ? 0.0 : std::pow (10.0, s.levelDb[b] / 20.0);
            if (s.decay != now.decay)
                followers[b].set (b, s.decay, rate);
        }
        now = s;
    }

    void reset()
    {
        filters.reset();
        for (auto& f : followers)
            f.peak = f.smooth = Pair {};
        phase = 0.0;
        left = 0;
        jump = true;
        came = 1.0;
    }

    // From rest in the middle of a sound: what the filters are fed rises over 5 ms, or the edge would ring in all of them.
    void start()
    {
        reset();
        came = 0.0;
    }

    // The band in the middle of the window, and where the knob has to be for a narrow one: both from 0.
    static double middle (double place, double width = 0.0) { return 7.5 + bands::span * (1.0 - width) * (2.0 * place - 1.0); }
    static double placeFor (double band) { return 0.5 + 0.5 * (band - 7.5) / bands::span; }

    // How far the higher of the two control voltages is under its threshold, and how far that opens the gate.
    static double under (int band, double place, double width)
    {
        const double low = bands::span * place * (1.0 - width) + bands::rest * width, high = bands::span * (1.0 - place) * (1.0 - width) + bands::rest * width;
        return std::min (8.0 - 0.5 * band - high, 0.5 + 0.5 * band - low);
    }
    static double openAt (double volts) { return std::clamp ((volts - bands::edgeStart) / bands::edge, 0.0, 1.0); }

    // Full scale in and out.
    void process (double& l, double& r)
    {
        using namespace bands;
        if (left == 0)
            advance();
        --left;
        came = std::min (1.0, came + comeStep);
        joined += joinStep;
        const Pair in = within (came * fullScaleVolts * Pair { l, r }, -15.0, 15.0), middle = both (0.5 * (in[0] + in[1]));
        Pair out[count], sum {};
        filters.process (in + joined * (middle - in), out);
        for (int b = 0; b < count; ++b)
        {
            const Pair x = within (out[b], -swing, swing);
            gain[b] += gainStep[b];
            sum += gain[b] * x;
            out[b] = x;
        }
        if (listening)
            for (int b = 0; b < count; ++b)
                followers[b].process (out[b]);
        wet += wetStep;
        const Pair heard = (sumGain / fullScaleVolts) * sum;
        l += wet * (heard[0] - l);
        r += wet * (heard[1] - r);
    }

    // For the panel: how far each gate of a side is open, the sliders left out.
    double open (int side, int band) const { return gate[band][side]; }

private:
    void advance()
    {
        using namespace bands;
        left = every;
        const auto glide = [this] (double& value, double goal, double part) { value += (jump ? 1.0 : part) * (goal - value); };
        phase += every * now.speedHz / rate;
        phase -= std::floor (phase);
        const double away = 0.5 * now.sweep * std::sin (2.0 * 3.141592653589793 * phase);
        const double place[2] = { std::clamp (now.place + away, 0.0, 1.0), std::clamp (now.place + (now.split == 2 ? -away : away), 0.0, 1.0) };
        bool any = now.transfer != 0;
        for (int b = 0; b < count; ++b)
        {
            const bool follows = b % 2 == 1 ? (now.transfer & 1) != 0 : (now.transfer & 2) != 0;
            glide (plain[b], now.transfer == 0 ? 1.0 : 0.0, slow);
            glide (led[b], follows ? 1.0 : 0.0, slow);
            any = any || led[b] > 1.0e-4;
        }
        if (any && ! listening)
            for (auto& f : followers)
                f.peak = f.smooth = Pair {};
        listening = any;
        for (int b = 0; b < count; ++b)
        {
            const Pair beside = within (followers[b ^ 1].volts() * (eager / followerFull), 0.0, 1.0);
            glide (slider[b], level[b], slow);
            Pair goal {};
            for (int side = 0; side < 2; ++side)
            {
                glide (window[b][side], openAt (under (b, place[side], now.width)), quick);
                glide (side_[b][side], now.split == 1 && b % 2 != side ? 0.0 : 1.0, slow);
                gate[b][side] = window[b][side] * (plain[b] + led[b] * beside[side]);
                goal[side] = gate[b][side] * slider[b] * side_[b][side];
            }
            if (jump)
                gain[b] = goal;
            gainStep[b] = (goal - gain[b]) * (1.0 / every);
        }
        ramp (joined, joinStep, joinGoal, now.split == 1 ? 1.0 : 0.0);
        ramp (wet, wetStep, wetGoal, now.mix);
        jump = false;
    }

    void ramp (double& value, double& step, double& goal, double target)
    {
        value = jump ? target : goal;   // where the last ramp was to end, to the last bit
        goal = jump || std::abs (target - value) < 1.0e-9 ? target : value + slow * (target - value);
        step = (goal - value) / every;
    }

    static constexpr int every = 32;   // samples between two looks at what moves slowly; a straight line between
    BandFilters filters;
    BandFollower followers[bands::count];
    BandSettings now;
    Pair gain[bands::count] {}, gainStep[bands::count] {};
    double window[bands::count][2] {}, side_[bands::count][2] {}, gate[bands::count][2] {}, slider[bands::count] {}, plain[bands::count] {}, led[bands::count] {}, level[bands::count] {};
    double joined = 0.0, joinStep = 0.0, joinGoal = 0.0, wet = 1.0, wetStep = 0.0, wetGoal = 1.0;
    double came = 1.0, comeStep = 1.0;
    double rate = 384000.0, quick = 1.0, slow = 1.0, phase = 0.0;
    int left = 0;
    bool listening = false, jump = true;
};
}
