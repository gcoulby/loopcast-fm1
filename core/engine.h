/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The sound engines and the voice they share. A patch is LC_NP small integers (what the knobs show): the first
 * LC_NCOMMON are the same for every engine (filter, envelopes, LFO), the rest belong to the engine. An engine makes
 * the raw oscillator signal for a voice; the voice shell (voice.c) adds the filter, the envelopes and the LFO.
 * Plain C99, float only, no libm. */
#ifndef ENGINE_H
#define ENGINE_H

#include <stdint.h>

enum {
    P_CUTOFF, P_RESO, P_FTYPE, P_FENV, P_KEYTRK,
    P_AA, P_AD, P_AS, P_AR,                  /* amplitude envelope: attack, decay, sustain, release */
    P_FA, P_FD, P_FS, P_FR,                  /* filter envelope */
    P_LRATE, P_LDEPTH, P_LSHAPE, P_LDEST,
    P_E0                                     /* the engine's own parameters follow */
};
#define LC_NCOMMON P_E0
#define LC_NENG_P 18
#define LC_NP (LC_NCOMMON + LC_NENG_P)

enum { EN_SUB, EN_FM, EN_WT, EN_ADD, EN_WS, EN_BASS, EN_DRUM, LC_NENGINES };
enum { SPK_NUM, SPK_BIP, SPK_ENUM };         /* shown as the number, as the number less 50, or as a word */
typedef struct {
    const char *name;                        /* as a knob's label */
    uint8_t max;                             /* the stored value runs 0 .. max */
    uint8_t kind;
    const char *const *labels;               /* SPK_ENUM: a word for each value */
} param_def;

/* the wavetables: built once from recipes, so there are no tables to store in flash */
#define WT_TABLES 16
#define WT_FRAMES 8
#define WT_LEN 256
typedef struct {
    int16_t t[WT_TABLES][WT_FRAMES][WT_LEN];
    int ready;
} wt_bank;
void wt_build(wt_bank *b);

typedef union {
    struct { int w1, w2; float det, mix, sub, pw, norm; } sub;
    struct { int alg; float fb, ratio[4], lvl[4], idxenv; } fm;
    struct { const int16_t *base; float pos, scan, det, mix, sub, oct2; } wt;
    struct { float h[16], bright, spread, norm; } add;
    struct { float lv[3], det, drive, bias, wet, envamt; int shape; } ws;
    struct { int wave; float pw, det, mix, sub, bite, growl, punch, pdecay; } bass;
    struct { int kit, snd, map; float tune, decay, tone, snap, drive; } drum;
} eng_comp;

typedef union {
    struct { float p1, p2, ps; } sub;
    struct { float ph[4], fb; } fm;
    struct { float p1, p2, ps; } wt;
    struct { float ph[16]; } add;
    struct { float ph[3]; } ws;
    struct { float p1, p2, ps, pg, penv; } bass;
    struct { float t, ph[6], env, env2, penv, f1, f2, f3, f0; uint32_t rng; int snd, n; } drum;
} eng_state;

typedef struct {
    const char *name;
    uint8_t nparam;                          /* the engine's own parameters */
    const param_def *pdef;
    void (*compile)(eng_comp *c, const uint8_t *ep, const wt_bank *wt);
    void (*start)(eng_state *s, int note, uint32_t seed);
    /* n raw samples at inc cycles a sample; tmod -1..1 is the LFO's push on the timbre, fenv 0..1 the filter envelope */
    void (*render)(eng_state *s, const eng_comp *c, float inc, float tmod, float fenv, float *raw, uint32_t n);
} engine_def;
extern const engine_def ENGINES[LC_NENGINES];

/* the common parameters, and the presets (a patch for one engine) */
extern const param_def COMMON_PARAMS[LC_NCOMMON];
typedef struct {
    const char *name;
    uint8_t engine;
    uint8_t p[LC_NP];
} preset_t;
#define LC_NPRESET 60
extern const preset_t PRESETS[LC_NPRESET];
const param_def *param_def_of(int engine, int idx);   /* idx 0 .. LC_NP-1; 0 when the engine has no such parameter */
int preset_first(int engine);                         /* the first preset of an engine */
int preset_next(int engine, int cur, int dir);        /* the preset a step from cur within its engine */

/* the voice shell */
typedef struct {
    int engine, ftype, lshape, ldest;
    float cut_oct, k, fenv_oct, keytrk;      /* cutoff as log2 Hz, damping, envelope depth in octaves, key tracking */
    float aa, ad, as, ar, fa, fd, fs, fr;    /* envelope coefficients per sample; as and fs are sustain levels */
    float lfo_inc, ldepth;                   /* cycles per sample, 0..1 */
    eng_comp e;
} vox_comp;

typedef struct {
    int note;                                /* MIDI note */
    uint8_t astage, fstage;                  /* 1 attack, 2 decay and sustain, 4 release */
    float aenv, fenv, vel, inc;              /* inc: cycles per sample at the note's pitch */
    float ic1, ic2;                          /* filter state */
    eng_state e;
} vox_voice;

typedef struct {
    float phase, sh;
    uint32_t cycle;
} vox_lfo;

void vox_compile(vox_comp *c, int engine, const uint8_t *p, const wt_bank *wt);
void vox_lfo_init(vox_lfo *l);
float vox_lfo_step(vox_lfo *l, const vox_comp *c, uint32_t len, uint32_t seed);   /* -1..1, then advances len samples */
void vox_voice_start(vox_voice *v, const vox_comp *c, int note, float vel, int fresh, uint32_t seed);
void vox_voice_release(vox_voice *v);
/* adds n frames (n <= 32) into out; the LFO value is held for the span. Returns 0 when the voice has ended */
int vox_voice_render(vox_voice *v, const vox_comp *c, float lfo, float *out, uint32_t n);

#endif
