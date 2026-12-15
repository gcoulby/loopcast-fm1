/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The voice shell: the filter, the two envelopes and the LFO around whichever engine the channel uses. */
#include "dsp.h"
#include "engine.h"

#define VOICE_GAIN 0.22f

static const char *const L_FTYPE[] = {"LP", "BP", "HP"};
static const char *const L_LSHAPE[] = {"SIN", "TRI", "SQR", "SH"};
static const char *const L_LDEST[] = {"PITCH", "CUT", "TIMB", "AMP"};

const param_def COMMON_PARAMS[LC_NCOMMON] = {
    {"CUTOFF", 100, SPK_NUM, 0},     {"RESO", 100, SPK_NUM, 0},       {"TYPE", 2, SPK_ENUM, L_FTYPE},
    {"FENV", 100, SPK_BIP, 0},       {"KEYTRK", 100, SPK_NUM, 0},     {"ATK", 100, SPK_NUM, 0},
    {"DEC", 100, SPK_NUM, 0},        {"SUS", 100, SPK_NUM, 0},        {"REL", 100, SPK_NUM, 0},
    {"ATK", 100, SPK_NUM, 0},        {"DEC", 100, SPK_NUM, 0},        {"SUS", 100, SPK_NUM, 0},
    {"REL", 100, SPK_NUM, 0},        {"RATE", 100, SPK_NUM, 0},       {"DEPTH", 100, SPK_NUM, 0},
    {"SHAPE", 3, SPK_ENUM, L_LSHAPE}, {"DEST", 3, SPK_ENUM, L_LDEST},
};

const param_def *param_def_of(int engine, int idx)
{
    if (idx < 0 || idx >= LC_NP)
        return 0;
    if (idx < LC_NCOMMON)
        return &COMMON_PARAMS[idx];
    if (idx - LC_NCOMMON >= ENGINES[engine].nparam)
        return 0;
    return &ENGINES[engine].pdef[idx - LC_NCOMMON];
}

/* an envelope's time, t0 seconds at 0 and 2^span times that at 100, as a one-pole coefficient per sample */
static float time_coef(uint8_t v, float t0, float span)
{
    float t = t0 * dsp_exp2((float)v * 0.01f * span);
    return 1.0f / (1.0f + t * DSP_RATE * 0.33f);
}

void vox_compile(vox_comp *c, int engine, const uint8_t *in, const wt_bank *wt)
{
    uint8_t p[LC_NP];
    int i;
    for (i = 0; i < LC_NP; i++) {
        const param_def *d = param_def_of(engine, i);
        p[i] = d ? (in[i] > d->max ? d->max : in[i]) : 0;
    }
    c->engine = engine;
    c->ftype = p[P_FTYPE];
    c->lshape = p[P_LSHAPE];
    c->ldest = p[P_LDEST];
    c->cut_oct = 4.9069f + (float)p[P_CUTOFF] * 0.09f;           /* 30 Hz to about 15 kHz */
    c->k = 2.0f - (float)p[P_RESO] * 0.019f;
    c->fenv_oct = (float)((int)p[P_FENV] - 50) * 0.1f;           /* -5 .. +5 octaves */
    c->keytrk = (float)p[P_KEYTRK] * 0.01f;
    c->aa = time_coef(p[P_AA], 0.002f, 10.0f);
    c->ad = time_coef(p[P_AD], 0.01f, 9.2f);
    c->as = (float)p[P_AS] * 0.01f;
    c->ar = time_coef(p[P_AR], 0.01f, 9.2f);
    c->fa = time_coef(p[P_FA], 0.002f, 10.0f);
    c->fd = time_coef(p[P_FD], 0.01f, 9.2f);
    c->fs = (float)p[P_FS] * 0.01f;
    c->fr = time_coef(p[P_FR], 0.01f, 9.2f);
    c->lfo_inc = 0.1f * dsp_exp2((float)p[P_LRATE] * 0.076f) / DSP_RATE;
    c->ldepth = (float)p[P_LDEPTH] * 0.01f;
    ENGINES[engine].compile(&c->e, p + LC_NCOMMON, wt);
}

void vox_lfo_init(vox_lfo *l)
{
    l->phase = 0.0f;
    l->sh = 0.0f;
    l->cycle = 0;
}

HOT float vox_lfo_step(vox_lfo *l, const vox_comp *c, uint32_t len, uint32_t seed)
{
    float v, p = l->phase;
    switch (c->lshape) {
    case 0: v = dsp_sin(p); break;
    case 1: v = 1.0f - 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f); break;
    case 2: v = p < 0.5f ? 1.0f : -1.0f; break;
    default: v = l->sh; break;
    }
    l->phase += c->lfo_inc * (float)len;
    if (l->phase >= 1.0f) {
        l->phase -= 1.0f;
        l->cycle++;
        l->sh = (float)(dsp_rand(seed, 0x4C46u, 0u, l->cycle) >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
    return v;
}

void vox_voice_start(vox_voice *v, const vox_comp *c, int note, float vel, int fresh, uint32_t seed)
{
    if (fresh) {                             /* a stolen voice keeps its level, phase and filter: no click */
        v->aenv = v->fenv = 0.0f;
        v->ic1 = v->ic2 = 0.0f;
        ENGINES[c->engine].start(&v->e, note, seed);
    }
    v->note = note;
    v->vel = vel;
    v->inc = dsp_mtof((float)note) / DSP_RATE;
    v->astage = v->fstage = 1;
}

void vox_voice_release(vox_voice *v)
{
    v->astage = v->fstage = 4;
}

HOT int vox_voice_render(vox_voice *v, const vox_comp *c, float lfo, float *out, uint32_t n)
{
    float pitch = 1.0f, tmod = 0.0f, trem = 1.0f, cut = c->cut_oct + c->keytrk * (float)(v->note - 60) * (1.0f / 12.0f);
    float k = c->k, g, a1, a2, a3, inc, x, raw[32];
    uint32_t i;
    switch (c->ldest) {
    case 0: pitch = dsp_exp2(lfo * c->ldepth * (2.0f / 12.0f)); break;
    case 1: cut += lfo * c->ldepth * 4.0f; break;
    case 2: tmod = lfo * c->ldepth; break;
    default: trem = 1.0f - c->ldepth * 0.5f * (1.0f + lfo); break;
    }
    cut += c->fenv_oct * v->fenv;
    cut = cut < 4.4f ? 4.4f : cut > 14.1f ? 14.1f : cut;
    x = dsp_exp2(cut) * (0.5f / DSP_RATE);   /* the cutoff's angle, pi f / fs, in turns */
    g = dsp_sin(x) / dsp_sin(x + 0.25f);     /* tan */
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    inc = v->inc * pitch;
    inc = inc > 0.45f ? 0.45f : inc;
    ENGINES[c->engine].render(&v->e, &c->e, inc, tmod, v->fenv, raw, n);
    for (i = 0; i < n; i++) {
        float s = raw[i], v1, v2, v3, y;
        if (v->astage == 1) {
            v->aenv += (1.2f - v->aenv) * c->aa;
            if (v->aenv >= 1.0f) {
                v->aenv = 1.0f;
                v->astage = 2;
            }
        } else if (v->astage == 2) {
            v->aenv += (c->as - v->aenv) * c->ad;
        } else {
            v->aenv -= v->aenv * c->ar;
        }
        if (v->fstage == 1) {
            v->fenv += (1.2f - v->fenv) * c->fa;
            if (v->fenv >= 1.0f) {
                v->fenv = 1.0f;
                v->fstage = 2;
            }
        } else if (v->fstage == 2) {
            v->fenv += (c->fs - v->fenv) * c->fd;
        } else {
            v->fenv -= v->fenv * c->fr;
        }
        v3 = s - v->ic2;                     /* the state-variable filter (a zero-delay topology: stable at any cutoff) */
        v1 = a1 * v->ic1 + a2 * v3;
        v2 = v->ic2 + a2 * v->ic1 + a3 * v3;
        v->ic1 = 2.0f * v1 - v->ic1;
        v->ic2 = 2.0f * v2 - v->ic2;
        y = c->ftype == 0 ? v2 : c->ftype == 1 ? k * v1 : s - k * v1 - v2;
        out[i] += y * v->aenv * trem * v->vel * VOICE_GAIN;
    }
    if (v->ic1 < 1e-15f && v->ic1 > -1e-15f)    /* no denormals in the filter's memory */
        v->ic1 = 0.0f;
    if (v->ic2 < 1e-15f && v->ic2 > -1e-15f)
        v->ic2 = 0.0f;
    if (v->astage == 4)
        return v->aenv >= 1e-4f;
    return !(v->astage == 2 && c->as < 1e-4f && v->aenv < 1e-4f);   /* a plucked voice that has died away is free */
}
