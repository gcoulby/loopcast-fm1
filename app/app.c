/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby
 * Copyright (C) 2026 Charles Vestal (the template this began as) */
/* LOOPCAST's app: four channels (core/scene.h), each with one of five engines, two rendered on each core, a
 * sequencer that loops the scene (core/seq.h), the keys playing the selected channel, and a load meter per core.
 * SELECT picks the channel, PRESET its patch, ALGORITHM its engine, and the page buttons open pages of four knobs.
 * PLAY starts the loop, REC records into it. Part of the unity build (device/unity.c, host/plat_host.c), after the
 * platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "factory.h"
#include "scene.h"
#include "seq.h"

#define SET_MAGIC 0x4C435035u            /* "LCP5": the global settings; another magic loads defaults */
#define NUSER 16                         /* scenes the player keeps */
#define NMENU 4                         /* the parts of the EDIT menu */
#define NSLOT (LC_NFACTORY + NUSER)      /* a scene's place in the list: the factory scenes, then the player's */

typedef struct {                         /* kept apart from the scenes */
    uint32_t magic;
    int8_t octave;                       /* -2 .. +2 */
    uint8_t ble_off;                     /* Bluetooth switched off (SCENE, SETTINGS); 0, the default: on */
    uint8_t sel;                         /* the selected channel, 0 .. 3 */
    uint8_t print;                       /* 0 off, 1 the mix, 2 .. 5 a stem: the channel's output only */
    uint8_t user;                        /* 1: start on the player's scene `idx`; 0: on factory scene `idx` */
    uint8_t idx;
    uint8_t rsv[2];
} glob_t;
static glob_t glob;

typedef struct {                         /* the scene being played and edited (the song is in `seq`) */
    char name[LC_NAME];
    uint8_t level[LC_CHANNELS];          /* 0 .. 100 */
    uint8_t pan[LC_CHANNELS];            /* 0 .. 100, 50 centre */
    uint8_t mute[LC_CHANNELS];
    int8_t trans[LC_CHANNELS];           /* semitones, -24 .. +24 */
    uint8_t cap[LC_CHANNELS];            /* the most voices a channel may hold, 1 .. LC_CAP_MAX */
    uint8_t preset[LC_CHANNELS];         /* the preset last loaded into the channel */
    uint8_t eng[LC_CHANNELS];            /* each channel's engine */
    uint8_t p[LC_CHANNELS][LC_NP];       /* each channel's patch */
    uint8_t fx[LC_CHANNELS][FX_NP];      /* each channel's effects */
} settings_t;
static settings_t set;
static uint8_t set_dirty;                /* changed since the last save: SAVE is lit */

/* the controls by their names in plat.h, in its order */
static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                         "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_NAME[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};
static const uint16_t CH_COL[LC_CHANNELS] = {RGB(255, 168, 128), RGB(128, 204, 246), RGB(148, 230, 178),
                                             RGB(210, 164, 242)};   /* peach, sky, mint, lilac */

/* ------------------------------------------------------------------ audio --- */
static PLAT_POOL lc_scene scene;         /* the big buffers live in the pool, which is not cleared at boot */
static seq_t seq;
static int8_t trans_now[LC_CHANNELS];    /* each channel's transpose, for the sequencer */
static volatile uint8_t print_now;       /* the print mode (0 off), for the render */
static volatile uint8_t req;             /* the main loop's request of the transport: 1 start, 2 stop */
static float mix_l[2][LC_BLOCK], mix_r[2][LC_BLOCK];     /* each core's sum of its channels */
static float gain_now;                   /* glides to MASTER: no step at a block's edge */
static int two_cores;                    /* the second core runs */

/* notes from the main loop to the render: one writer, one reader (the render drains them at a block's start) */
#define EVQ 64u
static volatile uint32_t evq[EVQ], evq_head, evq_tail;
static void ev_push(int ch, int note, uint32_t vel)        /* vel 0: note off */
{
    uint32_t h = evq_head;
    if (h - evq_tail >= EVQ)
        return;
    evq[h % EVQ] = (uint32_t)ch << 16 | (uint32_t)note << 8 | vel;
    evq_head = h + 1u;
}
static void ev_play(uint32_t e)
{
    int ch = (int)(e >> 16), note = (int)(e >> 8 & 0xFFu);
    uint32_t vel = e & 0xFFu;
    if (vel)
        lc_note_on(&scene, ch, note, (float)vel / 127.0f);
    else
        lc_note_off(&scene, ch, note);
}

static volatile int sel_now;             /* the selected channel: notes from MIDI channels 5 to 16 go to it */
static volatile uint32_t midi_last, midi_last_port, midi_count;   /* the last message in (shown), and how many */
static void midi_in(void)                /* audio interrupt: the packets that came in; MIDI channels 1 to 4 are the channels */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = pkt >> 24;
        int ch = (int)(st & 15u) < LC_CHANNELS ? (int)(st & 15u) : sel_now;
        if (st != 0xF8u && st != 0xFEu) {    /* (clock and active sensing would flood the screen) */
            midi_last = pkt;
            midi_last_port = (uint32_t)port;
            midi_count++;
        }
        if ((st & 0xF0u) == 0x90u && d2)
            lc_note_on(&scene, ch, (int)d1, (float)d2 / 127.0f);
        else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u)
            lc_note_off(&scene, ch, (int)d1);
    }
}

/* the load: per cent of a block's time, in tenths, as a running average (x256) and a peak the screen reads */
typedef struct {
    uint32_t avg_q8, peak;
} load_t;
static load_t load_total, load_c0, load_c1;
static void load_add(load_t *l, uint32_t ticks, uint32_t budget)
{
    uint32_t cost = ticks * 1000u / budget;
    l->avg_q8 = l->avg_q8 - (l->avg_q8 >> 6) + (cost << 2);
    if (cost > l->peak)
        l->peak = cost;
}

static volatile uint32_t job_ticks;      /* how long the second core's share took (written by it, read after the wait) */
static void core1_job(uint32_t n)        /* runs on the second core, or on the first when it cannot */
{
    uint32_t t0 = plat_ticks24();
    lc_core_render(&scene, 1, mix_l[1], mix_r[1], n);
    job_ticks += plat_ticks24() - t0;
}

/* the master bus: clean up to 0.8, then a curve that bends towards full scale and never passes it */
static float bus_limit(float x)
{
    const float a = x < 0.0f ? -x : x, t = (a - 0.8f) * 5.0f;
    if (a <= 0.8f)
        return x;
    return (x < 0.0f ? -1.0f : 1.0f) * (0.8f + 0.2f * t / (1.0f + t));
}

/* n frames: each core's channels, summed and limited; hold silences the output (a print's pre-roll pass) */
static void render_chunk(int32_t *lr, uint32_t n, float gain, int hold, uint32_t *t_c0)
{
    uint32_t i, t0;
    int on2;
    for (i = 0; i < n; i++)
        mix_l[0][i] = mix_r[0][i] = mix_l[1][i] = mix_r[1][i] = 0.0f;
    t0 = plat_ticks24();
    on2 = two_cores && plat_cpu2_run(core1_job, n);
    lc_core_render(&scene, 0, mix_l[0], mix_r[0], n);
    *t_c0 += plat_ticks24() - t0;
    if (!on2 || plat_cpu2_wait() != 0)
        core1_job(n);                    /* it did not take the job, or dropped it: the first core does it */
    else
        plat_cpu2_sync();
    for (i = 0; i < n; i++) {
        float l = mix_l[0][i] + mix_l[1][i], r = mix_r[0][i] + mix_r[1][i];
        gain_now += (gain - gain_now) * 0.004f;                  /* ~5 ms: turning MASTER does not click */
        l = bus_limit(l);
        r = bus_limit(r);
        lr[2 * i] = hold ? 0 : (int32_t)(l * gain_now);
        lr[2 * i + 1] = hold ? 0 : (int32_t)(r * gain_now);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* MASTER, read once a block */
    uint32_t done = 0, t_start = plat_ticks24(), t_c0 = 0, budget = n * (uint32_t)(PLAT_TICKS_PER_US * 1000000u / 44100u);
    while (evq_tail != evq_head) {
        ev_play(evq[evq_tail % EVQ]);
        evq_tail++;
    }
    midi_in();
    if (req) {
        if (req == 1)
            seq_start(&seq, &scene, trans_now);
        else
            seq_stop(&seq, &scene);
        req = 0;
    }
    job_ticks = 0;
    while (done < n) {                   /* the audio in pieces that end where the sequencer's next event falls */
        uint32_t c = seq_until(&seq);
        c = c > n - done ? n - done : c;
        c = c > LC_BLOCK ? LC_BLOCK : c;
        render_chunk(lr + 2u * done, c, gain, seq.playing && print_now && seq.pass == 0, &t_c0);
        seq_advance(&seq, &scene, trans_now, c);
        done += c;
    }
    load_add(&load_total, plat_ticks24() - t_start, budget);
    load_add(&load_c0, t_c0, budget);
    load_add(&load_c1, job_ticks, budget);
}

void app_panic(void)
{
    seq.playing = 0;
    lc_all_off(&scene);
    gain_now = 0.0f;
}

/* --------------------------------------------------------------- settings --- */
static void int_text(int32_t v, char *b);
static void ui_scene_loaded(void);
static uint32_t user_used;               /* bit n: the player's scene n has been saved */
static char user_name[NUSER][LC_NAME];
static int cur_slot;                     /* the loaded scene's place in the list */
static int save_to;                      /* the player's scene SAVE writes, 0 .. NUSER - 1 */
static lc_scene_data tmp;                /* a scene on its way to or from the flash */

static int glob_valid(void)
{
    return glob.magic == SET_MAGIC && glob.octave >= -2 && glob.octave <= 2 && glob.ble_off <= 1u &&
           glob.sel < LC_CHANNELS && glob.print <= 5u && glob.user <= 1u && glob.idx < (glob.user ? NUSER : LC_NFACTORY);
}

static void channel_apply(int c)         /* the settings of one channel into the scene */
{
    int i;
    scene.ch[c].level = (float)set.level[c] * 0.01f;
    scene.ch[c].pan = (float)set.pan[c] * 0.01f;
    scene.ch[c].mute = set.mute[c];
    lc_cap_set(&scene, c, set.cap[c]);
    trans_now[c] = set.trans[c];
    for (i = 0; i < FX_NP; i++)
        lc_fx_set(&scene, c, i, set.fx[c][i]);
}

static void tempo_apply(void)            /* a sixteenth note in samples, for the delays */
{
    scene.step_samples = 661500 / (int32_t)seq.song.bpm;
}

static void scene_unpack(const lc_scene_data *d)    /* a scene becomes the one being played */
{
    int c, i;
    for (i = 0; i < LC_NAME; i++)
        set.name[i] = d->name[i];
    for (c = 0; c < LC_CHANNELS; c++) {
        const lc_chan_data *k = &d->ch[c];
        set.level[c] = k->level;
        set.pan[c] = k->pan;
        set.mute[c] = k->mute;
        set.trans[c] = k->trans;
        set.cap[c] = k->cap;
        set.preset[c] = k->preset;
        set.eng[c] = k->eng;
        for (i = 0; i < LC_NP; i++)
            set.p[c][i] = k->p[i];
        for (i = 0; i < FX_NP; i++)
            set.fx[c][i] = k->fx[i];
        trans_now[c] = k->trans;
    }
    lc_scene_apply(&scene, d);
    seq.song = d->song;
}

static void scene_pack(lc_scene_data *d)
{
    int c, i;
    d->magic = LC_SCENE_MAGIC;
    for (i = 0; i < LC_NAME; i++)
        d->name[i] = set.name[i];
    for (c = 0; c < LC_CHANNELS; c++) {
        lc_chan_data *k = &d->ch[c];
        k->level = set.level[c];
        k->pan = set.pan[c];
        k->mute = set.mute[c];
        k->trans = set.trans[c];
        k->cap = set.cap[c];
        k->preset = set.preset[c];
        k->eng = set.eng[c];
        for (i = 0; i < LC_NP; i++)
            k->p[i] = set.p[c][i];
        for (i = 0; i < FX_NP; i++)
            k->fx[i] = set.fx[c][i];
    }
    d->song = seq.song;
}

static int first_empty_user(void)
{
    int i;
    for (i = 0; i < NUSER; i++)
        if (!(user_used >> i & 1u))
            return i;
    return 0;
}

static int slot_fill(int slot)           /* a list place into tmp: 0 ok; a place the player has not used is a blank scene */
{
    if (slot < LC_NFACTORY)
        return lc_factory_load(slot, &tmp);
    slot -= LC_NFACTORY;
    if (user_used >> slot & 1u) {
        if (plat_store_load(OBJ_SCENE0 + (uint32_t)slot, &tmp, sizeof tmp) == (int)sizeof tmp && lc_scene_valid(&tmp))
            return 0;
        return -1;
    }
    lc_scene_blank(&tmp);
    tmp.name[0] = 'S';
    tmp.name[1] = 'C';
    tmp.name[2] = 'E';
    tmp.name[3] = 'N';
    tmp.name[4] = 'E';
    tmp.name[5] = ' ';
    tmp.name[6] = 0;
    {
        char n[4];
        int_text(slot + 1, n);
        tmp.name[6] = n[0];
        tmp.name[7] = n[1];
        tmp.name[8] = 0;
    }
    return 0;
}

static void scene_select(int slot)       /* the loaded scene becomes the list's place `slot` */
{
    int was_playing = seq.playing;
    if (slot_fill(slot) != 0)
        lc_factory_load(0, &tmp), slot = 0;
    lc_all_off(&scene);
    scene_unpack(&tmp);
    tempo_apply();
    cur_slot = slot;
    save_to = slot >= LC_NFACTORY ? slot - LC_NFACTORY : first_empty_user();
    set_dirty = 0;
    ui_scene_loaded();
    if (was_playing)
        req = 1;                         /* the loop starts again from its top */
}

static void settings_defaults(void)
{
    glob.magic = SET_MAGIC;
    glob.octave = 0;
    glob.ble_off = 0;
    glob.sel = 0;
    glob.print = 0;
    glob.user = 0;
    glob.idx = 0;
}

static void settings_load(void)          /* the saved settings and the scene they name, or the defaults */
{
    int i;
    for (i = 0; i < NUSER; i++) {
        char head[4 + LC_NAME];
        user_name[i][0] = 0;
        if (plat_store_head(OBJ_SCENE0 + (uint32_t)i, head, sizeof head) == (int)sizeof head) {
            uint32_t m = (uint32_t)(uint8_t)head[0] | (uint32_t)(uint8_t)head[1] << 8 | (uint32_t)(uint8_t)head[2] << 16 | (uint32_t)(uint8_t)head[3] << 24;
            if (m == LC_SCENE_MAGIC) {
                int k;
                user_used |= 1u << i;
                for (k = 0; k < LC_NAME; k++)
                    user_name[i][k] = head[4 + k];
                user_name[i][LC_NAME - 1] = 0;
            }
        }
    }
    if (plat_store_load(OBJ_SETTINGS, &glob, sizeof glob) != (int)sizeof glob || !glob_valid())
        settings_defaults();
    sel_now = glob.sel;
    print_now = glob.print;
    lc_stem_set(&scene, glob.print >= 2 ? glob.print - 2 : -1);
    scene_select(glob.user && (user_used >> glob.idx & 1u) ? LC_NFACTORY + glob.idx : glob.user ? 0 : glob.idx);
}

void app_init(void)
{
    scene.wt.ready = 0;                  /* (the pool holds whatever was there) */
    lc_init(&scene);
    seq_init(&seq);
    settings_load();
    two_cores = plat_cpu2_set(1) == 0;   /* else one core: the first does all the work */
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];                     /* a short message over the header */
    uint32_t msg_until;
    uint32_t keys, btn;                  /* held at the last input */
    uint8_t vel[NKEYS];                  /* each key's last velocity */
    uint8_t key_ch[NKEYS];               /* the channel and notes each held key started, so its release finds them */
    uint8_t key_n[NKEYS];                /* how many notes the key started (a chord), and which */
    uint8_t key_notes[NKEYS][4];
    uint8_t cursor;                      /* the step the sequencer pages edit */
    uint8_t spage;                       /* the sequencer shows steps 1 to 16 (0) or 17 to 32 (1) */
    int8_t held_step;                    /* the step key held, or -1; a key played meanwhile sets its note */
    int8_t held_key;                     /* which key that is */
    uint8_t step_was;                    /* the held step was already the one being edited */
    uint8_t step_noted;                  /* a note was set while it was held: its release does not toggle */
    uint8_t edit;                        /* EDIT's depth: 0 not editing, 1 the menu, 2 a list inside a part, 3 a page of knobs or the preset list */
    uint8_t menu;                        /* what is being edited: the EDIT menu's highlighted entry */
    uint8_t sec[NMENU];                  /* the item last open in each part of the menu */
    uint32_t pend_until;                 /* a pattern action is waiting for a second turn to confirm it */
    int8_t pend;                         /* which action: 1 clear, -1 copy the pattern before */
    uint32_t warn_until;                 /* a warning about unsaved changes is waiting for a second turn */
    uint8_t rec, play;                   /* REC armed; PLAY asked for */
    uint8_t last_note;                   /* the note a rest becomes when the NOTE knob first turns */
    int32_t turns[NE];                   /* detents since boot, per encoder */
    uint32_t turned_at[NE];              /* when each was last turned: it shows lit for a moment */
    float meter[LC_CHANNELS];            /* each channel's level as shown: rises at once, falls away */
    float spin[LC_CHANNELS];             /* each record's speed, revolutions a second */
    float ang[LC_CHANNELS];              /* each record's angle, radians */
    float arm[LC_CHANNELS];              /* each tonearm: 0 parked, 1 on the record */
    uint32_t cell_at[LC_CHANNELS];       /* when each deck was last drawn */
    uint32_t anim_at;                    /* the last animation step */
    uint32_t peak_at;                    /* when the load peaks were last read */
    uint32_t peak_total, peak_c0, peak_c1;   /* the peaks over the last second, tenths of a per cent */
    uint8_t page, sub;                   /* the page of knobs, and which of a button's pages */
    uint8_t redraw;
} ui;

static void ui_scene_loaded(void)        /* a scene came in: the editing places go back to its start */
{
    ui.cursor = 0;
    ui.spage = 0;
    ui.warn_until = 0;
    ui.redraw = 1;
}

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)     /* signed, no padding */
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {                          /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void pan_text(int32_t p, char *t)     /* C, or L / R and how far (0 .. 100) */
{
    char n[6];
    t[0] = 0;
    if (p == 50) {
        text_cat(t, "C");
        return;
    }
    text_cat(t, p < 50 ? "L" : "R");
    int_text((p < 50 ? 50 - p : p - 50) * 2, n);
    text_cat(t, n);
}

static void trans_text(int32_t v, char *t)
{
    char n[6];
    t[0] = v < 0 ? '-' : '+';
    t[1] = 0;
    int_text(v < 0 ? -v : v, n);
    text_cat(t, n);
}

static void channel_text(int c, char *t)
{
    t[0] = 'C';
    t[1] = 'H';
    t[2] = ' ';
    t[3] = (char)('1' + c);
    t[4] = 0;
}

/* a screen reader that has just started listening (or asks) hears the whole screen */
static void speak(void)
{
    char t[96], n[8];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". CHANNEL ");
        int_text(glob.sel + 1, n);
        text_cat(t, n);
        text_cat(t, ". LEVEL ");
        int_text(set.level[glob.sel], n);
        text_cat(t, n);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(glob.octave + d, -2, 2);
    char t[4];
    if (o == glob.octave)
        return;
    glob.octave = (int8_t)o;
    set_dirty = 1;
    trans_text(o, t);
    app_say("OCTAVE", t);
}

int lc_ble_off(void) { return glob.ble_off; }

/* Bluetooth off or on (kept with the settings, so it stays so at the next power-on) */
static void ble_set(int off)
{
    glob.ble_off = (uint8_t)off;
    set_dirty = 1;
    plat_ble_enable(!glob.ble_off);
    app_say("BLUETOOTH", glob.ble_off ? "OFF" : "ON");
}

static void select_channel(int c)
{
    char t[8];
    if (c == glob.sel)
        return;
    glob.sel = (uint8_t)c;
    sel_now = c;
    set_dirty = 1;
    channel_text(c, t);
    app_say(t, lc_core_of(c) ? "CORE 1" : "CORE 0");
}

/* the pages of four knobs: a page button opens them, pressing it again steps through its pages. EDIT opens a menu of
 * what to edit; HOME goes back to the decks */
enum { PG_HOME, PG_FILTER, PG_FILT2, PG_AENV, PG_FENV, PG_LFO, PG_MENU, PG_SEQV, PG_STEP, PG_LOCK, PG_SCENES, PG_GLO,
       PG_SCALE, PG_CHORD, PG_FXD, PG_FXM, PG_FXL, PG_FXR, PG_PRESET, PG_OUT, PG_ENG0, NPG = PG_ENG0 + 5 };
#define NOP 255u
static const char *const PAGE_NAME[NPG] = {"HOME", "FILTER", "KEY", "AMP ENV", "FLT ENV", "LFO", "EDIT", "SEQUENCE", "STEP",
                                           "LOCK", "SCENES", "SETTINGS", "SCALE", "ARP", "DRIVE", "MOD", "DELAY", "REVERB",
                                           "PRESET", "OUTPUT", "OSC", "OSC 2", "OSC 3", "OSC 4", "OSC 5"};
static int is_seq_page(int p) { return p >= PG_SEQV && p <= PG_LOCK; }
static int draws_list(void) { return ui.page == PG_PRESET || (ui.page == PG_MENU && ui.edit == 2); }   /* the area is a list, not the decks */
static int is_custom(int p) { return p >= PG_MENU && p < PG_ENG0; }
static int page_id(int page, int k)      /* the parameter on a page's knob, or NOP */
{
    static const uint8_t F[5][4] = {{0, 0, 0, 0}, {P_CUTOFF, P_RESO, P_FENV, P_FTYPE}, {P_KEYTRK, NOP, NOP, NOP},
                                    {P_AA, P_AD, P_AS, P_AR}, {P_FA, P_FD, P_FS, P_FR}};
    int n;
    if (page == PG_HOME || is_custom(page))
        return NOP;
    if (page == PG_LFO) {
        static const uint8_t L[4] = {P_LRATE, P_LDEPTH, P_LSHAPE, P_LDEST};
        return L[k];
    }
    if (page < PG_LFO)
        return F[page][k];
    n = (page - PG_ENG0) * 4 + k;
    return n < ENGINES[set.eng[glob.sel]].nparam ? P_E0 + n : (int)NOP;
}
static int eng_pages(void) { return (ENGINES[set.eng[glob.sel]].nparam + 3) / 4; }

static void param_text(int id, int v, char *t)   /* a parameter's value as the card shows it */
{
    const param_def *d = param_def_of(set.eng[glob.sel], id);
    t[0] = 0;
    if (d->kind == SPK_ENUM)
        text_cat(t, d->labels[v]);
    else if (d->kind == SPK_BIP)
        trans_text(v - 50, t);
    else
        int_text(v, t);
}

static void param_step(int c, int id, int32_t e)
{
    const param_def *d = param_def_of(set.eng[c], id);
    int32_t v = clamp((int32_t)set.p[c][id] + (d->max > 10 ? 2 : 1) * e, 0, d->max);
    char t[12];
    if (v == set.p[c][id])
        return;
    set.p[c][id] = (uint8_t)v;
    lc_param_set(&scene, c, id, (int)v);
    set_dirty = 1;
    param_text(id, (int)v, t);
    app_say(d->name, t);
}

static const char *const PRINT_NAME[6] = {"OFF", "MIX", "STEM 1", "STEM 2", "STEM 3", "STEM 4"};
static const char *const BARS_NAME[3] = {"1 BAR", "2 BARS", "4 BARS"};
static const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const MENU_NAME[NMENU] = {"PRESET", "SOUND", "EFFECTS", "OUTPUT"};

/* EDIT is a tree: the menu (PRESET, SOUND, EFFECTS, OUTPUT); for SOUND and EFFECTS a list of what is in it; then the page
 * of knobs, or for PRESET the list of presets, which is the leaf. ui.edit is the depth: 1 menu, 2 list, 3 leaf */
static int cat_leaf(int cat) { return cat == 0 || cat == 3; }   /* PRESET and OUTPUT have no list of their own */
static int sec_count(int cat)
{
    return cat == 1 ? eng_pages() + 5 : cat == 2 ? 4 : 1;
}
static int sec_page(int cat, int i)
{
    static const uint8_t SND[5] = {PG_FILTER, PG_FILT2, PG_AENV, PG_FENV, PG_LFO};
    if (cat == 0)
        return PG_PRESET;
    if (cat == 3)
        return PG_OUT;
    if (cat == 2)
        return PG_FXD + i;
    return i < eng_pages() ? PG_ENG0 + i : SND[i - eng_pages()];
}

static int is_fx_page(int p) { return p >= PG_FXD && p <= PG_FXR; }

static seq_pat *cur_pat(int c) { return &seq.song.trk[c].pat[seq.song.trk[c].cur]; }
static int bars_index(void) { return seq.song.bars == 1 ? 0 : seq.song.bars == 2 ? 1 : 2; }
static seq_step *cur_step(int c)
{
    seq_pat *p = cur_pat(c);
    return &p->s[ui.cursor < p->length ? ui.cursor : p->length - 1];
}

static void note_text(int n, char *t)    /* a note's name and octave, or a dash for a rest */
{
    char o[6];
    t[0] = 0;
    if (!n) {
        text_cat(t, "--");
        return;
    }
    text_cat(t, ROOT_NAME[n % 12]);
    int_text(n / 12 - 1, o);
    text_cat(t, o);
}

static void lock_text(const seq_step *st, int which, char *t)    /* a step's lock: the parameter, or its value */
{
    t[0] = 0;
    if (st->lock_id == SEQ_NONE)
        text_cat(t, which ? "-" : "OFF");
    else if (which)
        int_text(st->lock_val, t);
    else
        text_cat(t, param_def_of(set.eng[glob.sel], st->lock_id)->name);
}

static int lock_next(int c, int id, int d)   /* the next parameter a lock may hold on this channel's engine; SEQ_NONE at both ends */
{
    int n = ENGINES[set.eng[c]].nparam, i = id == SEQ_NONE ? -1 : id < P_E0 ? id : id - P_E0 + LC_NCOMMON;
    i += d;
    if (i < 0 || i >= LC_NCOMMON + n)
        return SEQ_NONE;
    return i < LC_NCOMMON ? i : P_E0 + i - LC_NCOMMON;
}

static void slot_text(int slot, char *t)     /* F3 or U2 */
{
    char n[4];
    t[0] = slot < LC_NFACTORY ? 'F' : 'U';
    t[1] = 0;
    int_text(slot < LC_NFACTORY ? slot + 1 : slot - LC_NFACTORY + 1, n);
    text_cat(t, n);
}

static void home_knob(int k, int32_t e)  /* the home page's four: LEVEL, PAN, TRANS, VOICES */
{
    int c = glob.sel;
    char t[12];
    if (k == 0) {
        set.level[c] = (uint8_t)clamp((int32_t)set.level[c] + 2 * e, 0, 100);
        int_text(set.level[c], t);
        app_say("LEVEL", t);
    } else if (k == 1) {
        set.pan[c] = (uint8_t)clamp((int32_t)set.pan[c] + 2 * e, 0, 100);
        pan_text(set.pan[c], t);
        app_say("PAN", t);
    } else if (k == 2) {
        set.trans[c] = (int8_t)clamp((int32_t)set.trans[c] + e, -24, 24);
        trans_text(set.trans[c], t);
        app_say("TRANSPOSE", t);
    } else {
        set.cap[c] = (uint8_t)clamp((int32_t)set.cap[c] + e, 1, LC_CAP_MAX);
        int_text(set.cap[c], t);
        app_say("VOICES", t);
    }
    channel_apply(c);
    set_dirty = 1;
}

static void home_card(int k, char *label, char *value, int32_t *fill)
{
    int c = glob.sel;
    label[0] = value[0] = 0;
    if (k == 0) {
        text_cat(label, "LEVEL");
        int_text(set.level[c], value);
        *fill = set.level[c] * 46 / 100;
    } else if (k == 1) {
        text_cat(label, "PAN");
        pan_text(set.pan[c], value);
        *fill = (int32_t)set.pan[c] * 46 / 100;
    } else if (k == 2) {
        text_cat(label, "TRANS");
        trans_text(set.trans[c], value);
        *fill = ((int32_t)set.trans[c] + 24) * 46 / 48;
    } else {
        text_cat(label, "VOICES");
        int_text(set.cap[c], value);
        *fill = (int32_t)set.cap[c] * 46 / LC_CAP_MAX;
    }
}

static void pat_knob(int c, int32_t e)   /* the pattern that plays, A to D */
{
    char t[2];
    seq.song.trk[c].cur = (uint8_t)clamp((int32_t)seq.song.trk[c].cur + e, 0, SEQ_PATS - 1);
    t[0] = (char)('A' + seq.song.trk[c].cur);
    t[1] = 0;
    ui.spage = 0;
    app_say("PATTERN", t);
}

static void steps_knob(int c, int32_t e) /* how many steps the pattern has */
{
    seq_pat *pt = cur_pat(c);
    char t[8];
    pt->length = (uint8_t)clamp((int32_t)pt->length + e, 1, SEQ_STEPS);
    if (ui.spage && pt->length <= 16)
        ui.spage = 0;
    int_text(pt->length, t);
    app_say("STEPS", t);
}

static void pattern_blank(seq_pat *pt)
{
    int i;
    for (i = 0; i < SEQ_STEPS; i++) {
        pt->s[i].note = 0;
        pt->s[i].vel = 100;
        pt->s[i].len = 4;
        pt->s[i].lock_id = SEQ_NONE;
        pt->s[i].lock_val = 0;
    }
}

static void pattern_action(int c, int32_t e)     /* up: empty the pattern; down: copy the one before it over it; each asks twice */
{
    seq_trk *t = &seq.song.trk[c];
    const int dir = e > 0 ? 1 : -1;
    const uint32_t now = plat_ms();
    if (ui.pend != dir || now >= ui.pend_until) {
        ui.pend = (int8_t)dir;
        ui.pend_until = now + 3000u;
        app_say(dir > 0 ? "CLEAR PATTERN?" : "COPY PREVIOUS?", "TURN AGAIN");
        return;
    }
    ui.pend = 0;
    if (dir > 0) {
        pattern_blank(&t->pat[t->cur]);
        app_say("PATTERN", "CLEARED");
    } else {
        t->pat[t->cur] = t->pat[(t->cur + SEQ_PATS - 1) % SEQ_PATS];
        app_say("PATTERN", "COPIED");
    }
}

static void scene_say(void)
{
    char t[LC_NAME + 4];
    slot_text(cur_slot, t);
    text_cat(t, " ");
    text_cat(t, set.name);
    app_say("SCENE", t);
}

static int genre_of(int slot) { return slot < LC_NFACTORY ? lc_factory_genre(slot) : LC_NGENRE; }

static void scene_goto(int n)            /* the scene at place n; one that has been edited asks for a second try first */
{
    if (n == cur_slot)
        return;
    if (set_dirty && plat_ms() >= ui.warn_until) {
        ui.warn_until = plat_ms() + 3000u;
        app_say("UNSAVED", "TURN AGAIN");
        return;
    }
    scene_select(n);
    scene_say();
}

static void scene_turn(int32_t e)        /* the next or last scene in the list */
{
    scene_goto((int)clamp((int32_t)cur_slot + e, 0, NSLOT - 1));
}

static void genre_step(int32_t e)        /* PRESET on the scene pages: the first scene of the next or last genre; the player's own come last */
{
    int g = (int)clamp((int32_t)genre_of(cur_slot) + (e < 0 ? -1 : 1), 0, LC_NGENRE), n = LC_NFACTORY;
    if (g == genre_of(cur_slot))
        return;
    if (g < LC_NGENRE)
        for (n = 0; n < LC_NFACTORY && lc_factory_genre(n) != g; n++)
            ;
    app_say("GENRE", lc_genre_name(g));
    scene_goto(n);
}

static void scene_save(void)             /* SAVE: the scene into the player's place chosen on the scene page */
{
    lc_scene_data *d = &tmp;
    int i;
    char t[4];
    scene_pack(d);
    if (plat_store_save(OBJ_SCENE0 + (uint32_t)save_to, d, sizeof *d) != 0) {
        app_say("SAVE", "FAILED");
        return;
    }
    user_used |= 1u << save_to;
    for (i = 0; i < LC_NAME; i++)
        user_name[save_to][i] = d->name[i];
    cur_slot = LC_NFACTORY + save_to;
    glob.user = 1;
    glob.idx = (uint8_t)save_to;
    glob.magic = SET_MAGIC;
    if (plat_store_save(OBJ_SETTINGS, &glob, sizeof glob) != 0) {
        app_say("SAVE", "FAILED");
        return;
    }
    set_dirty = 0;
    ui.warn_until = 0;
    slot_text(cur_slot, t);
    app_say("SAVED", t);
}

static void preset_step(int32_t e);
static void engine_step(int32_t e);
static void page_show(int page);
static void edit_back(void);

static void edit_nav(int32_t e)          /* SELECT in the menu or a list: the highlight moves, and the page shown is the new place */
{
    if (ui.edit == 2) {
        ui.sec[ui.menu] = (uint8_t)clamp((int32_t)ui.sec[ui.menu] + e, 0, sec_count(ui.menu) - 1);
    } else {
        ui.menu = (uint8_t)clamp((int32_t)ui.menu + e, 0, NMENU - 1);
        app_say("EDIT", MENU_NAME[ui.menu]);
    }
    ui.redraw = 1;
}

static void seq_knob(int k, int32_t e)   /* the pages that are not a patch: the menu, the sequencer, the scene, keys and effects */
{
    int c = glob.sel;
    seq_pat *pt = cur_pat(c);
    seq_step *st;
    char t[16];
    if (ui.cursor >= pt->length)
        ui.cursor = (uint8_t)(pt->length - 1);
    st = cur_step(c);
    if (ui.page == PG_MENU) {
        if (k == 0)
            edit_nav(e);
        else
            home_knob(k - 1, e);
        return;
    }
    if (ui.page == PG_PRESET) {
        if (k == 0)
            engine_step(e);
        else if (k == 1)
            preset_step(e);
        else
            home_knob(k - 2, e);
        return;
    }
    if (ui.page == PG_OUT) {
        home_knob(k, e);
        return;
    }
    if (is_fx_page(ui.page)) {
        int id = (ui.page - PG_FXD) * 4 + k;
        const fx_def *d = &FX_PARAMS[id];
        int32_t v = clamp((int32_t)set.fx[c][id] + (d->max > 10 ? 2 : 1) * e, 0, d->max);
        if (v == set.fx[c][id])
            return;
        set.fx[c][id] = (uint8_t)v;
        lc_fx_set(&scene, c, id, (int)v);
        if (d->labels)
            app_say(d->name, d->labels[v]);
        else {
            int_text(v, t);
            app_say(d->name, t);
        }
        set_dirty = 1;
        return;
    }
    if (ui.page == PG_SEQV) {
        if (k == 0) {
            pat_knob(c, e);
        } else if (k == 1) {
            steps_knob(c, e);
        } else if (k == 2) {
            ui.spage = (uint8_t)(pt->length > 16 ? clamp((int32_t)ui.spage + e, 0, 1) : 0);
            int_text(ui.spage + 1, t);
            app_say("PAGE", t);
            return;
        } else {
            pattern_action(c, e);
        }
    } else if (ui.page == PG_STEP) {
        if (k == 0) {
            int n = st->note;
            if (!n && e > 0)
                n = ui.last_note;
            else
                n += (int)e;
            n = (int)clamp(n, 0, 127);
            st->note = (uint8_t)n;
            if (n)
                ui.last_note = (uint8_t)n;
            note_text(n, t);
            app_say("NOTE", t);
        } else if (k == 1) {
            st->vel = (uint8_t)clamp((int32_t)st->vel + 4 * e, 1, 127);
            int_text(st->vel, t);
            app_say("VELOCITY", t);
        } else if (k == 2) {
            st->len = (uint8_t)clamp((int32_t)st->len + e, 1, 64);
            int_text(st->len, t);
            app_say("GATE", t);
        } else {
            ui.cursor = (uint8_t)clamp((int32_t)ui.cursor + e, 0, pt->length - 1);
            ui.spage = ui.cursor >= 16 ? 1 : 0;
            int_text(ui.cursor + 1, t);
            app_say("STEP", t);
            return;
        }
    } else if (ui.page == PG_LOCK) {
        if (k == 0) {
            int id = lock_next(c, st->lock_id, e < 0 ? -1 : 1);
            if (st->lock_id == SEQ_NONE && e < 0)
                id = SEQ_NONE;
            st->lock_id = (uint8_t)id;
            if (id != SEQ_NONE)
                st->lock_val = set.p[c][id];
            lock_text(st, 0, t);
            app_say("LOCK", t);
        } else if (k == 1) {
            if (st->lock_id != SEQ_NONE) {
                st->lock_val = (uint8_t)clamp((int32_t)st->lock_val + e, 0, param_def_of(set.eng[c], st->lock_id)->max);
                int_text(st->lock_val, t);
                app_say("LOCKED", t);
            }
        } else if (k == 2) {
            pat_knob(c, e);
        } else {
            steps_knob(c, e);
        }
    } else if (ui.page == PG_SCENES) {
        if (k == 0) {
            scene_turn(e);
            return;
        } else if (k == 1) {
            save_to = (int)clamp(save_to + e, 0, NUSER - 1);
            slot_text(LC_NFACTORY + save_to, t);
            app_say("SAVE TO", t);
            return;
        } else if (k == 2) {
            seq.song.bpm = (uint8_t)clamp((int32_t)seq.song.bpm + e, 60, 200);
            tempo_apply();
            int_text(seq.song.bpm, t);
            app_say("TEMPO", t);
        } else {
            int b = (int)clamp(bars_index() + e, 0, 2);
            seq.song.bars = (uint8_t)(1 << b);
            app_say("LOOP", BARS_NAME[b]);
        }
    } else if (ui.page == PG_GLO) {
        if (k == 0) {
            seq.song.bpm = (uint8_t)clamp((int32_t)seq.song.bpm + e, 60, 200);
            tempo_apply();
            int_text(seq.song.bpm, t);
            app_say("TEMPO", t);
        } else if (k == 1) {
            int b = (int)clamp(bars_index() + e, 0, 2);
            seq.song.bars = (uint8_t)(1 << b);
            app_say("LOOP", BARS_NAME[b]);
        } else if (k == 2) {
            glob.print = (uint8_t)clamp((int32_t)glob.print + e, 0, 5);
            print_now = glob.print;
            lc_stem_set(&scene, glob.print >= 2 ? glob.print - 2 : -1);
            app_say("PRINT", PRINT_NAME[glob.print]);
        } else {
            ble_set((int)clamp((int32_t)glob.ble_off - e, 0, 1));
        }
    } else if (ui.page == PG_SCALE) {
        if (k == 0) {
            seq.song.scale = (uint8_t)clamp((int32_t)seq.song.scale + e, 0, SC_N - 1);
            app_say("SCALE", SEQ_SCALE_NAME[seq.song.scale]);
        } else if (k == 1) {
            seq.song.root = (uint8_t)clamp((int32_t)seq.song.root + e, 0, 11);
            app_say("ROOT", ROOT_NAME[seq.song.root]);
        } else if (k == 2) {
            home_knob(2, e);
        } else {
            octave_step(e);
            return;
        }
    } else if (ui.page == PG_CHORD) {
        if (k == 0) {
            seq.song.trk[c].chord = (uint8_t)clamp((int32_t)seq.song.trk[c].chord + e, 0, CH_N - 1);
            app_say("CHORD", SEQ_CHORD_NAME[seq.song.trk[c].chord]);
        } else if (k == 1) {
            home_knob(3, e);
        } else if (k == 2) {
            pat_knob(c, e);
        } else {
            steps_knob(c, e);
        }
    }
    set_dirty = 1;
}

static void knob_card(int k, char *label, char *value, int32_t *fill)   /* what a custom page shows on knob k */
{
    int c = glob.sel;
    const seq_pat *pt = cur_pat(c);
    const seq_step *st = &pt->s[ui.cursor < pt->length ? ui.cursor : 0];
    char pl[2], junk[12];
    label[0] = value[0] = 0;
    *fill = 0;
    text_cat(label, "-");
    pl[0] = (char)('A' + seq.song.trk[c].cur);
    pl[1] = 0;
    if (ui.page == PG_MENU) {
        if (k == 0) {
            label[0] = 0;
            text_cat(label, "EDIT");
            text_cat(value, MENU_NAME[ui.menu]);
            *fill = (ui.menu + 1) * 46 / NMENU;
        } else {
            home_card(k - 1, label, value, fill);
        }
    } else if (ui.page == PG_PRESET) {
        label[0] = 0;
        if (k == 0) {
            text_cat(label, "TYPE");
            text_cat(value, ENGINES[set.eng[c]].name);
            *fill = (set.eng[c] + 1) * 46 / LC_NENGINES;
        } else if (k == 1) {
            int n = 0, at = 0, p = preset_first(set.eng[c]), first = p;
            do {
                n++;
                if (p == set.preset[c])
                    at = n;
                p = preset_next(set.eng[c], p, 1);
            } while (p != first && n < LC_NPRESET);
            text_cat(label, "PRESET");
            int_text(at, value);
            text_cat(value, "/");
            int_text(n, junk);
            text_cat(value, junk);
            *fill = at * 46 / n;
        } else {
            home_card(k - 2, label, value, fill);
        }
    } else if (ui.page == PG_OUT) {
        home_card(k, label, value, fill);
    } else if (is_fx_page(ui.page)) {
        int id = (ui.page - PG_FXD) * 4 + k;
        const fx_def *d = &FX_PARAMS[id];
        label[0] = 0;
        text_cat(label, d->name);
        if (d->labels)
            text_cat(value, d->labels[set.fx[c][id]]);
        else
            int_text(set.fx[c][id], value);
        *fill = set.fx[c][id] * 46 / d->max;
    } else if (ui.page == PG_SEQV) {
        static const char *const L[4] = {"PAT", "STEPS", "PAGE", "ACTION"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            text_cat(value, pl);
            *fill = (seq.song.trk[c].cur + 1) * 46 / SEQ_PATS;
        } else if (k == 1) {
            int_text(pt->length, value);
            *fill = pt->length * 46 / SEQ_STEPS;
        } else if (k == 2) {
            int_text(ui.spage + 1, value);
            *fill = pt->length > 16 ? (ui.spage + 1) * 23 : 0;
        } else {
            text_cat(value, "+CLR -CPY");
        }
    } else if (ui.page == PG_STEP) {
        static const char *const L[4] = {"NOTE", "VEL", "GATE", "STEP"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            note_text(st->note, value);
            *fill = st->note * 46 / 127;
        } else if (k == 1) {
            int_text(st->vel, value);
            *fill = st->vel * 46 / 127;
        } else if (k == 2) {
            int_text(st->len, value);
            *fill = st->len * 46 / 64;
        } else {
            int_text(ui.cursor + 1, value);
            *fill = ui.cursor * 46 / (pt->length > 1 ? pt->length - 1 : 1);
        }
    } else if (ui.page == PG_LOCK) {
        static const char *const L[4] = {"LOCK", "LVAL", "PAT", "STEPS"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            lock_text(st, 0, value);
        } else if (k == 1) {
            lock_text(st, 1, value);
            if (st->lock_id != SEQ_NONE)
                *fill = st->lock_val * 46 / param_def_of(set.eng[c], st->lock_id)->max;
        } else if (k == 2) {
            text_cat(value, pl);
            *fill = (seq.song.trk[c].cur + 1) * 46 / SEQ_PATS;
        } else {
            int_text(pt->length, value);
            *fill = pt->length * 46 / SEQ_STEPS;
        }
    } else if (ui.page == PG_SCENES) {
        static const char *const L[4] = {"SCENE", "SAVE TO", "TEMPO", "LOOP"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            slot_text(cur_slot, value);
            *fill = (cur_slot + 1) * 46 / NSLOT;
        } else if (k == 1) {
            slot_text(LC_NFACTORY + save_to, value);
            *fill = (save_to + 1) * 46 / NUSER;
        } else if (k == 2) {
            int_text(seq.song.bpm, value);
            *fill = (seq.song.bpm - 60) * 46 / 140;
        } else {
            text_cat(value, BARS_NAME[bars_index()]);
        }
    } else if (ui.page == PG_GLO) {
        static const char *const L[4] = {"TEMPO", "LOOP", "PRINT", "BLE"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            int_text(seq.song.bpm, value);
            *fill = (seq.song.bpm - 60) * 46 / 140;
        } else if (k == 1) {
            text_cat(value, BARS_NAME[bars_index()]);
        } else if (k == 2) {
            text_cat(value, PRINT_NAME[glob.print]);
        } else {
            text_cat(value, glob.ble_off ? "OFF" : "ON");
        }
    } else if (ui.page == PG_SCALE) {
        static const char *const L[4] = {"SCALE", "ROOT", "TRANS", "OCT"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0)
            text_cat(value, SEQ_SCALE_NAME[seq.song.scale]);
        else if (k == 1)
            text_cat(value, ROOT_NAME[seq.song.root]);
        else if (k == 2)
            home_card(2, junk, value, fill);
        else
            trans_text(glob.octave, value);
    } else {
        static const char *const L[4] = {"CHORD", "VOICES", "PAT", "STEPS"};
        label[0] = 0;
        text_cat(label, L[k]);
        if (k == 0) {
            text_cat(value, SEQ_CHORD_NAME[seq.song.trk[c].chord]);
        } else if (k == 1) {
            home_card(3, junk, value, fill);
        } else if (k == 2) {
            text_cat(value, pl);
            *fill = (seq.song.trk[c].cur + 1) * 46 / SEQ_PATS;
        } else {
            int_text(pt->length, value);
            *fill = pt->length * 46 / SEQ_STEPS;
        }
    }
}

static void knob(int k, int32_t e)       /* K1 .. K4 turned by e detents, on the selected channel */
{
    int c = glob.sel;
    if (is_custom(ui.page)) {
        seq_knob(k, e);
        return;
    }
    if (ui.page != PG_HOME) {
        if (page_id(ui.page, k) != (int)NOP)
            param_step(c, page_id(ui.page, k), e);
        return;
    }
    home_knob(k, e);
}

static void page_show(int page)
{
    ui.page = (uint8_t)page;
    ui.redraw = 1;
    if (page >= PG_ENG0) {               /* the engine's name, and the page of its knobs */
        char t[12];
        t[0] = 0;
        text_cat(t, PAGE_NAME[page]);
        app_say(ENGINES[set.eng[glob.sel]].name, t);
    } else {
        app_say(PAGE_NAME[page], "");
    }
}

static void edit_back(void)              /* OCT-: one step back up the tree; from the menu, out to the decks */
{
    if (ui.edit == 3)
        ui.edit = cat_leaf(ui.menu) ? 1 : 2;
    else if (ui.edit == 2)
        ui.edit = 1;
    else {
        ui.edit = 0;
        page_show(PG_HOME);
        return;
    }
    page_show(PG_MENU);
}

static void edit_enter(void)             /* EDIT or OCT+: one step deeper; on a page of knobs, one step back */
{
    if (ui.edit == 3) {
        edit_back();
        return;
    }
    if (ui.sec[ui.menu] >= sec_count(ui.menu))
        ui.sec[ui.menu] = 0;
    if (ui.edit == 1 && !cat_leaf(ui.menu)) {
        ui.edit = 2;
        ui.redraw = 1;
        app_say(MENU_NAME[ui.menu], "");
        return;
    }
    ui.edit = 3;
    page_show(sec_page(ui.menu, ui.sec[ui.menu]));
}

static void edit_open(void)              /* EDIT from anywhere else: the menu */
{
    if (ui.edit) {
        edit_enter();
        return;
    }
    ui.edit = 1;
    page_show(PG_MENU);
}

static void page_go(int page)            /* a page button: the page, and the menu is left */
{
    ui.edit = 0;
    page_show(page);
}

static void preset_load(int c, int n)    /* a preset into a channel, and with it the preset's engine */
{
    int i;
    set.preset[c] = (uint8_t)n;
    set.eng[c] = PRESETS[n].engine;
    for (i = 0; i < LC_NP; i++)
        set.p[c][i] = PRESETS[n].p[i];
    lc_patch_set(&scene, c, set.eng[c], set.p[c]);
    set_dirty = 1;
    if (ui.page >= PG_ENG0 && ui.page - PG_ENG0 >= eng_pages())
        ui.page = PG_ENG0;
}

static void preset_step(int32_t e)       /* PRESET: the next patch of the engine, for the selected channel */
{
    int c = glob.sel, n = set.preset[c];
    for (; e != 0; e += e < 0 ? 1 : -1)
        n = preset_next(set.eng[c], n, e < 0 ? -1 : 1);
    preset_load(c, n);
    app_say("PRESET", PRESETS[n].name);
}

static void engine_step(int32_t e)       /* ALGORITHM: the next engine, on its first preset */
{
    int c = glob.sel, g = (int)set.eng[c] + (e < 0 ? -1 : 1);
    if (g < 0 || g >= LC_NENGINES)
        return;
    preset_load(c, preset_first(g));
    app_say("ENGINE", ENGINES[g].name);
}

static void transport_toggle(void)
{
    if (seq.playing) {
        req = 2;
        ui.play = 0;
        app_say("STOP", "");
    } else {
        req = 1;
        ui.play = 1;
        app_say("PLAY", glob.print ? "PRE-ROLL" : "");
    }
}

static void rec_toggle(void)
{
    ui.rec = (uint8_t)!ui.rec;
    app_say("REC", ui.rec ? "ARMED" : "OFF");
}

static void mute_toggle(void)
{
    int c = glob.sel;
    char t[8];
    set.mute[c] = (uint8_t)!set.mute[c];
    channel_apply(c);
    set_dirty = 1;
    channel_text(c, t);
    app_say(t, set.mute[c] ? "MUTED" : "ON");
}

/* the sixteen white keys along the bottom are the steps on the sequencer pages: key k's place among the white keys, or -1 */
static int white_index(uint32_t k)
{
    static const uint8_t WHITE[12] = {1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1};   /* from C */
    uint32_t i;
    int n = 0;
    for (i = 0; i < k; i++)
        n += WHITE[(53u + i) % 12u];
    return WHITE[(53u + k) % 12u] ? n : -1;
}

static int white_key(int wi)             /* the key that is the wi'th white key */
{
    uint32_t k;
    for (k = 0; k < NKEYS; k++)
        if (white_index(k) == wi)
            return (int)k;
    return -1;
}

static void key_sound(uint32_t k, uint32_t v, int32_t played)    /* the key plays the selected channel, chords and scale applied */
{
    int c = glob.sel, n, i, out[4];
    ui.key_ch[k] = (uint8_t)c;
    n = seq_expand(&seq, out, c, (int)clamp(played + set.trans[c], 0, 127));
    ui.key_n[k] = (uint8_t)n;
    for (i = 0; i < n; i++) {
        ui.key_notes[k][i] = (uint8_t)out[i];
        ev_push(c, out[i], v ? v : 1u);
        plat_midi_send(0x09u | (0x90u | (uint32_t)c) << 8 | (uint32_t)out[i] << 16 | v << 24, TO_USB | TO_BLE);
    }
}

static void key_down(uint32_t k)
{
    int c = glob.sel, wi = white_index(k);
    uint32_t v = touch_vel(k);
    int32_t played = clamp(53 + (int32_t)k + 12 * glob.octave, 0, 127);
    ui.vel[k] = (uint8_t)v;
    if (is_seq_page(ui.page) && !ui.rec) {   /* with REC armed the keys play and record instead */
        seq_pat *pt = cur_pat(c);
        if (ui.held_step < 0 && wi >= 0) {   /* a step key: held, it waits for a note; tapped, it selects the step */
            int step = ui.spage * 16 + wi;
            if (step < pt->length) {
                ui.held_step = (int8_t)step;
                ui.held_key = (int8_t)k;
                ui.step_noted = 0;
                ui.step_was = ui.cursor == step;
                ui.cursor = (uint8_t)step;
                ui.key_n[k] = 0;
            }
            return;
        }
        if (ui.held_step >= 0) {             /* another key while a step is held: its note goes into the step */
            seq_step *st = &pt->s[ui.held_step];
            st->note = (uint8_t)played;
            st->vel = (uint8_t)(v ? v : 100);
            ui.last_note = (uint8_t)played;
            ui.step_noted = 1;
            set_dirty = 1;
        }
        key_sound(k, v, played);
        return;
    }
    key_sound(k, v, played);
    if (ui.rec) {                            /* into the pattern: at the playhead, or at the cursor when stopped */
        int vel = v ? (int)v : 100;
        if (seq.playing) {
            seq_write(&seq, c, seq_nearest_step(&seq, c), (int)played, vel, 4);
        } else {
            seq_write(&seq, c, ui.cursor, (int)played, vel, 4);
            ui.cursor = (uint8_t)((ui.cursor + 1) % cur_pat(c)->length);
        }
        ui.last_note = (uint8_t)played;
        set_dirty = 1;
        ui.redraw = 1;
    }
}

static void key_up(uint32_t k)
{
    uint32_t i;
    if (ui.held_step >= 0 && (int)k == ui.held_key) {
        seq_step *st = &cur_pat(glob.sel)->s[ui.held_step];
        if (!ui.step_noted && is_seq_page(ui.page)) {   /* a tap: an empty step gets a note; a step with one is selected, and cleared by a second tap */
            if (!st->note) {
                st->note = ui.last_note ? ui.last_note : (uint8_t)(60 + seq.song.root);
                set_dirty = 1;
            } else if (ui.step_was) {
                st->note = 0;
                set_dirty = 1;
            }
        }
        ui.held_step = -1;
        ui.held_key = -1;
        ui.redraw = 1;
        return;
    }
    for (i = 0; i < ui.key_n[k]; i++) {
        ev_push(ui.key_ch[k], ui.key_notes[k][i], 0);
        plat_midi_send(0x08u | (0x80u | (uint32_t)ui.key_ch[k]) << 8 | (uint32_t)ui.key_notes[k][i] << 16,
                       TO_USB | TO_BLE);
    }
    ui.key_n[k] = 0;
}

static uint32_t key_lights(uint32_t keys)    /* on the sequencer pages the white keys show the steps: lit where there is a note */
{
    uint32_t lit = keys;
    const seq_pat *pt;
    int i, ph = -1;
    if (!is_seq_page(ui.page))
        return lit;
    pt = cur_pat(glob.sel);
    for (i = 0; i < 16; i++)
        lit &= ~(1u << white_key(i));
    if (seq.playing)
        ph = (int)((uint32_t)seq.step % (uint32_t)seq_loop_steps(&seq.song) % pt->length);
    for (i = 0; i < 16; i++) {
        int step = ui.spage * 16 + i, on;
        if (step >= pt->length)
            continue;
        on = pt->s[step].note != 0;
        if (step == ph)
            on = !on;                        /* the playhead flips its step: off on a note, on on a rest */
        if (step == ui.held_step)
            on = 1;
        if (on)
            lit |= 1u << white_key(i);
    }
    return lit;
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();                            /* the sensed keys' presses, velocities and pressure */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit))
            key_down(k);
        else if (!(keys & bit) && (ui.keys & bit))
            key_up(k);
    }
    for (k = 0; k < NB; k++) {               /* a button pressed: its name, and what it does here */
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_OCTDN && ui.edit)
            edit_back();
        else if (k == B_OCTUP && ui.edit)
            edit_enter();
        else if (k == B_OCTDN)
            octave_step(-1);
        else if (k == B_OCTUP)
            octave_step(1);
        else if (k == B_HOME) {
            if (ui.page == PG_HOME)
                mute_toggle();           /* HOME again, on the home page: mute the channel */
            else
                page_go(PG_HOME);
        } else if (k == B_EDIT)
            edit_open();
        else if (k == B_ENV)
            page_go(ui.page == PG_AENV ? PG_FENV : PG_AENV);
        else if (k == B_LFO)
            page_go(PG_LFO);
        else if (k == B_FX)
            page_go(is_fx_page(ui.page) && ui.page != PG_FXR ? ui.page + 1 : PG_FXD);
        else if (k == B_SEQ)
            page_go(!ui.edit && is_seq_page(ui.page) ? ui.page == PG_STEP ? PG_SEQV : ui.page == PG_SEQV ? PG_LOCK : PG_STEP : PG_STEP);
        else if (k == B_GLO)
            page_go(!ui.edit && ui.page == PG_SCENES ? PG_GLO : PG_SCENES);
        else if (k == B_SEL)
            page_go(PG_SCALE);
        else if (k == B_ARP)
            page_go(PG_CHORD);
        else if (k == B_PLAY)
            transport_toggle();
        else if (k == B_REC)
            rec_toggle();
        else if (k == B_SAVE)
            scene_save();
        else
            app_say("BUTTON", BTN_NAME[k]);
    }
    for (k = 0; k < NE; k++) {               /* an encoder turned */
        char t[12];
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.turns[k] += e;
        ui.turned_at[k] = plat_ms();
        ui.redraw = 1;
        if (k == EN_SELECT && ui.edit && ui.edit < 3) {
            edit_nav(e);
        } else if (k == EN_SELECT && ui.page == PG_PRESET) {
            preset_step(e);
        } else if (k == EN_SELECT) {
            select_channel((int)clamp((int32_t)glob.sel + e, 0, LC_CHANNELS - 1));
        } else if (k >= EN_K1 && k <= EN_K4) {
            knob((int)(k - EN_K1), e);
        } else if (k == EN_PRESET && (ui.page == PG_SCENES || ui.page == PG_GLO)) {
            genre_step(e);
        } else if (k == EN_PRESET) {
            preset_step(e);
        } else if (k == EN_ALGO) {
            engine_step(e);
        } else {
            int_text(ui.turns[k], t);
            app_say(ENC_NAME[k], t);
        }
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);                            /* the unlit buttons glow, readable in the dark */
    plat_leds(btn | (set_dirty ? 1u << B_SAVE : 0u) | (set.mute[glob.sel] ? 1u << B_HOME : 0u) |
                       (seq.playing ? 1u << B_PLAY : 0u) | (ui.rec ? 1u << B_REC : 0u), key_lights(keys));
}

void app_input_only(void) { input(); }

static void percent_text(uint32_t tenths, char *t)   /* a load in tenths of a per cent, as whole per cent */
{
    int_text((int32_t)((tenths + 5u) / 10u), t);
}

static void load_text(const load_t *l, uint32_t peak, char *t)   /* "average/peak" */
{
    char n[8];
    percent_text(l->avg_q8 >> 8, n);
    t[0] = 0;
    text_cat(t, n);
    text_cat(t, "/");
    percent_text(peak, n);
    text_cat(t, n);
}

/* The look: a lofi night, pastel colours, and a pixel-art record deck for each channel. A record spins while its
 * channel sounds and coasts to a stop; the tonearm lifts away when the channel is muted; the bars along the bottom
 * count the voices and jump with the level. Art pixels are 2 x 2 screen pixels. */
#define BG RGB(22, 17, 40)
#define CARD_BG RGB(40, 32, 66)
#define PLINTH RGB(52, 40, 78)
#define PLINTH_DK RGB(36, 29, 60)
#define VINYL RGB(24, 19, 38)
#define VINYL_GROOVE RGB(34, 28, 52)
#define VINYL_RIM RGB(48, 40, 70)
#define VINYL_SHINE RGB(170, 158, 215)
#define TAG RGB(120, 108, 160)
#define ARM RGB(226, 220, 238)
#define ARM_KNOB RGB(150, 138, 180)

static uint16_t shade(uint16_t c, uint32_t k)    /* c at k / 16 of its brightness */
{
    uint32_t r = (uint32_t)(c >> 11) & 31u, g = (uint32_t)(c >> 5) & 63u, b = (uint32_t)c & 31u;
    return (uint16_t)(((r * k / 16u) << 11) | ((g * k / 16u) << 5) | (b * k / 16u));
}

/* a 3 x 5 pixel font: the rows of each glyph, three bits a row */
static const char PX_MAP[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ/-+%.";
static const uint8_t PX_ROWS[sizeof PX_MAP - 1][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7},
    {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}, {2, 5, 7, 5, 5}, {6, 5, 6, 5, 6},
    {3, 4, 4, 4, 3}, {6, 5, 5, 5, 6}, {7, 4, 6, 4, 7}, {7, 4, 6, 4, 4}, {3, 4, 5, 5, 3}, {5, 5, 7, 5, 5},
    {7, 2, 2, 2, 7}, {1, 1, 1, 5, 2}, {5, 5, 6, 5, 5}, {4, 4, 4, 4, 7}, {5, 7, 7, 5, 5}, {6, 5, 5, 5, 5},
    {2, 5, 5, 5, 2}, {6, 5, 6, 4, 4}, {2, 5, 5, 7, 3}, {6, 5, 6, 5, 5}, {3, 4, 2, 1, 6}, {7, 2, 2, 2, 2},
    {5, 5, 5, 5, 7}, {5, 5, 5, 5, 2}, {5, 5, 7, 7, 5}, {5, 5, 2, 5, 5}, {5, 5, 2, 2, 2}, {7, 1, 2, 4, 7},
    {1, 1, 2, 4, 4}, {0, 0, 7, 0, 0}, {0, 2, 7, 2, 0}, {5, 1, 2, 4, 5}, {0, 0, 0, 0, 2}};

static int32_t px_text(int32_t x, int32_t y, int32_t sc, const char *s, uint16_t col)   /* returns the x after it */
{
    for (; *s; s++, x += 4 * sc) {
        uint32_t g, r, b;
        for (g = 0; g < sizeof PX_MAP - 1u && PX_MAP[g] != *s; g++)
            ;
        if (g == sizeof PX_MAP - 1u)
            continue;
        for (r = 0; r < 5u; r++)
            for (b = 0; b < 3u; b++)
                if (PX_ROWS[g][r] >> (2u - b) & 1u)
                    cv_rect(x + (int32_t)b * sc, y + (int32_t)r * sc, sc, sc, col);
    }
    return x;
}

static int32_t px_width(int32_t sc, const char *s)
{
    int32_t n = 0;
    while (s[n])
        n++;
    return n ? n * 4 * sc - sc : 0;
}

static void lpx(int32_t x, int32_t y, uint16_t c) { cv_rect(x * 2, y * 2, 2, 2, c); }   /* one art pixel */

static void lline(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)   /* a line of art pixels */
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1, n = dx > dy ? dx : dy, i;
    for (i = 0; i <= n; i++)
        lpx(n ? x0 + (x1 - x0) * i / n : x0, n ? y0 + (y1 - y0) * i / n : y0, c);
}

/* one deck: a 116 x 76 pixel cell, 58 x 38 art pixels. The record's centre is (20, 19), its radius 15; the arm's
 * pivot is (50, 7), and its tip rests at (51, 24) or lies on the record at (34, 13) */
static void draw_cell(int c)
{
    const int sel = c == glob.sel, mute = set.mute[c];
    const uint16_t col = CH_COL[c], edge = sel ? col : PLINTH_DK;
    const int32_t col_x = 2 + (c & 1) * 118, row_y = 30 + (c >> 1) * 78;
    const float sa = fm_sinf(ui.ang[c]), ca = fm_cosf(ui.ang[c]);
    int32_t x, y, tx, ty;
    char t[4];
    cv_begin(116, 76, BG);
    for (y = 1; y <= 36; y++)                /* the plinth, its corners cut, a lit top edge */
        for (x = 1; x <= 56; x++) {
            int corner = (x == 1 || x == 56) && (y == 1 || y == 36);
            if (corner)
                continue;
            lpx(x, y, x == 1 || x == 56 || y == 1 || y == 36 ? edge : (y == 2 ? shade(PLINTH, 13) : PLINTH));
        }
    for (y = 4; y <= 34; y++)                /* the record */
        for (x = 5; x <= 35; x++) {
            float dx = (float)(x - 20), dy = (float)(y - 19), d2 = dx * dx + dy * dy, d, along, across;
            uint16_t px;
            if (d2 > 225.0f)
                continue;
            d = fm_sqrtf(d2);
            along = dx * ca + dy * sa;
            across = dx * sa - dy * ca;
            if (d <= 1.2f) {
                px = BG;                     /* the spindle */
            } else if (d <= 5.5f) {
                px = mute ? shade(col, 5) : shade(col, 14);     /* the label, with a notch that turns */
                if (along > 2.5f && across * across < 0.7f)
                    px = BG;
            } else if (d > 14.0f) {
                px = VINYL_RIM;
            } else if (along > 6.0f && along < 13.0f && across * across < 0.45f) {
                px = mute ? VINYL_RIM : VINYL_SHINE;            /* the shine, a ray that turns with the record */
            } else if (along < -6.0f && along > -13.0f && across * across < 0.45f) {
                px = VINYL_RIM;
            } else {
                px = ((int32_t)d & 1) ? VINYL_GROOVE : VINYL;
            }
            lpx(x, y, px);
        }
    {                                        /* the step ring: a dot a step, lit where the pattern has a note */
        const seq_pat *pt = &seq.song.trk[c].pat[seq.song.trk[c].cur];
        int i, ph = -1;
        if (seq.playing) {
            int loop = (int)seq_loop_steps(&seq.song);
            ph = seq.step % loop % pt->length;
        }
        for (i = 0; i < pt->length; i++) {
            float an = -1.5707963f + 6.2831853f * (float)i / (float)pt->length;
            int32_t rx = 20 + (int32_t)(16.5f * fm_cosf(an) + 16.5f) - 16, ry = 19 + (int32_t)(16.5f * fm_sinf(an) + 16.5f) - 16;
            uint16_t dc = pt->s[i].note ? col : shade(PLINTH, 9);
            if (i == ph)
                dc = C_WHITE;
            else if (sel && is_seq_page(ui.page) && i == ui.cursor)
                dc = C_HI;
            lpx(rx, ry, dc);
        }
    }
    {                                        /* the tonearm: parked when muted, lying on the record otherwise */
        float a = ui.arm[c];
        float prog = seq.playing ? (float)seq.step / (float)seq_loop_steps(&seq.song) : 0.0f;
        float lie_x = 35.0f - 9.0f * prog;   /* the tip travels from the rim towards the label as the loop plays */
        tx = 51 + (int32_t)((lie_x - 51.0f) * a + (lie_x < 51.0f ? -0.5f : 0.5f));
        ty = 24 - (int32_t)(10.0f * a + 0.5f);
        lline(50, 7, tx, ty, ARM);
        lpx(tx, ty, mute ? ARM_KNOB : col);
        lpx(49, 6, ARM_KNOB);
        lpx(50, 6, ARM_KNOB);
        lpx(51, 6, ARM_KNOB);
        lpx(49, 7, ARM_KNOB);
        lpx(51, 7, ARM_KNOB);
        lpx(49, 8, ARM_KNOB);
        lpx(50, 8, ARM_KNOB);
        lpx(51, 8, ARM_KNOB);
    }
    {                                        /* the bars: one for each voice sounding, jumping with the level */
        int v = lc_voices(&scene, c), i;
        if (mute) {
            px_text(78, 60, 2, "MUTE", C_HI);
        } else {
            for (i = 0; i < set.cap[c]; i++) {
                int32_t h = 1;
                if (i < v) {
                    float wob = 0.55f + 0.45f * fm_sinf(ui.ang[c] * 1.7f + (float)i * 1.3f);
                    h = 2 + (int32_t)(ui.meter[c] * 7.0f * wob);
                }
                for (y = 0; y < h; y++)
                    lpx(38 + 2 * i, 35 - y, i < v ? col : shade(PLINTH, 8));
            }
        }
    }
    t[0] = (char)('1' + c);
    t[1] = 0;
    px_text(6, 6, 2, t, sel ? C_WHITE : shade(col, 11));
    px_text(6, 62, 2, lc_core_of(c) ? "C1" : "C0", TAG);
    cv_blit((uint32_t)col_x, (uint32_t)row_y);
    ui.cell_at[c] = plat_ms();
}

static void card(int k, const char *label, const char *value, int32_t fill)   /* a knob's label, value and bar */
{
    int32_t x = 4 + k * 58;
    int lit = ui.turned_at[EN_K1 + k] && plat_ms() - ui.turned_at[EN_K1 + k] < 300u;
    cv_rect(x, 1, 56, 49, CARD_BG);
    cv_rect(x + 1, 0, 54, 1, CARD_BG);
    cv_rect(x, 1, 56, 2, lit ? C_WHITE : CH_COL[glob.sel]);
    px_text(x + 5, 7, 2, label, lit ? C_WHITE : shade(CH_COL[glob.sel], 11));
    cv_text(x + 5, 21, &FONT_B, value, C_WHITE);
    cv_rect(x + 5, 42, 46, 3, BG);
    if (fill > 0)
        cv_rect(x + 5, 42, fill, 3, CH_COL[glob.sel]);
}

/* the sequencer view: a row for each channel's pattern, a column for each of 16 steps, the page of 16 chosen by PAGE.
 * A step with a note is a bar as tall as its pitch; the playhead's column is lit and the step being edited outlined */
static void draw_grid(void)
{
    int c, i, band;
    int loop = (int)seq_loop_steps(&seq.song);
    for (band = 0; band < 2; band++) {          /* two bands: the canvas is not tall enough for the whole area */
    cv_begin(240, 78, BG);
    cv_oy = -78 * band;
    for (c = 0; c < LC_CHANNELS; c++) {
        const seq_pat *pt = &seq.song.trk[c].pat[seq.song.trk[c].cur];
        const uint16_t col = CH_COL[c];
        const int32_t y0 = c * 39;
        char t[2];
        int ph = seq.playing ? seq.step % loop % pt->length : -1;
        cv_rect(0, y0, 240, 37, c == glob.sel ? CARD_BG : PLINTH_DK);
        t[0] = (char)('1' + c);
        t[1] = 0;
        px_text(5, y0 + 5, 2, t, col);
        t[0] = (char)('A' + seq.song.trk[c].cur);
        px_text(5, y0 + 21, 2, t, c == glob.sel ? C_WHITE : TAG);
        for (i = 0; i < 16; i++) {
            const int step = ui.spage * 16 + i;
            const int32_t x = 21 + i * 13;
            int n;
            if (step >= pt->length) {
                cv_rect(x + 3, y0 + 33, 5, 2, PLINTH_DK);
                continue;
            }
            n = pt->s[step].note;
            if (step == ph)
                cv_rect(x - 1, y0 + 1, 13, 35, shade(col, 5));
            if (n) {
                int32_t h = 4 + (clamp(n, 24, 96) - 24) * 26 / 72;
                cv_rect(x + 1, y0 + 34 - h, 9, h, shade(col, 8 + (uint32_t)pt->s[step].vel * 8u / 127u));
            } else {
                cv_rect(x + 3, y0 + 32, 5, 3, shade(PLINTH, 10));
            }
            if (c == glob.sel && step == ui.cursor) {
                cv_rect(x - 1, y0 + 1, 13, 1, C_HI);
                cv_rect(x - 1, y0 + 35, 13, 1, C_HI);
                cv_rect(x - 1, y0 + 1, 1, 35, C_HI);
                cv_rect(x + 11, y0 + 1, 1, 35, C_HI);
            }
        }
    }
    cv_blit(0, 30 + 78 * (uint32_t)band);
    }
    ui.cell_at[0] = plat_ms();
}

/* the scene list: seven places round the loaded scene, the factory scenes first, then the player's */
static void draw_scenes(void)
{
    int first = clamp(cur_slot - 3, 0, NSLOT - 7), r, band;
    for (band = 0; band < 2; band++) {          /* two bands: the canvas is not tall enough for the whole area */
    cv_begin(240, 78, BG);
    cv_oy = -78 * band;
    for (r = 0; r < 7; r++) {
        const int slot = first + r;
        const int32_t y = r * 22;
        const int on = slot == cur_slot, user = slot >= LC_NFACTORY, u = slot - LC_NFACTORY;
        char t[8];
        const char *name = !user ? lc_factory_name(slot) : (user_used >> u & 1u) ? user_name[u] : "EMPTY";
        uint16_t col = on ? CH_COL[glob.sel] : user && !(user_used >> u & 1u) ? shade(TAG, 9) : TAG;
        if (on)
            cv_rect(0, y, 240, 20, CARD_BG);
        slot_text(slot, t);
        px_text(8, y + 5, 2, t, col);
        px_text(46, y + 5, 2, name, on ? C_WHITE : col);
        px_text(196, y + 2, 1, lc_genre_name(genre_of(slot)), on ? C_WHITE : TAG);
        if (user && u == save_to)
            px_text(196, y + 8, 1, "SAVE TO", C_HI);
        if (on && set_dirty)
            px_text(196, y + 14, 1, "EDITED", C_HI);
    }
    cv_blit(0, 30 + 78 * (uint32_t)band);
    }
}

/* the EDIT menu: what to edit, with a hint of what is in each */
static void draw_menu(void)
{
    static const char *const HINT[NMENU] = {"TYPES AND PRESETS OF THE INSTRUMENT", "OSCILLATORS FILTER ENVELOPES LFO",
                                            "DRIVE MOD DELAY REVERB", "LEVEL PAN TRANSPOSE VOICES"};
    int r, band;
    for (band = 0; band < 2; band++) {          /* two bands: the canvas is not tall enough for the whole area */
    cv_begin(240, 78, BG);
    cv_oy = -78 * band;
    for (r = 0; r < NMENU; r++) {               /* each entry is 39 px tall: the four fill the area */
        const int32_t y = r * 39;
        const int on = r == ui.menu;
        if (on) {
            cv_rect(0, y, 240, 37, CARD_BG);
            cv_rect(0, y, 4, 37, CH_COL[glob.sel]);
        }
        px_text(14, y + 5, 3, MENU_NAME[r], on ? C_WHITE : shade(CH_COL[glob.sel], 11));
        px_text(14, y + 27, 1, HINT[r], on ? C_HI : TAG);
    }
    cv_blit(0, 30 + 78 * (uint32_t)band);
    }
}

/* a list of names with one highlighted, seven rows in view: the instrument's sections, or an engine's presets */
static void draw_rows(int count, int cur, const char *(*name)(int, char *))
{
    int first = clamp(cur - 3, 0, count > 7 ? count - 7 : 0), r, band;
    for (band = 0; band < 2; band++) {          /* two bands: the canvas is not tall enough for the whole area */
        cv_begin(240, 78, BG);
        cv_oy = -78 * band;
        for (r = 0; r < 7 && first + r < count; r++) {
            const int i = first + r, on = i == cur;
            char buf[16];
            const int32_t y = r * 22;
            if (on) {
                cv_rect(0, y, 240, 20, CARD_BG);
                cv_rect(0, y, 4, 20, CH_COL[glob.sel]);
            }
            px_text(12, y + 5, 2, name(i, buf), on ? C_WHITE : shade(CH_COL[glob.sel], 11));
        }
        cv_blit(0, 30 + 78 * (uint32_t)band);
    }
}

static const char *sec_name(int i, char *buf)     /* an item of the open list: an engine page, or one of the effects */
{
    const int page = sec_page(ui.menu, i);
    buf[0] = 0;
    if (page >= PG_ENG0) {
        text_cat(buf, ENGINES[set.eng[glob.sel]].name);
        if (eng_pages() > 1) {
            char n[4];
            text_cat(buf, " ");
            int_text(page - PG_ENG0 + 1, n);
            text_cat(buf, n);
        }
    } else {
        text_cat(buf, PAGE_NAME[page]);
    }
    return buf;
}

static uint8_t plist[LC_NPRESET];        /* the presets of the selected channel's engine, in order */
static int plist_n;
static const char *plist_name(int i, char *buf) { (void)buf; return PRESETS[plist[i]].name; }

static void plist_build(void)
{
    const int e = set.eng[glob.sel];
    int p = preset_first(e), first = p;
    plist_n = 0;
    do {
        plist[plist_n++] = (uint8_t)p;
        p = preset_next(e, p, 1);
    } while (p != first && plist_n < LC_NPRESET);
}

static void draw(void)
{
    char t[24], v[12];
    int32_t x, i;
    int c = glob.sel;
    uint32_t now = plat_ms();
    /* the header: the name in pixels and the colours of the channels, each core's load, or a message for a moment */
    cv_begin(240, 28, BG);
    if (now < ui.msg_until) {
        x = cv_text(10, 5, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 5, &FONT_B, ui.msg[1], C_HI);
    } else {
        if (ui.page == PG_HOME) {
            x = 8;
            for (i = 0; APP_NAME[i]; i++) {
                char g[2] = {APP_NAME[i], 0};
                x = px_text(x, 6, 3, g, CH_COL[i * LC_CHANNELS / 8]);
            }
        } else {                             /* the page: the channel and the name of the knobs */
            t[0] = 'C';
            t[1] = 'H';
            t[2] = (char)('1' + c);
            t[3] = ' ';
            t[4] = 0;
            text_cat(t, ui.page >= PG_ENG0 ? ENGINES[set.eng[c]].name : PAGE_NAME[ui.page]);
            if (ui.page >= PG_ENG0 && eng_pages() > 1) {
                text_cat(t, " ");
                v[0] = (char)('1' + ui.page - PG_ENG0);
                v[1] = 0;
                text_cat(t, v);
            }
            px_text(8, 9, 2, t, CH_COL[c]);
        }
        for (i = 0; i < 2; i++) {            /* each core: its load, average and peak, and its voices in use */
            const load_t *l = i ? &load_c1 : &load_c0;
            uint32_t pk = i ? ui.peak_c1 : ui.peak_c0;
            char n[8];
            t[0] = 'C';
            t[1] = (char)('0' + i);
            t[2] = ' ';
            t[3] = 0;
            if (i && !two_cores) {
                px_text(240 - 6 - px_width(2, "ONE CORE"), 15, 2, "ONE CORE", C_HI);
                continue;
            }
            load_text(l, pk, t + 3);
            text_cat(t, " V");
            int_text(lc_pool_used(&scene, (int)i), n);
            text_cat(t, n);
            text_cat(t, "/12");
            px_text(240 - 6 - px_width(2, t), 2 + 13 * (int32_t)i, 2,
                    t, lc_oversubscribed(&scene, (int)i) ? C_HI : pk > 800u ? C_HI : shade(C_WHITE, 12));
        }
    }
    if (now >= ui.msg_until) {               /* the transport, the tempo and what is being printed */
        slot_text(cur_slot, t);
        text_cat(t, " ");
        int_text(seq.song.bpm, v);
        text_cat(t, v);
        text_cat(t, " BPM ");
        text_cat(t, BARS_NAME[bars_index()]);
        if (seq.playing)
            text_cat(t, seq.pass == 0 && glob.print ? "  PRE-ROLL" : "  PLAY");
        if (glob.print && seq.playing && seq.pass > 0) {
            text_cat(t, " PRINT ");
            text_cat(t, PRINT_NAME[glob.print]);
        }
        if (ui.rec)
            text_cat(t, "  REC");
        if (ui.edit) {                       /* where you are in the EDIT tree */
            t[0] = 0;
            text_cat(t, "EDIT");
            if (ui.edit >= 2) {
                text_cat(t, " > ");
                text_cat(t, MENU_NAME[ui.menu]);
            }
            if (ui.edit == 3 && !cat_leaf(ui.menu)) {
                text_cat(t, " > ");
                text_cat(t, ui.page >= PG_ENG0 ? ENGINES[set.eng[glob.sel]].name : PAGE_NAME[ui.page]);
            }
        }
        px_text(8, 22, 1, t, ui.edit || seq.playing ? C_HI : TAG);
    }
    cv_blit(0, 0);
    if (is_seq_page(ui.page))
        draw_grid();
    else if (ui.page == PG_SCENES)
        draw_scenes();
    else if (ui.page == PG_MENU && ui.edit != 2)
        draw_menu();
    else if (ui.page == PG_PRESET) {
        int i, at = 0;
        plist_build();
        for (i = 0; i < plist_n; i++)
            if (plist[i] == set.preset[glob.sel])
                at = i;
        draw_rows(plist_n, at, plist_name);
    } else if (ui.page == PG_MENU && ui.edit == 2)
        draw_rows(sec_count(ui.menu), ui.sec[ui.menu], sec_name);
    else
        for (c = 0; c < LC_CHANNELS; c++)
            draw_cell(c);
    c = glob.sel;
    cv_begin(240, 52, BG);                   /* K1 to K4: the page's four values */
    if (ui.page == PG_HOME) {
        int_text(set.level[c], v);
        card(0, "LEVEL", v, set.level[c] * 46 / 100);
        pan_text(set.pan[c], v);
        card(1, "PAN", v, (int32_t)set.pan[c] * 46 / 100);
        trans_text(set.trans[c], v);
        card(2, "TRANS", v, ((int32_t)set.trans[c] + 24) * 46 / 48);
        int_text(set.cap[c], v);
        card(3, "VOICES", v, (int32_t)set.cap[c] * 46 / LC_CAP_MAX);
    } else if (is_custom(ui.page)) {
        for (i = 0; i < 4; i++) {
            char lab[12];
            int32_t fill;
            knob_card((int)i, lab, v, &fill);
            card((int)i, lab, v, fill);
        }
    } else {
        for (i = 0; i < 4; i++) {
            int id = page_id(ui.page, (int)i);
            if (id == (int)NOP) {
                card((int)i, "-", "", 0);
                continue;
            }
            param_text(id, set.p[c][id], v);
            card((int)i, param_def_of(set.eng[c], id)->name, v, (int32_t)set.p[c][id] * 46 / param_def_of(set.eng[c], id)->max);
        }
    }
    cv_blit(0, 188);
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity and pressure: the keys' readings on */
    lcd_fill(0, 0, 240, 240, BG);
    ui.page = PG_HOME;
    ui.held_step = ui.held_key = -1;
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_ble, last_midi;
    static int last_step = -1;
    int stepped;
    uint32_t i, now = plat_ms();
    input();
    speak();
    if (midi_count != last_midi) {
        last_midi = midi_count;
        ui.redraw = 1;
    }
    if (now - ui.peak_at >= 1000u) {         /* the peaks over the last second */
        ui.peak_at = now;
        ui.peak_total = load_total.peak;
        ui.peak_c0 = load_c0.peak;
        ui.peak_c1 = load_c1.peak;
        load_total.peak = load_c0.peak = load_c1.peak = 0;
        ui.redraw = 1;
    }
    if ((uint32_t)(plat_ble_connected() | plat_ble_device() << 1) != last_ble || (ui.msg_until && now >= ui.msg_until)) {
        last_ble = (uint32_t)(plat_ble_connected() | plat_ble_device() << 1);
        if (now >= ui.msg_until)
            ui.msg_until = 0;
        ui.redraw = 1;
    }
    for (i = 0; i < NE; i++)                 /* a knob card's light goes out */
        if (ui.turned_at[i] && now - ui.turned_at[i] >= 300u && now - ui.turned_at[i] < 360u)
            ui.redraw = 1;
    for (i = 0; i < LC_CHANNELS; i++) {      /* the voice counts follow the notes */
        static uint8_t last_v[LC_CHANNELS];
        uint8_t v = (uint8_t)(lc_voices(&scene, (int)i) | lc_pool_used(&scene, (int)i >> 1) << 4);
        if (v != last_v[i]) {
            last_v[i] = v;
            ui.redraw = 1;
        }
    }
    stepped = seq.playing ? seq.step != last_step : last_step != -1;
    last_step = seq.playing ? seq.step : -1;
    if (stepped && is_seq_page(ui.page))
        ui.redraw = 1;                       /* the playhead moves along the grid and the white keys */
    {                                        /* the decks: records turn, arms swing, bars jump */
        uint32_t dt = now - ui.anim_at;
        int moving[LC_CHANNELS];
        ui.anim_at = now;
        dt = dt > 100u ? 100u : dt;
        for (i = 0; i < LC_CHANNELS; i++) {
            float m = scene.ch[i].peak * 2.5f, was = ui.meter[i], spin = ui.spin[i], arm = ui.arm[i];
            float k = (float)dt * 0.006f, goal = set.mute[i] ? 0.0f : 1.0f, step = (float)dt * 0.0025f;
            m = m > 1.0f ? 1.0f : m;
            ui.meter[i] = m > was ? m : was * 0.88f;
            if (ui.meter[i] < 0.01f)
                ui.meter[i] = 0.0f;
            ui.spin[i] += (((lc_voices(&scene, (int)i) > 0 || seq.playing) && !set.mute[i] ? 0.55f : 0.0f) - spin) * (k > 1.0f ? 1.0f : k);
            if (ui.spin[i] < 0.004f)
                ui.spin[i] = 0.0f;
            ui.ang[i] += ui.spin[i] * 6.2831853f * (float)dt * 0.001f;
            if (ui.ang[i] > 6.2831853f)
                ui.ang[i] -= 6.2831853f;
            ui.arm[i] = arm < goal ? (arm + step > goal ? goal : arm + step) : (arm - step < goal ? goal : arm - step);
            moving[i] = ui.meter[i] != was || ui.spin[i] != spin || ui.arm[i] != arm || stepped;
        }
        if (ui.redraw) {
            ui.redraw = 0;
            draw();
        } else {
            if (!is_seq_page(ui.page) && ui.page != PG_SCENES && ui.page != PG_MENU && !draws_list())
                for (i = 0; i < LC_CHANNELS; i++)
                    if (moving[i] && now - ui.cell_at[i] >= 50u)
                        draw_cell((int)i);
        }
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "octave"))
        *got = glob.octave;
    else if (!strcmp(what, "sel"))           /* the selected channel, 0 .. 3 */
        *got = glob.sel;
    else if (!strncmp(what, "level", 5))     /* levelN: channel N's level */
        *got = set.level[atoi(what + 5) % LC_CHANNELS];
    else if (!strncmp(what, "pan", 3))
        *got = set.pan[atoi(what + 3) % LC_CHANNELS];
    else if (!strncmp(what, "mute", 4))
        *got = set.mute[atoi(what + 4) % LC_CHANNELS];
    else if (!strncmp(what, "trans", 5))
        *got = set.trans[atoi(what + 5) % LC_CHANNELS];
    else if (!strncmp(what, "voices", 6))    /* voicesN: sounding voices on channel N */
        *got = lc_voices(&scene, atoi(what + 6) % LC_CHANNELS);
    else if (!strcmp(what, "page"))          /* the page of knobs: 0 home, 1 osc, 2 tone, 3 filter, 4 amp env, 5 filter env, 6 lfo */
        *got = ui.page;
    else if (!strncmp(what, "eng", 3))
        *got = set.eng[atoi(what + 3) % LC_CHANNELS];
    else if (!strncmp(what, "p", 1) && what[1] >= '0' && what[1] <= '9')   /* pN: the selected channel's parameter N */
        *got = set.p[glob.sel][atoi(what + 1) % LC_NP];
    else if (!strncmp(what, "cap", 3))
        *got = set.cap[atoi(what + 3) % LC_CHANNELS];
    else if (!strncmp(what, "preset", 6))
        *got = set.preset[atoi(what + 6) % LC_CHANNELS];
    else if (!strncmp(what, "pool", 4))      /* poolN: voices in use on core N */
        *got = lc_pool_used(&scene, atoi(what + 4) & 1);
    else if (!strcmp(what, "bpm"))
        *got = seq.song.bpm;
    else if (!strcmp(what, "bars"))
        *got = seq.song.bars;
    else if (!strcmp(what, "playing"))
        *got = seq.playing;
    else if (!strcmp(what, "rec"))
        *got = ui.rec;
    else if (!strcmp(what, "pass"))
        *got = (int)seq.pass;
    else if (!strcmp(what, "print"))
        *got = glob.print;
    else if (!strcmp(what, "slot"))          /* the loaded scene's place in the list */
        *got = cur_slot;
    else if (!strcmp(what, "used"))          /* the player's scenes saved, as a bit for each */
        *got = (int)user_used;
    else if (!strcmp(what, "saveto"))
        *got = save_to;
    else if (!strcmp(what, "spage"))
        *got = ui.spage;
    else if (!strcmp(what, "menu"))
        *got = ui.menu;
    else if (!strcmp(what, "edit"))
        *got = ui.edit;
    else if (!strcmp(what, "sec"))
        *got = ui.sec[ui.menu];
    else if (!strcmp(what, "held"))
        *got = ui.held_step;
    else if (!strcmp(what, "notes0"))        /* the notes in the selected channel's pattern */
    {
        int i, n = 0;
        for (i = 0; i < SEQ_STEPS; i++)
            n += cur_pat(glob.sel)->s[i].note != 0;
        *got = n;
    }
    else if (!strcmp(what, "cursor"))
        *got = ui.cursor;
    else if (!strcmp(what, "stepnote"))
        *got = cur_step(glob.sel)->note;
    else if (!strcmp(what, "stepvel"))
        *got = cur_step(glob.sel)->vel;
    else if (!strcmp(what, "steplen"))
        *got = cur_step(glob.sel)->len;
    else if (!strcmp(what, "lock"))
        *got = cur_step(glob.sel)->lock_id;
    else if (!strcmp(what, "lockval"))
        *got = cur_step(glob.sel)->lock_val;
    else if (!strcmp(what, "pat"))
        *got = seq.song.trk[glob.sel].cur;
    else if (!strcmp(what, "plen"))
        *got = cur_pat(glob.sel)->length;
    else if (!strcmp(what, "scale"))
        *got = seq.song.scale;
    else if (!strcmp(what, "root"))
        *got = seq.song.root;
    else if (!strcmp(what, "chord"))
        *got = seq.song.trk[glob.sel].chord;
    else if (!strncmp(what, "fx", 2))        /* fxN: the selected channel's effect setting N */
        *got = set.fx[glob.sel][atoi(what + 2) % FX_NP];
    else if (!strcmp(what, "ble"))
        *got = !glob.ble_off;
    else if (!strcmp(what, "cores"))         /* 1: the second core runs */
        *got = two_cores;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strncmp(what, "turns", 5))    /* turnsN: encoder N's count (plat.h EN_*) */
        *got = ui.turns[atoi(what + 5) % NE];
    else
        return 0;
    return 1;
}
#endif
