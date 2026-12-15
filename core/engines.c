/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The engines: subtractive oscillators, four-operator FM, wavetable, additive, wave-shaping multi-oscillator, a bass
 * and a drum engine. Each turns its parameters into a block of raw samples for one voice. */
#include "dsp.h"
#include "engine.h"

DSP_INL float absf(float x) { return x < 0.0f ? -x : x; }
DSP_INL float wrap(float p) { return p >= 1.0f ? p - 1.0f : p; }
DSP_INL float tri(float p) { return 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f) - 1.0f; }
static float rnd01(uint32_t seed, uint32_t a, uint32_t b, uint32_t c)
{
    return (float)(dsp_rand(seed, a, b, c) >> 8) * (1.0f / 16777216.0f);
}

/* ------------------------------------------------------------ subtractive --- */
static const char *const L_WAVE[] = {"SAW", "SQR", "TRI", "SINE"};
static const param_def SUB_P[] = {
    {"WAVE1", 3, SPK_ENUM, L_WAVE}, {"WAVE2", 3, SPK_ENUM, L_WAVE}, {"DETUNE", 100, SPK_BIP, 0},
    {"MIX", 100, SPK_NUM, 0},       {"SUB", 100, SPK_NUM, 0},       {"PW", 100, SPK_NUM, 0},
};

DSP_INL float blep(float t, float dt)         /* the band-limiting correction at a step */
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

DSP_INL float osc(int wave, float p, float dt, float pw)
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
        return tri(p);
    default:
        return dsp_sin(p);
    }
}

static void sub_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    (void)wt;
    c->sub.w1 = p[0];
    c->sub.w2 = p[1];
    c->sub.det = dsp_exp2((float)((int)p[2] - 50) * (1.0f / 1200.0f));
    c->sub.mix = (float)p[3] * 0.01f;
    c->sub.sub = (float)p[4] * 0.01f;
    c->sub.pw = 0.05f + 0.9f * (float)p[5] * 0.01f;
    c->sub.norm = 1.0f / (1.0f + 0.6f * (c->sub.mix + c->sub.sub));
}

static void sub_start(eng_state *s, int note, uint32_t seed)
{
    s->sub.p1 = s->sub.ps = 0.0f;
    s->sub.p2 = rnd01(seed, 0x5356u, (uint32_t)note, 0u);
}

HOT static void sub_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    float pw = c->sub.pw + tmod * 0.4f, inc2 = inc * c->sub.det, incs = inc * 0.5f;
    uint32_t i;
    (void)fenv;
    pw = pw < 0.05f ? 0.05f : pw > 0.95f ? 0.95f : pw;
    inc2 = inc2 > 0.45f ? 0.45f : inc2;
    for (i = 0; i < n; i++) {
        float o;
        s->sub.p1 = wrap(s->sub.p1 + inc);
        s->sub.p2 = wrap(s->sub.p2 + inc2);
        s->sub.ps = wrap(s->sub.ps + incs);
        o = osc(c->sub.w1, s->sub.p1, inc, pw);
        if (c->sub.mix > 0.0f)
            o += c->sub.mix * osc(c->sub.w2, s->sub.p2, inc2, pw);
        if (c->sub.sub > 0.0f)
            o += c->sub.sub * tri(s->sub.ps);
        raw[i] = o * c->sub.norm;
    }
}

/* --------------------------------------------------------------------- FM --- */
static const char *const L_ALG[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char *const L_RATIO[] = {"0.25", "0.5", "0.75", "1", "1.25", "1.5", "2", "2.5", "3", "3.5", "4", "5",
                                      "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "1.004"};
static const float RATIO[24] = {0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f,
                                6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f, 1.004f};
static const param_def FM_P[] = {
    {"ALGO", 15, SPK_ENUM, L_ALG},   {"FEEDBK", 100, SPK_NUM, 0},     {"RATIO1", 23, SPK_ENUM, L_RATIO},
    {"RATIO2", 23, SPK_ENUM, L_RATIO}, {"RATIO3", 23, SPK_ENUM, L_RATIO}, {"RATIO4", 23, SPK_ENUM, L_RATIO},
    {"LEVEL1", 100, SPK_NUM, 0},    {"LEVEL2", 100, SPK_NUM, 0},     {"LEVEL3", 100, SPK_NUM, 0},
    {"LEVEL4", 100, SPK_NUM, 0},    {"IDX ENV", 100, SPK_NUM, 0},
};
/* for each algorithm: which operators modulate each operator (bit n is operator n + 1, only higher ones), and which
 * are carriers */
static const uint8_t FM_MOD[16][4] = {{2, 4, 8, 0}, {2, 12, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0},
                                      {14, 0, 0, 0}, {4, 4, 8, 0}, {2, 0, 0, 0}, {0, 0, 0, 0},
                                      {8, 8, 8, 0}, {4, 8, 0, 0}, {6, 8, 0, 0}, {10, 0, 8, 0},
                                      {2, 4, 0, 0}, {0, 4, 8, 0}, {0, 12, 0, 0}, {0, 8, 8, 0}};
static const uint8_t FM_CAR[16] = {1, 1, 1, 5, 1, 3, 13, 15, 7, 3, 1, 5, 9, 3, 3, 7};

static void fm_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    int i;
    (void)wt;
    c->fm.alg = p[0];
    c->fm.fb = (float)p[1] * 0.005f;
    for (i = 0; i < 4; i++) {
        c->fm.ratio[i] = RATIO[p[2 + i]];
        c->fm.lvl[i] = (float)p[6 + i] * 0.01f;
    }
    c->fm.idxenv = (float)p[10] * 0.01f;
}

static void fm_start(eng_state *s, int note, uint32_t seed)
{
    int i;
    (void)note;
    (void)seed;
    for (i = 0; i < 4; i++)
        s->fm.ph[i] = 0.0f;
    s->fm.fb = 0.0f;
}

HOT static void fm_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    const uint8_t *mod = FM_MOD[c->fm.alg], car = FM_CAR[c->fm.alg];
    float idx[4], gain = 1.0f, ncar = 0.0f;
    uint32_t i;
    int k, j;
    float shape = 1.0f - c->fm.idxenv + c->fm.idxenv * fenv;   /* the modulation index follows the filter envelope */
    shape *= 1.0f + 0.5f * tmod;
    for (k = 0; k < 4; k++) {
        idx[k] = c->fm.lvl[k] * 1.6f * shape;      /* a modulator's depth in cycles */
        ncar += (float)(car >> k & 1);
    }
    gain = 1.0f / (1.0f + 0.5f * (ncar - 1.0f));
    for (i = 0; i < n; i++) {
        float o[4], out = 0.0f;
        for (k = 3; k >= 0; k--) {
            float ph, m = 0.0f;
            s->fm.ph[k] = wrap(s->fm.ph[k] + inc * c->fm.ratio[k]);
            for (j = k + 1; j < 4; j++)
                if (mod[k] >> j & 1)
                    m += o[j] * idx[j];
            ph = s->fm.ph[k] + m + (k == 3 ? c->fm.fb * s->fm.fb : 0.0f);
            o[k] = dsp_sin(ph);
            if (k == 3)
                s->fm.fb = o[k];
            if (car >> k & 1)
                out += o[k] * c->fm.lvl[k];
        }
        raw[i] = out * gain;
    }
}

/* -------------------------------------------------------------- wavetable --- */
static const char *const L_TABLE[] = {"SAW", "PULSE", "ORGAN", "VOWEL", "GLASS", "BELL", "BUZZ", "CHOIR",
                                      "SQUARE", "FMTONE", "STRING", "RESO", "METAL", "DIGITAL", "GROWL", "MORPH"};
static const char *const L_OCT[] = {"-1", "0", "+1", "+2"};
static const param_def WT_P[] = {
    {"TABLE", 15, SPK_ENUM, L_TABLE}, {"POS", 100, SPK_NUM, 0},     {"SCAN", 100, SPK_BIP, 0},
    {"DETUNE", 100, SPK_BIP, 0},     {"MIX", 100, SPK_NUM, 0},     {"OCT2", 3, SPK_ENUM, L_OCT},
    {"SUB", 100, SPK_NUM, 0},
};

/* the harmonic amplitude of table t, frame f (0..7), partial h (1..31) */
static float wt_amp(int t, int f, int h)
{
    float x = (float)f * (1.0f / 7.0f), hf = (float)h;
    static const float F1[5] = {730.0f, 530.0f, 270.0f, 570.0f, 300.0f}, F2[5] = {1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f};
    switch (t) {
    case 0:                                  /* sine to saw */
        return h <= 1 + (int)(x * 30.0f) ? 1.0f / hf : 0.0f;
    case 1:                                  /* a pulse narrowing */
        return 2.0f * absf(dsp_sin(hf * (0.5f - 0.4f * x) * 0.5f)) / hf;
    case 2:                                  /* drawbars opening */
        return (h == 1 || h == 2 || h == 3 || h == 4 || h == 6 || h == 8) ? 1.0f / (1.0f + 0.5f * (hf - 1.0f) * (1.0f - x)) : 0.0f;
    case 3: {                                /* vowels: a e i o u, by their formants over a 110 Hz voice */
        float v = x * 4.0f, fa, fb;
        int i = (int)v;
        float fr = v - (float)i, fq = 110.0f * hf, g1, g2;
        i = i > 3 ? 3 : i;
        fa = F1[i] + (F1[i + 1] - F1[i]) * fr;
        fb = F2[i] + (F2[i + 1] - F2[i]) * fr;
        g1 = (fq - fa) / 150.0f;
        g2 = (fq - fb) / 250.0f;
        return (dsp_exp2(-1.4427f * g1 * g1) + 0.6f * dsp_exp2(-1.4427f * g2 * g2)) / hf + 0.04f / hf;
    }
    case 4:                                  /* odd harmonics, brightening */
        return (h & 1) ? 1.0f / (1.0f + (hf - 1.0f) * (0.5f - 0.35f * x)) : 0.08f / hf;
    case 5:                                  /* a bell's scatter of partials, different in each frame */
        return (0.3f + 0.7f * rnd01(7u, 5u, (uint32_t)f, (uint32_t)h)) / (1.0f + 0.35f * hf);
    case 6:                                  /* a comb that sweeps */
        return (1.0f + dsp_sin(hf * x * 0.5f + 0.25f)) * 0.5f / hf;
    case 7:                                  /* a choir: wide formants, a little scatter */
        return (0.6f + 0.4f * rnd01(11u, 7u, (uint32_t)f, (uint32_t)h)) / (1.0f + 0.6f * (hf - 1.0f)) *
               (h < 12 ? 1.0f : 0.5f);
    case 8:                                  /* a square opening: odd harmonics, a few and then many */
        return (h & 1) && h <= 1 + (int)(x * 30.0f) ? 1.0f / hf : 0.0f;
    case 9:                                  /* the spectrum of a sine that frequency-modulates itself harder and harder */
        return dsp_exp2(-hf / (1.5f + x * 14.0f)) * (1.0f + dsp_sin(hf * x * 0.37f)) * 0.5f / (0.6f + 0.4f * hf);
    case 10:                                 /* a string plucked nearer the bridge: a saw with a notch that moves */
        return absf(dsp_sin(hf * (0.05f + 0.4f * x) * 0.5f)) * 1.4f / hf;
    case 11: {                               /* a resonant filter sweeping up a saw */
        float peak = 2.0f + x * 18.0f, d = hf - peak;
        return (1.0f + 6.0f * dsp_exp2(-0.7213f * d * d)) / hf;
    }
    case 12:                                 /* metal: sparse partials that fill in */
        return rnd01(13u, 9u, (uint32_t)f, (uint32_t)h) < 0.15f + 0.6f * x ? (0.4f + 0.6f * rnd01(17u, 9u, (uint32_t)f, (uint32_t)h)) / (1.0f + 0.15f * hf) : 0.0f;
    case 13:                                 /* digital: a hash of each harmonic, steady in the frame, hard-edged */
        return rnd01(19u, 3u, (uint32_t)(f >> 1), (uint32_t)h) > 0.5f ? 1.0f / (1.0f + 0.3f * hf) : 0.0f;
    case 14: {                               /* a growl: a formant that travels far, over a low voice */
        float c1 = 3.0f + x * 20.0f, d1 = hf - c1, d2 = hf - (c1 * 2.2f);
        return (dsp_exp2(-0.5f * d1 * d1 * 0.3f) + 0.5f * dsp_exp2(-0.5f * d2 * d2 * 0.2f)) / (1.0f + 0.2f * hf) + 0.05f / hf;
    }
    default:                                 /* a morph from odd harmonics to every harmonic */
        return ((h & 1) ? 1.0f : x) / (1.0f + 0.5f * (hf - 1.0f));
    }
}

void wt_build(wt_bank *b)
{
    int t, f, h, x;
    if (b->ready)
        return;
    for (t = 0; t < WT_TABLES; t++)
        for (f = 0; f < WT_FRAMES; f++) {
            float tmp[WT_LEN], peak = 0.0001f, a[32];
            for (h = 1; h < 32; h++)
                a[h] = wt_amp(t, f, h);
            for (x = 0; x < WT_LEN; x++) {
                float s = 0.0f;
                for (h = 1; h < 32; h++)
                    if (a[h] > 0.0005f)
                        s += a[h] * dsp_sin((float)h * (float)x * (1.0f / (float)WT_LEN));
                tmp[x] = s;
                if (absf(s) > peak)
                    peak = absf(s);
            }
            for (x = 0; x < WT_LEN; x++)
                b->t[t][f][x] = (int16_t)(tmp[x] / peak * 29000.0f);
        }
    b->ready = 1;
}

static void wt_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    static const float OCT[4] = {0.5f, 1.0f, 2.0f, 4.0f};
    c->wt.base = &wt->t[p[0]][0][0];
    c->wt.pos = (float)p[1] * 0.01f;
    c->wt.scan = (float)((int)p[2] - 50) * 0.02f;
    c->wt.det = dsp_exp2((float)((int)p[3] - 50) * (1.0f / 1200.0f));
    c->wt.mix = (float)p[4] * 0.01f;
    c->wt.oct2 = OCT[p[5]];
    c->wt.sub = (float)p[6] * 0.01f;
}

static void wt_start(eng_state *s, int note, uint32_t seed)
{
    s->wt.p1 = s->wt.ps = 0.0f;
    s->wt.p2 = rnd01(seed, 0x5754u, (uint32_t)note, 0u);
}

DSP_INL float wt_read(const int16_t *base, int f0, float ff, float ph)
{
    float x = ph * (float)WT_LEN, fr;
    int i = (int)x, i1;
    const int16_t *a = base + f0 * WT_LEN, *b = a + (f0 < WT_FRAMES - 1 ? WT_LEN : 0);
    fr = x - (float)i;
    i1 = (i + 1) & (WT_LEN - 1);
    i &= WT_LEN - 1;
    return ((float)a[i] + ((float)a[i1] - (float)a[i]) * fr) * (1.0f - ff) * (1.0f / 32768.0f) +
           ((float)b[i] + ((float)b[i1] - (float)b[i]) * fr) * ff * (1.0f / 32768.0f);
}

HOT static void wt_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    float pos = c->wt.pos + tmod * 0.5f + c->wt.scan * fenv, inc2 = inc * c->wt.det * c->wt.oct2, ff, norm;
    int f0;
    uint32_t i;
    pos = pos < 0.0f ? 0.0f : pos > 1.0f ? 1.0f : pos;
    pos *= (float)(WT_FRAMES - 1);
    f0 = (int)pos;
    ff = pos - (float)f0;
    inc2 = inc2 > 0.45f ? 0.45f : inc2;
    norm = 1.0f / (1.0f + 0.6f * (c->wt.mix + c->wt.sub));
    for (i = 0; i < n; i++) {
        float o;
        s->wt.p1 = wrap(s->wt.p1 + inc);
        s->wt.p2 = wrap(s->wt.p2 + inc2);
        s->wt.ps = wrap(s->wt.ps + inc * 0.5f);
        o = wt_read(c->wt.base, f0, ff, s->wt.p1);
        if (c->wt.mix > 0.0f)
            o += c->wt.mix * wt_read(c->wt.base, f0, ff, s->wt.p2);
        if (c->wt.sub > 0.0f)
            o += c->wt.sub * dsp_sin(s->wt.ps);
        raw[i] = o * norm;
    }
}

/* --------------------------------------------------------------- additive --- */
static const param_def ADD_P[] = {
    {"H1", 100, SPK_NUM, 0},  {"H2", 100, SPK_NUM, 0},  {"H3", 100, SPK_NUM, 0},  {"H4", 100, SPK_NUM, 0},
    {"H5", 100, SPK_NUM, 0},  {"H6", 100, SPK_NUM, 0},  {"H7", 100, SPK_NUM, 0},  {"H8", 100, SPK_NUM, 0},
    {"H9", 100, SPK_NUM, 0},  {"H10", 100, SPK_NUM, 0}, {"H11", 100, SPK_NUM, 0}, {"H12", 100, SPK_NUM, 0},
    {"H13", 100, SPK_NUM, 0}, {"H14", 100, SPK_NUM, 0}, {"H15", 100, SPK_NUM, 0}, {"H16", 100, SPK_NUM, 0},
    {"BRIGHT", 100, SPK_NUM, 0}, {"SPREAD", 100, SPK_NUM, 0},
};

static void add_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    float sum = 0.0f;
    int i;
    (void)wt;
    for (i = 0; i < 16; i++) {
        c->add.h[i] = (float)p[i] * 0.01f;
        sum += c->add.h[i];
    }
    c->add.bright = (float)p[16] * 0.01f;
    c->add.spread = (float)p[17] * 0.00012f;
    c->add.norm = 1.0f / (1.0f + 0.5f * sum);
}

static void add_start(eng_state *s, int note, uint32_t seed)
{
    int i;
    (void)note;
    (void)seed;
    for (i = 0; i < 16; i++)
        s->add.ph[i] = 0.0f;
}

HOT static void add_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    float lv[16], mult[16];
    int idx[16], cnt = 0, k;
    uint32_t i;
    float bright = c->add.bright * (1.0f + 0.5f * tmod);
    for (k = 0; k < 16; k++) {
        float m = (float)(k + 1) * (1.0f + c->add.spread * (float)(k * k));
        float l = c->add.h[k] * (1.0f - bright * (1.0f - fenv) * (float)k * (1.0f / 15.0f));
        if (l > 0.001f && inc * m < 0.48f) {     /* partials above the Nyquist are left out */
            lv[cnt] = l * c->add.norm;
            mult[cnt] = inc * m;
            idx[cnt++] = k;
        }
    }
    for (i = 0; i < n; i++) {
        float o = 0.0f;
        for (k = 0; k < cnt; k++) {
            float *ph = &s->add.ph[idx[k]];
            *ph = wrap(*ph + mult[k]);
            o += lv[k] * dsp_sin(*ph);
        }
        raw[i] = o;
    }
}

/* ------------------------------------------------- wave-shaping multi-osc --- */
static const char *const L_SHAPE[] = {"TANH", "FOLD", "SFOLD", "CLIP"};
static const param_def WS_P[] = {
    {"SINE", 100, SPK_NUM, 0},   {"TRI", 100, SPK_NUM, 0},     {"SAW", 100, SPK_NUM, 0},
    {"DETUNE", 100, SPK_NUM, 0}, {"SHAPE", 3, SPK_ENUM, L_SHAPE}, {"DRIVE", 100, SPK_NUM, 0},
    {"BIAS", 100, SPK_BIP, 0},   {"WET", 100, SPK_NUM, 0},     {"ENV AMT", 100, SPK_NUM, 0},
};

static void ws_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    (void)wt;
    c->ws.lv[0] = (float)p[0] * 0.01f;
    c->ws.lv[1] = (float)p[1] * 0.01f;
    c->ws.lv[2] = (float)p[2] * 0.01f;
    c->ws.det = dsp_exp2((float)p[3] * (1.0f / 1200.0f) * 0.5f);
    c->ws.shape = p[4];
    c->ws.drive = (float)p[5];
    c->ws.bias = (float)((int)p[6] - 50) * 0.012f;
    c->ws.wet = (float)p[7] * 0.01f;
    c->ws.envamt = (float)p[8] * 0.01f;
}

static void ws_start(eng_state *s, int note, uint32_t seed)
{
    s->ws.ph[0] = 0.0f;
    s->ws.ph[1] = rnd01(seed, 0x5753u, (uint32_t)note, 1u);
    s->ws.ph[2] = rnd01(seed, 0x5753u, (uint32_t)note, 2u);
}

DSP_INL float shaper(int shape, float x)
{
    switch (shape) {
    case 0:
        x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
        return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
    case 1: {                                /* a triangle fold, period 4 */
        float u = x + 1.0f;
        u -= 4.0f * (float)(int)(u * 0.25f - (u < 0.0f ? 1.0f : 0.0f));
        return (u < 2.0f ? u : 4.0f - u) - 1.0f;
    }
    case 2:
        return dsp_sin(x * 0.25f);
    default:
        return x > 0.9f ? 0.9f : x < -0.5f ? -0.5f : x;
    }
}

HOT static void ws_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    float i2 = inc * c->ws.det, i3 = inc / c->ws.det, norm, g;
    uint32_t i;
    float dr = c->ws.drive + tmod * 50.0f + c->ws.envamt * 60.0f * fenv;
    dr = dr < 0.0f ? 0.0f : dr;
    g = 1.0f + dr * 0.12f;
    i2 = i2 > 0.45f ? 0.45f : i2;
    i3 = i3 > 0.45f ? 0.45f : i3;
    norm = c->ws.lv[0] + c->ws.lv[1] + c->ws.lv[2];
    norm = 1.0f / (norm < 0.3f ? 0.3f : norm);
    for (i = 0; i < n; i++) {
        float x;
        s->ws.ph[0] = wrap(s->ws.ph[0] + inc);
        s->ws.ph[1] = wrap(s->ws.ph[1] + i2);
        s->ws.ph[2] = wrap(s->ws.ph[2] + i3);
        x = (c->ws.lv[0] * dsp_sin(s->ws.ph[0]) + c->ws.lv[1] * tri(s->ws.ph[1]) +
             c->ws.lv[2] * (2.0f * s->ws.ph[2] - 1.0f)) * norm;
        raw[i] = c->ws.wet * shaper(c->ws.shape, x * g + c->ws.bias) + (1.0f - c->ws.wet) * x;
    }
}

/* ------------------------------------------------------------------- bass --- */
static const param_def BASS_P[] = {
    {"SUB", 100, SPK_NUM, 0},      {"WAVE", 3, SPK_ENUM, L_WAVE}, {"PW", 100, SPK_NUM, 0},
    {"DETUNE", 100, SPK_BIP, 0},   {"MIX", 100, SPK_NUM, 0},      {"BITE", 100, SPK_NUM, 0},
    {"GROWL", 100, SPK_NUM, 0},    {"PUNCH", 100, SPK_NUM, 0},    {"PDECAY", 100, SPK_NUM, 0},
};

static void bass_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    (void)wt;
    c->bass.sub = (float)p[0] * 0.01f;
    c->bass.wave = p[1];
    c->bass.pw = 0.05f + 0.9f * (float)p[2] * 0.01f;
    c->bass.det = dsp_exp2((float)((int)p[3] - 50) * (1.0f / 1200.0f));
    c->bass.mix = (float)p[4] * 0.01f;
    c->bass.bite = (float)p[5] * 0.01f;
    c->bass.growl = (float)p[6] * 0.01f;
    c->bass.punch = (float)p[7] * 0.01f * 12.0f;                           /* semitones above the note at the start */
    c->bass.pdecay = 1.4427f / (0.01f * dsp_exp2((float)p[8] * 0.01f * 5.0f) * DSP_RATE);   /* 10 ms to 320 ms */
}

static void bass_start(eng_state *s, int note, uint32_t seed)
{
    s->bass.p1 = s->bass.ps = s->bass.pg = 0.0f;
    s->bass.p2 = rnd01(seed, 0x4253u, (uint32_t)note, 0u);
    s->bass.penv = 1.0f;
}

HOT static void bass_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    float k = dsp_exp2(c->bass.punch * s->bass.penv * (1.0f / 12.0f));   /* the pitch drop's current ratio */
    float f = inc * k, f2 = f * c->bass.det, fs = f * 0.5f, g = 1.0f + c->bass.bite * 6.0f + (tmod > 0.0f ? tmod * 2.0f : 0.0f);
    float norm = 1.0f / (1.0f + 0.6f * (c->bass.mix + c->bass.sub)), pw = c->bass.pw;
    uint32_t i;
    (void)fenv;
    f = f > 0.45f ? 0.45f : f;
    f2 = f2 > 0.45f ? 0.45f : f2;
    s->bass.penv *= dsp_exp2(-c->bass.pdecay * (float)n);                /* a falling exponential, in steps of one call */
    for (i = 0; i < n; i++) {
        float o, ph;
        s->bass.p1 = wrap(s->bass.p1 + f);
        s->bass.p2 = wrap(s->bass.p2 + f2);
        s->bass.ps = wrap(s->bass.ps + fs);
        s->bass.pg = wrap(s->bass.pg + f * 2.0f);
        ph = c->bass.growl > 0.0f ? wrap(s->bass.p1 + 1.0f + c->bass.growl * 0.22f * dsp_sin(s->bass.pg)) : s->bass.p1;
        o = osc(c->bass.wave, ph, f, pw);
        if (c->bass.mix > 0.0f)
            o += c->bass.mix * osc(c->bass.wave, s->bass.p2, f2, pw);
        if (c->bass.sub > 0.0f)
            o += c->bass.sub * dsp_sin(s->bass.ps);
        o *= norm;
        if (g > 1.0f) {                      /* the bite: a soft clip, levelled so it does not get louder */
            float x = o * g;
            x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
            o = x * (27.0f + x * x) / (27.0f + 9.0f * x * x) / (1.0f + 0.35f * (g - 1.0f));
        }
        raw[i] = o;
    }
}

/* ------------------------------------------------------------------ drums --- */
/* an 808-like and a 909-like kit: kick, snare, clap, hats, tom, rim and cowbell, made from oscillators and noise. With
 * MAP on KEYS the note chooses the sound (C kick, D snare ...); with it SINGLE every note plays the chosen sound, and
 * the kick and the tom take their pitch from the note, so a kick is a bass */
enum { DK_KICK, DK_SNARE, DK_CLAP, DK_HATC, DK_HATO, DK_TOM, DK_RIM, DK_COW, DK_N };
static const char *const L_KIT[] = {"808", "909"};
static const char *const L_SOUND[] = {"KICK", "SNARE", "CLAP", "HAT C", "HAT O", "TOM", "RIM", "COWBELL"};
static const char *const L_MAP[] = {"SINGLE", "KEYS"};
static const param_def DRUM_P[] = {
    {"KIT", 1, SPK_ENUM, L_KIT},       {"SOUND", 7, SPK_ENUM, L_SOUND}, {"MAP", 1, SPK_ENUM, L_MAP},
    {"TUNE", 100, SPK_BIP, 0},         {"DECAY", 100, SPK_NUM, 0},      {"TONE", 100, SPK_NUM, 0},
    {"SNAP", 100, SPK_NUM, 0},         {"DRIVE", 100, SPK_NUM, 0},
};
static const uint8_t DRUM_KEYS[12] = {DK_KICK, DK_RIM, DK_SNARE, DK_CLAP, DK_TOM, DK_HATC,
                                      DK_HATC, DK_TOM, DK_HATO, DK_TOM, DK_HATO, DK_COW};
static const float HAT_FREQ[6] = {205.3f, 304.4f, 369.4f, 522.7f, 540.0f, 800.0f};

static void drum_compile(eng_comp *c, const uint8_t *p, const wt_bank *wt)
{
    (void)wt;
    c->drum.kit = p[0];
    c->drum.snd = p[1];
    c->drum.map = p[2];
    c->drum.tune = dsp_exp2((float)((int)p[3] - 50) * (1.0f / 50.0f));   /* two octaves each way */
    c->drum.decay = 0.25f + (float)p[4] * 0.025f;
    c->drum.tone = (float)p[5] * 0.01f;
    c->drum.snap = (float)p[6] * 0.01f;
    c->drum.drive = (float)p[7] * 0.01f;
}

static void drum_start(eng_state *s, int note, uint32_t seed)
{
    int i;
    s->drum.t = 0.0f;
    for (i = 0; i < 6; i++)
        s->drum.ph[i] = 0.0f;
    s->drum.env = s->drum.env2 = s->drum.penv = 1.0f;
    s->drum.f1 = s->drum.f2 = s->drum.f3 = 0.0f;
    s->drum.rng = dsp_rand(seed, 0x4452u, (uint32_t)note, 0u) | 1u;
    s->drum.snd = DRUM_KEYS[(note % 12 + 12) % 12];      /* used when the map is on keys */
    s->drum.n = 0;
}

DSP_INL float drum_noise(eng_state *s)
{
    uint32_t x = s->drum.rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->drum.rng = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

DSP_INL float decay_coef(float tau)           /* the per-sample factor of an exponential with time constant tau seconds */
{
    return dsp_exp2(-1.4427f / (tau * DSP_RATE));
}

HOT static void drum_render(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n)
{
    const int snd = c->drum.map ? s->drum.snd : c->drum.snd, k909 = c->drum.kit;
    const float dec = c->drum.decay * (1.0f + 0.5f * tmod), tune = c->drum.tune, tone = c->drum.tone, snap = c->drum.snap;
    float f0, ca = 0.0f, cb = 0.0f, cp = 0.0f, drive = 1.0f + c->drum.drive * 5.0f;
    uint32_t i;
    (void)fenv;
    switch (snd) {
    case DK_KICK:
        f0 = c->drum.map ? 48.0f / DSP_RATE * tune : inc * tune;
        ca = decay_coef((k909 ? 0.30f : 0.55f) * dec);
        cp = decay_coef(k909 ? 0.022f : 0.045f);
        cb = decay_coef(0.004f);
        break;
    case DK_TOM:
        f0 = c->drum.map ? 110.0f / DSP_RATE * tune : inc * tune;
        ca = decay_coef((k909 ? 0.20f : 0.32f) * dec);
        cp = decay_coef(0.05f);
        cb = decay_coef(0.01f);
        break;
    case DK_SNARE:
        f0 = (k909 ? 190.0f : 180.0f) / DSP_RATE * tune;
        ca = decay_coef((k909 ? 0.07f : 0.09f) * dec);             /* the tone */
        cb = decay_coef((k909 ? 0.20f : 0.17f) * dec);             /* the noise */
        break;
    case DK_CLAP:
        f0 = 0.0f;
        ca = decay_coef(0.004f);
        cb = decay_coef((k909 ? 0.14f : 0.20f) * dec);
        break;
    case DK_HATC:
    case DK_HATO:
        f0 = tune * (k909 ? 1.08f : 1.0f);
        ca = decay_coef((snd == DK_HATC ? 0.035f : 0.32f) * dec);
        break;
    case DK_RIM:
        f0 = 1750.0f / DSP_RATE * tune;
        ca = decay_coef(0.012f * dec);
        break;
    default:                                 /* the cowbell */
        f0 = 540.0f / DSP_RATE * tune;
        ca = decay_coef(0.22f * dec);
        break;
    }
    for (i = 0; i < n; i++) {
        float o = 0.0f, nz;
        s->drum.t += 1.0f;
        switch (snd) {
        case DK_KICK:
        case DK_TOM: {
            const float depth = snd == DK_KICK ? (k909 ? 5.0f : 2.6f) * (0.35f + snap) : 1.1f * (0.4f + snap);
            float f = f0 * (1.0f + depth * s->drum.penv);
            s->drum.ph[0] = wrap(s->drum.ph[0] + (f > 0.45f ? 0.45f : f));
            o = dsp_sin(s->drum.ph[0]) * s->drum.env;
            if (tone > 0.0f)
                o += tone * 0.5f * tri(s->drum.ph[0]) * s->drum.env;      /* a few harmonics: more body on a small speaker */
            nz = drum_noise(s) * s->drum.env2 * snap * (snd == DK_KICK ? 0.6f : 0.25f);
            o = (o + nz) * 0.9f;
            s->drum.penv *= cp;
            s->drum.env2 *= cb;
            s->drum.env *= ca;
            break;
        }
        case DK_SNARE:
            s->drum.ph[0] = wrap(s->drum.ph[0] + f0);
            s->drum.ph[1] = wrap(s->drum.ph[1] + f0 * 1.83f);
            nz = drum_noise(s);
            s->drum.f1 += (nz - s->drum.f1) * 0.25f;              /* the noise, high-passed */
            nz -= s->drum.f1;
            o = (1.0f - 0.5f * tone) * 0.55f * (dsp_sin(s->drum.ph[0]) + 0.6f * dsp_sin(s->drum.ph[1])) * s->drum.env * (0.5f + 0.5f * tone) * 1.6f +
                nz * s->drum.env2 * (0.35f + 0.5f * (1.0f - tone)) * 1.2f + nz * snap * 0.4f * s->drum.env;
            s->drum.env *= ca;
            s->drum.env2 *= cb;
            break;
        case DK_CLAP: {
            float band;
            nz = drum_noise(s);
            s->drum.f1 += (nz - s->drum.f1) * 0.08f;
            s->drum.f2 += (nz - s->drum.f2) * 0.5f;
            band = (s->drum.f2 - s->drum.f1) * 3.0f;                 /* a band of noise */
            if (s->drum.n < 3 && s->drum.t >= (float)(s->drum.n + 1) * 0.011f * DSP_RATE) {
                s->drum.n++;
                s->drum.env = 1.0f;                                  /* the next of the slaps */
            }
            if (s->drum.n >= 3 && s->drum.t >= 3.0f * 0.011f * DSP_RATE && s->drum.env2 == 1.0f)
                s->drum.env2 = 0.999f;
            o = band * (s->drum.n < 3 ? s->drum.env : s->drum.env2 * (0.4f + 0.6f * tone)) * 1.1f;
            if (s->drum.n < 3)
                s->drum.env *= ca;
            else
                s->drum.env2 *= cb;
            break;
        }
        case DK_HATC:
        case DK_HATO: {
            float m = 0.0f;
            int j;
            for (j = 0; j < 6; j++) {
                float fr = HAT_FREQ[j] * f0 / DSP_RATE;
                s->drum.ph[j] = wrap(s->drum.ph[j] + fr);
                m += s->drum.ph[j] < 0.5f ? 1.0f : -1.0f;
            }
            nz = drum_noise(s);
            m = m * (1.0f / 6.0f) * (1.0f - 0.5f * tone * (float)(k909 + 1)) + nz * (0.15f + 0.5f * tone * (float)(k909 + 1));
            s->drum.f1 += (m - s->drum.f1) * 0.55f;                /* a high-pass */
            o = (m - s->drum.f1) * s->drum.env * 0.8f * (1.0f + snap * 0.5f);
            s->drum.env *= ca;
            break;
        }
        case DK_RIM:
            s->drum.ph[0] = wrap(s->drum.ph[0] + f0);
            s->drum.ph[1] = wrap(s->drum.ph[1] + f0 * 0.26f);
            o = (dsp_sin(s->drum.ph[0]) * 0.5f + dsp_sin(s->drum.ph[1]) * 0.8f + drum_noise(s) * 0.25f * snap) * s->drum.env;
            s->drum.env *= ca;
            break;
        default: {                           /* cowbell */
            float a, b;
            s->drum.ph[0] = wrap(s->drum.ph[0] + f0);
            s->drum.ph[1] = wrap(s->drum.ph[1] + f0 * 1.4815f);
            a = (s->drum.ph[0] < 0.5f ? 1.0f : -1.0f) + (s->drum.ph[1] < 0.5f ? 1.0f : -1.0f);
            s->drum.f1 += (a - s->drum.f1) * 0.18f;                /* a band-pass round the two */
            s->drum.f2 += (s->drum.f1 - s->drum.f2) * 0.18f;
            b = s->drum.f1 - s->drum.f2;
            o = b * s->drum.env * (1.0f + tone) * 0.9f + a * 0.0f;
            s->drum.env *= (s->drum.env > 0.35f ? ca * ca : ca);   /* a quick fall, then a ring */
            break;
        }
        }
        if (drive > 1.0f) {
            float x = o * drive;
            x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
            o = x * (27.0f + x * x) / (27.0f + 9.0f * x * x) / (1.0f + 0.3f * (drive - 1.0f));
        }
        raw[i] = o;
    }
}

const engine_def ENGINES[LC_NENGINES] = {
    {"SUBTRACTIVE", 6, SUB_P, sub_compile, sub_start, sub_render},
    {"FM", 11, FM_P, fm_compile, fm_start, fm_render},
    {"WAVETABLE", 7, WT_P, wt_compile, wt_start, wt_render},
    {"ADDITIVE", 18, ADD_P, add_compile, add_start, add_render},
    {"WAVESHAPER", 9, WS_P, ws_compile, ws_start, ws_render},
    {"BASS", 9, BASS_P, bass_compile, bass_start, bass_render},
    {"DRUMS", 8, DRUM_P, drum_compile, drum_start, drum_render},
};
