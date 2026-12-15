/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* A channel's effects, in one fixed order, each with its own settings: drive (soft, hard, fold or crush), a modulation
 * effect (chorus, flanger, phaser or tremolo), a tempo-synced delay and a reverb (room, hall, plate or space). The delay
 * and the reverb run at half the sample rate, which halves their memory and their work. The state is never cleared
 * while an effect is in use, so the tail of a loop's end carries on over the start of the next pass. Plain C99. */
#ifndef FX_H
#define FX_H

#include <stdint.h>

#define FX_NP 16
#define FX_DLY 12288                 /* the delay line, in half-rate samples */
#define FX_MOD 1536                  /* the modulation line, in samples */
#define FX_COMBS 4
#define FX_COMB_TOTAL 2468           /* the combs' lengths, summed (half rate) */
#define FX_AP_TOTAL 498              /* the all-pass filters' lengths, summed */

enum {
    FX_D_TYPE, FX_D_AMT, FX_D_TONE, FX_D_MIX,         /* drive */
    FX_M_TYPE, FX_M_RATE, FX_M_DEPTH, FX_M_MIX,       /* modulation */
    FX_L_TIME, FX_L_FB, FX_L_TONE, FX_L_MIX,          /* delay */
    FX_R_TYPE, FX_R_SIZE, FX_R_DAMP, FX_R_MIX         /* reverb */
};
enum { FXD_SOFT, FXD_HARD, FXD_FOLD, FXD_CRUSH, FXD_N };
enum { FXM_OFF, FXM_CHORUS, FXM_FLANGER, FXM_PHASER, FXM_TREMOLO, FXM_N };
enum { FXR_ROOM, FXR_HALL, FXR_PLATE, FXR_SPACE, FXR_N };
#define FXL_N 7                      /* delay times: 1/16T, 1/16, 1/8T, 1/16 dotted, 1/8, 1/8 dotted, 1/4 */

typedef struct {
    uint8_t max, def;                /* the knob's range and the patch's default */
    const char *name;
    const char *const *labels;       /* for a choice: its words; else 0 */
} fx_def;
extern const fx_def FX_PARAMS[FX_NP];

typedef struct {
    int16_t dly[FX_DLY];
    float mod[FX_MOD];
    float comb[FX_COMB_TOTAL];
    float ap[FX_AP_TOTAL];
    float cl[FX_COMBS];              /* each comb's damping filter */
    float tone_z, dly_z, crush_hold;
    float lfo;                       /* the modulation's phase, 0..1 */
    float phz[2][4][2];              /* the phaser's all-pass stages: input and output memory, for each side */
    float phfb[2];
    float acc;                       /* the first of a pair of samples, waiting for the second */
    float wd[2], wl[2], wr[2];       /* the half-rate stage's last two outputs, interpolated between */
    uint32_t ci[FX_COMBS], ai[2];
    uint32_t dw, mw;
    uint32_t crush_n;
    uint8_t ph;                      /* 0: the next sample is the first of a pair */
    uint8_t half_live;               /* the delay or the reverb holds sound */
} lc_fx;

void fx_defaults(uint8_t *p);
void fx_clear(lc_fx *fx);            /* silence, every state at rest */
/* in -> l, r (replaced). step is the samples in a sixteenth note, for the delay's time. n <= 256 */
void fx_process(lc_fx *fx, const uint8_t *p, int32_t step, const float *in, float *l, float *r, uint32_t n);

#endif
