// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <cstdint>

namespace antiphase
{
// White noise, uniform, unit variance. A linear congruential generator is plenty for hiss.
struct WhiteNoise
{
    uint32_t seed = 0x9E3779B9u;

    double operator()()
    {
        seed = seed * 1664525u + 1013904223u;
        return ((double) seed / 4294967296.0 - 0.5) * 3.4641016151377544;
    }
};
}
