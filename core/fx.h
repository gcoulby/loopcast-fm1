/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* A channel's effects, in one fixed order: drive, tone, a tempo-synced delay, and a reverb. The state is never cleared
 * while the effects are in use, so the tail of a loop's end carries on over the start of the next pass. Plain C99. */
#ifndef FX_H
#define FX_H

#include <stdint.h>

#define FX_NP 8
#define FX_DLY 12288                 /* the delay line, in samples */
#define FX_COMBS 4
#define FX_COMB_TOTAL 4937           /* the combs' lengths, summed */
#define FX_AP_TOTAL 997              /* the all-pass filters' lengths, summed */

enum { FX_DRIVE, FX_TONE, FX_DTIME, FX_DMIX, FX_DFB, FX_RMIX, FX_RSIZE, FX_RDAMP };

typedef struct {
    uint8_t max, def;                /* the knob's range and the patch's default */
    const char *name;
    const char *const *labels;       /* for a choice: its words; else 0 */
} fx_def;
extern const fx_def FX_PARAMS[FX_NP];

typedef struct {
    int16_t dly[FX_DLY];
    uint32_t dw;                     /* the delay's write position */
    float comb[FX_COMB_TOTAL];
    float cl[FX_COMBS];              /* each comb's damping filter */
    uint32_t ci[FX_COMBS];
    float ap[FX_AP_TOTAL];
    uint32_t ai[2];
    float tone_z;
    uint8_t dly_live, rev_live;      /* the delay and the reverb hold sound */
} lc_fx;

void fx_defaults(uint8_t *p);
void fx_clear(lc_fx *fx);            /* silence, every state at rest */
/* in -> l, r (replaced). step is the samples in a sixteenth note, for the delay's time. n <= 256 */
void fx_process(lc_fx *fx, const uint8_t *p, int32_t step, const float *in, float *l, float *r, uint32_t n);

#endif
