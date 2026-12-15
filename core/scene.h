/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The scene: four channels, each with an engine and a patch, a level, a pan and a mute. Two channels share a voice
 * pool on each core (lc_core_of says which): a voice is taken when a note starts, a channel never holds more than
 * its cap, and when the pool runs out the oldest voice goes, one already fading first. While the caps on a core
 * add up to no more than the pool, a channel never takes another's voice, so it sounds the same alone (a stem) as
 * in the mix. Plain C99, float only, no libm. */
#ifndef SCENE_H
#define SCENE_H

#include <stdint.h>

#include "dsp.h"
#include "engine.h"
#include "fx.h"

#define LC_CHANNELS 4
#define LC_BLOCK 256u                /* the most frames one render call takes */
#define LC_POOL 12                   /* voices on each core */
#define LC_CAP_MAX 8                 /* the most a channel may hold */
#define LC_CAP_DEFAULT 6

typedef struct {
    vox_voice d;
    uint8_t used, ch, gate;
    uint32_t age;                    /* the note's number in its pool, for finding the oldest */
} lc_voice;

typedef struct {
    lc_voice v[LC_POOL];
    uint32_t clock;
} lc_pool;

typedef struct {
    uint8_t engine;                  /* EN_SUB ... */
    uint8_t p[LC_NP];                /* the patch, as the knobs show it */
    volatile uint32_t ver;           /* counts changes to the patch: the render compiles it when this has moved */
    uint32_t comp_ver;
    vox_comp comp;
    vox_lfo lfo;
    float level;                     /* 0..1 */
    float pan;                       /* 0 left, 0.5 centre, 1 right */
    uint8_t mute, cap;
    uint8_t lock_id;                 /* a parameter locked for the current step (LC_NP: none) */
    uint8_t lock_val;
    float peak;                      /* the loudest sample of the last block, after level and pan (0 when muted) */
    float tl[LC_BLOCK];              /* the channel's voices, summed, before the effects, level and pan */
    float fl[LC_BLOCK], fr[LC_BLOCK];    /* after the effects */
    uint8_t fxp[FX_NP];              /* the effects' settings */
} lc_channel;

typedef struct {
    lc_channel ch[LC_CHANNELS];
    lc_pool pool[2];
    wt_bank wt;                      /* the wavetables, built by lc_init */
    lc_fx fx[LC_CHANNELS];           /* each channel's effects */
    volatile int32_t step_samples;   /* a sixteenth note in samples, for the delays */
    int8_t stem;                     /* -1: every channel is heard; else only this one (a stem pass) */
} lc_scene;

void lc_init(lc_scene *s);
static inline __attribute__((always_inline)) int lc_core_of(int ch) { return ch >> 1; }   /* the core that renders a channel: 0 and 1, then 2 and 3 */
void lc_patch_set(lc_scene *s, int ch, int engine, const uint8_t *p);   /* a whole patch, for an engine */
void lc_param_set(lc_scene *s, int ch, int idx, int v);
void lc_cap_set(lc_scene *s, int ch, int cap);
void lc_lock_set(lc_scene *s, int ch, int id, int val);   /* id LC_NP or more clears the lock */
void lc_fx_set(lc_scene *s, int ch, int idx, int v);      /* one effect setting */
void lc_stem_set(lc_scene *s, int ch);                    /* -1: the mix */
void lc_note_on(lc_scene *s, int ch, int note, float vel);
void lc_note_off(lc_scene *s, int ch, int note);
void lc_all_off(lc_scene *s);        /* every voice of every channel silent now */
int lc_voices(const lc_scene *s, int ch);        /* sounding voices on the channel */
int lc_pool_used(const lc_scene *s, int core);   /* voices in use on the core */
int lc_oversubscribed(const lc_scene *s, int core);   /* 1: the caps on the core add up to more than its pool */

/* adds the channel's block, with its level and pan, into l and r (n <= LC_BLOCK); a muted channel adds nothing */
void lc_channel_render(lc_scene *s, int ch, float *l, float *r, uint32_t n);
/* adds every channel that lc_core_of puts on `core` into l and r */
void lc_core_render(lc_scene *s, int core, float *l, float *r, uint32_t n);

#endif
