/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "fx.h"

#include "dsp.h"

static const char *const DRIVE_NAMES[FXD_N] = {"SOFT", "HARD", "FOLD", "CRUSH"};
static const char *const MOD_NAMES[FXM_N] = {"OFF", "CHORUS", "FLANGE", "PHASER", "TREMOLO"};
static const char *const TIME_NAMES[FXL_N] = {"1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/8.", "1/4"};
static const char *const ROOM_NAMES[FXR_N] = {"ROOM", "HALL", "PLATE", "SPACE"};

const fx_def FX_PARAMS[FX_NP] = {
    {FXD_N - 1, 0, "TYPE", DRIVE_NAMES}, {100, 0, "DRIVE", 0}, {100, 100, "TONE", 0}, {100, 100, "MIX", 0},
    {FXM_N - 1, 0, "TYPE", MOD_NAMES},   {100, 40, "RATE", 0}, {100, 50, "DEPTH", 0}, {100, 50, "MIX", 0},
    {FXL_N - 1, 4, "TIME", TIME_NAMES},  {100, 40, "FEEDBK", 0}, {100, 70, "TONE", 0}, {100, 0, "MIX", 0},
    {FXR_N - 1, 1, "TYPE", ROOM_NAMES},  {100, 60, "SIZE", 0}, {100, 50, "DAMP", 0},   {100, 0, "MIX", 0},
};

static const uint16_t COMB_LEN[FX_COMBS] = {558, 594, 638, 678};
static const uint16_t AP_LEN[2] = {278, 220};
static const float TIME_STEPS[FXL_N] = {2.0f / 3.0f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 3.0f, 4.0f};   /* in sixteenths */

void fx_defaults(uint8_t *p)
{
    int i;
    for (i = 0; i < FX_NP; i++)
        p[i] = FX_PARAMS[i].def;
}

HOT static void clear_half(lc_fx *fx)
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
    fx->ai[0] = fx->ai[1] = 0;
    fx->dw = 0;
    fx->dly_z = 0.0f;
    fx->acc = 0.0f;
    fx->wd[0] = fx->wd[1] = fx->wl[0] = fx->wl[1] = fx->wr[0] = fx->wr[1] = 0.0f;
    fx->ph = 0;
    fx->half_live = 0;
}

void fx_clear(lc_fx *fx)
{
    uint32_t i, k, s;
    FAR(clear_half)(fx);
    for (i = 0; i < FX_MOD; i++)
        fx->mod[i] = 0.0f;
    for (k = 0; k < 2; k++) {
        for (s = 0; s < 4; s++)
            fx->phz[k][s][0] = fx->phz[k][s][1] = 0.0f;
        fx->phfb[k] = 0.0f;
    }
    fx->mw = 0;
    fx->tone_z = 0.0f;
    fx->crush_hold = 0.0f;
    fx->crush_n = 0;
    fx->lfo = 0.0f;
}

DSP_INL float sat(float x)                /* a soft clip: full scale at three, no slope there */
{
    x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

DSP_INL float fold(float x)               /* a triangle fold: folds back each time it passes full scale */
{
    float t = (x + 1.0f) * 0.25f;
    int i = (int)t;
    if ((float)i > t)
        i--;
    t -= (float)i;
    t = t * 4.0f - 2.0f;
    return (t < 0.0f ? -t : t) - 1.0f;
}

DSP_INL int16_t to_i16(float x)
{
    x *= 8192.0f;
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}

DSP_INL float lfo_at(float ph)            /* -1..1 */
{
    ph -= (float)(int)ph;
    if (ph < 0.0f)
        ph += 1.0f;
    return dsp_sin(ph);
}

DSP_INL float line_read(const float *line, uint32_t w, float back)   /* the sample `back` samples ago, linearly interpolated */
{
    int32_t n = (int32_t)back;
    float f = back - (float)n;
    uint32_t a = (w + FX_MOD - (uint32_t)n) % FX_MOD, b = (a + FX_MOD - 1u) % FX_MOD;
    return line[a] + (line[b] - line[a]) * f;
}

DSP_INL float allpass(float *z, float a, float x)    /* a first-order all-pass, z holds [input, output] */
{
    float y = a * x + z[0] - a * z[1];
    z[0] = x;
    z[1] = y;
    return y;
}

HOT void fx_process(lc_fx *fx, const uint8_t *p, int32_t step, const float *in, float *l, float *r, uint32_t n)
{
    const int dtype = p[FX_D_TYPE], damt = p[FX_D_AMT], tone = p[FX_D_TONE], mtype = p[FX_M_TYPE];
    const int lmix = p[FX_L_MIX], rmix = p[FX_R_MIX], rtype = p[FX_R_TYPE];
    const float dmixf = (float)p[FX_D_MIX] * 0.01f;
    const float g = 1.0f + (float)damt * 0.07f, comp = dtype == FXD_FOLD ? 0.7f : 1.0f / (1.0f + 0.5f * (g - 1.0f));
    const float ta = dsp_exp2((float)tone * 0.0663f) * 200.0f * 6.2831853f / DSP_RATE, tc = ta / (1.0f + ta);
    const float mrate = (0.1f + (float)p[FX_M_RATE] * 0.06f) / DSP_RATE, mdepth = (float)p[FX_M_DEPTH] * 0.01f;
    const float mmix = (float)p[FX_M_MIX] * 0.01f;
    const float lmixf = (float)lmix * 0.01f, lfb = (float)p[FX_L_FB] * 0.0095f;
    const float lta = dsp_exp2((float)p[FX_L_TONE] * 0.0663f) * 200.0f * 6.2831853f / (DSP_RATE * 0.5f);
    const float ltc = lta / (1.0f + lta);
    const float rmixf = (float)rmix * 0.01f * 2.0f;
    const int bits = 16 - damt * 12 / 100, hold = 1 + damt / 12;
    float rfb, rd, rscale, rin = 0.12f;
    int32_t dt = (int32_t)((float)step * TIME_STEPS[p[FX_L_TIME] < FXL_N ? p[FX_L_TIME] : 0]) / 2;
    uint32_t i, k, clen[FX_COMBS];
    const float s = (float)p[FX_R_SIZE] * 0.01f;
    switch (rtype) {
    case FXR_ROOM: rscale = 0.55f; rfb = 0.60f + 0.28f * s; rd = (float)p[FX_R_DAMP] * 0.008f; break;
    case FXR_PLATE: rscale = 0.8f; rfb = 0.74f + 0.22f * s; rd = (float)p[FX_R_DAMP] * 0.004f; break;
    case FXR_SPACE: rscale = 1.0f; rfb = 0.86f + 0.125f * s; rd = 0.2f + (float)p[FX_R_DAMP] * 0.006f; break;
    default: rscale = 1.0f; rfb = 0.70f + 0.26f * s; rd = (float)p[FX_R_DAMP] * 0.008f; break;
    }
    for (k = 0; k < FX_COMBS; k++)
        clen[k] = (uint32_t)((float)COMB_LEN[k] * rscale);
    while (dt >= FX_DLY)                 /* a time that does not fit plays a shorter note value of the same tempo */
        dt /= 2;
    if (dt < 1)
        dt = 1;
    if (!lmix && !rmix && fx->half_live)
        clear_half(fx);
    else if (!lmix && fx->half_live) {   /* the delay switched off: its line empties */
        for (i = 0; i < FX_DLY; i++)
            fx->dly[i] = 0;
        fx->dly_z = 0.0f;
    }
    for (i = 0; i < n; i++) {
        float x = in[i], xl, xr, wetd = 0.0f, wetl = 0.0f, wetr = 0.0f;
        if (damt) {                      /* drive */
            float y;
            switch (dtype) {
            case FXD_HARD: y = x * g; y = (y > 1.0f ? 1.0f : y < -1.0f ? -1.0f : y) * comp; break;
            case FXD_FOLD: y = fold(x * g) * comp; break;
            case FXD_CRUSH:
                if (fx->crush_n == 0) {
                    float lv = (float)(1 << (bits > 1 ? bits - 1 : 1)), q = x * lv;
                    int qi = (int)(q < 0.0f ? q - 0.5f : q + 0.5f);
                    fx->crush_hold = (float)qi / lv;
                }
                fx->crush_n = fx->crush_n + 1u >= (uint32_t)hold ? 0u : fx->crush_n + 1u;
                y = fx->crush_hold;
                break;
            default: y = sat(x * g) * comp; break;
            }
            x += (y - x) * dmixf;
        }
        if (tone < 100) {
            fx->tone_z += (x - fx->tone_z) * tc;
            x = fx->tone_z;
        }
        xl = xr = x;
        if (mtype != FXM_OFF) {          /* modulation */
            float ph = fx->lfo, a, b;
            fx->lfo += mrate;
            if (fx->lfo >= 1.0f)
                fx->lfo -= 1.0f;
            if (mtype == FXM_TREMOLO) {
                float gt = 1.0f - mdepth * 0.5f * (1.0f - lfo_at(ph));
                xl = xr = x + (x * gt - x) * mmix;
            } else if (mtype == FXM_PHASER) {
                int side, st;
                float out[2];
                for (side = 0; side < 2; side++) {
                    float lf = 0.5f + 0.5f * lfo_at(ph + 0.25f * (float)side), w = 0.012f + lf * mdepth * 0.12f;
                    float a1 = (1.0f - w) / (1.0f + w), y = x + fx->phfb[side] * 0.4f;
                    for (st = 0; st < 4; st++)
                        y = allpass(fx->phz[side][st], a1, y);
                    fx->phfb[side] = y;
                    out[side] = y;
                }
                xl = x + out[0] * mmix;
                xr = x + out[1] * mmix;
            } else {
                const int flange = mtype == FXM_FLANGER;
                float base = flange ? 40.0f : 530.0f, span = flange ? 40.0f + mdepth * 160.0f : 20.0f + mdepth * 440.0f;
                a = line_read(fx->mod, fx->mw, base + span * (0.5f + 0.5f * lfo_at(ph)) + 1.0f);
                b = line_read(fx->mod, fx->mw, base + span * (0.5f + 0.5f * lfo_at(ph + 0.25f)) + 1.0f);
                fx->mod[fx->mw] = flange ? x + a * 0.5f : x;
                fx->mw = (fx->mw + 1u) % FX_MOD;
                xl = x + a * mmix;
                xr = x + b * mmix;
            }
        }
        if (lmix || rmix) {              /* the half-rate stage: a pair of samples becomes one */
            float mid = 0.5f * (xl + xr);
            if (!fx->ph) {
                fx->acc = mid;
                fx->ph = 1;
                wetd = fx->wd[1];
                wetl = fx->wl[1];
                wetr = fx->wr[1];
            } else {
                float m = 0.5f * (fx->acc + mid), dd = 0.0f, rl = 0.0f, rr = 0.0f, o[FX_COMBS], sum;
                fx->ph = 0;
                if (lmix) {
                    uint32_t rp = (fx->dw + FX_DLY - (uint32_t)dt) % FX_DLY;
                    float d = (float)fx->dly[rp] * (1.0f / 8192.0f);
                    fx->dly_z += (d - fx->dly_z) * ltc;
                    dd = fx->dly_z;
                    fx->dly[fx->dw] = to_i16(m + dd * lfb);
                    fx->dw = (fx->dw + 1u) % FX_DLY;
                }
                if (rmix) {
                    float sin_ = (m + dd * lmixf) * rin;
                    uint32_t off = 0;
                    for (k = 0; k < FX_COMBS; k++) {
                        float *bf = fx->comb + off, c;
                        if (fx->ci[k] >= clen[k])
                            fx->ci[k] = 0;
                        c = bf[fx->ci[k]];
                        fx->cl[k] = c + (fx->cl[k] - c) * rd;
                        bf[fx->ci[k]] = sin_ + fx->cl[k] * rfb;
                        fx->ci[k] = fx->ci[k] + 1u >= clen[k] ? 0u : fx->ci[k] + 1u;
                        o[k] = c;
                        off += COMB_LEN[k];
                    }
                    sum = o[0] + o[1] + o[2] + o[3];
                    for (k = 0; k < 2; k++) {    /* the all-pass filters smear the sum; the stereo comes from which combs feed a side */
                        float *bf = fx->ap + (k ? AP_LEN[0] : 0u), z = bf[fx->ai[k]];
                        float v = sum * 0.5f + (k ? o[1] + o[3] : o[0] + o[2]) * 0.5f, out = z - v;
                        bf[fx->ai[k]] = v + z * 0.5f;
                        fx->ai[k] = fx->ai[k] + 1u == AP_LEN[k] ? 0u : fx->ai[k] + 1u;
                        if (k)
                            rr = out;
                        else
                            rl = out;
                    }
                }
                fx->wd[0] = fx->wd[1];
                fx->wl[0] = fx->wl[1];
                fx->wr[0] = fx->wr[1];
                fx->wd[1] = dd;
                fx->wl[1] = rl;
                fx->wr[1] = rr;
                wetd = 0.5f * (fx->wd[0] + dd);
                wetl = 0.5f * (fx->wl[0] + rl);
                wetr = 0.5f * (fx->wr[0] + rr);
            }
            fx->half_live = 1;
        }
        l[i] = xl + wetd * lmixf + wetl * rmixf;
        r[i] = xr + wetd * lmixf + wetr * rmixf;
    }
}
