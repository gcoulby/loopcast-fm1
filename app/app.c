/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby
 * Copyright (C) 2026 Charles Vestal (the template this began as) */
/* LOOPCAST's app: four channels (core/scene.h), two rendered on each core, the keys playing the selected channel,
 * and a load meter per core. SELECT picks the channel, K1 to K3 shape it, HOME mutes it. Part of the unity build
 * (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "scene.h"

#define SET_MAGIC 0x4C435031u            /* "LCP1": the settings record; another magic loads defaults */
typedef struct {
    uint32_t magic;
    int8_t octave;                       /* -2 .. +2 */
    uint8_t ble_off;                     /* Bluetooth switched off (REC held); 0, the default: on */
    uint8_t sel;                         /* the selected channel, 0 .. 3 */
    uint8_t rsv;
    uint8_t level[LC_CHANNELS];          /* 0 .. 100 */
    uint8_t pan[LC_CHANNELS];            /* 0 .. 100, 50 centre */
    uint8_t mute[LC_CHANNELS];
    int8_t trans[LC_CHANNELS];           /* semitones, -24 .. +24 */
} settings_t;
static settings_t set;
static uint8_t set_dirty;                /* changed since the last save: SAVE is lit */

/* the controls by their names in plat.h, in its order */
static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                         "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_NAME[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};
static const uint16_t CH_COL[LC_CHANNELS] = {RGB(242, 120, 72), RGB(86, 190, 255), RGB(120, 220, 140),
                                             RGB(220, 130, 235)};

/* ------------------------------------------------------------------ audio --- */
static lc_scene scene;
static float mix_l[2][LC_BLOCK], mix_r[2][LC_BLOCK];     /* each core's sum of its channels */
static float gain_now;                   /* glides to MASTER: no step at a block's edge */
static int two_cores;                    /* the second core runs */

/* notes from the main loop to the render: one writer, one reader (the render drains them at a block's start) */
#define EVQ 32u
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
    job_ticks = plat_ticks24() - t0;
}

static void render_chunk(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i, t0, t1, tc0, budget = n * (uint32_t)(PLAT_TICKS_PER_US * 1000000u / 44100u);
    int on2;
    for (i = 0; i < n; i++)
        mix_l[0][i] = mix_r[0][i] = mix_l[1][i] = mix_r[1][i] = 0.0f;
    t0 = plat_ticks24();
    on2 = two_cores && plat_cpu2_run(core1_job, n);
    lc_core_render(&scene, 0, mix_l[0], mix_r[0], n);
    tc0 = plat_ticks24() - t0;
    if (!on2 || plat_cpu2_wait() != 0)
        core1_job(n);                    /* it did not take the job, or dropped it: the first core does it */
    else
        plat_cpu2_sync();
    for (i = 0; i < n; i++) {
        float l = mix_l[0][i] + mix_l[1][i], r = mix_r[0][i] + mix_r[1][i];
        gain_now += (gain - gain_now) * 0.004f;                  /* ~5 ms: turning MASTER does not click */
        l = fm_clampf(l, -1.0f, 1.0f);
        r = fm_clampf(r, -1.0f, 1.0f);
        l = l * (1.5f - 0.5f * l * l);   /* a soft clip: full scale is reached with no slope */
        r = r * (1.5f - 0.5f * r * r);
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
    t1 = plat_ticks24() - t0;
    load_add(&load_total, t1, budget);
    load_add(&load_c0, tc0, budget);
    load_add(&load_c1, job_ticks, budget);
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* MASTER, read once a block */
    uint32_t done = 0;
    while (evq_tail != evq_head) {
        ev_play(evq[evq_tail % EVQ]);
        evq_tail++;
    }
    midi_in();
    while (done < n) {
        uint32_t c = n - done < LC_BLOCK ? n - done : LC_BLOCK;
        render_chunk(lr + 2u * done, c, gain);
        done += c;
    }
}

void app_panic(void)
{
    lc_all_off(&scene);
    gain_now = 0.0f;
}

/* --------------------------------------------------------------- settings --- */
static void settings_defaults(void)
{
    int c;
    set.magic = SET_MAGIC;
    set.octave = 0;
    set.ble_off = 0;
    set.sel = 0;
    for (c = 0; c < LC_CHANNELS; c++) {
        set.level[c] = 80;
        set.pan[c] = 50;
        set.mute[c] = 0;
        set.trans[c] = 0;
    }
}

static int settings_valid(void)
{
    int c;
    if (set.magic != SET_MAGIC || set.octave < -2 || set.octave > 2 || set.ble_off > 1u || set.sel >= LC_CHANNELS)
        return 0;
    for (c = 0; c < LC_CHANNELS; c++)
        if (set.level[c] > 100u || set.pan[c] > 100u || set.mute[c] > 1u || set.trans[c] < -24 || set.trans[c] > 24)
            return 0;
    return 1;
}

static void channel_apply(int c)         /* the settings of one channel into the scene */
{
    scene.ch[c].level = (float)set.level[c] * 0.01f;
    scene.ch[c].pan = (float)set.pan[c] * 0.01f;
    scene.ch[c].mute = set.mute[c];
}

static void settings_load(void)          /* the saved settings, or the defaults when there are none or they are wrong */
{
    int c;
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !settings_valid())
        settings_defaults();
    for (c = 0; c < LC_CHANNELS; c++)
        channel_apply(c);
    sel_now = set.sel;
}

void app_init(void)
{
    lc_init(&scene);
    settings_load();
    two_cores = plat_cpu2_set(1) == 0;   /* else one core: the first does all the work */
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];                     /* a short message over the header */
    uint32_t msg_until;
    uint32_t keys, btn;                  /* held at the last input */
    uint8_t vel[NKEYS];                  /* each key's last velocity */
    uint8_t key_ch[NKEYS];               /* the channel and note each held key started, so its release finds them */
    uint8_t key_note[NKEYS];
    uint8_t looking;                     /* Bluetooth MIDI devices: REC pressed, the scan's list up (lib/btdev) */
    uint32_t rec_t;                      /* REC went down (0: not held, or its hold already acted) */
    int32_t turns[NE];                   /* detents since boot, per encoder */
    uint32_t turned_at[NE];              /* when each was last turned: it shows lit for a moment */
    float meter[LC_CHANNELS];            /* each channel's level as shown: rises at once, falls away */
    uint32_t scope_at;                   /* when the rings were last drawn */
    uint32_t peak_at;                    /* when the load peaks were last read */
    uint32_t peak_total, peak_c0, peak_c1;   /* the peaks over the last second, tenths of a per cent */
    uint8_t redraw;
} ui;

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
        int_text(set.sel + 1, n);
        text_cat(t, n);
        text_cat(t, ". LEVEL ");
        int_text(set.level[set.sel], n);
        text_cat(t, n);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(set.octave + d, -2, 2);
    char t[4];
    if (o == set.octave)
        return;
    set.octave = (int8_t)o;
    set_dirty = 1;
    trans_text(o, t);
    app_say("OCTAVE", t);
}

int lc_ble_off(void) { return set.ble_off; }

/* REC held a second: Bluetooth off or on (kept with the settings, so it stays so at the next power-on) */
static void ble_toggle(void)
{
    set.ble_off = (uint8_t)!set.ble_off;
    set_dirty = 1;
    plat_ble_enable(!set.ble_off);
    app_say("BLUETOOTH", set.ble_off ? "OFF" : "ON");
}

/* REC: a Bluetooth MIDI device (FM1B_BLE_CENTRAL, lib/btdev): look for devices, then connect to the one ALGORITHM
 * picks, then let it go */
static void ble_device_say(void)
{
    char name[21];
    if (btdev_found(btdev_pick(), name, 0))
        app_say("DEVICE", name);
    else
        app_say("BLE", "SCANNING");
}
static void ble_device_button(void)
{
    int ev;
    if (!btdev_busy() && !ui.looking) {
        ui.looking = 1;
        app_say("BLE", "SCANNING");
        return;
    }
    ev = btdev_save();
    ui.looking = 0;
    app_say(ev == BTDEV_CONNECTING ? btdev_word(ev) : "BLE", ev == BTDEV_CONNECTING ? btdev_name() : btdev_word(ev));
}

static void select_channel(int c)
{
    char t[8];
    if (c == set.sel)
        return;
    set.sel = (uint8_t)c;
    sel_now = c;
    set_dirty = 1;
    channel_text(c, t);
    app_say(t, lc_core_of(c) ? "CORE 1" : "CORE 0");
}

static void knob(int k, int32_t e)       /* K1 .. K4 turned by e detents, on the selected channel */
{
    int c = set.sel;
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
        return;
    }
    channel_apply(c);
    set_dirty = 1;
}

static void mute_toggle(void)
{
    int c = set.sel;
    char t[8];
    set.mute[c] = (uint8_t)!set.mute[c];
    channel_apply(c);
    set_dirty = 1;
    channel_text(c, t);
    app_say(t, set.mute[c] ? "MUTED" : "ON");
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();                            /* the sensed keys' presses, velocities and pressure */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k, v;
        if ((keys & bit) && !(ui.keys & bit)) {
            int c = set.sel;
            int32_t note = clamp(53 + (int32_t)k + 12 * set.octave + set.trans[c], 0, 127);
            v = touch_vel(k);
            ui.vel[k] = (uint8_t)v;
            ui.key_ch[k] = (uint8_t)c;
            ui.key_note[k] = (uint8_t)note;
            ev_push(c, (int)note, v ? v : 1u);
            plat_midi_send(0x09u | (0x90u | (uint32_t)c) << 8 | (uint32_t)note << 16 | v << 24, TO_USB | TO_BLE);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            ev_push(ui.key_ch[k], ui.key_note[k], 0);
            plat_midi_send(0x08u | (0x80u | (uint32_t)ui.key_ch[k]) << 8 | (uint32_t)ui.key_note[k] << 16,
                           TO_USB | TO_BLE);
        }
    }
    for (k = 0; k < NB; k++) {               /* a button pressed: its name, and what it does here */
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_OCTDN)
            octave_step(-1);
        else if (k == B_OCTUP)
            octave_step(1);
        else if (k == B_HOME)
            mute_toggle();
        else if (k == B_REC && FM1B_BLE)
            ui.rec_t = plat_ms();                /* a press: on release (a hold switches Bluetooth) */
        else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else {
                app_say("SAVE", "FAILED");
            }
        } else {
            app_say("BUTTON", BTN_NAME[k]);
        }
    }
    if (FM1B_BLE && ui.rec_t) {             /* REC: held a second, Bluetooth on / off; a press, a device */
        if (btn >> B_REC & 1u) {
            if (plat_ms() - ui.rec_t >= 1000u) {
                ui.rec_t = 0;
                ble_toggle();
            }
        } else {
            ui.rec_t = 0;
            if (FM1B_BLE_CENTRAL && !set.ble_off)
                ble_device_button();
            else
                app_say("BUTTON", "REC");
        }
    }
    for (k = 0; k < NE; k++) {               /* an encoder turned */
        char t[12];
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.turns[k] += e;
        ui.turned_at[k] = plat_ms();
        ui.redraw = 1;
        if (k == EN_ALGO && FM1B_BLE_CENTRAL && ui.looking) {
            btdev_choose(btdev_pick() + e);
            ble_device_say();
        } else if (k == EN_SELECT) {
            select_channel((int)clamp((int32_t)set.sel + e, 0, LC_CHANNELS - 1));
        } else if (k >= EN_K1 && k <= EN_K4) {
            knob((int)(k - EN_K1), e);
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
    plat_leds(btn | (set_dirty ? 1u << B_SAVE : 0u) | (set.mute[set.sel] ? 1u << B_HOME : 0u), keys);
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

/* The look: a deep indigo ground, a colour for each channel, and four concentric loop rings that breathe with what
 * each channel is playing. The dot at the top of a ring is where its loop will begin. */
#define BG RGB(10, 8, 22)
#define CARD_BG RGB(28, 24, 52)

static uint16_t shade(uint16_t c, uint32_t k)    /* c at k / 16 of its brightness */
{
    uint32_t r = (uint32_t)(c >> 11) & 31u, g = (uint32_t)(c >> 5) & 63u, b = (uint32_t)c & 31u;
    return (uint16_t)(((r * k / 16u) << 11) | ((g * k / 16u) << 5) | (b * k / 16u));
}

static void ring(int32_t cx, int32_t cy, float rad, float half, uint16_t col)   /* an annulus, row by row */
{
    float ro = rad + half, ri = rad - half;
    int32_t y;
    for (y = (int32_t)(cy - ro); y <= (int32_t)(cy + ro) + 1; y++) {
        float dy = (float)(y - cy), o2 = ro * ro - dy * dy, i2 = ri * ri - dy * dy;
        int32_t xo, xi;
        if (o2 <= 0.0f)
            continue;
        xo = (int32_t)fm_sqrtf(o2);
        if (i2 <= 0.0f) {
            cv_rect(cx - xo, y, 2 * xo + 1, 1, col);
            continue;
        }
        xi = (int32_t)fm_sqrtf(i2);
        cv_rect(cx - xo, y, xo - xi + 1, 1, col);
        cv_rect(cx + xi, y, xo - xi + 1, 1, col);
    }
}

static void draw_scope(void)             /* the rings, 152 x 152 */
{
    static const float R[LC_CHANNELS] = {69.0f, 55.0f, 41.0f, 27.0f};
    int c;
    char t[4];
    int32_t w;
    cv_begin(152, 152, BG);
    for (c = LC_CHANNELS - 1; c >= 0; c--) {
        float m = ui.meter[c];
        int mute = set.mute[c], live = lc_voices(&scene, c) > 0;
        uint16_t col = mute ? shade(CH_COL[c], 3) : shade(CH_COL[c], live ? 9u + (uint32_t)(m * 7.0f) : 5u);
        ring(76, 76, R[c], 1.5f + (mute ? 0.0f : m * 3.5f), col);
        if (c == set.sel) {              /* the selected loop: a bright origin and a thin halo */
            ring(76, 76, R[c] + 6.5f, 0.5f, shade(CH_COL[c], 7));
            cv_rect(76 - 4, 76 - (int32_t)R[c] - 4, 9, 9, C_WHITE);
        } else {
            cv_rect(76 - 2, 76 - (int32_t)R[c] - 2, 5, 5, shade(CH_COL[c], mute ? 4u : 12u));
        }
    }
    t[0] = (char)('1' + set.sel);
    t[1] = 0;
    w = text_w(&FONT_L, t);
    cv_text(76 - w / 2, 76 - 16, &FONT_L, t, set.mute[set.sel] ? C_DIM : CH_COL[set.sel]);
    cv_blit(4, 34);
}

static void draw_side(void)              /* the channel list with polyphony pips, and each core's load */
{
    int c;
    int32_t i;
    char t[12];
    cv_begin(78, 152, BG);
    for (c = 0; c < LC_CHANNELS; c++) {
        int32_t y = c * 23;
        int sel = c == set.sel, mute = set.mute[c], v = lc_voices(&scene, c);
        cv_rect(0, y, 78, 21, sel ? CARD_BG : BG);
        cv_rect(0, y, 3, 21, mute ? C_DIM : CH_COL[c]);
        t[0] = (char)('1' + c);
        t[1] = 0;
        cv_text(9, y + 2, &FONT_B, t, sel ? C_WHITE : C_GRAY);
        cv_text(26, y + 0, &FONT_XS, lc_core_of(c) ? "C1" : "C0", C_DIM);
        if (mute)
            cv_text(44, y + 0, &FONT_XS, "MUTE", C_HI);
        for (i = 0; i < SYN_VOICES; i++)
            cv_rect(26 + i * 6, y + 15, 4, 4, i < v ? (mute ? C_DIM : CH_COL[c]) : (sel ? C_LINE : CARD_BG));
    }
    for (c = 0; c < 2; c++) {            /* the cores' load: average, then the peak of the last second */
        const load_t *l = c ? &load_c1 : &load_c0;
        uint32_t pk = c ? ui.peak_c1 : ui.peak_c0, pct = (l->avg_q8 >> 8) / 10u;
        int32_t y = 98 + c * 28;
        cv_text(2, y, &FONT_XS, c ? "CORE 1" : "CORE 0", C_GRAY);
        load_text(l, pk, t);
        cv_text(76 - text_w(&FONT_XS, t), y, &FONT_XS, t, pk > 800u ? C_HI : C_WHITE);
        cv_rect(2, y + 14, 74, 4, CARD_BG);
        cv_rect(2, y + 14, (int32_t)(pct > 100u ? 100u : pct) * 74 / 100, 4, pk > 800u ? C_HI : C_AMB);
    }
    cv_blit(158, 34);
}

static void card(int k, const char *label, const char *value, int32_t fill)   /* a knob's label, value and bar */
{
    int32_t x = 4 + k * 58;
    int lit = ui.turned_at[EN_K1 + k] && plat_ms() - ui.turned_at[EN_K1 + k] < 300u;
    cv_rect(x, 0, 56, 50, CARD_BG);
    cv_rect(x, 0, 56, 2, lit ? C_WHITE : CH_COL[set.sel]);
    cv_text(x + 5, 5, &FONT_XS, label, lit ? C_WHITE : C_GRAY);
    cv_text(x + 5, 16, &FONT_M, value, C_WHITE);
    cv_rect(x + 5, 42, 46, 3, BG);
    if (fill > 0)
        cv_rect(x + 5, 42, fill, 3, CH_COL[set.sel]);
}

static void draw(void)
{
    char t[24], v[12];
    int32_t x;
    int c = set.sel;
    uint32_t now = plat_ms(), i;
    /* the header: the name in the four channel colours, the cores and the load, or a message for a moment */
    cv_begin(240, 32, BG);
    if (now < ui.msg_until) {
        x = cv_text(10, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        x = 10;
        for (i = 0; APP_NAME[i]; i++) {
            char g[2] = {APP_NAME[i], 0};
            x = cv_text(x, 6, &FONT_B, g, CH_COL[i * LC_CHANNELS / 8u]);
        }
        cv_text(x + 8, 10, &FONT_XS, two_cores ? "2 CORES" : "1 CORE", two_cores ? C_DIM : C_HI);
        load_text(&load_total, ui.peak_total, t);
        x = 232 - text_w(&FONT_B, t);
        cv_text(x, 6, &FONT_B, t, ui.peak_total > 800u ? C_HI : C_WHITE);
        cv_text(x - 14, 10, &FONT_XS, "L", C_GRAY);
    }
    cv_rect(4, 28, 232, 1, C_LINE);
    cv_blit(0, 0);
    draw_scope();
    draw_side();
    cv_begin(240, 52, BG);                   /* K1 to K4: the selected channel */
    int_text(set.level[c], v);
    card(0, "LEVEL", v, set.level[c] * 46 / 100);
    pan_text(set.pan[c], v);
    card(1, "PAN", v, (int32_t)set.pan[c] * 46 / 100);
    trans_text(set.trans[c], v);
    card(2, "TRANS", v, ((int32_t)set.trans[c] + 24) * 46 / 48);
    card(3, "K4", "-", 0);
    cv_blit(0, 188);
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity and pressure: the keys' readings on */
    lcd_fill(0, 0, 240, 240, BG);
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_ble, last_midi;
    uint32_t i, now = plat_ms();
    input();
    speak();
    if (FM1B_BLE_CENTRAL) {                  /* looking: a device found is named at once (REC connects to it) */
        static int found;
        int n = ui.looking ? btdev_count() : 0, ev;
        btdev_page(ui.looking && !set.ble_off);
        if (n > found && btdev_pick() < n)
            ble_device_say();
        found = n;
        while ((ev = btdev_event()) != BTDEV_NONE)   /* a device connected, given up or lost */
            if (ev == BTDEV_CONNECTED || ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST)
                app_say("DEVICE", btdev_word(ev));
    }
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
        uint8_t v = (uint8_t)lc_voices(&scene, (int)i);
        if (v != last_v[i]) {
            last_v[i] = v;
            ui.redraw = 1;
        }
    }
    {                                        /* the rings breathe: about 25 a second while anything moves */
        int moving = 0;
        for (i = 0; i < LC_CHANNELS; i++) {
            float m = scene.ch[i].peak * 2.5f, was = ui.meter[i];
            m = m > 1.0f ? 1.0f : m;
            ui.meter[i] = m > was ? m : was * 0.88f;
            if (ui.meter[i] < 0.01f)
                ui.meter[i] = 0.0f;
            moving |= ui.meter[i] != was;
        }
        if (ui.redraw) {
            ui.redraw = 0;
            ui.scope_at = now;
            draw();
        } else if (moving && now - ui.scope_at >= 40u) {
            ui.scope_at = now;
            draw_scope();
        }
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "octave"))
        *got = set.octave;
    else if (!strcmp(what, "sel"))           /* the selected channel, 0 .. 3 */
        *got = set.sel;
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
