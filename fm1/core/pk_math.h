/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the small maths the engine needs, single precision and without libm (the FM-1's audio path may
 * not call it). Accurate to a few parts in 10^7 over the ranges the engine uses. */
#ifndef GLYPHBOX_POCKET_MATH_H
#define GLYPHBOX_POCKET_MATH_H

#include <stdint.h>

#define PK_PI 3.14159265358979f

static inline float pk_floorf(float x)
{
    const float t = (float)(int32_t)x;
    return t > x ? t - 1.0f : t;
}

static inline float pk_roundf(float x) { return x >= 0.0f ? pk_floorf(x + 0.5f) : -pk_floorf(-x + 0.5f); }

/* 2^x, |x| < 126: the integer part by the exponent bits, the fraction by a polynomial (rel. error < 2e-7). */
static inline float pk_exp2f(float x)
{
    const float fl = pk_floorf(x);
    const float f = x - fl;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022650f + f * (0.05550411f + f * (0.00961813f +
                     f * (0.00133336f + f * (0.00015404f + f * 0.00001525f))))));
    union { float f; uint32_t u; } b;
    b.u = (uint32_t)((int32_t)fl + 127) << 23;
    return p * b.f;
}

static inline float pk_expf(float x) { return pk_exp2f(x * 1.44269504f); }

/* sqrt(x), x >= 0: the exponent halved, then Newton (rel. error < 1e-6) */
static inline float pk_sqrtf(float x)
{
    if (x <= 0.0f)
        return 0.0f;
    union { float f; uint32_t u; } b;
    b.f = x;
    b.u = (b.u >> 1) + 0x1FBD1DF5u;
    b.f = 0.5f * (b.f + x / b.f);
    b.f = 0.5f * (b.f + x / b.f);
    return 0.5f * (b.f + x / b.f);
}

/* log2(x), x > 0 (for the screens' scales: abs. error < 1e-4) */
static inline float pk_log2f(float x)
{
    union { float f; uint32_t u; } b;
    b.f = x;
    const float e = (float)((int32_t)((b.u >> 23) & 0xFFu) - 127);
    b.u = (b.u & 0x007FFFFFu) | 0x3F800000u;          /* the mantissa, 1 .. 2 */
    const float m = b.f, t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    /* ln(m) = 2 atanh(t) */
    const float ln = 2.0f * t * (1.0f + t2 * (1.0f / 3.0f + t2 * (1.0f / 5.0f + t2 * (1.0f / 7.0f + t2 / 9.0f))));
    return e + ln * 1.44269504f;
}

/* sin(x), |x| <= pi / 2 (a Taylor series to x^13) */
static inline float pk_sin_quarter(float x)
{
    const float x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f *
           (1.0f - x2 / 110.0f * (1.0f - x2 / 156.0f))))));
}

/* sin(2 pi p), p a fraction of a turn (any value) */
static inline float pk_sin_turnf(float p)
{
    p -= pk_floorf(p);
    if (p < 0.25f)
        return pk_sin_quarter(2.0f * PK_PI * p);
    if (p < 0.75f)
        return pk_sin_quarter(2.0f * PK_PI * (0.5f - p));
    return pk_sin_quarter(2.0f * PK_PI * (p - 1.0f));
}

/* tan(x), 0 <= x < pi / 2 */
static inline float pk_tanf(float x)
{
    const float s = pk_sin_quarter(x), c = pk_sin_quarter(0.5f * PK_PI - x);
    return s / c;
}

/* tanh(x) */
static inline float pk_tanhf(float x)
{
    if (x > 9.0f)
        return 1.0f;
    if (x < -9.0f)
        return -1.0f;
    const float e = pk_expf(2.0f * x);
    return (e - 1.0f) / (e + 1.0f);
}

#endif
