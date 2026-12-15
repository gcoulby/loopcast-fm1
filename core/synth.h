/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The engine core's starting point: plain C99, no FM-1 and no OS, so it compiles for the device and natively for the
 * host tests. Single-precision floats only (the AC79 has no double FPU), no libm (its own sine), no allocation, and
 * the same output for the same input every time (randomness from a counter-based hash).
 *
 * A pool of voices, each a sine with a decaying envelope, rendered a block at a time. Replace it with the firmware's
 * own engine; keep the shape: state in one struct the app owns, events in, a block of stereo floats out. */
#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>

#define SYN_VOICES 8
#define SYN_RATE 44100.0f            /* fm1-base renders at 44.1 kHz */

typedef struct {
    float phase, inc;                /* phase in cycles [0, 1) */
    float amp, decay;                /* envelope: amp *= decay each sample */
    uint32_t age;                    /* for stealing: the oldest goes first */
    int note;                        /* -1: free */
} syn_voice;

typedef struct {
    syn_voice v[SYN_VOICES];
    uint32_t clock;                  /* notes started, for ages */
    float level;                     /* 0..1 */
} syn_state;

void syn_init(syn_state *s);
void syn_note_on(syn_state *s, int note, float vel);
void syn_note_off(syn_state *s, int note);
void syn_render(syn_state *s, float *l, float *r, uint32_t n);   /* adds nothing: writes n frames */
int syn_active(const syn_state *s);

float syn_sin(float cycles);         /* sin(2 pi x), from a table (syn_init fills it): no libm */
float syn_mtof(float note);          /* MIDI note to Hz */
uint32_t syn_rand(uint32_t seed, uint32_t id, uint32_t stream, uint32_t index);   /* stateless, counter-based */

#endif
