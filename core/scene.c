/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "scene.h"

#define STEP 16u                     /* samples between the control updates (LFO, filter) */

void lc_init(lc_scene *s)
{
    int c, i, k;
    dsp_init();
    wt_build(&s->wt);
    for (c = 0; c < LC_CHANNELS; c++) {
        lc_channel *ch = &s->ch[c];
        ch->engine = EN_SUB;
        for (i = 0; i < LC_NP; i++)
            ch->p[i] = PRESETS[0].p[i];
        ch->ver = 1;
        ch->comp_ver = 0;
        vox_lfo_init(&ch->lfo);
        ch->level = 0.8f;
        ch->pan = 0.5f;
        ch->mute = 0;
        ch->cap = LC_CAP_DEFAULT;
        ch->peak = 0.0f;
    }
    for (k = 0; k < 2; k++) {
        s->pool[k].clock = 0;
        for (i = 0; i < LC_POOL; i++)
            s->pool[k].v[i].used = 0;
    }
}

int lc_core_of(int ch) { return ch >> 1; }

void lc_patch_set(lc_scene *s, int ch, int engine, const uint8_t *p)
{
    int i;
    s->ch[ch].engine = (uint8_t)(engine < 0 || engine >= LC_NENGINES ? 0 : engine);
    for (i = 0; i < LC_NP; i++) {
        const param_def *d = param_def_of(s->ch[ch].engine, i);
        s->ch[ch].p[i] = d && p[i] > d->max ? d->max : d ? p[i] : 0;
    }
    s->ch[ch].ver++;
}

void lc_param_set(lc_scene *s, int ch, int idx, int v)
{
    const param_def *d = param_def_of(s->ch[ch].engine, idx);
    if (!d)
        return;
    s->ch[ch].p[idx] = (uint8_t)(v < 0 ? 0 : v > d->max ? d->max : v);
    s->ch[ch].ver++;
}

void lc_cap_set(lc_scene *s, int ch, int cap)
{
    s->ch[ch].cap = (uint8_t)(cap < 1 ? 1 : cap > LC_CAP_MAX ? LC_CAP_MAX : cap);
}

/* a voice's rank for stealing: one already fading goes before one held, and within each the oldest goes first */
static lc_voice *oldest(lc_pool *pl, int ch)    /* ch < 0: any channel */
{
    lc_voice *best = 0;
    int i;
    for (i = 0; i < LC_POOL; i++) {
        lc_voice *v = &pl->v[i];
        if (!v->used || (ch >= 0 && v->ch != ch))
            continue;
        if (!best || (best->gate && !v->gate) || (best->gate == v->gate && v->age < best->age))
            best = v;
    }
    return best;
}

void lc_note_on(lc_scene *s, int ch, int note, float vel)
{
    lc_pool *pl;
    lc_voice *v = 0;
    lc_channel *c;
    int i, mine = 0, fresh = 1;
    if (ch < 0 || ch >= LC_CHANNELS)
        return;
    c = &s->ch[ch];
    pl = &s->pool[lc_core_of(ch)];
    for (i = 0; i < LC_POOL; i++) {
        lc_voice *u = &pl->v[i];
        if (u->used && u->ch == ch) {
            mine++;
            if (u->d.note == note && u->gate)    /* the same key struck again: it restarts */
                v = u;
        }
    }
    if (v) {
        fresh = 0;
    } else if (mine >= c->cap) {
        v = oldest(pl, ch);
        fresh = 0;
    } else {
        for (i = 0; i < LC_POOL && !v; i++)
            if (!pl->v[i].used)
                v = &pl->v[i];
        if (!v) {
            v = oldest(pl, -1);
            fresh = 0;
        }
    }
    v->used = 1;
    v->ch = (uint8_t)ch;
    v->gate = 1;
    v->age = ++pl->clock;
    vox_voice_start(&v->d, &c->comp, note, vel, fresh, (uint32_t)ch);
}

void lc_note_off(lc_scene *s, int ch, int note)
{
    lc_pool *pl;
    int i;
    if (ch < 0 || ch >= LC_CHANNELS)
        return;
    pl = &s->pool[lc_core_of(ch)];
    for (i = 0; i < LC_POOL; i++) {
        lc_voice *v = &pl->v[i];
        if (v->used && v->ch == ch && v->gate && v->d.note == note) {
            v->gate = 0;
            vox_voice_release(&v->d);
        }
    }
}

void lc_all_off(lc_scene *s)
{
    int k, i;
    for (k = 0; k < 2; k++)
        for (i = 0; i < LC_POOL; i++)
            s->pool[k].v[i].used = 0;
}

int lc_voices(const lc_scene *s, int ch)
{
    const lc_pool *pl;
    int i, n = 0;
    if (ch < 0 || ch >= LC_CHANNELS)
        return 0;
    pl = &s->pool[lc_core_of(ch)];
    for (i = 0; i < LC_POOL; i++)
        n += pl->v[i].used && pl->v[i].ch == ch;
    return n;
}

int lc_pool_used(const lc_scene *s, int core)
{
    int i, n = 0;
    for (i = 0; i < LC_POOL; i++)
        n += s->pool[core].v[i].used;
    return n;
}

int lc_oversubscribed(const lc_scene *s, int core)
{
    int c, sum = 0;
    for (c = 0; c < LC_CHANNELS; c++)
        if (lc_core_of(c) == core)
            sum += s->ch[c].cap;
    return sum > LC_POOL;
}

void lc_channel_render(lc_scene *s, int ch, float *l, float *r, uint32_t n)
{
    lc_channel *c = &s->ch[ch];
    lc_pool *pl = &s->pool[lc_core_of(ch)];
    float gl, gr;
    uint32_t k, at;
    int i;
    if (c->ver != c->comp_ver) {
        c->comp_ver = c->ver;
        vox_compile(&c->comp, c->engine, c->p, &s->wt);
    }
    for (k = 0; k < n; k++)
        c->tl[k] = 0.0f;
    for (at = 0; at < n; at += STEP) {           /* the voices run even when muted, so unmuting joins in time */
        uint32_t len = n - at < STEP ? n - at : STEP;
        float lfo = vox_lfo_step(&c->lfo, &c->comp, len, (uint32_t)ch);
        for (i = 0; i < LC_POOL; i++) {
            lc_voice *v = &pl->v[i];
            if (v->used && v->ch == ch && !vox_voice_render(&v->d, &c->comp, lfo, c->tl + at, len))
                v->used = 0;
        }
    }
    c->peak = 0.0f;
    if (c->mute)
        return;
    gl = c->level * (c->pan < 0.5f ? 1.0f : 2.0f * (1.0f - c->pan));
    gr = c->level * (c->pan > 0.5f ? 1.0f : 2.0f * c->pan);
    for (k = 0; k < n; k++) {
        float a = c->tl[k] * gl, b = c->tl[k] * gr;
        l[k] += a;
        r[k] += b;
        a = a < 0.0f ? -a : a;
        b = b < 0.0f ? -b : b;
        if (a > c->peak)
            c->peak = a;
        if (b > c->peak)
            c->peak = b;
    }
}

void lc_core_render(lc_scene *s, int core, float *l, float *r, uint32_t n)
{
    int c;
    for (c = 0; c < LC_CHANNELS; c++)
        if (lc_core_of(c) == core)
            lc_channel_render(s, c, l, r, n);
}
