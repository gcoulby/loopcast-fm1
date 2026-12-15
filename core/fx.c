/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "fx.h"

#include "dsp.h"

static const char *const DTIME_NAMES[3] = {"1/16", "DOT 1/16", "1/8"};

const fx_def FX_PARAMS[FX_NP] = {
    {100, 0, "DRIVE", 0},   {100, 100, "TONE", 0}, {2, 2, "D TIME", DTIME_NAMES}, {100, 0, "D MIX", 0},
    {100, 40, "D FB", 0}, {100, 0, "R MIX", 0}, {100, 60, "R SIZE", 0},       {100, 50, "R DAMP", 0},
};

static const uint16_t COMB_LEN[FX_COMBS] = {1116, 1188, 1277, 1356};
static const uint16_t AP_LEN[2] = {556, 441};

void fx_defaults(uint8_t *p)
{
    int i;
    for (i = 0; i < FX_NP; i++)
        p[i] = FX_PARAMS[i].def;
}

void fx_clear(lc_fx *fx)
{
    uint32_t i;
    for (i = 0; i < FX_DLY; i++)
        fx->dly[i] = 0;
    for (i = 0; i < FX_COMB_TOTAL; i++)
        fx->comb[i] = 0.0f;
    for (i = 0; i < FX_AP_TOTAL; i++)
        fx->ap[i] = 0.0f;
    for (i = 0; i < FX_COMBS; i++) {
        fx->cl[i] = 0.0f;
        fx->ci[i] = 0;
    }
    fx->dw = fx->ai[0] = fx->ai[1] = 0;
    fx->tone_z = 0.0f;
    fx->dly_live = fx->rev_live = 0;
}

static float sat(float x)                /* a soft clip: full scale at three, no slope there */
{
    x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static int16_t to_i16(float x)
{
    x *= 8192.0f;
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}

void fx_process(lc_fx *fx, const uint8_t *p, int32_t step, const float *in, float *l, float *r, uint32_t n)
{
    const int drive = p[FX_DRIVE], tone = p[FX_TONE], dmix = p[FX_DMIX], rmix = p[FX_RMIX];
    const float g = 1.0f + (float)drive * 0.07f, comp = 1.0f / (1.0f + 0.5f * (g - 1.0f));
    const float ta = dsp_exp2((float)tone * 0.0663f) * 200.0f * 6.2831853f / (float)DSP_RATE;
    const float tc = ta / (1.0f + ta);
    const float dmixf = (float)dmix * 0.01f, dfb = (float)p[FX_DFB] * 0.0085f;
    const float rmixf = (float)rmix * 0.01f * 2.0f, rfb = 0.70f + 0.26f * (float)p[FX_RSIZE] * 0.01f;
    const float rd = (float)p[FX_RDAMP] * 0.008f;
    int32_t dt = step * (p[FX_DTIME] == 0 ? 2 : p[FX_DTIME] == 1 ? 3 : 4) / 2;
    uint32_t i, k;
    while (dt >= FX_DLY)                 /* a time that does not fit plays a shorter note value of the same tempo */
        dt /= 2;
    if (dt < 1)
        dt = 1;
    if (!dmix && fx->dly_live) {         /* switched off: the line empties at once */
        for (i = 0; i < FX_DLY; i++)
            fx->dly[i] = 0;
        fx->dly_live = 0;
    }
    if (!rmix && fx->rev_live) {
        for (i = 0; i < FX_COMB_TOTAL; i++)
            fx->comb[i] = 0.0f;
        for (i = 0; i < FX_AP_TOTAL; i++)
            fx->ap[i] = 0.0f;
        for (k = 0; k < FX_COMBS; k++)
            fx->cl[k] = 0.0f;
        fx->rev_live = 0;
    }
    for (i = 0; i < n; i++) {
        float x = in[i], wet = 0.0f, rl = 0.0f, rr = 0.0f, y;
        if (drive)
            x = sat(x * g) * comp;
        if (tone < 100) {
            fx->tone_z += (x - fx->tone_z) * tc;
            x = fx->tone_z;
        }
        y = x;
        if (dmix) {
            uint32_t rp = (fx->dw + FX_DLY - (uint32_t)dt) % FX_DLY;
            float d = (float)fx->dly[rp] * (1.0f / 8192.0f);
            fx->dly[fx->dw] = to_i16(x + d * dfb);
            fx->dw = (fx->dw + 1u) % FX_DLY;
            wet = d * dmixf;
            fx->dly_live = 1;
            y += wet;
        }
        if (rmix) {
            float s = y * 0.12f, o[FX_COMBS], m;
            uint32_t off = 0;
            for (k = 0; k < FX_COMBS; k++) {
                float *b = fx->comb + off, c = b[fx->ci[k]];
                fx->cl[k] = c + (fx->cl[k] - c) * rd;
                b[fx->ci[k]] = s + fx->cl[k] * rfb;
                fx->ci[k] = fx->ci[k] + 1u == COMB_LEN[k] ? 0u : fx->ci[k] + 1u;
                o[k] = c;
                off += COMB_LEN[k];
            }
            m = o[0] + o[1] + o[2] + o[3];
            for (k = 0; k < 2; k++) {    /* the all-pass filters smear the sum; the stereo comes from which combs feed a side */
                float *b = fx->ap + (k ? AP_LEN[0] : 0), z = b[fx->ai[k]], v = m * 0.5f + (k ? o[1] + o[3] : o[0] + o[2]) * 0.5f;
                float out = z - v;
                b[fx->ai[k]] = v + z * 0.5f;
                fx->ai[k] = fx->ai[k] + 1u == AP_LEN[k] ? 0u : fx->ai[k] + 1u;
                if (k)
                    rr = out;
                else
                    rl = out;
            }
            fx->rev_live = 1;
        }
        l[i] = y + rl * rmixf;
        r[i] = y + rr * rmixf;
    }
}
