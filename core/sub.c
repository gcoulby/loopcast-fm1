/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "sub.h"

#include "dsp.h"

#define VOICE_GAIN 0.22f

static const char *const L_WAVE[] = {"SAW", "SQR", "TRI", "SINE"};
static const char *const L_FTYPE[] = {"LP", "BP", "HP"};
static const char *const L_LSHAPE[] = {"SIN", "TRI", "SQR", "SH"};
static const char *const L_LDEST[] = {"PITCH", "CUT", "PW", "AMP"};

const sub_param_def SUB_PARAMS[SUB_NPARAM] = {
    {"WAVE1", 3, SPK_ENUM, L_WAVE}, {"WAVE2", 3, SPK_ENUM, L_WAVE}, {"DETUNE", 100, SPK_BIP, 0},
    {"MIX", 100, SPK_NUM, 0},       {"SUB", 100, SPK_NUM, 0},       {"PW", 100, SPK_NUM, 0},
    {"CUTOFF", 100, SPK_NUM, 0},    {"RESO", 100, SPK_NUM, 0},      {"TYPE", 2, SPK_ENUM, L_FTYPE},
    {"FENV", 100, SPK_BIP, 0},      {"KEYTRK", 100, SPK_NUM, 0},    {"ATK", 100, SPK_NUM, 0},
    {"DEC", 100, SPK_NUM, 0},       {"SUS", 100, SPK_NUM, 0},       {"REL", 100, SPK_NUM, 0},
    {"ATK", 100, SPK_NUM, 0},       {"DEC", 100, SPK_NUM, 0},       {"SUS", 100, SPK_NUM, 0},
    {"REL", 100, SPK_NUM, 0},       {"RATE", 100, SPK_NUM, 0},      {"DEPTH", 100, SPK_NUM, 0},
    {"SHAPE", 3, SPK_ENUM, L_LSHAPE}, {"DEST", 3, SPK_ENUM, L_LDEST},
};

/*                   W1 W2 DET MIX SUB PW  CUT RES TY FENV KEY  AA AD AS AR  FA FD FS FR  LR LD LS LD */
const sub_preset SUB_PRESETS[SUB_NPRESET] = {
    {"PAD",     {0, 0, 58, 70, 20, 50, 42, 15, 0, 60, 40, 55, 50, 80, 60, 60, 60, 50, 60, 25, 20, 1, 1}},
    {"SUB BASS", {1, 0, 52, 15, 80, 50, 30, 25, 0, 75, 20, 2, 40, 70, 20, 0, 35, 20, 20, 0, 0, 0, 0}},
    {"PLUCK",   {0, 0, 55, 50, 0, 50, 25, 30, 0, 85, 50, 0, 38, 0, 25, 0, 32, 0, 25, 0, 0, 0, 0}},
    {"LEAD",    {0, 1, 52, 60, 15, 40, 60, 20, 0, 65, 60, 5, 40, 75, 25, 5, 40, 60, 30, 45, 15, 0, 0}},
    {"KEYS",    {2, 3, 52, 50, 0, 50, 55, 10, 0, 70, 50, 0, 55, 35, 40, 0, 40, 30, 40, 0, 0, 0, 0}},
    {"STRINGS", {0, 0, 60, 80, 0, 50, 50, 5, 0, 55, 30, 60, 50, 85, 65, 60, 50, 70, 60, 30, 25, 0, 0}},
    {"WOBBLE",  {0, 0, 54, 40, 50, 50, 30, 55, 0, 50, 20, 2, 40, 80, 25, 0, 40, 60, 30, 40, 70, 1, 1}},
    {"ACID",    {0, 0, 50, 0, 0, 50, 25, 70, 0, 90, 10, 0, 30, 30, 15, 0, 30, 0, 15, 0, 0, 0, 0}},
};

/* an envelope's time, t0 seconds at 0 and 2^span times that at 100, as a one-pole coefficient per sample */
static float time_coef(uint8_t v, float t0, float span)
{
    float t = t0 * dsp_exp2((float)v * 0.01f * span);
    return 1.0f / (1.0f + t * DSP_RATE * 0.33f);
}

void sub_compile(sub_comp *c, const uint8_t *in)
{
    uint8_t p[SUB_NPARAM];
    int i;
    for (i = 0; i < SUB_NPARAM; i++)
        p[i] = in[i] > SUB_PARAMS[i].max ? SUB_PARAMS[i].max : in[i];
    c->wave1 = p[P_WAVE1];
    c->wave2 = p[P_WAVE2];
    c->ftype = p[P_FTYPE];
    c->lshape = p[P_LSHAPE];
    c->ldest = p[P_LDEST];
    c->det = dsp_exp2((float)((int)p[P_DETUNE] - 50) * (1.0f / 1200.0f));
    c->mix = (float)p[P_MIX] * 0.01f;
    c->sub = (float)p[P_SUB] * 0.01f;
    c->pw = 0.05f + 0.9f * (float)p[P_PW] * 0.01f;
    c->norm = 1.0f / (1.0f + 0.6f * (c->mix + c->sub));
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
}

void sub_lfo_init(sub_lfo *l)
{
    l->phase = 0.0f;
    l->sh = 0.0f;
    l->cycle = 0;
}

float sub_lfo_step(sub_lfo *l, const sub_comp *c, uint32_t len, uint32_t seed)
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

static float blep(float t, float dt)         /* the band-limiting correction at a step */
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static float osc(int wave, float p, float dt, float pw)
{
    switch (wave) {
    case 0:
        return 2.0f * p - 1.0f - blep(p, dt);
    case 1: {
        float q = p - pw;
        if (q < 0.0f)
            q += 1.0f;
        return (p < pw ? 1.0f : -1.0f) + blep(p, dt) - blep(q, dt);
    }
    case 2:
        return 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f) - 1.0f;
    default:
        return dsp_sin(p);
    }
}

void sub_voice_start(sub_voice *v, const sub_comp *c, int note, float vel, int fresh, uint32_t seed)
{
    (void)c;
    if (fresh) {                             /* a stolen voice keeps its level, phase and filter: no click */
        v->aenv = v->fenv = 0.0f;
        v->p1 = v->ps = 0.0f;
        v->p2 = (float)(dsp_rand(seed, 0x5356u, (uint32_t)note, 0u) >> 8) * (1.0f / 16777216.0f);
        v->ic1 = v->ic2 = 0.0f;
    }
    v->note = note;
    v->vel = vel;
    v->inc = dsp_mtof((float)note) / DSP_RATE;
    v->astage = v->fstage = 1;
}

void sub_voice_release(sub_voice *v)
{
    v->astage = v->fstage = 4;
}

int sub_voice_render(sub_voice *v, const sub_comp *c, float lfo, float *out, uint32_t n)
{
    float pitch = 1.0f, pw = c->pw, trem = 1.0f, cut = c->cut_oct + c->keytrk * (float)(v->note - 60) * (1.0f / 12.0f);
    float k = c->k, g, a1, a2, a3, inc1, inc2, incs, x;
    uint32_t i;
    switch (c->ldest) {
    case 0: pitch = dsp_exp2(lfo * c->ldepth * (2.0f / 12.0f)); break;
    case 1: cut += lfo * c->ldepth * 4.0f; break;
    case 2: pw += lfo * c->ldepth * 0.4f; break;
    default: trem = 1.0f - c->ldepth * 0.5f * (1.0f + lfo); break;
    }
    pw = pw < 0.05f ? 0.05f : pw > 0.95f ? 0.95f : pw;
    cut += c->fenv_oct * v->fenv;
    cut = cut < 4.4f ? 4.4f : cut > 14.1f ? 14.1f : cut;
    x = dsp_exp2(cut) * (0.5f / DSP_RATE);   /* the cutoff's angle, pi f / fs, in turns */
    g = dsp_sin(x) / dsp_sin(x + 0.25f);     /* tan */
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    inc1 = v->inc * pitch;
    inc1 = inc1 > 0.45f ? 0.45f : inc1;
    inc2 = inc1 * c->det;
    incs = inc1 * 0.5f;
    for (i = 0; i < n; i++) {
        float s, v1, v2, v3, y;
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
        v->p1 += inc1;
        v->p1 -= v->p1 >= 1.0f ? 1.0f : 0.0f;
        v->p2 += inc2;
        v->p2 -= v->p2 >= 1.0f ? 1.0f : 0.0f;
        v->ps += incs;
        v->ps -= v->ps >= 1.0f ? 1.0f : 0.0f;
        s = osc(c->wave1, v->p1, inc1, pw);
        if (c->mix > 0.0f)
            s += c->mix * osc(c->wave2, v->p2, inc2 > 0.45f ? 0.45f : inc2, pw);
        if (c->sub > 0.0f)
            s += c->sub * (4.0f * (v->ps < 0.5f ? 0.5f - v->ps : v->ps - 0.5f) - 1.0f);
        s *= c->norm;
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
