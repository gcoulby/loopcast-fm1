/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The scene: four independent channels. A channel owns its instrument, its level, pan and mute, and renders from its
 * own state into its own scratch, so it sounds the same whether it is printed alone (a stem) or summed with the
 * others (the mix). Two channels run on each core: lc_core_of says which. Plain C99, float only, no libm. */
#ifndef SCENE_H
#define SCENE_H

#include <stdint.h>

#include "synth.h"

#define LC_CHANNELS 4
#define LC_BLOCK 256u                /* the most frames one render call takes */

typedef struct {
    syn_state syn;                   /* the instrument (a placeholder sine voice until the engines arrive) */
    float level;                     /* 0..1 */
    float pan;                       /* 0 left, 0.5 centre, 1 right */
    uint8_t mute;
    float peak;                      /* the loudest sample of the last block, after level and pan (0 when muted) */
    float tl[LC_BLOCK], tr[LC_BLOCK];   /* the instrument's block, before level and pan */
} lc_channel;

typedef struct {
    lc_channel ch[LC_CHANNELS];
} lc_scene;

void lc_init(lc_scene *s);
int lc_core_of(int ch);              /* 0 or 1: the core that renders the channel */
void lc_note_on(lc_scene *s, int ch, int note, float vel);
void lc_note_off(lc_scene *s, int ch, int note);
void lc_all_off(lc_scene *s);        /* every voice of every channel silent now */
int lc_voices(const lc_scene *s, int ch);   /* sounding voices on the channel */

/* adds the channel's block, with its level and pan, into l and r (n <= LC_BLOCK); a muted channel adds nothing */
void lc_channel_render(lc_scene *s, int ch, float *l, float *r, uint32_t n);
/* adds every channel that lc_core_of puts on `core` into l and r */
void lc_core_render(lc_scene *s, int core, float *l, float *r, uint32_t n);

#endif
