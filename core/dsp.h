/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The core's maths: plain C99, no FM-1 and no OS, so it compiles for the device and natively for the host tests.
 * Single-precision floats only (the AC79 has no double FPU), no libm (its own sine and exponential), no allocation,
 * and the same output for the same input every time (randomness from a counter-based hash). */
#ifndef DSP_H
#define DSP_H

#include <stdint.h>

#define DSP_RATE 44100.0f            /* fm1-base renders at 44.1 kHz */

/* HOT puts a function in RAM, out of the flash cache's way (app/hot.h defines it for the build; the native tests run it from
 * memory like any code). DSP_INL is for the helpers a HOT function uses: they are compiled into it, since RAM code may not
 * call the flash. */
#ifndef HOT
#define HOT
#endif
/* FAR(fn): a call into HOT code from the flash goes through a pointer, which the device's linker needs */
#ifndef FAR
#define FAR(fn) (&(fn))
#endif
#define DSP_INL static inline __attribute__((always_inline))

#define DSP_TAB 1024
extern float dsp_sin_tab[DSP_TAB + 1];

void dsp_init(void);                 /* fills the sine table: call once before any other core call */

DSP_INL float dsp_sin(float cycles)  /* sin(2 pi x), from a table: no libm */
{
    float p = cycles - (float)(int32_t)cycles, f;
    int i;
    if (p < 0.0f)
        p += 1.0f;
    if (p >= 1.0f)                                  /* a tiny negative phase rounds up to 1 */
        p = 0.0f;
    p *= (float)DSP_TAB;
    i = (int)p;
    f = p - (float)i;
    return dsp_sin_tab[i] + (dsp_sin_tab[i + 1] - dsp_sin_tab[i]) * f;
}

/* 2^x for |x| up to about 100, by the exponent's bits and a short series */
DSP_INL float dsp_exp2(float x)
{
    int32_t whole = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)whole, p;
    union { float f; uint32_t u; } u;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * (0.0013334f + f * 0.0001540f)))));
    u.f = p;
    u.u += (uint32_t)whole << 23;
    return u.f;
}

DSP_INL float dsp_mtof(float note) { return 440.0f * dsp_exp2((note - 69.0f) / 12.0f); }   /* MIDI note to Hz */

DSP_INL uint32_t dsp_rand(uint32_t seed, uint32_t id, uint32_t stream, uint32_t index)   /* stateless, counter-based */
{
    uint32_t h = seed ^ 0x9E3779B9u;
    uint32_t k[3] = {id, stream, index};
    int i;
    for (i = 0; i < 3; i++) {
        h ^= k[i] + 0x7F4A7C15u + (h << 6) + (h >> 2);
        h ^= h >> 16;
        h *= 0x85EBCA6Bu;
        h ^= h >> 13;
        h *= 0xC2B2AE35u;
        h ^= h >> 16;
    }
    return h;
}

#endif
