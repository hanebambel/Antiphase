// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <algorithm>
#include <cmath>

namespace antiphase
{
// The last stage's gain: one for both sides. It drops the moment a sample would pass the ceiling, stays for 40 ms after
// the last time it was needed, so that a wave with one crest a cycle keeps its shape down to 25 Hz, and then lets go
// over 100 ms.
// It runs at the host's rate, behind the way down, whose filter would otherwise ring over the ceiling again. The
// clipper (Engine.h) ends in it too, for that ringing: a second cut here instead would fold back 30 dB more.
// ponytail: it does not look ahead, so the first peak of something loud is cut flat. Looking ahead costs latency for
// everybody, all the time. The release is fixed: a knob, if it is missed.
struct Limiter
{
    void prepare (double sampleRate)
    {
        hold = (int) std::ceil (0.04 * sampleRate);
        release = 1.0 - std::exp (-1.0 / (0.1 * sampleRate));
        reset();
    }

    void reset()
    {
        gain = 1.0;
        wait = 0;
    }

    // `peak` is the larger side's.
    double next (double peak, double ceiling)
    {
        const double need = peak > ceiling ? ceiling / peak : 1.0;
        if (need < 1.0 && need <= 1.01 * gain)   // still needed: samples do not hit every crest at its top
            wait = hold;
        else if (wait > 0)
            --wait;
        else
            gain = gain > 0.99999 ? 1.0 : gain + release * (1.0 - gain);
        return gain = std::min (gain, need);
    }

    double gain = 1.0;

private:
    double release = 1.0;
    int hold = 0, wait = 0;
};
}
