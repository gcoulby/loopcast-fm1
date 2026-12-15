/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "factory.h"

typedef struct {
    uint8_t ch, pat, step, note, len, vel;
} fnote;

typedef struct {
    uint8_t preset, chord, level, pan;
    uint8_t fx[FX_NP];
    uint8_t nov, ov[6][2];               /* parameters of the preset the scene sets for itself: index, value */
} fchan;

typedef struct {
    const char *name;
    uint8_t genre, bpm, bars, scale, root;
    fchan ch[LC_CHANNELS];
    const fnote *notes;
    uint32_t nnotes;
} fscene;

#include "factory_data.inc"

static void set_name(char *d, const char *s)
{
    int i;
    for (i = 0; i < LC_NAME - 1 && s[i]; i++)
        d[i] = s[i];
    for (; i < LC_NAME; i++)
        d[i] = 0;
}

static void chan_preset(lc_chan_data *c, int preset)
{
    int i;
    c->preset = (uint8_t)preset;
    c->eng = PRESETS[preset].engine;
    for (i = 0; i < LC_NP; i++)
        c->p[i] = PRESETS[preset].p[i];
}

static void empty_pats(seq_song *s, int length)
{
    int c, p, i;
    for (c = 0; c < LC_CHANNELS; c++) {
        for (p = 0; p < SEQ_PATS; p++) {
            seq_pat *pt = &s->trk[c].pat[p];
            pt->length = (uint8_t)length;
            for (i = 0; i < SEQ_STEPS; i++) {
                pt->s[i].note = 0;
                pt->s[i].vel = 100;
                pt->s[i].len = 4;
                pt->s[i].lock_id = SEQ_NONE;
                pt->s[i].lock_val = 0;
            }
        }
        s->trk[c].cur = 0;
        s->trk[c].chord = 0;
    }
}

void lc_scene_blank(lc_scene_data *d)
{
    static const uint8_t PICK[LC_CHANNELS] = {0, 1, 8, 14};   /* a pad, a bass, an electric piano, a glass */
    int c;
    d->magic = LC_SCENE_MAGIC;
    set_name(d->name, "NEW SCENE");
    for (c = 0; c < LC_CHANNELS; c++) {
        lc_chan_data *k = &d->ch[c];
        chan_preset(k, PICK[c]);
        k->level = 80;
        k->pan = 50;
        k->mute = 0;
        k->cap = LC_CAP_DEFAULT;
        k->trans = 0;
        fx_defaults(k->fx);
    }
    empty_pats(&d->song, 16);
    d->song.bpm = 90;
    d->song.bars = 1;
    d->song.scale = SC_MINOR;
    d->song.root = 0;
}

int lc_factory_load(int n, lc_scene_data *d)
{
    const fscene *f;
    uint32_t i;
    int c, k;
    if (n < 0 || n >= LC_NFACTORY)
        return -1;
    f = &FSCENES[n];
    lc_scene_blank(d);
    set_name(d->name, f->name);
    empty_pats(&d->song, f->bars * 16);
    d->song.bpm = f->bpm;
    d->song.bars = f->bars;
    d->song.scale = f->scale;
    d->song.root = f->root;
    for (c = 0; c < LC_CHANNELS; c++) {
        lc_chan_data *q = &d->ch[c];
        chan_preset(q, f->ch[c].preset);
        q->level = f->ch[c].level;
        q->pan = f->ch[c].pan;
        for (k = 0; k < FX_NP; k++)
            q->fx[k] = f->ch[c].fx[k];
        for (k = 0; k < f->ch[c].nov; k++) {
            const int id = f->ch[c].ov[k][0];
            const param_def *pd = param_def_of(q->eng, id);
            if (pd && f->ch[c].ov[k][1] <= pd->max)
                q->p[id] = f->ch[c].ov[k][1];
        }
        d->song.trk[c].chord = f->ch[c].chord;
    }
    for (i = 0; i < f->nnotes; i++) {
        const fnote *e = &f->notes[i];
        seq_step *s = &d->song.trk[e->ch].pat[e->pat].s[e->step];
        s->note = e->note;
        s->len = e->len;
        s->vel = e->vel;
    }
    return 0;
}

int lc_scene_valid(const lc_scene_data *d)
{
    int c, i;
    if (d->magic != LC_SCENE_MAGIC || d->name[LC_NAME - 1] != 0 || !seq_song_valid(&d->song))
        return 0;
    for (c = 0; c < LC_CHANNELS; c++) {
        const lc_chan_data *k = &d->ch[c];
        if (k->level > 100u || k->pan > 100u || k->mute > 1u || k->trans < -24 || k->trans > 24 || k->cap < 1u ||
            k->cap > LC_CAP_MAX || k->preset >= LC_NPRESET || k->eng >= LC_NENGINES)
            return 0;
        for (i = 0; i < LC_NP; i++) {
            const param_def *p = param_def_of(k->eng, i);
            if (p ? k->p[i] > p->max : k->p[i] != 0)
                return 0;
        }
        for (i = 0; i < FX_NP; i++)
            if (k->fx[i] > FX_PARAMS[i].max)
                return 0;
    }
    return 1;
}

void lc_scene_apply(lc_scene *sc, const lc_scene_data *d)
{
    int c, i;
    for (c = 0; c < LC_CHANNELS; c++) {
        const lc_chan_data *k = &d->ch[c];
        lc_patch_set(sc, c, k->eng, k->p);
        sc->ch[c].level = (float)k->level * 0.01f;
        sc->ch[c].pan = (float)k->pan * 0.01f;
        sc->ch[c].mute = k->mute;
        lc_cap_set(sc, c, k->cap);
        for (i = 0; i < FX_NP; i++)
            lc_fx_set(sc, c, i, k->fx[i]);
    }
    sc->step_samples = 661500 / (int32_t)d->song.bpm;
}

int lc_factory_genre(int n)
{
    return n >= 0 && n < LC_NFACTORY ? FSCENES[n].genre : LC_NGENRE;
}

const char *lc_genre_name(int g)
{
    return g >= 0 && g < LC_NGENRE ? GENRE_NAME[g] : "USER";
}

const char *lc_factory_name(int n)
{
    return n >= 0 && n < LC_NFACTORY ? FSCENES[n].name : "";
}
