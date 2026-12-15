/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "scene.h"

void lc_init(lc_scene *s)
{
    int c;
    for (c = 0; c < LC_CHANNELS; c++) {
        lc_channel *ch = &s->ch[c];
        syn_init(&ch->syn);
        ch->level = 0.8f;
        ch->pan = 0.5f;
        ch->mute = 0;
        ch->peak = 0.0f;
    }
}

int lc_core_of(int ch) { return ch >> 1; }

void lc_note_on(lc_scene *s, int ch, int note, float vel)
{
    if (ch >= 0 && ch < LC_CHANNELS)
        syn_note_on(&s->ch[ch].syn, note, vel);
}

void lc_note_off(lc_scene *s, int ch, int note)
{
    if (ch >= 0 && ch < LC_CHANNELS)
        syn_note_off(&s->ch[ch].syn, note);
}

void lc_all_off(lc_scene *s)
{
    int c, i;
    for (c = 0; c < LC_CHANNELS; c++)
        for (i = 0; i < SYN_VOICES; i++)
            s->ch[c].syn.v[i].note = -1;
}

int lc_voices(const lc_scene *s, int ch)
{
    return ch >= 0 && ch < LC_CHANNELS ? syn_active(&s->ch[ch].syn) : 0;
}

void lc_channel_render(lc_scene *s, int ch, float *l, float *r, uint32_t n)
{
    lc_channel *c = &s->ch[ch];
    float gl, gr;
    uint32_t k;
    syn_render(&c->syn, c->tl, c->tr, n);        /* the voices run even when muted, so unmuting joins the loop in time */
    c->peak = 0.0f;
    if (c->mute)
        return;
    gl = c->level * (c->pan < 0.5f ? 1.0f : 2.0f * (1.0f - c->pan));
    gr = c->level * (c->pan > 0.5f ? 1.0f : 2.0f * c->pan);
    for (k = 0; k < n; k++) {
        float a = c->tl[k] * gl, b = c->tr[k] * gr;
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
