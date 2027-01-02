// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 hanebambel
#pragma once
#include <cmath>
#if ANTIPHASE_NEON   // one instruction where a comparison and a choice take two. Off unless a build asks for it: with -ffp-contract=fast the last bit can move
 #include <arm_neon.h>
#endif

namespace antiphase
{
// Left and right in one register, for a circuit that waits for itself: the compiler (clang or gcc) then works on both at once, which
// left to itself it does not see. A comparison gives a Mask, all bits set where it holds; `mask ? a : b` picks side by side.
typedef double Pair __attribute__ ((vector_size (16)));
typedef decltype (Pair {} < Pair {}) Mask;

inline Pair both (double x) { return { x, x }; }

// a * b + c, rounded once where the processor does that in one step; elsewhere it would be a slow call.
inline Pair fused (Pair a, Pair b, Pair c)
{
#if defined(__aarch64__)
    return __builtin_elementwise_fma (a, b, c);
#else
    return a * b + c;
#endif
}

inline bool any (Mask m) { return (m[0] | m[1]) != 0; }
inline bool any (bool one) { return one; }   // for what is written for one side or both
inline bool all (Mask m) { return (m[0] & m[1]) != 0; }
#if ANTIPHASE_NEON
inline Pair magnitude (Pair x) { return (Pair) vabsq_f64 ((float64x2_t) x); }
#else
inline Pair magnitude (Pair x) { return x < 0.0 ? -x : x; }
#endif
inline Pair least (Pair a, Pair b) { return a < b ? a : b; }
inline Pair greatest (Pair a, Pair b) { return a > b ? a : b; }
inline Pair within (Pair x, double low, double high)   // what is no number stays that
{
#if ANTIPHASE_NEON
    return (Pair) vmaxq_f64 (vminq_f64 ((float64x2_t) x, vdupq_n_f64 (high)), vdupq_n_f64 (low));
#else
    x = x > high ? both (high) : x;
    return x < low ? both (low) : x;
#endif
}
#if ANTIPHASE_NEON
inline Pair root (Pair x) { return (Pair) vsqrtq_f64 ((float64x2_t) x); }
#else
inline Pair root (Pair x) { return { std::sqrt (x[0]), std::sqrt (x[1]) }; }
#endif

// Both split off the power of two and leave a series the rest. exp: within 3e-10 of the function as a share of it; past the 700th
// power it stays where it is. log: within 2e-11, for what is above 0 and not vanishingly small.
inline Pair exp (Pair x)
{
    const Pair turns = within (x, -700.0, 700.0) * 1.4426950408889634;
#if ANTIPHASE_NEON
    const float64x2_t round = vrndaq_f64 ((float64x2_t) turns);
    const Mask whole = (Mask) vcvtq_s64_f64 (round);
    const Pair f = (turns - (Pair) round) * 0.6931471805599453, f2 = f * f, f4 = f2 * f2;
#else
    const Mask whole = __builtin_convertvector (turns + (turns < 0.0 ? both (-0.5) : both (0.5)), Mask);
    const Pair f = (turns - __builtin_convertvector (whole, Pair)) * 0.6931471805599453, f2 = f * f, f4 = f2 * f2;
#endif
    const Pair series = (1.0 + f) + f2 * (1.0 / 2.0 + f * (1.0 / 6.0)) + f4 * ((1.0 / 24.0 + f * (1.0 / 120.0)) + f2 * (1.0 / 720.0 + f * (1.0 / 5040.0)) + f4 * (1.0 / 40320.0));
    return series * (Pair) ((whole + 1023) << 52);
}

inline Pair log (Pair x)
{
    const Mask bits = (Mask) x, whole = (bits - 0x3FE6A09E667F3BCDll) >> 52;   // from the root of a half: the rest lies between it and the root of two
    const Pair m = (Pair) (bits - (whole << 52)), s = (m - 1.0) / (m + 1.0), q = s * s, q2 = q * q;
    return __builtin_convertvector (whole, Pair) * 0.6931471805599453
         + 2.0 * s * ((1.0 + q * (1.0 / 3.0)) + q2 * ((1.0 / 5.0 + q * (1.0 / 7.0)) + q2 * (1.0 / 9.0 + q * (1.0 / 11.0))));
}
}
