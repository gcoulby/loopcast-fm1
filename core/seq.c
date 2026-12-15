/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "seq.h"

#define SAMPLES_PER_MIN_16 661500    /* 44100 * 60 / 4: a step's samples times the tempo */

const char *const SEQ_SCALE_NAME[SC_N] = {"OFF", "MAJOR", "MINOR", "DORIAN", "PENT MAJ", "PENT MIN", "BLUES"};
const char *const SEQ_CHORD_NAME[CH_N] = {"OFF", "TRIAD", "7TH", "SUS", "POWER", "OCT"};

static const uint16_t SCALE_MASK[SC_N] = {
    0xFFFu,                                  /* every note */
    0xAB5u,                                  /* 0 2 4 5 7 9 11 */
    0x5ADu,                                  /* 0 2 3 5 7 8 10 */
    0x6B5u,                                  /* 0 2 3 5 7 9 10 */
    0x295u,                                  /* 0 2 4 7 9 */
    0x4A9u,                                  /* 0 3 5 7 10 */
    0x4E9u,                                  /* 0 3 5 6 7 10 */
};

static int in_scale(int note, int scale, int root)
{
    int d = ((note - root) % 12 + 12) % 12;
    return SCALE_MASK[scale] >> d & 1;
}

int seq_quantize(int note, int scale, int root)
{
    int d;
    if (scale <= 0 || scale >= SC_N)
        return note;
    for (d = 0; d < 7; d++) {                /* downwards first, so a tie goes to the lower note */
        if (note - d >= 0 && in_scale(note - d, scale, root))
            return note - d;
        if (note + d <= 127 && in_scale(note + d, scale, root))
            return note + d;
    }
    return note;
}

/* the note `steps` scale degrees above a note that is in the scale */
static int degree_up(int note, int steps, int scale, int root)
{
    while (steps > 0 && note < 127) {
        note++;
        if (in_scale(note, scale, root))
            steps--;
    }
    return note;
}

int seq_chord(int *out, int note, int chord, int scale, int root)
{
    static const uint8_t SEMI[CH_N][4] = {{0, 0, 0, 0}, {0, 4, 7, 0}, {0, 4, 7, 11}, {0, 5, 7, 0}, {0, 7, 12, 0}, {0, 12, 0, 0}};
    static const uint8_t DEG[CH_N][4] = {{0, 0, 0, 0}, {0, 2, 4, 0}, {0, 2, 4, 6}, {0, 3, 4, 0}, {0, 4, 7, 0}, {0, 7, 0, 0}};
    static const uint8_t COUNT[CH_N] = {1, 3, 4, 3, 3, 2};
    int i, n = chord > 0 && chord < CH_N ? COUNT[chord] : 1;
    if (n == 1) {
        out[0] = note;
        return 1;
    }
    for (i = 0; i < n; i++) {
        int v = scale > 0 && scale < SC_N ? degree_up(note, DEG[chord][i], scale, root) : note + SEMI[chord][i];
        out[i] = v > 127 ? 127 : v;
    }
    return n;
}

int32_t seq_loop_steps(const seq_song *s) { return 16 * (s->bars < 1 ? 1 : s->bars > 4 ? 4 : s->bars); }

static void put(seq_pat *p, int i, int note, int vel, int len)
{
    p->s[i].note = (uint8_t)note;
    p->s[i].vel = (uint8_t)vel;
    p->s[i].len = (uint8_t)len;
    p->s[i].lock_id = SEQ_NONE;
    p->s[i].lock_val = 0;
}

void seq_song_default(seq_song *s)
{
    /* a slow loop in C minor: a pad, a bass, an arpeggio and a sparse lead (pattern A; the others start empty) */
    static const uint8_t PAD[2][2] = {{0, 60}, {8, 56}}, BASS[6][2] = {{0, 48}, {3, 48}, {6, 51}, {8, 44}, {11, 44}, {14, 46}},
                         ARP[8][2] = {{0, 67}, {2, 72}, {4, 75}, {6, 72}, {8, 68}, {10, 72}, {12, 75}, {14, 72}},
                         LEAD[3][2] = {{4, 79}, {10, 77}, {13, 75}};
    int c, p, i;
    for (c = 0; c < LC_CHANNELS; c++) {
        seq_trk *t = &s->trk[c];
        for (p = 0; p < SEQ_PATS; p++) {
            seq_pat *pt = &t->pat[p];
            pt->length = 16;
            for (i = 0; i < SEQ_STEPS; i++)
                put(pt, i, 0, 100, 4);
        }
        t->cur = 0;
        t->chord = 0;
    }
    s->trk[0].chord = CH_TRIAD;
    for (i = 0; i < 2; i++)
        put(&s->trk[0].pat[0], PAD[i][0], PAD[i][1], 80, 30);
    for (i = 0; i < 6; i++)
        put(&s->trk[1].pat[0], BASS[i][0], BASS[i][1], 105, 10);
    for (i = 0; i < 8; i++)
        put(&s->trk[2].pat[0], ARP[i][0], ARP[i][1], 85, 6);
    for (i = 0; i < 3; i++)
        put(&s->trk[3].pat[0], LEAD[i][0], LEAD[i][1], 95, 10);
    s->bpm = 84;
    s->bars = 1;
    s->scale = SC_MINOR;
    s->root = 0;
}

int seq_song_valid(const seq_song *g)
{
    int c, p, i;
    if (g->bpm < 60 || g->bpm > 200 || (g->bars != 1 && g->bars != 2 && g->bars != 4) || g->scale >= SC_N || g->root > 11)
        return 0;
    for (c = 0; c < LC_CHANNELS; c++) {
        if (g->trk[c].cur >= SEQ_PATS || g->trk[c].chord >= CH_N)
            return 0;
        for (p = 0; p < SEQ_PATS; p++) {
            const seq_pat *pt = &g->trk[c].pat[p];
            if (pt->length < 1 || pt->length > SEQ_STEPS)
                return 0;
            for (i = 0; i < SEQ_STEPS; i++)
                if (pt->s[i].note > 127 || pt->s[i].vel < 1 || pt->s[i].vel > 127 || pt->s[i].len < 1 || pt->s[i].len > 64 ||
                    (pt->s[i].lock_id >= LC_NP && pt->s[i].lock_id != SEQ_NONE))
                    return 0;
        }
    }
    return 1;
}

void seq_init(seq_t *q)
{
    int c;
    seq_song_default(&q->song);
    q->playing = 0;
    q->step = 0;
    q->to_step = 0;
    q->rem = 0;
    q->step_len = 0;
    q->pass = 0;
    for (c = 0; c < LC_CHANNELS; c++) {
        q->to_off[c] = -1;
        q->nheld[c] = 0;
    }
}

static void release(seq_t *q, lc_scene *sc, int c)
{
    int i;
    for (i = 0; i < q->nheld[c]; i++)
        lc_note_off(sc, c, q->held[c][i]);
    q->nheld[c] = 0;
    q->to_off[c] = -1;
}

int seq_expand(const seq_t *q, int *out, int ch, int note)
{
    int n = seq_quantize(note, q->song.scale, q->song.root);
    return seq_chord(out, n, q->song.trk[ch].chord, q->song.scale, q->song.root);
}

static void next_step_len(seq_t *q)      /* the next step's samples: the tempo's whole part, and the remainder spread */
{
    int32_t bpm = q->song.bpm < 60 ? 60 : q->song.bpm > 200 ? 200 : q->song.bpm;
    int32_t base = SAMPLES_PER_MIN_16 / bpm, r = SAMPLES_PER_MIN_16 - base * bpm;
    q->rem += r;
    q->step_len = base;
    if (q->rem >= bpm) {
        q->rem -= bpm;
        q->step_len++;
    }
    q->to_step = q->step_len;
}

static void fire(seq_t *q, lc_scene *sc, const int8_t *trans)
{
    int c;
    for (c = 0; c < LC_CHANNELS; c++) {
        const seq_trk *t = &q->song.trk[c];
        const seq_pat *p = &t->pat[t->cur < SEQ_PATS ? t->cur : 0];
        int len = p->length < 1 ? 1 : p->length > SEQ_STEPS ? SEQ_STEPS : p->length;
        const seq_step *st = &p->s[q->step % len];
        int notes[4], n, i;
        release(q, sc, c);
        if (!st->note) {
            lc_lock_set(sc, c, -1, 0);
            continue;
        }
        if (st->lock_id < LC_NP)
            lc_lock_set(sc, c, st->lock_id, st->lock_val);
        else
            lc_lock_set(sc, c, -1, 0);
        {
            int raw = st->note + trans[c];
            n = seq_expand(q, notes, c, raw < 0 ? 0 : raw > 127 ? 127 : raw);
        }
        for (i = 0; i < n; i++) {
            lc_note_on(sc, c, notes[i], (float)st->vel / 127.0f);
            q->held[c][i] = (uint8_t)notes[i];
        }
        q->nheld[c] = (uint8_t)n;
        q->to_off[c] = (int32_t)st->len * q->step_len / 4;
        if (q->to_off[c] < 1)
            q->to_off[c] = 1;
    }
}

void seq_start(seq_t *q, lc_scene *sc, const int8_t *trans)
{
    int c;
    for (c = 0; c < LC_CHANNELS; c++)
        release(q, sc, c);
    q->playing = 1;
    q->step = 0;
    q->rem = 0;
    q->pass = 0;
    next_step_len(q);
    fire(q, sc, trans);
}

void seq_stop(seq_t *q, lc_scene *sc)
{
    int c;
    for (c = 0; c < LC_CHANNELS; c++) {
        release(q, sc, c);
        lc_lock_set(sc, c, -1, 0);
    }
    q->playing = 0;
}

uint32_t seq_until(const seq_t *q)
{
    int32_t m = q->to_step;
    int c;
    if (!q->playing)
        return 0xFFFFFFFFu;
    for (c = 0; c < LC_CHANNELS; c++)
        if (q->to_off[c] >= 0 && q->to_off[c] < m)
            m = q->to_off[c];
    return m < 1 ? 1u : (uint32_t)m;
}

void seq_advance(seq_t *q, lc_scene *sc, const int8_t *trans, uint32_t n)
{
    int c;
    if (!q->playing)
        return;
    q->to_step -= (int32_t)n;
    for (c = 0; c < LC_CHANNELS; c++)
        if (q->to_off[c] >= 0) {
            q->to_off[c] -= (int32_t)n;
            if (q->to_off[c] <= 0)
                release(q, sc, c);
        }
    if (q->to_step <= 0) {
        int32_t loop = seq_loop_steps(&q->song);
        if (++q->step >= loop) {
            q->step = 0;
            q->rem = 0;
            q->pass++;
        }
        next_step_len(q);
        fire(q, sc, trans);
    }
}

int seq_nearest_step(const seq_t *q, int ch)
{
    const seq_trk *t = &q->song.trk[ch];
    int len = t->pat[t->cur].length < 1 ? 1 : t->pat[t->cur].length;
    int loop = (int)seq_loop_steps(&q->song), s = q->step;
    if (q->step_len > 0 && (q->step_len - q->to_step) * 2 > q->step_len)
        s = (s + 1) % loop;
    return s % len;
}

void seq_write(seq_t *q, int ch, int step, int note, int vel, int len)
{
    seq_pat *p = &q->song.trk[ch].pat[q->song.trk[ch].cur];
    if (step < 0 || step >= SEQ_STEPS)
        return;
    if (!note) {
        p->s[step].note = 0;
        return;
    }
    put(p, step, note < 1 ? 1 : note > 127 ? 127 : note, vel < 1 ? 1 : vel > 127 ? 127 : vel, len < 1 ? 1 : len > 64 ? 64 : len);
}
