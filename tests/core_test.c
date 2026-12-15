/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* Host tests of the engine core (core/), compiled natively by tests/run_tests.sh:
 *   tests/core_test GOLDEN_FILE [--update]
 * Checks the core's own maths against libm, the engine's behaviour (filter, envelopes, voices, pools, caps, stealing,
 * stems), that it renders the same twice, and the hash of each render against the golden file. A golden hash changes
 * only when the sound is meant to change: then GOLDEN_UPDATE=1 tests/run_tests.sh rewrites the file, and the commit
 * says why. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "factory.h"
#include "scene.h"
#include "seq.h"

#define BLOCK LC_BLOCK

static int failures;

static void check(int ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

/* FNV-1a over the bit patterns of the samples */
static uint32_t hash_floats(uint32_t h, const float *x, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        uint32_t u;
        int b;
        memcpy(&u, &x[i], 4);
        for (b = 0; b < 4; b++) {
            h ^= (u >> (8 * b)) & 0xFFu;
            h *= 0x01000193u;
        }
    }
    return h;
}

static struct {
    char name[48];
    uint32_t hash;
} results[160];
static int nresults;

static void record(const char *name, uint32_t h)
{
    snprintf(results[nresults].name, sizeof results[nresults].name, "%s", name);
    results[nresults].hash = h;
    nresults++;
}

static int all_finite(const float *x, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (!(x[i] == x[i]) || x[i] > 1e6f || x[i] < -1e6f)
            return 0;
    return 1;
}

typedef struct {
    float at;                        /* seconds */
    int ch, note;
    float vel;                       /* 0: off */
} event;

/* a render of `seconds` of the scene with a script of events: the hash over every block, the loudest sample, and
 * the last block's left channel */
typedef struct {
    uint32_t hash;
    float peak;
    int bad;
    float last[BLOCK];
} run_t;

static void run(lc_scene *sc, const event *ev, int nev, float seconds, run_t *out)
{
    static float l[BLOCK], r[BLOCK];
    uint32_t done = 0, total = (uint32_t)(seconds * DSP_RATE), k;
    int next = 0;
    out->hash = 0x811c9dc5u;
    out->peak = 0.0f;
    out->bad = 0;
    while (done < total) {
        while (next < nev && (uint32_t)(ev[next].at * DSP_RATE) <= done) {
            if (ev[next].vel > 0.0f)
                lc_note_on(sc, ev[next].ch, ev[next].note, ev[next].vel);
            else
                lc_note_off(sc, ev[next].ch, ev[next].note);
            next++;
        }
        for (k = 0; k < BLOCK; k++)
            l[k] = r[k] = 0.0f;
        lc_core_render(sc, 0, l, r, BLOCK);
        lc_core_render(sc, 1, l, r, BLOCK);
        out->bad |= !all_finite(l, BLOCK) || !all_finite(r, BLOCK);
        for (k = 0; k < BLOCK; k++)
            if (fabsf(l[k]) > out->peak)
                out->peak = fabsf(l[k]);
        out->hash = hash_floats(out->hash, l, BLOCK) * 31u ^ hash_floats(0x811c9dc5u, r, BLOCK);
        memcpy(out->last, l, sizeof out->last);
        done += BLOCK;
    }
}

static void test_math(void)
{
    float worst = 0.0f, x, worst2 = 0.0f;
    dsp_init();
    for (x = -2.0f; x <= 2.0f; x += 0.001f) {
        float e = fabsf(dsp_sin(x) - (float)sin(6.283185307179586 * x));
        if (e > worst)
            worst = e;
    }
    for (x = -20.0f; x <= 20.0f; x += 0.01f) {
        float e = fabsf(dsp_exp2(x) / (float)pow(2.0, x) - 1.0f);
        if (e > worst2)
            worst2 = e;
    }
    printf("math: sine error %.2g, exp2 relative error %.2g\n", worst, worst2);
    check(worst < 1e-4f, "the table sine is within 1e-4 of libm's");
    check(worst2 < 1e-4f, "the exponential is within 1e-4 of libm's");
    check(fabsf(dsp_mtof(69.0f) - 440.0f) < 0.01f && fabsf(dsp_mtof(81.0f) - 880.0f) < 0.05f, "A4 is 440 Hz, A5 880");
    check(dsp_rand(1, 2, 3, 4) == dsp_rand(1, 2, 3, 4) && dsp_rand(1, 2, 3, 4) != dsp_rand(1, 2, 3, 5),
          "the hash is stateless and moves with its index");
}

/* the sum of absolute differences of a render: how much high frequency there is */
static float roughness(const run_t *r)
{
    float s = 0.0f;
    int k;
    for (k = 1; k < (int)BLOCK; k++)
        s += fabsf(r->last[k] - r->last[k - 1]);
    return s;
}

static void blocks(lc_scene *sc, int n)     /* renders and discards n blocks */
{
    static float l[BLOCK], r[BLOCK];
    int b;
    uint32_t k;
    for (b = 0; b < n; b++) {
        for (k = 0; k < BLOCK; k++)
            l[k] = r[k] = 0.0f;
        lc_core_render(sc, 0, l, r, BLOCK);
        lc_core_render(sc, 1, l, r, BLOCK);
    }
}

static void test_engine(void)
{
    static lc_scene a, b;
    static run_t ra, rb, rc;
    static const event held[] = {{0.0f, 0, 48, 1.0f}};
    uint8_t p[LC_NP];
    int i;
    printf("engine\n");
    lc_init(&a);
    lc_init(&b);
    run(&a, held, 1, 0.5f, &ra);
    run(&b, held, 1, 0.5f, &rb);
    check(ra.hash == rb.hash, "the same notes render the same twice");
    check(ra.peak > 0.02f && ra.peak < 1.0f && !ra.bad, "a note sounds, within bounds, with no NaN");
    for (i = 0; i < LC_NP; i++)
        p[i] = PRESETS[2].p[i];                    /* the pluck, filter shut then open */
    p[P_CUTOFF] = 10;
    p[P_FENV] = 50;
    p[P_RESO] = 0;
    lc_init(&a);
    lc_patch_set(&a, 0, EN_SUB, p);
    run(&a, held, 1, 0.0058f, &ra);             /* the first block, while the note is loud */
    p[P_CUTOFF] = 90;
    lc_init(&b);
    lc_patch_set(&b, 0, EN_SUB, p);
    run(&b, held, 1, 0.0058f, &rb);
    printf("  roughness: cutoff 10 %.2f, cutoff 90 %.2f\n", roughness(&ra), roughness(&rb));
    check(roughness(&ra) > 0.001f && roughness(&rb) > 3.0f * roughness(&ra), "a lower cutoff takes out the high frequencies");
    for (i = 0; i < LC_NP; i++)
        p[i] = PRESETS[6].p[i];                    /* the wobble: the most resonant, the busiest LFO */
    p[P_RESO] = 100;
    p[P_CUTOFF] = 100;
    lc_init(&a);
    lc_patch_set(&a, 0, EN_SUB, p);
    lc_note_on(&a, 0, 100, 1.0f);
    run(&a, held, 1, 1.0f, &ra);
    check(!ra.bad && ra.peak < 4.0f, "full resonance at full cutoff stays finite and bounded");
    p[P_FTYPE] = 2;
    lc_init(&a);
    lc_patch_set(&a, 0, EN_SUB, p);
    run(&a, held, 1, 0.5f, &ra);
    check(!ra.bad && ra.peak < 4.0f, "the high-pass stays finite and bounded");
    lc_init(&a);                                   /* the pad: a note, its key held, then let go */
    lc_note_on(&a, 0, 60, 1.0f);
    blocks(&a, 40);
    check(lc_voices(&a, 0) == 1, "a voice sounds while the key is down");
    lc_note_off(&a, 0, 60);
    blocks(&a, 4);
    check(lc_voices(&a, 0) == 1, "and in its release");
    blocks(&a, 800);
    check(lc_voices(&a, 0) == 0, "a released voice ends and is free");
    for (i = 0; i < LC_NP; i++)
        p[i] = PRESETS[2].p[i];
    lc_init(&a);
    lc_patch_set(&a, 0, EN_SUB, p);
    run(&a, held, 1, 4.0f, &ra);
    check(lc_voices(&a, 0) == 0, "a plucked voice that has died away frees itself while the key is held");
    lc_init(&a);                                   /* a tame range of every parameter: clamped, never broken */
    memset(p, 255, sizeof p);
    lc_patch_set(&a, 0, EN_SUB, p);
    check(a.ch[0].p[P_E0] == 3 && a.ch[0].p[P_CUTOFF] == 100, "parameters are held to their range");
    run(&a, held, 1, 0.5f, &rc);
    check(!rc.bad, "every parameter at its limit still renders finite samples");
}

static void test_pool(void)
{
    static lc_scene s;
    int i, held = 0;
    printf("pool\n");
    lc_init(&s);
    lc_cap_set(&s, 0, 3);
    for (i = 0; i < 5; i++)
        lc_note_on(&s, 0, 60 + i, 0.8f);
    check(lc_voices(&s, 0) == 3, "a channel never holds more than its cap");
    for (i = 0; i < LC_POOL; i++)
        if (s.pool[0].v[i].used && (s.pool[0].v[i].d.note == 60 || s.pool[0].v[i].d.note == 61))
            held++;
    check(held == 0, "the oldest notes are the ones stolen");
    lc_init(&s);
    lc_cap_set(&s, 0, 8);
    lc_cap_set(&s, 1, 8);
    for (i = 0; i < 8; i++)
        lc_note_on(&s, 0, 40 + i, 0.8f);
    for (i = 0; i < 8; i++)
        lc_note_on(&s, 1, 60 + i, 0.8f);
    check(lc_oversubscribed(&s, 0), "caps that add up to more than the pool are reported");
    check(lc_pool_used(&s, 0) == LC_POOL, "the pool is full, never over");
    check(lc_voices(&s, 0) + lc_voices(&s, 1) == LC_POOL, "the two channels share it");
    lc_init(&s);
    check(!lc_oversubscribed(&s, 0) && !lc_oversubscribed(&s, 1), "the default caps fit the pool");
    lc_note_on(&s, 0, 60, 1.0f);
    lc_note_on(&s, 0, 62, 1.0f);
    lc_note_off(&s, 0, 60);
    for (i = 0; i < 5; i++)
        lc_note_on(&s, 0, 70 + i, 1.0f);                 /* cap 6: the fifth new note forces a steal */
    {
        int has60 = 0, has62 = 0;
        for (i = 0; i < LC_POOL; i++) {
            has60 |= s.pool[0].v[i].used && s.pool[0].v[i].d.note == 60;
            has62 |= s.pool[0].v[i].used && s.pool[0].v[i].d.note == 62;
        }
        check(!has60 && has62, "a note already fading is stolen before one still held");
    }
    lc_init(&s);
    lc_note_on(&s, 2, 60, 1.0f);
    lc_note_on(&s, 2, 60, 1.0f);
    check(lc_voices(&s, 2) == 1, "the same key struck twice restarts its voice");
    lc_note_on(&s, 3, 60, 1.0f);
    check(lc_voices(&s, 3) == 1 && lc_voices(&s, 2) == 1 && lc_pool_used(&s, 1) == 2 && lc_pool_used(&s, 0) == 0,
          "channels 3 and 4 use core 1's pool, and the first two are untouched");
    lc_all_off(&s);
    check(lc_pool_used(&s, 0) + lc_pool_used(&s, 1) == 0, "all off empties the pools");
}

/* four channels on their own presets, notes, pans and levels */
static void scene_setup(lc_scene *sc)
{
    int c;
    lc_init(sc);
    for (c = 0; c < LC_CHANNELS; c++) {                /* a pad, a bass, an electric piano and a wavetable glass */
        static const int pick[LC_CHANNELS] = {0, 1, 8, 14};
        lc_patch_set(sc, c, PRESETS[pick[c]].engine, PRESETS[pick[c]].p);
    }
    sc->ch[0].pan = 0.2f;
    sc->ch[1].level = 0.5f;
    sc->ch[2].pan = 0.8f;
}

static const event band[] = {
    {0.00f, 0, 48, 0.9f}, {0.00f, 0, 55, 0.7f}, {0.00f, 0, 60, 0.7f}, {0.00f, 1, 36, 1.0f}, {0.30f, 1, 36, 0.0f},
    {0.30f, 1, 43, 1.0f}, {0.10f, 2, 64, 0.8f}, {0.25f, 2, 67, 0.8f}, {0.40f, 2, 72, 0.6f}, {0.05f, 3, 76, 0.9f},
    {0.45f, 3, 76, 0.0f}, {0.60f, 0, 48, 0.0f}, {0.60f, 0, 55, 0.0f},
};

static int by_time(const void *a, const void *b)
{
    float x = ((const event *)a)->at, y = ((const event *)b)->at;
    return x < y ? -1 : x > y;
}

static void sorted(event *out)
{
    memcpy(out, band, sizeof band);
    {   /* a stable insertion sort by time (qsort is not stable) */
        size_t i, j, n = sizeof band / sizeof band[0];
        for (i = 1; i < n; i++) {
            event e = out[i];
            for (j = i; j > 0 && by_time(&out[j - 1], &e) > 0; j--)
                out[j] = out[j - 1];
            out[j] = e;
        }
    }
}

static void test_scene(void)
{
    static lc_scene s1, s2, full, solo;
    static run_t r1, r2, ra, rb;
    static event ev[16];
    static float l[BLOCK], r[BLOCK], l0[BLOCK], r0[BLOCK], l1[BLOCK], r1b[BLOCK];
    size_t nev = sizeof band / sizeof band[0], k;
    uint32_t h_full = 0x811c9dc5u, h_solo = 0x811c9dc5u;
    float worst = 0.0f;
    int c, same = 1;
    printf("scene\n");
    sorted(ev);
    scene_setup(&s1);
    run(&s1, ev, (int)nev, 1.0f, &r1);
    scene_setup(&s2);
    run(&s2, ev, (int)nev, 1.0f, &r2);
    check(r1.peak > 0.05f && r1.peak < 4.0f && !r1.bad, "four channels sound, within bounds");
    check(r1.hash == r2.hash, "the same scene renders the same twice");
    record("scene_mix", r1.hash);
    {   /* the two cores' halves add up to the mix, however the cores' work is summed */
        scene_setup(&s1);
        {
            uint32_t done = 0;
            int next = 0;
            while (done < (uint32_t)(0.5f * DSP_RATE)) {
                while (next < (int)nev && (uint32_t)(ev[next].at * DSP_RATE) <= done) {
                    if (ev[next].vel > 0.0f)
                        lc_note_on(&s1, ev[next].ch, ev[next].note, ev[next].vel);
                    else
                        lc_note_off(&s1, ev[next].ch, ev[next].note);
                    next++;
                }
                for (k = 0; k < BLOCK; k++)
                    l[k] = r[k] = l0[k] = r0[k] = l1[k] = r1b[k] = 0.0f;
                for (c = 0; c < LC_CHANNELS; c++)
                    lc_channel_render(&s1, c, l, r, BLOCK);
                done += BLOCK;
                if (done >= (uint32_t)(0.5f * DSP_RATE))
                    break;
            }
        }
        scene_setup(&s2);
        {
            uint32_t done = 0;
            int next = 0;
            while (done < (uint32_t)(0.5f * DSP_RATE)) {
                while (next < (int)nev && (uint32_t)(ev[next].at * DSP_RATE) <= done) {
                    if (ev[next].vel > 0.0f)
                        lc_note_on(&s2, ev[next].ch, ev[next].note, ev[next].vel);
                    else
                        lc_note_off(&s2, ev[next].ch, ev[next].note);
                    next++;
                }
                for (k = 0; k < BLOCK; k++)
                    l0[k] = r0[k] = l1[k] = r1b[k] = 0.0f;
                lc_core_render(&s2, 0, l0, r0, BLOCK);
                lc_core_render(&s2, 1, l1, r1b, BLOCK);
                done += BLOCK;
                if (done >= (uint32_t)(0.5f * DSP_RATE))
                    break;
            }
        }
        for (k = 0; k < BLOCK; k++)
            if (fabsf(l[k] - (l0[k] + l1[k])) > worst)
                worst = fabsf(l[k] - (l0[k] + l1[k]));
        check(worst < 1e-5f, "the two cores' halves add up to the mix");
    }
    {   /* channel 3's stem: on its own, and in the mix beside a neighbour holding more notes than its cap */
        static const event alone[] = {{0.10f, 2, 64, 0.8f}, {0.25f, 2, 67, 0.8f}, {0.40f, 2, 72, 0.6f}};
        static const event crowd[] = {{0.00f, 3, 60, 0.9f}, {0.01f, 3, 62, 0.9f}, {0.02f, 3, 64, 0.9f},
                                      {0.03f, 3, 65, 0.9f}, {0.04f, 3, 67, 0.9f}, {0.05f, 3, 69, 0.9f},
                                      {0.06f, 3, 71, 0.9f}, {0.07f, 3, 72, 0.9f}, {0.08f, 3, 74, 0.9f},
                                      {0.10f, 2, 64, 0.8f}, {0.25f, 2, 67, 0.8f}, {0.40f, 2, 72, 0.6f}};
        uint32_t done = 0, total = (uint32_t)(0.8f * DSP_RATE);
        int na = 0, nb = 0;
        scene_setup(&solo);
        scene_setup(&full);
        for (c = 0; c < LC_CHANNELS; c++)
            full.ch[c].mute = 0;
        while (done < total) {
            while (na < 3 && (uint32_t)(alone[na].at * DSP_RATE) <= done)
                lc_note_on(&solo, 2, alone[na].note, alone[na].vel), na++;
            while (nb < 12 && (uint32_t)(crowd[nb].at * DSP_RATE) <= done) {
                lc_note_on(&full, crowd[nb].ch, crowd[nb].note, crowd[nb].vel);
                nb++;
            }
            for (k = 0; k < BLOCK; k++)
                l[k] = r[k] = l0[k] = r0[k] = 0.0f;
            lc_channel_render(&solo, 2, l, r, BLOCK);
            lc_channel_render(&full, 2, l0, r0, BLOCK);
            lc_channel_render(&full, 3, l1, r1b, BLOCK);
            h_solo = hash_floats(h_solo, l, BLOCK);
            h_full = hash_floats(h_full, l0, BLOCK);
            for (k = 0; k < BLOCK; k++)
                same &= l[k] == l0[k] && r[k] == r0[k];
            done += BLOCK;
        }
        check(lc_voices(&full, 3) <= (int)full.ch[3].cap, "the crowded neighbour stays within its cap");
        check(same && h_solo == h_full, "a channel in the mix sounds the same as on its own (a stem), bit for bit");
        record("scene_stem", h_solo);
    }
    (void)ra;
    (void)rb;
    check(lc_core_of(0) == 0 && lc_core_of(1) == 0 && lc_core_of(2) == 1 && lc_core_of(3) == 1,
          "channels 1 and 2 are on core 0, 3 and 4 on core 1");
}

/* every engine at its extremes and in between, low and very high notes: finite, bounded, and quiet when told to be */
static void test_extremes(void)
{
    static lc_scene s;
    static run_t r;
    static event hi[2] = {{0.0f, 0, 24, 1.0f}, {0.0f, 0, 120, 1.0f}};
    uint8_t p[LC_NP];
    int e, mode, i, bad = 0, loud = 0;
    printf("extremes\n");
    for (e = 0; e < LC_NENGINES; e++)
        for (mode = 0; mode < 4; mode++) {
            for (i = 0; i < LC_NP; i++) {
                const param_def *d = param_def_of(e, i);
                p[i] = !d ? 0 : mode == 0 ? 0 : mode == 1 ? d->max : (uint8_t)(dsp_rand(3, (uint32_t)e, (uint32_t)mode, (uint32_t)i) % (d->max + 1u));
            }
            lc_init(&s);
            lc_patch_set(&s, 0, e, p);
            p[P_AS] = 100;
            run(&s, hi, 2, 0.25f, &r);
            bad |= r.bad;
            loud |= r.peak > 4.0f;
        }
    check(!bad, "every engine at zero, full and scattered settings, a low and a very high note, stays finite");
    check(!loud, "and stays bounded");
}

/* plays a song from the top the way the app does: the audio in pieces that end where the sequencer's next event is */
static void play_song(seq_t *q, lc_scene *sc, const int8_t *trans, uint32_t total, run_t *out)
{
    static float l[BLOCK], r[BLOCK];
    uint32_t done = 0, k;
    out->hash = 0x811c9dc5u;
    out->peak = 0.0f;
    out->bad = 0;
    seq_start(q, sc, trans);
    while (done < total) {
        uint32_t chunk = seq_until(q);
        chunk = chunk > total - done ? total - done : chunk;
        chunk = chunk > BLOCK ? BLOCK : chunk;
        for (k = 0; k < chunk; k++)
            l[k] = r[k] = 0.0f;
        lc_core_render(sc, 0, l, r, chunk);
        lc_core_render(sc, 1, l, r, chunk);
        out->bad |= !all_finite(l, chunk) || !all_finite(r, chunk);
        for (k = 0; k < chunk; k++)
            if (fabsf(l[k]) > out->peak)
                out->peak = fabsf(l[k]);
        out->hash = hash_floats(out->hash, l, chunk) * 31u ^ hash_floats(0x811c9dc5u, r, chunk);
        seq_advance(q, sc, trans, chunk);
        done += chunk;
    }
}

static void test_seq(void)
{
    static seq_t q, q2;
    static lc_scene sc, sc2;
    static run_t r1, r2;
    static const int8_t trans[LC_CHANNELS] = {0, -12, 0, 0};
    int notes[4], n, i, c;
    printf("sequencer\n");
    check(seq_quantize(60, SC_MINOR, 0) == 60 && seq_quantize(61, SC_MINOR, 0) == 60 && seq_quantize(64, SC_MINOR, 0) == 63,
          "the scale lock pulls a note to the nearest in key, the lower on a tie");
    check(seq_quantize(61, SC_OFF, 0) == 61 && seq_quantize(66, SC_MAJOR, 7) == 66, "scale off leaves notes alone; a root moves the scale");
    n = seq_chord(notes, 60, CH_TRIAD, SC_MINOR, 0);
    check(n == 3 && notes[0] == 60 && notes[1] == 63 && notes[2] == 67, "a triad in C minor is C, E flat, G");
    n = seq_chord(notes, 60, CH_TRIAD, SC_OFF, 0);
    check(n == 3 && notes[1] == 64 && notes[2] == 67, "a triad with the scale off is major");
    n = seq_chord(notes, 60, CH_7TH, SC_MAJOR, 0);
    check(n == 4 && notes[3] == 71, "a seventh in C major tops out on B");
    seq_init(&q);
    scene_setup(&sc);
    seq_start(&q, &sc, trans);
    check(lc_voices(&sc, 0) == 3 && lc_voices(&sc, 1) == 1 && lc_voices(&sc, 2) == 1, "the first step fires at once: a pad chord, a bass note, an arpeggio note");
    check(lc_voices(&sc, 3) == 0, "a channel with a rest on that step is silent");
    {   /* the loop is the same length every pass, to the sample, at a tempo that does not divide evenly */
        uint32_t t = 0, mark[4] = {0, 0, 0, 0}, prev;
        q.song.bpm = 83;
        seq_start(&q, &sc, trans);
        prev = q.pass;
        while (q.pass < 3) {
            uint32_t u = seq_until(&q);
            t += u;
            seq_advance(&q, &sc, trans, u);
            if (q.pass != prev) {
                mark[q.pass] = t;
                prev = q.pass;
            }
        }
        printf("  loop at 83 bpm: %u, %u, %u samples\n", mark[1], mark[2] - mark[1], mark[3] - mark[2]);
        check(mark[1] == mark[2] - mark[1] && mark[1] == mark[3] - mark[2] && (mark[1] == 127518u || mark[1] == 127519u),
              "the loop is the same number of samples every pass, the tempo's own length to within a sample");
    }
    seq_init(&q);                                  /* a lock holds for its step only */
    scene_setup(&sc);
    seq_write(&q, 1, 0, 48, 100, 4);
    q.song.trk[1].pat[0].s[0].lock_id = P_CUTOFF;
    q.song.trk[1].pat[0].s[0].lock_val = 77;
    seq_start(&q, &sc, trans);
    check(sc.ch[1].lock_id == P_CUTOFF && sc.ch[1].lock_val == 77, "a step's parameter lock is set while it plays");
    for (i = 0; i < 4 && sc.ch[1].lock_id < LC_NP; i++)
        seq_advance(&q, &sc, trans, seq_until(&q));
    check(sc.ch[1].lock_id >= LC_NP, "and cleared on the next step");
    seq_init(&q);                                  /* the gate: a note ends when its length is up */
    scene_setup(&sc);
    for (c = 0; c < LC_CHANNELS; c++)
        for (i = 0; i < 16; i++)
            seq_write(&q, c, i, 0, 100, 4);
    seq_write(&q, 0, 0, 60, 100, 2);               /* two quarters of a step: half a step */
    q.song.trk[0].chord = 0;
    seq_start(&q, &sc, trans);
    check(q.nheld[0] == 1 && q.to_off[0] == q.step_len / 2, "a gate of 2 quarters of a step ends half a step in");
    seq_advance(&q, &sc, trans, seq_until(&q));
    check(q.nheld[0] == 0, "and the note is released then");
    seq_init(&q);                                  /* recording picks the nearest step */
    seq_start(&q, &sc, trans);
    seq_advance(&q, &sc, trans, (uint32_t)q.step_len - 10u);     /* just before step 1 */
    check(seq_nearest_step(&q, 0) == 1, "a note played just before a step belongs to that step");
    {   /* the default song renders the same twice, audibly, bounded; and a stem is the channel's part of the mix */
        seq_init(&q);
        scene_setup(&sc);
        play_song(&q, &sc, trans, 2u * 126000u, &r1);
        seq_init(&q2);
        scene_setup(&sc2);
        play_song(&q2, &sc2, trans, 2u * 126000u, &r2);
        check(!r1.bad && r1.peak > 0.05f && r1.peak < 4.0f, "the default song sounds, finite and within bounds");
        check(r1.hash == r2.hash, "the same song renders the same twice");
        record("song_loops", r1.hash);
    }
    check(q.pass >= 1, "the song has looped");
}

static float rms_of(const float *x, int n)
{
    float a = 0.0f;
    int i;
    for (i = 0; i < n; i++)
        a += x[i] * x[i];
    return sqrtf(a / (float)n);
}

/* a block of a tone, then silence, through the effects: the loudest sample and whether every sample was sound */
static void fx_run(lc_fx *fx, const uint8_t *p, int blocks, float *l_out, float *r_out, int *finite)
{
    static float in[BLOCK], l[BLOCK], r[BLOCK];
    int b, i;
    *finite = 1;
    for (b = 0; b < blocks; b++) {
        for (i = 0; i < (int)BLOCK; i++)
            in[i] = b < 4 ? 0.5f * sinf((float)(b * (int)BLOCK + i) * 0.2f) : 0.0f;
        fx_process(fx, p, 7875, in, l, r, BLOCK);
        *finite &= all_finite(l, BLOCK) && all_finite(r, BLOCK);
        for (i = 0; i < (int)BLOCK; i++) {
            l_out[b * (int)BLOCK + i] = l[i];
            r_out[b * (int)BLOCK + i] = r[i];
        }
    }
}

static void test_fx(void)
{
    static lc_fx fx;
    static float in[BLOCK], l[BLOCK], r[BLOCK], tail[44100 * 2], tail_r[44100 * 2];
    uint8_t p[FX_NP];
    int i, b, finite, ok;
    float early = 0.0f, e1 = 0.0f, e2 = 0.0f;
    int at1 = -1, at2 = -1;
    fx_clear(&fx);
    fx_defaults(p);
    for (i = 0; i < (int)BLOCK; i++)
        in[i] = 0.5f * sinf((float)i * 0.2f);
    fx_process(&fx, p, 7875, in, l, r, BLOCK);          /* the defaults pass the sound through untouched */
    for (i = 0; i < (int)BLOCK; i++)
        if (l[i] != in[i] || r[i] != in[i])
            break;
    check(i == (int)BLOCK, "fx: the defaults are a bypass");
    fx_clear(&fx);                                       /* the delay: an impulse, its echoes at the note value */
    p[FX_L_MIX] = 100;
    p[FX_L_FB] = 50;
    p[FX_L_TIME] = 1;
    p[FX_L_TONE] = 100;
    for (b = 0; b < 140; b++) {
        for (i = 0; i < (int)BLOCK; i++)
            in[i] = b == 0 && i == 0 ? 1.0f : 0.0f;
        fx_process(&fx, p, 7875, in, l, r, BLOCK);
        for (i = 0; i < (int)BLOCK; i++) {
            int at = b * (int)BLOCK + i;
            float a = fabsf(l[i]);
            if (at > 8 && at < 7875 - 8 && a > 1e-3f)
                early = a;
            if (at > 7875 - 8 && at < 7875 + 8 && a > e1)
                e1 = a, at1 = at;
            if (at > 15750 - 8 && at < 15750 + 8 && a > e2)
                e2 = a, at2 = at;
        }
    }
    check(early == 0.0f, "fx: the delay is silent until its time");
    check(e1 > 0.15f && abs(at1 - 7875) <= 4 && abs(at2 - 15750) <= 4, "fx: the echo lands on the note value");
    check(e2 > 0.2f * e1 && e2 < 0.8f * e1, "fx: the echoes follow the feedback");
    check(rms_of(l, BLOCK) < 1e-3f, "fx: the echoes die away");
    p[FX_L_MIX] = 0;                                     /* switched off, the line is empty */
    for (i = 0; i < (int)BLOCK; i++)
        in[i] = 0.0f;
    fx_process(&fx, p, 7875, in, l, r, BLOCK);
    check(rms_of(l, BLOCK) == 0.0f, "fx: a delay switched off leaves nothing behind");
    for (b = 0; b < FXL_N; b++) {                        /* every note value fits, or is halved to fit */
        fx_clear(&fx);
        fx_defaults(p);
        p[FX_L_MIX] = 80;
        p[FX_L_TIME] = (uint8_t)b;
        fx_run(&fx, p, 40, tail, tail_r, &finite);
        check(finite, "fx: every delay time is finite");
    }
    fx_defaults(p);                                      /* the reverbs: a burst, then a tail that decays */
    for (b = 0; b < FXR_N; b++) {
        fx_clear(&fx);
        p[FX_R_TYPE] = (uint8_t)b;
        p[FX_R_MIX] = 50;
        p[FX_R_SIZE] = 80;
        fx_run(&fx, p, 2 * 44100 / (int)BLOCK, tail, tail_r, &finite);
        ok = finite && rms_of(tail + 4096, 4096) > 1e-3f && rms_of(tail, 8192) < 0.5f;
        check(ok, "fx: each reverb rings on after the input stops, within bounds");
        if (b == FXR_HALL) {
            check(rms_of(tail + 22050, 4096) > rms_of(tail + 80000, 4096), "fx: the tail decays");
            for (i = 8192; i < 20000; i++)
                if (tail[i] != tail_r[i])
                    break;
            check(i < 20000, "fx: the reverb is stereo");
        }
    }
    fx_defaults(p);                                      /* drive: every type bounded, and each changes the sound */
    for (b = 0; b < FXD_N; b++) {
        fx_clear(&fx);
        p[FX_D_TYPE] = (uint8_t)b;
        p[FX_D_AMT] = 100;
        for (i = 0; i < (int)BLOCK; i++)
            in[i] = 2.0f * sinf((float)i * 0.1f);
        fx_process(&fx, p, 7875, in, l, r, BLOCK);
        ok = all_finite(l, BLOCK) && rms_of(l, BLOCK) < 1.5f && rms_of(l, BLOCK) > 0.01f;
        for (i = 0; i < (int)BLOCK; i++)
            if (l[i] != in[i])
                break;
        check(ok && i < (int)BLOCK, "fx: each drive type is bounded and changes the sound");
    }
    fx_defaults(p);                                      /* modulation: every type finite, audible, and different from dry */
    for (b = FXM_CHORUS; b < FXM_N; b++) {
        fx_clear(&fx);
        p[FX_M_TYPE] = (uint8_t)b;
        p[FX_M_DEPTH] = 80;
        p[FX_M_MIX] = 100;
        fx_run(&fx, p, 60, tail, tail_r, &finite);
        for (i = 0; i < 4 * (int)BLOCK; i++)
            if (fabsf(tail[i] - 0.5f * sinf((float)i * 0.2f)) > 1e-3f)
                break;
        check(finite && i < 4 * (int)BLOCK && rms_of(tail, 1024) < 2.0f, "fx: each modulation type is finite and changes the sound");
    }
}

static void test_fx_scene(void)
{
    static lc_scene sc;
    static run_t a, b;
    static const event one[] = {{0.0f, 0, 60, 0.8f}, {0.3f, 0, 60, 0.0f}};
    uint32_t i;
    int c;
    float tail_dry, tail_wet;
    scene_setup(&sc);
    run(&sc, one, 2, 1.0f, &a);
    tail_dry = rms_of(a.last, BLOCK);
    scene_setup(&sc);
    lc_fx_set(&sc, 0, FX_R_MIX, 60);
    lc_fx_set(&sc, 0, FX_R_SIZE, 90);
    lc_fx_set(&sc, 0, FX_L_MIX, 40);
    run(&sc, one, 2, 1.0f, &a);
    tail_wet = rms_of(a.last, BLOCK);
    check(!a.bad && tail_wet > tail_dry * 4.0f + 1e-4f, "fx scene: the tail carries on after the note ends");
    scene_setup(&sc);                                    /* a stem with effects is the channel as it sounds in the mix */
    for (c = 0; c < LC_CHANNELS; c++)
        lc_fx_set(&sc, c, FX_R_MIX, 30), lc_fx_set(&sc, c, FX_L_MIX, 30);
    for (c = 1; c < LC_CHANNELS; c++)
        sc.ch[c].mute = 1;
    run(&sc, band, (int)(sizeof band / sizeof band[0]), 1.0f, &a);
    scene_setup(&sc);
    for (c = 0; c < LC_CHANNELS; c++)
        lc_fx_set(&sc, c, FX_R_MIX, 30), lc_fx_set(&sc, c, FX_L_MIX, 30);
    lc_stem_set(&sc, 0);
    run(&sc, band, (int)(sizeof band / sizeof band[0]), 1.0f, &b);
    check(a.hash == b.hash, "fx scene: a stem with effects is bit-identical to the channel in the mix");
    record("fx_scene", b.hash);
    (void)i;
}

static void test_factory(void)
{
    static lc_scene sc;
    static seq_t q;
    static lc_scene_data d;
    static run_t r;
    int n, bad_valid = 0, bad_audio = 0, silent = 0, empty_ok = 1;
    int8_t trans[LC_CHANNELS] = {0, 0, 0, 0};
    char name[40];
    lc_scene_blank(&d);
    check(lc_scene_valid(&d), "factory: the blank scene is valid");
    for (n = 0; n < LC_CHANNELS; n++)
        empty_ok &= d.song.trk[n].pat[0].s[0].note == 0;
    check(empty_ok, "factory: the blank scene has empty patterns");
    check(lc_factory_load(LC_NFACTORY, &d) < 0, "factory: a scene past the last is refused");
    for (n = 0; n < LC_NFACTORY; n++) {
        lc_factory_load(n, &d);
        if (!lc_scene_valid(&d))
            bad_valid++;
        lc_init(&sc);
        seq_init(&q);
        lc_scene_apply(&sc, &d);
        q.song = d.song;
        play_song(&q, &sc, trans, DSP_RATE * 16, &r);
        printf("  scene %s peak %.3f\n", lc_factory_name(n), r.peak);
        if (r.bad || r.peak > 0.95f)
            bad_audio++;
        if (r.peak < 0.02f)
            silent++;
        snprintf(name, sizeof name, "factory_%d", n);
        record(name, r.hash);
    }
    check(bad_valid == 0, "factory: every scene is valid");
    check(bad_audio == 0, "factory: every scene renders finite samples within bounds");
    check(silent == 0, "factory: every scene is audible");
}

static void test_presets(void)
{
    static lc_scene s;
    static run_t r;
    static const event chord[] = {{0.0f, 0, 48, 0.9f}, {0.0f, 0, 55, 0.9f}, {0.0f, 0, 60, 0.9f}, {0.0f, 0, 64, 0.9f},
                                  {0.8f, 0, 48, 0.0f}, {0.8f, 0, 55, 0.0f}, {0.8f, 0, 60, 0.0f}, {0.8f, 0, 64, 0.0f}};
    int i, ok = 1;
    printf("presets\n");
    for (i = 0; i < LC_NPRESET; i++) {
        char name[48] = "preset_";
        int j;
        lc_init(&s);
        lc_patch_set(&s, 0, PRESETS[i].engine, PRESETS[i].p);
        run(&s, chord, 8, 1.2f, &r);
        if (r.bad || r.peak <= 0.005f || r.peak >= 2.0f)
            printf("  preset %s: peak %.4f%s\n", PRESETS[i].name, r.peak, r.bad ? ", not finite" : "");
        ok &= !r.bad && r.peak > 0.005f && r.peak < 2.0f;
        for (j = 0; PRESETS[i].name[j] && j < 20; j++)
            name[7 + j] = PRESETS[i].name[j] == ' ' ? '_' : PRESETS[i].name[j];
        name[7 + j] = 0;
        record(name, r.hash);
    }
    check(ok, "every preset (all engines) plays a chord, audible, finite and within bounds");
}

static int compare_golden(const char *path, int update)
{
    FILE *f;
    char line[256];
    int i, bad = 0;
    if (update) {
        f = fopen(path, "w");
        if (!f) {
            perror(path);
            return 1;
        }
        fprintf(f, "# Golden render hashes of the engine core (tests/core_test.c). Rewritten only by\n");
        fprintf(f, "# GOLDEN_UPDATE=1 tests/run_tests.sh, after an intended change of the sound.\n");
        for (i = 0; i < nresults; i++)
            fprintf(f, "%s %08x\n", results[i].name, results[i].hash);
        fclose(f);
        printf("golden: %d hashes written to %s\n", nresults, path);
        return 0;
    }
    f = fopen(path, "r");
    if (!f) {
        printf("golden: %s missing (GOLDEN_UPDATE=1 tests/run_tests.sh writes it)\n", path);
        return 1;
    }
    printf("golden\n");
    while (fgets(line, sizeof line, f)) {
        char name[200];
        unsigned h;
        if (line[0] == '#' || sscanf(line, "%199s %x", name, &h) != 2)
            continue;
        for (i = 0; i < nresults && strcmp(results[i].name, name); i++)
            ;
        if (i == nresults) {
            printf("  FAIL %s: in the golden file, not rendered\n", name);
            bad++;
        } else if (results[i].hash != h) {
            printf("  FAIL %s: %08x, golden %08x\n", name, results[i].hash, h);
            bad++;
        } else {
            printf("  ok   %s %08x\n", name, h);
        }
    }
    fclose(f);
    return bad;
}

int main(int argc, char **argv)
{
    const char *golden = argc > 1 ? argv[1] : "tests/golden.txt";
    int update = argc > 2 && !strcmp(argv[2], "--update");
    test_math();
    test_engine();
    test_pool();
    test_scene();
    test_seq();
    test_fx();
    test_fx_scene();
    test_factory();
    test_presets();
    test_extremes();
    failures += compare_golden(golden, update);
    printf(failures ? "core: %d FAILED\n" : "core: all passed\n", failures);
    return failures != 0;
}
