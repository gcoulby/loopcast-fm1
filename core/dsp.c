/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "dsp.h"

#define TAB 1024
static float sin_tab[TAB + 1];
static int sin_ready;

/* the table from a recurrence (no libm): a rotation by 2 pi / TAB, renormalised every step */
static void sin_fill(void)
{
    const float c = 0.99998117528260111f, s = 0.00613588464915447536f;   /* cos and sin of 2 pi / 1024 */
    float x = 1.0f, y = 0.0f;
    int i;
    for (i = 0; i <= TAB; i++) {
        float nx, m;
        sin_tab[i] = y;
        nx = x * c - y * s;
        y = x * s + y * c;
        x = nx;
        m = 1.5f - 0.5f * (x * x + y * y);   /* one Newton step towards length 1 */
        x *= m;
        y *= m;
    }
    sin_ready = 1;
}

float dsp_sin(float cycles)
{
    float p = cycles - (float)(int32_t)cycles, f;
    int i;
    if (p < 0.0f)
        p += 1.0f;
    if (p >= 1.0f)                                  /* a tiny negative phase rounds up to 1 */
        p = 0.0f;
    p *= (float)TAB;
    i = (int)p;
    f = p - (float)i;
    return sin_tab[i] + (sin_tab[i + 1] - sin_tab[i]) * f;
}

/* 2^x for |x| up to about 100, by the exponent's bits and a short series */
float dsp_exp2(float x)
{
    int32_t whole = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)whole, p;
    union { float f; uint32_t u; } u;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * (0.0013334f + f * 0.0001540f)))));
    u.f = p;
    u.u += (uint32_t)whole << 23;
    return u.f;
}

float dsp_mtof(float note) { return 440.0f * dsp_exp2((note - 69.0f) / 12.0f); }

uint32_t dsp_rand(uint32_t seed, uint32_t id, uint32_t stream, uint32_t index)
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

void dsp_init(void)
{
    if (!sin_ready)
        sin_fill();
}
