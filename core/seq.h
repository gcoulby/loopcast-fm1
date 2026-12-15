/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The sequencer: each channel has four patterns of up to 32 steps, one chosen at a time, and the scene loops a whole
 * number of bars. A step holds a note (played as a chord when the channel's chord mode is on), a velocity, a gate
 * length and one parameter lock. The scale lock pulls every note into key. Time is counted in whole samples, so the
 * loop is the same length every pass. Plain C99. */
#ifndef SEQ_H
#define SEQ_H

#include <stdint.h>

#include "scene.h"

#define SEQ_STEPS 32                 /* the longest pattern */
#define SEQ_PATS 4                   /* patterns a channel holds */
#define SEQ_NONE 255                 /* no lock */

typedef struct {
    uint8_t note;                    /* 0 is a rest; else the key as played, before the channel's transpose */
    uint8_t vel;                     /* 1 .. 127 */
    uint8_t len;                     /* the gate, in quarters of a step (1 .. 64) */
    uint8_t lock_id, lock_val;       /* a parameter and its value for this step; lock_id SEQ_NONE: none */
} seq_step;

typedef struct {
    seq_step s[SEQ_STEPS];
    uint8_t length;                  /* 1 .. SEQ_STEPS */
} seq_pat;

typedef struct {
    seq_pat pat[SEQ_PATS];
    uint8_t cur;                     /* the pattern that plays */
    uint8_t chord;                   /* 0 off, else a chord type */
} seq_trk;

typedef struct {                     /* everything that is saved */
    seq_trk trk[LC_CHANNELS];
    uint8_t bpm;                     /* 60 .. 200 */
    uint8_t bars;                    /* the loop: 1, 2 or 4 bars of 16 steps */
    uint8_t scale;                   /* 0 off (every note), else a scale */
    uint8_t root;                    /* 0 .. 11 */
} seq_song;

enum { SC_OFF, SC_MAJOR, SC_MINOR, SC_DORIAN, SC_PENT_MAJ, SC_PENT_MIN, SC_BLUES, SC_N };
enum { CH_OFF, CH_TRIAD, CH_7TH, CH_SUS, CH_POWER, CH_OCT, CH_N };
extern const char *const SEQ_SCALE_NAME[SC_N];
extern const char *const SEQ_CHORD_NAME[CH_N];

typedef struct {
    seq_song song;
    uint8_t playing;
    int32_t step;                    /* the loop step playing now */
    int32_t to_step;                 /* samples to the next step */
    int32_t rem;                     /* the tempo's remainder, so a step is a whole number of samples that average out */
    int32_t step_len;                /* the samples in the current step */
    int32_t to_off[LC_CHANNELS];     /* samples to a channel's gate end, or -1 */
    uint8_t held[LC_CHANNELS][4];
    uint8_t nheld[LC_CHANNELS];
    uint32_t pass;                   /* loops completed since the start */
} seq_t;

void seq_song_default(seq_song *s);                  /* the first loop a new scene holds */
int seq_song_valid(const seq_song *g);               /* every field in its range */
void seq_init(seq_t *q);
int seq_quantize(int note, int scale, int root);     /* the nearest note in the scale (the lower on a tie) */
int seq_chord(int *out, int note, int chord, int scale, int root);   /* the notes of a chord on note; returns how many */
int32_t seq_loop_steps(const seq_song *s);
void seq_start(seq_t *q, lc_scene *sc, const int8_t *trans);   /* from the top of the loop */
void seq_stop(seq_t *q, lc_scene *sc);
uint32_t seq_until(const seq_t *q);                  /* samples to the next event: the most to render before seq_advance */
void seq_advance(seq_t *q, lc_scene *sc, const int8_t *trans, uint32_t n);   /* n <= seq_until */
int seq_nearest_step(const seq_t *q, int ch);        /* the step of a channel's pattern nearest to now, for recording */
void seq_write(seq_t *q, int ch, int step, int note, int vel, int len);      /* note 0 clears the step */
/* plays a note now as the channel would (the scale lock and chord mode applied): the keys */
int seq_expand(const seq_t *q, int *out, int ch, int note);

#endif
