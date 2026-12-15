#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Graham Coulby
"""Writes core/factory_data.inc: the factory scenes' notes, from the progressions and motifs below.

    python3 tools/gen_factory.py > core/factory_data.inc
"""
import json
import os
import re

NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
SCALES = {"MAJOR": 0xAB5, "MINOR": 0x5AD, "DORIAN": 0x6B5, "PENT MAJ": 0x295, "PENT MIN": 0x4A9, "BLUES": 0x4E9}
SCALE_ID = {"OFF": 0, "MAJOR": 1, "MINOR": 2, "DORIAN": 3, "PENT MAJ": 4, "PENT MIN": 5, "BLUES": 6}
CHORD_ID = {"OFF": 0, "TRIAD": 1, "7TH": 2, "SUS": 3, "POWER": 4, "OCT": 5}
def _presets():
    names = []
    for line in open("core/presets.c"):
        m = re.match(r'\s*\{"([^"]+)", *[0-9]+,', line)
        if m:
            names.append(m.group(1))
    return {n: i for i, n in enumerate(names)}


PRESET = _presets()


def note(s):
    n = NAMES[s[0]]
    i = 1
    if s[i] == "#":
        n += 1
        i += 1
    elif s[i] == "b":
        n -= 1
        i += 1
    return n + 12 * (int(s[i:]) + 1)


DELAY_TIME = {0: 1, 1: 3, 2: 4}      # 1/16, dotted 1/16, 1/8 -> the delay's list (1/16T 1/16 1/8T 1/16. 1/8 1/8. 1/4)


def fx(drive=0, tone=100, dtime=2, dmix=0, dfb=40, rmix=0, rsize=60, rdamp=50, dtype=0, rtype=1, mod=0, mrate=40, mdepth=50, mmix=50, ltone=70):
    return [dtype, drive, tone, 100, mod, mrate, mdepth, mmix, DELAY_TIME[dtime], dfb, ltone, dmix, rtype, rsize, rdamp, rmix]


def toks(s, vel=90):
    out = []
    for t in s.split():
        nm, rest = t.split("@")
        st, ln = rest.split("/")
        out.append((note(nm), int(st), int(ln), vel))
    return out


def tones(root, scale_mask, root_pc, deg):
    n, d = root, 0
    while d < deg:
        n += 1
        if scale_mask >> ((n - root_pc) % 12) & 1:
            d += 1
    return n


def chords(prog, every, ln, vel=80):
    return [(note(r), i * every, ln, vel) for i, r in enumerate(prog)]


def bass(prog, every, rhythm, vel=105):
    out = []
    for i, r in enumerate(prog):
        for st, ln, up in rhythm:
            out.append((note(r) + 12 * up, i * every + st, ln, vel))
    return out


def arp(prog, every, shape, scale, root, ln=3, vel=80):
    m = SCALES[scale]
    pc = NAMES[root]
    out = []
    for i, r in enumerate(prog):
        base = note(r)
        for k, deg in enumerate(shape):
            if deg is None:
                continue
            out.append((tones(base, m, pc, deg), i * every + k * (every // len(shape)), ln, vel))
    return out




# a delay's time: an index into 1/16T 1/16 1/8T 1/16. 1/8 1/8. 1/4
T16T, T16, T8T, T16D, T8, T8D, T4 = range(7)
CH, FL, PH, TR = 1, 2, 3, 4          # modulation types
HALL, PLATE, SPACE, ROOM = 1, 2, 3, 0


def fx(drive=0, tone=100, dtime=T8, dmix=0, dfb=40, rmix=0, rsize=60, rdamp=50, dtype=0, rtype=HALL, mod=0, mrate=40,
       mdepth=50, mmix=50, ltone=70):
    return [dtype, drive, tone, 100, mod, mrate, mdepth, mmix, dtime, dfb, ltone, dmix, rtype, rsize, rdamp, rmix]


PIDX = {"CUT": 0, "RESO": 1, "FENV": 3, "KEY": 4, "AA": 5, "AD": 6, "AS": 7, "AR": 8, "FA": 9, "FD": 10, "FS": 11,
        "FR": 12, "LRATE": 13, "LDEPTH": 14, "LSHAPE": 15, "LDEST": 16}


def pidx(k):
    return PIDX[k] if k in PIDX else 17 + int(k[1:])      # "E3": the engine's fourth parameter


def toks(s, vel=90):
    out = []
    for t in s.split():
        nm, rest = t.split("@")
        st, ln = rest.split("/")
        out.append((note(nm), int(st), int(ln), vel))
    return out


def tones(root, scale_mask, root_pc, deg):
    n, d = root, 0
    while d < deg:
        n += 1
        if scale_mask >> ((n - root_pc) % 12) & 1:
            d += 1
    return n


def chords(prog, every, ln, vel=80):
    return [(note(r), i * every, ln, vel) for i, r in enumerate(prog)]


def bass(prog, every, rhythm, vel=105):
    out = []
    for i, r in enumerate(prog):
        for st, ln, up in rhythm:
            out.append((note(r) + 12 * up, i * every + st, ln, vel))
    return out


def arp(prog, every, shape, scale, root, ln=3, vel=80):
    m = SCALES[scale]
    pc = NAMES[root]
    out = []
    for i, r in enumerate(prog):
        base = note(r)
        for k, deg in enumerate(shape):
            if deg is None:
                continue
            out.append((tones(base, m, pc, deg), i * every + k * (every // len(shape)), ln, vel))
    return out


# the drum engine on its keys map: each note is a different drum
KICK, RIM, SNARE, CLAP, TOM, HATC, HATO = 48, 49, 50, 51, 52, 53, 56


def drums(bars, kick=(), snare=(), clap=(), hat=(), ohat=(), rim=(), vel=100, hvel=62, accent=14):
    """A step holds one note, so where drums share a step the louder voice wins: kick, snare, clap, rim, open hat, hat."""
    at = {}
    for b in range(bars):
        o = b * 16
        for s in hat:
            at[o + s] = (HATC, 1, hvel + (accent if s % 4 == 0 else 0))
        for s in ohat:
            at[o + s] = (HATO, 3, hvel + 6)
        for s in rim:
            at[o + s] = (RIM, 2, vel - 14)
        for s in clap:
            at[o + s] = (CLAP, 2, vel - 10)
        for s in snare:
            at[o + s] = (SNARE, 2, vel - 6)
        for s in kick:
            at[o + s] = (KICK, 2, vel)
    return [(n, s, ln, v) for s, (n, ln, v) in sorted(at.items())]


# each scene's level trim, in per cent, set so its loudest peak lands near 0.75 (tools/factory_trim.py measures them)
TRIMS = json.load(open("tools/factory_trim.json")) if os.path.exists("tools/factory_trim.json") else {}
GENRES = ["LOFI", "HIP HOP", "AMBIENT", "SYNTH", "SOUL", "MOODY"]
SCENES = []


def scene(genre, name, bpm, bars, scale, root, chans, trim=100):
    trim = TRIMS.get(name, trim)
    SCENES.append((GENRES.index(genre), name, bpm, bars, scale, NAMES[root[0]] + (1 if "#" in root else 0), chans, trim))


def ch(preset, chord, level, pan, fxs, a, b=None, c=None, d=None, ov=None):
    return (PRESET[preset], CHORD_ID[chord], level, pan, fxs, [a, b or [], c or [], d or []],
            sorted((pidx(k), v) for k, v in (ov or {}).items()))


UP = [0, 2, 4, 7, 4, 2, 0, 2]
DOWN = [7, 4, 2, 0, 2, 4, 7, 4]
SLOW = [0, 2, 4, 2]
PULSE = [(0, 6, 0), (7, 2, 0)]
WALK = [(0, 3, 0), (3, 2, 0), (4, 3, 1), (6, 2, 0)]
ONE = [(0, 14, 0)]
OFFB = [(0, 2, 0), (3, 2, 0), (5, 2, 1), (7, 1, 0)]
LAZY = [(0, 5, 0), (6, 2, 0)]

# ---- LOFI: dull, wobbly, warm: low cutoffs, a chorus for the drift, a little drive for the tape, small rooms
scene("LOFI", "FIRST LOOP", 84, 1, "MINOR", "C", [
    ch("PAD", "TRIAD", 70, 50, fx(drive=10, tone=70, mod=CH, mrate=25, mdepth=45, mmix=45, rmix=35, rsize=70, rtype=PLATE),
       toks("C4@0/30 G#3@8/30", 80), ov={"CUT": 36}),
    ch("MOOG BASS", "OFF", 78, 50, fx(drive=8, tone=60), toks("C2@0/10 C2@3/10 D#2@6/10 G#1@8/10 G#1@11/10 A#1@14/10", 105)),
    ch("EPIANO", "OFF", 64, 35, fx(drive=14, tone=65, mod=CH, mrate=30, mdepth=40, mmix=40, dmix=18, rmix=20),
       toks("G4@0/6 C5@2/6 D#5@4/6 C5@6/6 G#4@8/6 C5@10/6 D#5@12/6 C5@14/6", 82), ov={"CUT": 58}),
    ch("WT GLASS", "OFF", 50, 65, fx(tone=70, dtime=T16D, dmix=30, dfb=45, rmix=25, rtype=PLATE),
       toks("G5@4/10 F5@10/10 D#5@13/10", 90), ov={"CUT": 55})], trim=95)
scene("LOFI", "LOFI KEYS", 78, 2, "MINOR", "A", [
    ch("EPIANO", "7TH", 66, 42, fx(drive=16, tone=60, mod=CH, mrate=22, mdepth=50, mmix=50, rmix=28, rsize=65, rtype=PLATE),
       chords(["A3", "F3", "C4", "G3"], 8, 28), ov={"CUT": 52, "AR": 60}),
    ch("MOOG BASS", "OFF", 74, 50, fx(drive=10, tone=55), bass(["A1", "F1", "C2", "G1"], 8, LAZY)),
    ch("808 KIT", "OFF", 62, 50, fx(drive=30, tone=62, rmix=12, rtype=ROOM),
       drums(2, kick=[0, 10], snare=[4, 12], hat=range(0, 16, 2), ohat=[14], hvel=48), ov={"E4": 40, "E5": 35}),
    ch("TINE", "OFF", 52, 62, fx(tone=65, dtime=T16D, dmix=35, dfb=50, rmix=30, rtype=PLATE, mod=CH, mrate=18, mdepth=35, mmix=35),
       toks("E5@4/6 C5@12/6 G5@20/6 B4@28/6", 78), ov={"CUT": 50})], trim=95)
scene("LOFI", "TAPE SUNDAY", 72, 2, "DORIAN", "D", [
    ch("KEYS", "7TH", 64, 44, fx(drive=14, tone=58, mod=CH, mrate=20, mdepth=55, mmix=50, rmix=25, rtype=PLATE),
       chords(["D3", "G3", "D3", "A3"], 8, 26, 74), ov={"CUT": 40, "AR": 55}),
    ch("PLUCK BASS", "OFF", 74, 50, fx(drive=8, tone=55), bass(["D2", "G2", "D2", "A1"], 8, LAZY)),
    ch("FM MARIMBA", "OFF", 56, 64, fx(tone=60, dtime=T8D, dmix=32, dfb=45, rmix=28, rtype=PLATE),
       toks("A4@2/3 F4@6/3 A4@10/3 C5@14/3 D5@18/3 C5@22/3 A4@26/3", 76), ov={"CUT": 55}),
    ch("808 KIT", "OFF", 58, 50, fx(drive=28, tone=60, rmix=10, rtype=ROOM),
       drums(2, kick=[0, 7, 10], rim=[4, 12], hat=range(0, 16, 4), ohat=[14], hvel=46), ov={"E4": 38})], trim=95)
scene("LOFI", "RAINY WINDOW", 68, 2, "MINOR", "E", [
    ch("EPIANO", "OFF", 62, 40, fx(drive=12, tone=58, mod=CH, mrate=18, mdepth=50, mmix=50, dtime=T8D, dmix=30, dfb=50, rmix=40, rsize=75, rtype=PLATE),
       arp(["E3", "C3", "G3", "D3"], 8, SLOW, "MINOR", "E", 3, 66), ov={"CUT": 64}),
    ch("DEEP SUB", "OFF", 70, 50, fx(tone=50), toks("E1@0/30 C2@8/30 G1@16/30 D2@24/30", 95)),
    ch("GLASS BELLS", "OFF", 46, 66, fx(tone=60, dtime=T8D, dmix=40, dfb=55, rmix=45, rsize=80, rtype=SPACE),
       toks("B5@6/6 G5@14/6 E5@22/6 D5@30/2", 66), ov={"CUT": 66}),
    ch("CHOIR AH", "OFF", 44, 36, fx(tone=60, mod=PH, mrate=12, mdepth=40, mmix=35, rmix=50, rsize=85, rtype=SPACE),
       toks("E4@0/30 G4@16/30", 62), ov={"CUT": 50})], trim=95)

# ---- HIP HOP: drums and bass up front, the keys chopped short
scene("HIP HOP", "BOOM BAP", 90, 2, "MINOR", "C", [
    ch("FM STAB", "7TH", 60, 44, fx(drive=12, tone=70, rmix=18, rtype=ROOM),
       toks("C4@0/3 C4@6/2 D#4@8/3 G3@16/3 G3@22/2 A#3@24/3", 114), ov={"CUT": 60}),
    ch("DEEP SUB", "OFF", 80, 50, fx(drive=18, tone=70),
       toks("C2@0/6 C2@7/2 D#2@10/4 G1@16/6 G1@23/2 A#1@26/4", 120)),
    ch("808 KIT", "OFF", 66, 50, fx(drive=20, tone=80, rmix=10, rtype=ROOM),
       drums(2, kick=[0, 7, 10], snare=[4, 12], hat=range(0, 16, 2), ohat=[15], hvel=54)),
    ch("FM CLAV", "OFF", 50, 66, fx(tone=70, dtime=T8D, dmix=28, dfb=40, rmix=20),
       toks("G4@2/2 D#4@10/2 G4@18/2 A#4@26/2", 106), ov={"CUT": 62})], trim=92)
scene("HIP HOP", "DUSTY CRATES", 86, 2, "MINOR", "F", [
    ch("EPIANO", "7TH", 64, 40, fx(drive=24, tone=50, mod=CH, mrate=15, mdepth=45, mmix=45, rmix=25, rtype=PLATE),
       chords(["F3", "D#3", "G#3", "C4"], 8, 10, 78), ov={"CUT": 46, "AR": 40}),
    ch("PUNCH BASS", "OFF", 78, 50, fx(drive=12, tone=60), bass(["F1", "D#1", "G#1", "C2"], 8, OFFB)),
    ch("909 KIT", "OFF", 62, 50, fx(drive=26, tone=56, rmix=12, rtype=ROOM),
       drums(2, kick=[0, 5, 10], snare=[4, 12], hat=range(0, 16, 2), hvel=46), ov={"E5": 40}),
    ch("BELL", "OFF", 44, 64, fx(tone=60, dtime=T16D, dmix=34, dfb=45, rmix=35, rtype=PLATE),
       toks("C5@6/6 G#4@14/6 D#5@22/6 C5@30/2", 66), ov={"CUT": 52})], trim=92)
scene("HIP HOP", "TRAP SOUL", 70, 2, "MINOR", "G", [
    ch("MORPH PAD", "TRIAD", 56, 42, fx(tone=60, mod=PH, mrate=14, mdepth=45, mmix=40, rmix=40, rsize=75, rtype=SPACE),
       chords(["G3", "D#3", "A#3", "F3"], 8, 30, 70), ov={"CUT": 40}),
    ch("DEEP SUB", "OFF", 82, 50, fx(drive=22, tone=65),
       toks("G1@0/12 G1@12/3 D#1@16/10 D#1@26/3 A#1@28/3", 110)),
    ch("808 KIT", "OFF", 64, 50, fx(drive=18, tone=78, rmix=8, rtype=ROOM),
       drums(2, kick=[0, 9], snare=[8], clap=[8], hat=range(0, 16, 1), ohat=[14], hvel=40, accent=8)),
    ch("GLASS BELLS", "OFF", 46, 66, fx(tone=62, dtime=T8D, dmix=40, dfb=50, rmix=40, rtype=SPACE),
       toks("D5@4/8 A#4@12/8 G5@20/8 F5@28/4", 72), ov={"CUT": 55})], trim=92)

# ---- AMBIENT: slow, wide, long reverbs, a phaser or chorus for the drift
scene("AMBIENT", "GLASS GARDEN", 70, 2, "PENT MAJ", "C", [
    ch("FM GLASS", "OFF", 56, 40, fx(tone=70, dtime=T16D, dmix=42, dfb=55, rmix=45, rsize=80, rtype=SPACE, mod=CH, mrate=15, mdepth=40, mmix=35),
       arp(["C4", "A3", "G3", "E4"], 8, UP, "PENT MAJ", "C", 3, 66)),
    ch("GLASS BELLS", "OFF", 50, 64, fx(rmix=50, rsize=85, rtype=SPACE), toks("E5@0/12 G5@12/12 D5@20/10 C5@28/4", 72)),
    ch("FM PAD", "TRIAD", 58, 50, fx(mod=PH, mrate=10, mdepth=45, mmix=40, rmix=40, rsize=80, rtype=SPACE), chords(["C3", "A2", "G2", "E3"], 8, 30, 66), ov={"CUT": 45}),
    ch("DEEP SUB", "OFF", 62, 50, fx(tone=55), toks("C2@0/30 A1@8/30 G1@16/30 E2@24/30", 85))], trim=95)
scene("AMBIENT", "SLOW BLOOM", 64, 2, "MAJOR", "F", [
    ch("STRINGS", "7TH", 52, 36, fx(tone=70, mod=CH, mrate=12, mdepth=55, mmix=50, rmix=40, rsize=80, rtype=SPACE),
       chords(["F3", "D3", "A#2", "C3"], 8, 30, 68), ov={"CUT": 42}),
    ch("SOFT BRASS", "TRIAD", 44, 64, fx(tone=65, mod=CH, mrate=10, mdepth=45, mmix=40, rmix=40, rsize=75, rtype=SPACE),
       chords(["A3", "F3", "D3", "G3"], 8, 22, 62), ov={"CUT": 38}),
    ch("PAD", "OFF", 46, 50, fx(mod=PH, mrate=8, mdepth=50, mmix=40, rmix=45, rsize=85, rtype=SPACE), toks("C5@0/28 A4@8/28 F4@16/28 G4@24/28", 60), ov={"CUT": 40}),
    ch("DEEP SUB", "OFF", 60, 50, fx(tone=55), toks("F1@0/30 D2@8/30 A#1@16/30 C2@24/30", 80))], trim=82)
scene("AMBIENT", "DEEP SPACE", 60, 2, "MINOR", "C#", [
    ch("FM PAD", "SUS", 56, 40, fx(mod=PH, mrate=8, mdepth=50, mmix=45, rmix=55, rsize=90, rdamp=60, rtype=SPACE),
       chords(["C#3", "A2", "E3", "B2"], 8, 30, 66), ov={"CUT": 42}),
    ch("WT GLASS", "OFF", 46, 66, fx(dtime=T8, dmix=50, dfb=60, rmix=50, rsize=85, rtype=SPACE), toks("G#5@6/8 E5@16/8 B4@26/6", 68), ov={"CUT": 50}),
    ch("DEEP SUB", "OFF", 66, 50, fx(tone=45), toks("C#2@0/30 A1@8/30 E2@16/30 B1@24/30", 92)),
    ch("MORPH PAD", "OFF", 44, 36, fx(mod=CH, mrate=10, mdepth=50, mmix=45, rmix=55, rsize=85, rtype=SPACE), toks("C#4@0/30 E4@16/30", 62), ov={"CUT": 36})], trim=88)

# ---- SYNTH: brighter and wider, with a pulse in the bass
scene("SYNTH", "NIGHT DRIVE", 100, 1, "MINOR", "E", [
    ch("STRINGS", "TRIAD", 58, 50, fx(mod=CH, mrate=28, mdepth=60, mmix=55, rmix=30, rtype=PLATE), chords(["E3", "C3"], 8, 30, 74), ov={"CUT": 52}),
    ch("ACID", "OFF", 66, 50, fx(drive=30, tone=75), toks("E2@0/2 E2@2/2 E3@4/2 E2@6/2 G2@8/2 E2@10/2 E3@12/2 D3@14/2", 98), ov={"CUT": 30}),
    ch("LEAD", "OFF", 52, 70, fx(drive=10, tone=80, dtime=T16D, dmix=34, dfb=45, rmix=22, rtype=PLATE, mod=CH, mrate=35, mdepth=35, mmix=30),
       toks("B4@0/6 G4@6/4 A4@10/6 E4@14/2", 92), toks("E5@0/6 D5@6/4 B4@10/6 G4@14/2", 92)),
    ch("909 KIT", "OFF", 56, 50, fx(drive=16, tone=90, rmix=8, rtype=ROOM),
       drums(1, kick=[0, 4, 8, 12], snare=[4, 12], hat=[2, 6, 10, 14], hvel=50))], trim=92)
scene("SYNTH", "CHIP SUNSET", 120, 1, "PENT MAJ", "G", [
    ch("PLUCK", "OFF", 60, 36, fx(tone=85, dtime=T16, dmix=34, dfb=45, rmix=15, mod=CH, mrate=40, mdepth=30, mmix=30), arp(["G4", "E4"], 8, UP, "PENT MAJ", "G", 2, 82)),
    ch("SINE TRI", "TRIAD", 48, 50, fx(rmix=25, rtype=PLATE, mod=PH, mrate=20, mdepth=40, mmix=30), chords(["G3", "E3"], 8, 14, 70)),
    ch("BUZZ LEAD", "OFF", 44, 64, fx(tone=70, dtime=T8D, dmix=34, dfb=40, rmix=15, mod=CH, mrate=30, mdepth=35, mmix=35),
       toks("D5@0/2 E5@2/2 G5@4/4 E5@8/2 D5@10/2 B4@12/4", 86)),
    ch("PUNCH BASS", "OFF", 72, 50, fx(drive=10), bass(["G1", "E1"], 8, OFFB))], trim=92)
scene("SYNTH", "WARM MACHINES", 110, 1, "MINOR", "F", [
    ch("WARM FOLD", "POWER", 54, 40, fx(drive=14, tone=70, mod=CH, mrate=24, mdepth=50, mmix=50, rmix=20, rtype=PLATE), chords(["F3", "D#3"], 8, 14, 82), ov={"CUT": 52}),
    ch("GRIT BASS", "OFF", 66, 50, fx(drive=20, tone=75), bass(["F1", "D#1"], 8, OFFB)),
    ch("PLUCK", "OFF", 58, 62, fx(tone=80, dtime=T16, dmix=34, dfb=40, rmix=20, rtype=PLATE), arp(["F4", "D#4"], 8, UP, "MINOR", "F", 2, 76)),
    ch("808 KIT", "OFF", 56, 50, fx(drive=22, tone=82, rmix=8, rtype=ROOM),
       drums(1, kick=[0, 3, 8, 11], snare=[4, 12], clap=[12], hat=range(0, 16, 2), hvel=50))], trim=90)

# ---- SOUL: organ, keys and a walking bass
scene("SOUL", "SUNDAY ORGAN", 96, 1, "DORIAN", "D", [
    ch("ORGAN", "TRIAD", 56, 50, fx(drive=12, tone=75, mod=TR, mrate=45, mdepth=30, mmix=100, rmix=25, rtype=ROOM), chords(["D3", "G3"], 8, 28, 78)),
    ch("FM BASS", "OFF", 70, 50, fx(drive=6), bass(["D2", "G2"], 8, WALK)),
    ch("TINE", "OFF", 50, 32, fx(tone=70, dtime=T8D, dmix=30, rmix=22, rtype=PLATE, mod=CH, mrate=25, mdepth=30, mmix=30), toks("A4@2/3 F4@5/3 A4@10/3 C5@13/3", 80), ov={"CUT": 62}),
    ch("CHOIR AH", "OFF", 44, 66, fx(tone=65, rmix=40, rsize=75, rtype=SPACE), toks("D5@0/14 C5@8/12", 66), ov={"CUT": 50})], trim=92)
scene("SOUL", "FOUR CHORDS", 92, 2, "MAJOR", "C", [
    ch("KEYS", "TRIAD", 60, 44, fx(drive=10, tone=72, mod=CH, mrate=26, mdepth=45, mmix=45, rmix=24, rtype=PLATE), chords(["C4", "G3", "A3", "F3"], 8, 14, 80), ov={"CUT": 52}),
    ch("PLUCK BASS", "OFF", 72, 50, fx(drive=6), bass(["C2", "G1", "A1", "F1"], 8, WALK)),
    ch("EPIANO", "OFF", 54, 62, fx(drive=10, tone=65, dtime=T16, dmix=26, rmix=24, rtype=PLATE, mod=CH, mrate=22, mdepth=40, mmix=40),
       arp(["C4", "G3", "A3", "F3"], 8, UP, "MAJOR", "C", 2, 72), ov={"CUT": 56}),
    ch("909 KIT", "OFF", 52, 50, fx(drive=14, tone=70, rmix=10, rtype=ROOM),
       drums(2, kick=[0, 6, 10], snare=[4, 12], hat=range(0, 16, 2), ohat=[14], hvel=46))], trim=92)
scene("SOUL", "GOSPEL HOUR", 80, 2, "MAJOR", "A#", [
    ch("FM ORGAN", "TRIAD", 54, 46, fx(drive=10, tone=70, mod=TR, mrate=42, mdepth=28, mmix=100, rmix=30, rsize=70, rtype=HALL), chords(["A#3", "F3", "G3", "D#3"], 8, 28, 76)),
    ch("MOOG BASS", "OFF", 70, 50, fx(drive=8), bass(["A#1", "F1", "G1", "D#1"], 8, WALK)),
    ch("FM MARIMBA", "OFF", 50, 64, fx(tone=62, dtime=T8D, dmix=28, rmix=26, rtype=PLATE), toks("D5@2/3 F5@6/3 A#4@10/3 D5@14/3 C5@18/3 A4@22/3 F5@26/3", 74), ov={"CUT": 60}),
    ch("SOFT BRASS", "OFF", 40, 36, fx(tone=62, rmix=34, rsize=70, rtype=HALL, mod=CH, mrate=18, mdepth=40, mmix=40), toks("F4@0/14 G4@8/14 D#4@16/14 F4@24/14", 66), ov={"CUT": 40})], trim=92)

# ---- MOODY: low, slow and a bit threatening
scene("MOODY", "WOBBLE ROOM", 88, 1, "MINOR", "G", [
    ch("WOBBLE", "OFF", 72, 50, fx(drive=14, tone=80), toks("G1@0/6 G1@7/2 A#1@8/4 G1@12/2 F1@14/2", 120)),
    ch("PAD", "TRIAD", 50, 36, fx(mod=PH, mrate=16, mdepth=45, mmix=40, rmix=35, rtype=PLATE), chords(["G3", "D#3"], 8, 28, 70), ov={"CUT": 34}),
    ch("KEYS", "OFF", 56, 62, fx(drive=10, tone=65, dtime=T16, dmix=30, rmix=15, mod=CH, mrate=20, mdepth=40, mmix=40), arp(["G4", "D#4"], 8, DOWN, "MINOR", "G", 2, 90), ov={"CUT": 46}),
    ch("808 KIT", "OFF", 56, 50, fx(drive=24, tone=70, rmix=10, rtype=ROOM),
       drums(1, kick=[0, 6, 10], snare=[8], hat=[0, 4, 8, 12], ohat=[14], hvel=46))], trim=92)
scene("MOODY", "RAIN ON TIN", 76, 2, "PENT MIN", "D", [
    ch("TINE", "OFF", 58, 38, fx(tone=62, dtime=T16D, dmix=34, dfb=50, rmix=38, rtype=PLATE, mod=CH, mrate=16, mdepth=40, mmix=40),
       arp(["D4", "A#3", "G3", "A3"], 8, SLOW, "PENT MIN", "D", 2, 68), ov={"CUT": 66}),
    ch("BELL", "OFF", 44, 66, fx(tone=62, rmix=48, rsize=80, rtype=SPACE), toks("A5@6/6 F5@14/6 D5@22/6 C5@30/2", 64), ov={"CUT": 68}),
    ch("VOWEL PAD", "OFF", 50, 50, fx(mod=PH, mrate=10, mdepth=45, mmix=40, rmix=42, rsize=75, rtype=SPACE), toks("D4@0/30 A#3@8/30 G3@16/30 A3@24/30", 64), ov={"CUT": 52}),
    ch("DEEP SUB", "OFF", 66, 50, fx(tone=50), toks("D2@0/14 A#1@8/14 G1@16/14 A1@24/14", 90))], trim=90)
scene("MOODY", "UNDERGROUND", 94, 2, "MINOR", "A", [
    ch("REESE", "OFF", 66, 50, fx(drive=20, tone=70), toks("A1@0/10 A1@12/3 C2@16/8 G1@24/6 A1@30/2", 120)),
    ch("FM PAD", "SUS", 46, 36, fx(mod=FL, mrate=10, mdepth=40, mmix=35, rmix=40, rsize=80, rtype=SPACE), chords(["A3", "F3", "G3", "E3"], 8, 30, 64), ov={"CUT": 36}),
    ch("909 KIT", "OFF", 60, 50, fx(drive=24, tone=76, rmix=10, rtype=ROOM),
       drums(2, kick=[0, 4, 8, 12], snare=[4, 12], hat=[2, 6, 10, 14], ohat=[7], hvel=48)),
    ch("METAL HIT", "OFF", 40, 66, fx(tone=60, dtime=T16D, dmix=40, dfb=55, rmix=42, rtype=SPACE), toks("E5@6/2 A5@14/2 G5@22/2 D5@30/2", 92))], trim=88)

print("/* generated by tools/gen_factory.py: do not edit */")
for si, (genre, name, bpm, bars, scale, root, chans, trim) in enumerate(SCENES):
    ents = []
    for c, (preset, chord, level, pan, fxs, pats, ov) in enumerate(chans):
        for p, plist in enumerate(pats):
            for (n, st, ln, vel) in plist:
                ents.append((c, p, st, n, ln, vel))
    print(f"static const fnote F{si}_NOTES[] = {{")
    print("    " + ", ".join("{%d, %d, %d, %d, %d, %d}" % e for e in ents))
    print("};")
print("static const fscene FSCENES[LC_NFACTORY] = {")
for si, (genre, name, bpm, bars, scale, root, chans, trim) in enumerate(SCENES):
    cs = []
    top = max(c[2] for c in chans)
    trim = min(trim, 10000 // top)           # the loudest channel stops at 100 and the rest keep their balance
    for (preset, chord, level, pan, fxs, pats, ov) in chans:
        ovs = ", ".join("{%d, %d}" % o for o in ov) or "{0, 0}"
        cs.append("{%d, %d, %d, %d, {%s}, %d, {%s}}" % (preset, chord, level * trim // 100, pan, ", ".join(map(str, fxs)), len(ov), ovs))
    print('    {"%s", %d, %d, %d, %d, %d, {%s}, F%d_NOTES, sizeof F%d_NOTES / sizeof F%d_NOTES[0]},' % (name, genre, bpm, bars, SCALE_ID[scale], root, ", ".join(cs), si, si, si))
print("};")
print("static const char *const GENRE_NAME[LC_NGENRE] = {%s};" % ", ".join('"%s"' % g for g in GENRES))
print("#define LC_NFACTORY_CHECK %d" % len(SCENES))
