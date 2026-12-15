/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The subtractive engine: two oscillators and a sub oscillator, a resonant state-variable filter, an amplitude and a
 * filter envelope, and an LFO. A patch is SUB_NPARAM small integers (what the knobs show); sub_compile turns them
 * into the floats the voices use. Plain C99, float only. */
#ifndef SUB_H
#define SUB_H

#include <stdint.h>

enum {
    P_WAVE1, P_WAVE2, P_DETUNE, P_MIX, P_SUB, P_PW,
    P_CUTOFF, P_RESO, P_FTYPE, P_FENV, P_KEYTRK,
    P_AA, P_AD, P_AS, P_AR,                  /* amplitude envelope: attack, decay, sustain, release */
    P_FA, P_FD, P_FS, P_FR,                  /* filter envelope */
    P_LRATE, P_LDEPTH, P_LSHAPE, P_LDEST,
    SUB_NPARAM
};

enum { SPK_NUM, SPK_BIP, SPK_ENUM };         /* shown as the number, as the number less 50, or as a word */
typedef struct {
    const char *name;                        /* as a knob's label */
    uint8_t max;                             /* the stored value runs 0 .. max */
    uint8_t kind;
    const char *const *labels;               /* SPK_ENUM: a word for each value */
} sub_param_def;
extern const sub_param_def SUB_PARAMS[SUB_NPARAM];

typedef struct {
    const char *name;
    uint8_t p[SUB_NPARAM];
} sub_preset;
#define SUB_NPRESET 8
extern const sub_preset SUB_PRESETS[SUB_NPRESET];

typedef struct {
    int wave1, wave2, ftype, lshape, ldest;
    float det, mix, sub, pw, norm;           /* osc 2's frequency ratio and level, the sub level, pulse width, mix gain */
    float cut_oct, k, fenv_oct, keytrk;      /* cutoff as log2 Hz, damping, envelope depth in octaves, key tracking */
    float aa, ad, as, ar, fa, fd, fs, fr;    /* envelope coefficients per sample; as and fs are sustain levels */
    float lfo_inc, ldepth;                   /* cycles per sample, 0..1 */
} sub_comp;

typedef struct {
    int note;                                /* MIDI note */
    uint8_t astage, fstage;                  /* 1 attack, 2 decay and sustain, 4 release */
    float aenv, fenv, vel, inc;              /* inc: cycles per sample at the note's pitch */
    float p1, p2, ps;                        /* oscillator phases */
    float ic1, ic2;                          /* filter state */
} sub_voice;

typedef struct {
    float phase, sh;
    uint32_t cycle;
} sub_lfo;

void sub_compile(sub_comp *c, const uint8_t *p);
void sub_lfo_init(sub_lfo *l);
float sub_lfo_step(sub_lfo *l, const sub_comp *c, uint32_t len, uint32_t seed);   /* -1..1, then advances len samples */
void sub_voice_start(sub_voice *v, const sub_comp *c, int note, float vel, int fresh, uint32_t seed);
void sub_voice_release(sub_voice *v);
/* adds n frames (n <= 32) into out; the LFO value is held for the span. Returns 0 when the voice has ended */
int sub_voice_render(sub_voice *v, const sub_comp *c, float lfo, float *out, uint32_t n);

#endif
