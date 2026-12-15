#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Graham Coulby
"""Writes core/factory_data.inc: the factory scenes' notes, from the progressions and motifs below.

    python3 tools/gen_factory.py > core/factory_data.inc
"""
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
SCALES = {"MAJOR": 0xAB5, "MINOR": 0x5AD, "DORIAN": 0x6B5, "PENT MAJ": 0x295, "PENT MIN": 0x4A9, "BLUES": 0x4E9}
SCALE_ID = {"OFF": 0, "MAJOR": 1, "MINOR": 2, "DORIAN": 3, "PENT MAJ": 4, "PENT MIN": 5, "BLUES": 6}
CHORD_ID = {"OFF": 0, "TRIAD": 1, "7TH": 2, "SUS": 3, "POWER": 4, "OCT": 5}
PRESET = {n: i for i, n in enumerate(
    "PAD,SUB BASS,PLUCK,LEAD,KEYS,STRINGS,WOBBLE,ACID,EPIANO,FM BASS,BELL,FM PAD,FM GLASS,VOWEL PAD,WT GLASS,TINE,"
    "BUZZ BASS,CHOIR,ORGAN,CHOIR AH,GLASS BELLS,SOFT BRASS,WARM FOLD,GRIT BASS,BUZZ LEAD,SINE TRI".split(","))}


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


SCENES = []


def scene(name, bpm, bars, scale, root, chans):
    SCENES.append((name, bpm, bars, scale, NAMES[root[0]] + (1 if "#" in root else 0), chans))


def ch(preset, chord, level, pan, fxs, a, b=None, c=None, d=None):
    return (PRESET[preset], CHORD_ID[chord], level, pan, fxs, [a, b or [], c or [], d or []])


UP = [0, 2, 4, 7, 4, 2, 0, 2]
DOWN = [7, 4, 2, 0, 2, 4, 7, 4]
SLOW = [0, 2, 4, 2]
PULSE = [(0, 6, 0), (7, 2, 0)]
WALK = [(0, 3, 0), (3, 2, 0), (4, 3, 1), (6, 2, 0)]
ONE = [(0, 14, 0)]
OFFB = [(0, 2, 0), (3, 2, 0), (5, 2, 1), (7, 1, 0)]

scene("FIRST LOOP", 84, 1, "MINOR", "C", [
    ch("PAD", "TRIAD", 80, 50, fx(rmix=35, rsize=70), toks("C4@0/30 G#3@8/30", 80)),
    ch("SUB BASS", "OFF", 80, 50, fx(), toks("C2@0/10 C2@3/10 D#2@6/10 G#1@8/10 G#1@11/10 A#1@14/10", 105)),
    ch("EPIANO", "OFF", 70, 35, fx(dmix=20, rmix=20), toks("G4@0/6 C5@2/6 D#5@4/6 C5@6/6 G#4@8/6 C5@10/6 D#5@12/6 C5@14/6", 85)),
    ch("WT GLASS", "OFF", 60, 65, fx(dmix=30, dfb=45, rmix=25), toks("G5@4/10 F5@10/10 D#5@13/10", 95))])
scene("LOFI KEYS", 78, 2, "MINOR", "A", [
    ch("EPIANO", "7TH", 78, 42, fx(tone=70, rmix=30, rsize=65), chords(["A3", "F3", "C4", "G3"], 8, 28)),
    ch("SUB BASS", "OFF", 80, 50, fx(tone=60), bass(["A1", "F1", "C2", "G1"], 8, PULSE)),
    ch("BELL", "OFF", 55, 62, fx(dtime=1, dmix=40, dfb=50, rmix=35), toks("E5@4/6 C5@12/6 G5@20/6 B4@28/6", 80)),
    ch("TINE", "OFF", 55, 30, fx(tone=75, dmix=25, rmix=20), arp(["A3", "F3", "C4", "G3"], 8, SLOW, "MINOR", "A", 3, 70))])
scene("NIGHT DRIVE", 100, 1, "MINOR", "E", [
    ch("STRINGS", "TRIAD", 72, 50, fx(rmix=30), chords(["E3", "C3"], 8, 30, 78)),
    ch("ACID", "OFF", 78, 50, fx(drive=25, tone=80), toks("E2@0/2 E2@2/2 E3@4/2 E2@6/2 G2@8/2 E2@10/2 E3@12/2 D3@14/2", 100)),
    ch("LEAD", "OFF", 62, 70, fx(dtime=1, dmix=35, dfb=45, rmix=20), toks("B4@0/6 G4@6/4 A4@10/6 E4@14/2", 95), toks("E5@0/6 D5@6/4 B4@10/6 G4@14/2", 95)),
    ch("WOBBLE", "OFF", 50, 30, fx(), toks("E1@0/14", 100))])
scene("GLASS GARDEN", 70, 2, "PENT MAJ", "C", [
    ch("FM GLASS", "OFF", 66, 40, fx(dtime=1, dmix=45, dfb=55, rmix=45, rsize=80), arp(["C4", "A3", "G3", "E4"], 8, UP, "PENT MAJ", "C", 3, 70)),
    ch("GLASS BELLS", "OFF", 60, 64, fx(rmix=50, rsize=85), toks("E5@0/12 G5@12/12 D5@20/10 C5@28/4", 75)),
    ch("FM PAD", "TRIAD", 70, 50, fx(rmix=40, rsize=80), chords(["C3", "A2", "G2", "E3"], 8, 30, 70)),
    ch("SUB BASS", "OFF", 70, 50, fx(tone=55), toks("C2@0/30 A1@8/30 G1@16/30 E2@24/30", 90))])
scene("SUNDAY ORGAN", 96, 1, "DORIAN", "D", [
    ch("ORGAN", "TRIAD", 70, 50, fx(rmix=25), chords(["D3", "G3"], 8, 28, 80)),
    ch("FM BASS", "OFF", 80, 50, fx(), bass(["D2", "G2"], 8, WALK)),
    ch("TINE", "OFF", 58, 32, fx(dtime=1, dmix=30, rmix=20), toks("A4@2/3 F4@5/3 A4@10/3 C5@13/3", 82)),
    ch("CHOIR AH", "OFF", 52, 66, fx(rmix=40, rsize=75), toks("D5@0/14 C5@8/12", 70))])
scene("WARM MACHINES", 110, 1, "MINOR", "F", [
    ch("WARM FOLD", "POWER", 68, 40, fx(drive=15), chords(["F3", "D#3"], 8, 14, 85)),
    ch("GRIT BASS", "OFF", 78, 50, fx(drive=20), bass(["F1", "D#1"], 8, OFFB)),
    ch("PLUCK", "OFF", 66, 62, fx(dtime=0, dmix=35, dfb=40, rmix=20), arp(["F4", "D#4"], 8, UP, "MINOR", "F", 2, 78)),
    ch("BUZZ LEAD", "OFF", 52, 36, fx(tone=60, dmix=30, rmix=15), toks("C5@0/4 G#4@6/4 G4@10/6", 90))])
scene("SLOW BLOOM", 64, 2, "MAJOR", "F", [
    ch("STRINGS", "7TH", 70, 36, fx(rmix=45, rsize=80), chords(["F3", "D3", "A#2", "C3"], 8, 30, 72)),
    ch("SOFT BRASS", "TRIAD", 58, 64, fx(rmix=40, rsize=70), chords(["A3", "F3", "D3", "G3"], 8, 22, 70)),
    ch("PAD", "OFF", 62, 50, fx(rmix=50, rsize=85), toks("C5@0/28 A4@8/28 F4@16/28 G4@24/28", 66)),
    ch("CHOIR", "OFF", 50, 50, fx(rmix=45, rsize=80), toks("F2@0/30 D2@8/30 A#1@16/30 C2@24/30", 80))])
scene("WOBBLE ROOM", 88, 1, "MINOR", "G", [
    ch("WOBBLE", "OFF", 80, 50, fx(drive=10), toks("G1@0/6 G1@7/2 A#1@8/4 G1@12/2 F1@14/2", 105)),
    ch("PAD", "TRIAD", 62, 36, fx(rmix=35), chords(["G3", "D#3"], 8, 28, 74)),
    ch("KEYS", "OFF", 66, 62, fx(dtime=0, dmix=30, rmix=15), arp(["G4", "D#4"], 8, DOWN, "MINOR", "G", 2, 76)),
    ch("LEAD", "OFF", 52, 50, fx(dtime=1, dmix=40, rmix=20), toks("D5@2/4 C5@8/4 A#4@12/4", 92))])
scene("RAIN ON TIN", 76, 2, "PENT MIN", "D", [
    ch("TINE", "OFF", 68, 38, fx(dtime=1, dmix=35, dfb=50, rmix=35), arp(["D4", "A#3", "G3", "A3"], 8, SLOW, "PENT MIN", "D", 2, 72)),
    ch("BELL", "OFF", 52, 66, fx(rmix=45, rsize=80), toks("A5@6/6 F5@14/6 D5@22/6 C5@30/2", 70)),
    ch("VOWEL PAD", "OFF", 60, 50, fx(rmix=40, rsize=75), toks("D4@0/30 A#3@8/30 G3@16/30 A3@24/30", 70)),
    ch("SUB BASS", "OFF", 72, 50, fx(tone=50), toks("D2@0/14 A#1@8/14 G1@16/14 A1@24/14", 95))])
scene("CHIP SUNSET", 120, 1, "PENT MAJ", "G", [
    ch("PLUCK", "OFF", 68, 36, fx(dtime=0, dmix=35, dfb=45, rmix=15), arp(["G4", "E4"], 8, UP, "PENT MAJ", "G", 2, 85)),
    ch("SINE TRI", "TRIAD", 58, 50, fx(rmix=25), chords(["G3", "E3"], 8, 14, 72)),
    ch("BUZZ LEAD", "OFF", 50, 64, fx(tone=65, dmix=35, rmix=15), toks("D5@0/2 E5@2/2 G5@4/4 E5@8/2 D5@10/2 B4@12/4", 88)),
    ch("SUB BASS", "OFF", 78, 50, fx(), bass(["G1", "E1"], 8, OFFB))])
scene("DEEP SPACE", 60, 2, "MINOR", "C#", [
    ch("FM PAD", "SUS", 68, 40, fx(rmix=55, rsize=90, rdamp=60), chords(["C#3", "A2", "E3", "B2"], 8, 30, 70)),
    ch("WT GLASS", "OFF", 52, 66, fx(dtime=2, dmix=50, dfb=60, rmix=50, rsize=85), toks("G#5@6/8 E5@16/8 B4@26/6", 72)),
    ch("SUB BASS", "OFF", 78, 50, fx(tone=45), toks("C#2@0/30 A1@8/30 E2@16/30 B1@24/30", 100)),
    ch("CHOIR", "OFF", 56, 36, fx(rmix=50, rsize=85), toks("C#4@0/30 E4@16/30", 68))])
scene("FOUR CHORDS", 92, 2, "MAJOR", "C", [
    ch("KEYS", "TRIAD", 74, 44, fx(rmix=25), chords(["C4", "G3", "A3", "F3"], 8, 14, 82)),
    ch("FM BASS", "OFF", 80, 50, fx(), bass(["C2", "G1", "A1", "F1"], 8, WALK)),
    ch("EPIANO", "OFF", 62, 62, fx(dtime=0, dmix=30, rmix=25), arp(["C4", "G3", "A3", "F3"], 8, UP, "MAJOR", "C", 2, 74)),
    ch("BELL", "OFF", 52, 36, fx(dtime=1, dmix=40, rmix=30), toks("E5@0/6 D5@8/6 C5@16/6 A4@24/6", 80))])

print("/* generated by tools/gen_factory.py: do not edit */")
for si, (name, bpm, bars, scale, root, chans) in enumerate(SCENES):
    ents = []
    for c, (preset, chord, level, pan, fxs, pats) in enumerate(chans):
        for p, plist in enumerate(pats):
            for (n, st, ln, vel) in plist:
                ents.append((c, p, st, n, ln, vel))
    print(f"static const fnote F{si}_NOTES[] = {{")
    print("    " + ", ".join("{%d, %d, %d, %d, %d, %d}" % e for e in ents))
    print("};")
print("static const fscene FSCENES[LC_NFACTORY] = {")
for si, (name, bpm, bars, scale, root, chans) in enumerate(SCENES):
    cs = ", ".join("{%d, %d, %d, %d, {%s}}" % (preset, chord, level, pan, ", ".join(map(str, fxs))) for (preset, chord, level, pan, fxs, pats) in chans)
    print('    {"%s", %d, %d, %d, %d, {%s}, F%d_NOTES, sizeof F%d_NOTES / sizeof F%d_NOTES[0]},' % (name, bpm, bars, SCALE_ID[scale], root, cs, si, si, si))
print("};")
print("#define LC_NFACTORY_CHECK %d" % len(SCENES))
