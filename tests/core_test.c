/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* Host tests of the engine core (core/), compiled natively by tests/run_tests.sh:
 *   tests/core_test GOLDEN_FILE [--update]
 * Checks the core's own maths against libm, its behaviour (voices, stealing, silence), that it renders the same
 * twice, and the hash of each render against the golden file. A golden hash changes only when the sound is meant to
 * change: then GOLDEN_UPDATE=1 tests/run_tests.sh rewrites the file, and the commit says why. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "synth.h"

#define BLOCK 256u

static int failures;

static void check(int ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

/* FNV-1a over the bit patterns of the samples */
static uint32_t hash_floats(const float *x, size_t n)
{
    uint32_t h = 0x811c9dc5u;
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
    const char *name;
    uint32_t hash;
} results[64];
static int nresults;

static void record(const char *name, uint32_t h)
{
    results[nresults].name = name;
    results[nresults].hash = h;
    nresults++;
}

typedef struct {
    float at;   /* seconds */
    int note;
    float vel;  /* 0: off */
} event;

/* renders `seconds` with a script of events; returns the hash, and the peak in *peak */
static uint32_t render(const event *ev, int nev, float seconds, float *peak)
{
    static syn_state s;
    float l[BLOCK], r[BLOCK];
    uint32_t h = 0x811c9dc5u, done = 0, total = (uint32_t)(seconds * SYN_RATE);
    int next = 0;
    syn_init(&s);
    *peak = 0.0f;
    while (done < total) {
        uint32_t k;
        while (next < nev && (uint32_t)(ev[next].at * SYN_RATE) <= done) {
            if (ev[next].vel > 0.0f)
                syn_note_on(&s, ev[next].note, ev[next].vel);
            else
                syn_note_off(&s, ev[next].note);
            next++;
        }
        syn_render(&s, l, r, BLOCK);
        for (k = 0; k < BLOCK; k++)
            if (!(fabsf(l[k]) <= *peak))
                *peak = fabsf(l[k]) == fabsf(l[k]) ? fabsf(l[k]) : 99.0f;   /* NaN shows as 99 */
        h ^= hash_floats(l, BLOCK) * 31u ^ hash_floats(r, BLOCK);
        done += BLOCK;
    }
    return h;
}

static void test_math(void)
{
    static syn_state s;
    float worst = 0.0f, x;
    syn_init(&s);                                   /* (fills the sine table) */
    for (x = -2.0f; x <= 2.0f; x += 0.001f) {
        float e = fabsf(syn_sin(x) - (float)sin(6.283185307179586 * x));
        if (e > worst)
            worst = e;
    }
    printf("math: sine error %.2g\n", worst);
    check(worst < 1e-4f, "the table sine is within 1e-4 of libm's");
    check(fabsf(syn_mtof(69.0f) - 440.0f) < 0.01f && fabsf(syn_mtof(81.0f) - 880.0f) < 0.05f, "A4 is 440 Hz, A5 880");
    check(syn_rand(1, 2, 3, 4) == syn_rand(1, 2, 3, 4) && syn_rand(1, 2, 3, 4) != syn_rand(1, 2, 3, 5),
          "the hash is stateless and moves with its index");
}

static void test_voices(void)
{
    static const event one[] = {{0.0f, 60, 1.0f}, {0.5f, 60, 0.0f}};
    static const event many[] = {{0.00f, 60, 0.5f}, {0.01f, 62, 0.5f}, {0.02f, 64, 0.5f}, {0.03f, 65, 0.5f},
                                 {0.04f, 67, 0.5f}, {0.05f, 69, 0.5f}, {0.06f, 71, 0.5f}, {0.07f, 72, 0.5f},
                                 {0.08f, 74, 0.5f}, {0.09f, 76, 0.5f}};
    float pk, pk2;
    uint32_t h1 = render(one, 2, 1.0f, &pk), h2 = render(one, 2, 1.0f, &pk2);
    static syn_state s;
    printf("voices\n");
    check(h1 == h2, "the same events render the same twice");
    check(pk > 0.1f && pk <= 1.0f, "one note sounds, within full scale");
    record("one", h1);
    record("many", render(many, 10, 1.0f, &pk));
    check(pk <= 4.0f, "ten notes on eight voices stay bounded");
    syn_init(&s);
    {
        int i;
        for (i = 0; i < 10; i++)
            syn_note_on(&s, 60 + i, 0.5f);
    }
    check(syn_active(&s) == SYN_VOICES, "ten notes take every voice and steal, never more");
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
    test_voices();
    failures += compare_golden(golden, update);
    printf(failures ? "core: %d FAILED\n" : "core: all passed\n", failures);
    return failures != 0;
}
