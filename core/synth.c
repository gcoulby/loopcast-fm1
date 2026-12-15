/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "synth.h"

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

float syn_sin(float cycles)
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

/* 2^x for the range notes need, by the exponent's bits and a short series */
static float exp2f_own(float x)
{
    int32_t whole = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)whole, p;
    union { float f; uint32_t u; } u;
    p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    u.f = p;
    u.u += (uint32_t)whole << 23;
    return u.f;
}

float syn_mtof(float note) { return 440.0f * exp2f_own((note - 69.0f) / 12.0f); }

uint32_t syn_rand(uint32_t seed, uint32_t id, uint32_t stream, uint32_t index)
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

void syn_init(syn_state *s)
{
    int i;
    if (!sin_ready)
        sin_fill();
    for (i = 0; i < SYN_VOICES; i++) {             /* (no memset: the device's core units are freestanding) */
        syn_voice z = {0.0f, 0.0f, 0.0f, 0.0f, 0u, -1};
        s->v[i] = z;
    }
    s->clock = 0;
    s->level = 0.5f;
}

void syn_note_on(syn_state *s, int note, float vel)
{
    syn_voice *v = 0;
    int i;
    for (i = 0; i < SYN_VOICES && !v; i++)          /* a free voice */
        if (s->v[i].note < 0)
            v = &s->v[i];
    if (!v) {                                       /* else the oldest */
        v = &s->v[0];
        for (i = 1; i < SYN_VOICES; i++)
            if (s->v[i].age < v->age)
                v = &s->v[i];
    }
    v->note = note;
    v->phase = 0.0f;
    v->inc = syn_mtof((float)note) / SYN_RATE;
    v->amp = vel;
    v->decay = 0.99995f;
    v->age = ++s->clock;
}

void syn_note_off(syn_state *s, int note)
{
    int i;
    for (i = 0; i < SYN_VOICES; i++)
        if (s->v[i].note == note)
            s->v[i].decay = 0.9995f;                /* release: a faster decay */
}

void syn_render(syn_state *s, float *l, float *r, uint32_t n)
{
    uint32_t k;
    int i;
    for (k = 0; k < n; k++)
        l[k] = r[k] = 0.0f;
    for (i = 0; i < SYN_VOICES; i++) {
        syn_voice *v = &s->v[i];
        if (v->note < 0)
            continue;
        for (k = 0; k < n; k++) {
            float x = syn_sin(v->phase) * v->amp * s->level;
            l[k] += x;
            r[k] += x;
            v->phase += v->inc;
            if (v->phase >= 1.0f)
                v->phase -= 1.0f;
            v->amp *= v->decay;
        }
        if (v->amp < 1e-4f)
            v->note = -1;
    }
}

int syn_active(const syn_state *s)
{
    int i, n = 0;
    for (i = 0; i < SYN_VOICES; i++)
        n += s->v[i].note >= 0;
    return n;
}
