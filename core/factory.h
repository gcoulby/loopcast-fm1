/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* A scene is everything that is heard: four channels with their patches and effects, and their patterns, the tempo, the
 * loop and the scale. This file holds the saved form, the blank scene and the factory scenes that ship in the firmware.
 * Plain C99. */
#ifndef FACTORY_H
#define FACTORY_H

#include <stdint.h>

#include "engine.h"
#include "fx.h"
#include "scene.h"
#include "seq.h"

#define LC_NFACTORY 19
#define LC_NGENRE 6                  /* the factory scenes' kinds of music; the player's own are the one after */
#define LC_NAME 12                   /* a scene's name, with its end */

typedef struct {
    uint8_t eng, preset, level, pan, mute, cap;
    int8_t trans;
    uint8_t p[LC_NP];
    uint8_t fx[FX_NP];
} lc_chan_data;

typedef struct {
    uint32_t magic;
    char name[LC_NAME];
    lc_chan_data ch[LC_CHANNELS];
    seq_song song;
} lc_scene_data;

#define LC_SCENE_MAGIC 0x4C435333u   /* "LCS3" */

void lc_scene_blank(lc_scene_data *d);                  /* the four starting instruments, every pattern empty */
int lc_factory_load(int n, lc_scene_data *d);           /* a factory scene: 0 on success */
const char *lc_factory_name(int n);                    /* its name, without building it */
int lc_factory_genre(int n);                            /* its kind of music, 0 .. LC_NGENRE - 1 (the factory scenes are grouped by it) */
const char *lc_genre_name(int g);                       /* a genre's name; USER past the last */
int lc_scene_valid(const lc_scene_data *d);             /* every field in its range */

void lc_scene_apply(lc_scene *sc, const lc_scene_data *d);   /* the channels' patches, effects, levels and tempo into a scene */

#endif
