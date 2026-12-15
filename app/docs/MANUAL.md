# LOOPCAST

LOOPCAST turns the M-VAVE FM-1 into a four-channel loop synth that sits next to an MPC. You build one looping scene, print it over USB audio into the MPC, and build the beat there. It makes melodic and harmonic samples. It is not a beat machine: there are no drums, no sample playback and no song timeline.

![LOOPCAST playing: four record decks, one for each channel, each with a ring of steps and a tonearm that follows the loop](img/playing.png "The scene playing")

---

## Contents

1. Install
2. The idea
3. Your first loop
4. The screen
5. Controls
6. Sounds
7. Patterns, scales and chords
8. Effects
9. Printing to the MPC
10. Saving
11. MIDI and audio
12. When it runs hot
13. Troubleshooting

---

## 1. Install

Use M-Flasher, the easiest way. Connect the FM-1 by USB, open M-Flasher, choose the LOOPCAST package ([{{PKG}}](../firmware/{{PKG}})) and press Install. Don't unplug the cable while it writes.

To try it first, open the emulator. It runs the same code in your browser, with sound, and you can play it with a mouse, a touch screen or your computer keyboard.

To install from the browser instead, use Chrome or Edge, open the installer and press Install. The browser asks once to allow MIDI, so allow it. From a terminal, run `python3 tools/fm1_install.py {{PKG}}`.

To go back to the stock firmware, use the last section of the web installer, which writes M-VAVE's own firmware back. You install LOOPCAST at your own risk.

This is version {{VERSION}}. It has been tested in a simulator and in the fm1-emu emulator, and listened to by its maker only after that. Tell the maker how it feels on a real FM-1.

---

## 2. The idea

There are four **channels**. Each has one instrument (an engine and its settings), its own effects, its own four patterns, and its own level, pan and mute. The four channels together are the **scene**, and the scene is the whole project.

Channels 1 and 2 are made by the FM-1's first processor core, and 3 and 4 by its second. Each core has a pool of 12 **voices** that its two channels share. A channel can hold at most the **VOICES** cap you set (6 to start with, up to 8). When a channel is full, or the pool is, the oldest note is the one that stops. The header shows how many voices each core is using, as V 4/12.

A channel's output sounds the same on its own as it does in the mix. That is what makes a stem print match the mix.

---

## 3. Your first loop

1. **Switch it on.** The first scene, FIRST LOOP, is waiting: a pad, a bass, an electric piano and a glass lead in C minor. Press **PLAY**. The records spin, and a dot on each ring runs round with the beat.
2. **Choose a scene.** Press **GLO** for the scene list. Turn **PRESET** to change genre (LOFI, HIP HOP, AMBIENT, SYNTH, SOUL, MOODY), and **K1** to move through the scenes.
3. **Choose a channel.** Turn **SELECT**. The frame moves to the next deck.
4. **Change its sound.** Turn **PRESET** to step through the channel's presets, and **ALGORITHM** to change the engine itself.
5. **Shape it.** Press **EDIT**. The menu offers PRESET, SOUND, EFFECTS and OUTPUT. Turn **SELECT** to choose and press **EDIT** (or **OCT+**) to go in; **OCT−** comes back. SOUND and EFFECTS open a list of pages; choose one and go in to get its four knobs.
6. **Add notes.** Press **SEQ**. The white keys along the bottom are the sixteen steps, and a key is lit where its step has a note. Tap an empty step to give it a note. Hold a step and play any key to give it that note, or press OCT− to clear it.
7. **Or play them in.** Press **REC**, then play. The notes land on the steps as the loop runs.
8. **Mute a channel.** Press **HOME**, then **HOME** again. The tonearm lifts away.
9. **Save.** Press **SAVE**. The scene goes to the place named on the scene page.

![The step page: the keys along the bottom are the steps](img/step.png "The step page")

---

## 4. The screen

The screen is a lofi night with four record decks.

| Part | What it shows |
| --- | --- |
| Header | The name, or the page you are on. At the right, each core's load (average and peak, in per cent) and the voices it is using. At the bottom left, the tempo, the loop length, and PLAY, PRE-ROLL, PRINT or REC. A message shows here for a moment after a change. |
| Decks | One for each channel, numbered 1 to 4. The frame marks the selected one. The record spins while the channel sounds or the loop plays. The tonearm moves along the record as the loop plays, and lifts away when the channel is muted. |
| Ring | Round each record, one dot for each step: lit where the pattern has a note, white at the playhead, and yellow at the step you are editing. |
| Bars | One bar for each voice that is sounding, up to the channel's cap. |
| Cards | K1 to K4: what each knob does on the current page, its value, and a bar. |

---

## 5. Controls

| Control | What it does |
| --- | --- |
| Keys | Play the selected channel. The scale lock and the channel's chord mode apply. Harder keys are louder. On the sequence pages the white keys are the steps, unless REC is armed. |
| SELECT | Picks the channel, 1 to 4. In the EDIT menu and its lists it moves the highlight instead, and on the preset list it scrolls the presets. |
| PRESET | The next or last preset of the channel's engine. On the scene pages it changes genre. |
| ALGORITHM | The next or last engine, on its first preset. |
| K1 to K4 | The four values on the current page. |
| HOME | Back to the decks, from anywhere, leaving EDIT. On the decks, press it again to mute the channel. |
| EDIT | Opens the menu. Inside it, goes one step in (and back, from a page of knobs). |
| ENV | The amplitude envelope, then the filter envelope. |
| LFO | The channel's LFO: RATE, DEPTH, SHAPE and the destination. |
| FX | The channel's effects: drive, modulation, delay and reverb, one page each. |
| SEQ | The notes page, then the pattern page, then the lock page. |
| SEL | The scale lock: SCALE, ROOT, TRANS and OCT. |
| ARP | The channel's chord mode: CHORD, VOICES, PAT and STEPS. |
| GLO | The scene list, then the settings. |
| PLAY | Starts the loop from the top, or stops it. It lights while the loop runs. |
| REC | Arms recording. It lights while armed. |
| OCT− · OCT+ | The octave, from −2 to +2. In the EDIT menu, back and in. |
| SAVE | Saves the scene. It lights while there is something to save. |
| MASTER | The volume of the whole output. |

### The EDIT menu

EDIT is a tree, and the second line of the header always says where you are (for example EDIT > SOUND > FILTER).

| Part | What is inside |
| --- | --- |
| PRESET | The list of the instrument's presets. SELECT scrolls it, and K1 chooses the engine type. |
| SOUND | A list: the engine's own pages, FILTER, KEY, AMP ENV, FLT ENV and LFO. |
| EFFECTS | A list: DRIVE, MOD, DELAY and REVERB. |
| OUTPUT | LEVEL, PAN, TRANS and VOICES. |

**SELECT** moves the highlight in the menu and the lists. **EDIT** or **OCT+** goes in, **OCT−** comes back, and **HOME** leaves for the decks. On a page of knobs the four knobs change the values and SELECT picks the channel again.

The shortcut buttons (ENV, LFO, FX, SEQ, SEL, ARP, GLO) go straight to pages as live controls and leave the menu.

![The EDIT menu](img/menu.png "EDIT: what to edit")

![The SOUND list](img/sound.png "SOUND: a list of pages")

![An FM engine's first page](img/engine.png "A page of knobs")

![The preset list](img/presets.png "PRESET: the engine's presets")

---

## 6. Sounds

Each channel has one of seven engines, and each engine has pages of knobs in the INSTRUMENT part of **EDIT**. The filter (a state-variable filter with low-pass, band-pass and high-pass), the two envelopes and the LFO are the same on every engine.

| Engine | What it is | Its knobs |
| --- | --- | --- |
| SUB | Subtractive: two oscillators and a sub, then the filter. | WAVE1, WAVE2, DETUNE, MIX, SUB, PW |
| FM | Four operators, sixteen algorithms, with feedback. | ALGO, FEEDBK, RATIO1 to 4, LEVEL1 to 4, IDX ENV |
| WT | Wavetable: sixteen tables of eight frames, which POS and SCAN move through. | TABLE, POS, SCAN, DETUNE, MIX, OCT2, SUB |
| ADD | Additive: sixteen harmonics. | H1 to H16, BRIGHT, SPREAD |
| WS | Wave-shaping: sine, triangle and saw into a shaper. | SINE, TRI, SAW, DETUNE, SHAPE, DRIVE, BIAS, WET, ENV AMT |

Two more engines are made for the low end and for drums:

| Engine | What it is | Its knobs |
| --- | --- | --- |
| BASS | A sub sine under a shaped oscillator, with a pitch punch at the start and a growl. | SUB, WAVE, PW, DETUNE, MIX, BITE, GROWL, PUNCH, PDECAY |
| DRUMS | 808 and 909 style drums made from noise and tuned oscillators. | KIT, SOUND, MAP, TUNE, DECAY, TONE, SNAP, DRIVE |

With MAP on KEYS each key is a different drum (C kick, C♯ rim, D snare, D♯ clap, E tom, F hat, G♯ open hat), so one channel plays a whole kit. With MAP on SINGLE the channel plays the SOUND you choose, tuned by the key. A step holds one note, so a drum channel plays one drum on each step.

There are 60 presets across the seven engines, including basses (DEEP SUB, MOOG BASS, REESE, GROWL BASS and more), drums (808 and 909 kicks, snares, claps, hats, toms, a rim shot, a cowbell, and a kit of each), extra FM sounds (CLAV, BRASS, MARIMBA, STAB, ORGAN) and extra wavetable sounds (SQUARE PAD, FM TONE, STRING PLUCK, RESO SWEEP, METAL HIT, DIGITAL LEAD, GROWL LEAD, MORPH PAD). FM has sixteen algorithms and the wavetable engine sixteen tables.

![An FM electric piano on channel 2, on the first page of its knobs](img/engine.png "An engine's page")

![The filter page](img/filter.png "FILTER: CUTOFF, RESO, FENV and the filter type")

![The amplitude envelope](img/envelope.png "ENV: attack, decay, sustain, release")

---

## 7. Patterns, scales and chords

Each channel holds four patterns, A to D, of up to 32 steps. One of them plays at a time, and you pick it. There is no chaining and no song: a scene is one loop. A **sequence** is the notes of one channel's pattern; the **scene** is the four instruments with all their effects.

On the **notes page** (SEQ), the white keys along the bottom are the steps 1 to 16, and each key is lit where its step has a note. The playhead flips its key as the loop runs.

- **Tap** a step key to select it. An empty step gets a note (the last one you used); a step that has one is only selected, however often you tap it, and keeps its note, velocity and gate.
- **Hold** a step key and play any key: that is the step's note. Hold it and press **OCT−** to clear the step. (The NOTE knob turned down to a dash clears it too.)
- With **REC** armed the white keys play and record as normal.

K1 sets the selected step's note, K2 its velocity, K3 its gate in quarters of a step, and K4 moves the cursor.

The **pattern page** (SEQ again) shows all four channels' patterns. K1 picks the pattern A to D, K2 sets its length from 1 to 32, K3 chooses the page of steps (17 to 32), and K4 clears the pattern (up) or copies the one before it over it (down). Each asks twice: the first turn shows what it is about to do, and a second turn within three seconds does it.

The **lock page** (SEQ a third time) gives a step a **parameter lock**: K1 chooses the parameter and K2 its value. The locked parameter takes that value for the length of the step, then the patch's own value comes back. K3 and K4 are the pattern and its length.

![The pattern page](img/sequencer.png "The pattern page")

![A parameter lock on the step](img/lock.png "The lock page")

The **scale lock** (SEL) pulls every note you play or record into the scale and root you choose: major, minor, dorian, pentatonic major, pentatonic minor or blues. With the scale off, every note plays as it is.

**Chord mode** (ARP) plays a chord for each note: a triad, a seventh, a suspended chord, a power chord or an octave. It applies to the keys and to the pattern, and the chord follows the scale.

![The scale page](img/scale.png "SEL: the scale and its root")

The loop is 1, 2 or 4 bars of 16 steps, counted in whole samples, so it is the same length on every pass at any tempo. The first step of the loop plays the moment you press PLAY.

---

## 8. Effects

Every channel has the same chain, in this order: drive, modulation, delay and reverb. **FX** opens the first page and steps through the four. Each effect has its own page and a type. A mix of 0 is off, and the defaults leave the sound untouched.

| Page | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| DRIVE | TYPE (soft, hard, fold, crush) | DRIVE | TONE | MIX |
| MOD | TYPE (off, chorus, flanger, phaser, tremolo) | RATE | DEPTH | MIX |
| DELAY | TIME (1/16T, 1/16, 1/8T, dotted 1/16, 1/8, dotted 1/8, 1/4) | FEEDBK | TONE | MIX |
| REVERB | TYPE (room, hall, plate, space) | SIZE | DAMP | MIX |

The delay is **tempo-synced**, with triplet and dotted times. The effects keep their sound at the end of the loop, so a tail rings on over the start of the next pass. See the next section.

![The drive page](img/fx-drive.png "FX: drive")

![The modulation page](img/fx-mod.png "FX: chorus, flanger, phaser and tremolo")

![The delay page](img/fx-delay.png "FX: delay")

![The reverb page](img/fx-reverb.png "FX: reverb")

---

## 9. Printing to the MPC

Over USB the FM-1 is a sound card, and the MPC records its stereo output. **PRINT** is on the GLO page:

| PRINT | What you hear |
| --- | --- |
| OFF | The mix, and the loop starts at once. |
| MIX | The mix. |
| STEM 1 to 4 | One channel only, with its own effects, level and pan. Printing four stems gives four files that add up to the mix. |

With PRINT on, the first pass of the loop is silent. It is a **pre-roll**: the notes play, the effects fill up with their tails, and the header says PRE-ROLL. From the second pass the output is heard, and what it plays has the reverb and delay tails of the loop's end folded onto its start, so the printed loop repeats with no click. Start the MPC recording when the pre-roll ends, or earlier and trim: the pass is exactly the same length every time.

To record, select the MPC's input as the FM-1's USB audio, press PLAY, wait for PRE-ROLL to end, and record one pass (or two or four). Record-on-sound is done on the MPC's side.

![Pre-roll with PRINT on MIX](img/preroll.png "PRE-ROLL: the first pass is silent")

![The scene page](img/scene.png "GLO: tempo, loop, print and Bluetooth")

---

## 10. Saving

There are **19 factory scenes**, grouped by genre, and **16 places of your own**. On the scene page (GLO), **K1** moves through them all, with your own places last, **PRESET** jumps to the next genre, **K2** chooses the place to save to, **K3** sets the tempo and **K4** the loop length.

**SAVE** keeps the whole scene in the place chosen by SAVE TO: every channel's engine, patch, effects, level, pan, mute, transpose and voice cap, the patterns, the tempo, the loop length, the scale, the chords, the print mode, the octave and whether Bluetooth is on. SAVE stays lit while there are changes to save. An empty place is a blank scene with four starting instruments, ready for notes.

If you move to another scene with changes unsaved, the first turn warns you (UNSAVED, TURN AGAIN) and a second turn within three seconds goes. The factory scenes are never overwritten: edit one, then save it into a place of your own.

The FM-1 starts with the scene you last used.

![The scene list](img/scenes.png "GLO: the scenes")

---

## 11. MIDI and audio

MIDI comes in over USB, Bluetooth and the TRS jack. MIDI channels 1 to 4 play channels 1 to 4. Notes on any other channel play the selected channel. The keys send notes, with their velocity, out over USB and Bluetooth, on the selected channel's MIDI channel.

Over Bluetooth, LOOPCAST shows up as "FM-1". On a Mac, open Audio MIDI Setup, choose Window > Show MIDI Studio, click the Bluetooth button, then click Connect next to FM-1. On an iPad or iPhone, connect from a music app's Bluetooth MIDI settings. To switch Bluetooth off, turn K4 on the GLO page. Press SAVE to keep it that way.

LOOPCAST does not follow the MPC's clock yet. The tempo is its own, set under GLO.

The keys sense how hard you play them. The 20 lowest keys (F3 to C5) give velocity and pressure. The top seven give velocity only.

Over the USB cable, the FM-1 is also a sound card: your computer or the MPC can record what it plays from an input named "LOOPCAST FM-1".

---

## 12. When it runs hot

Each core's load is in the header, as average and peak in per cent of the time it has for each block of sound. If the peak goes near 100, you hear crackles. The heaviest things are the additive engine, many voices, and chords on a channel with a high cap. Turn VOICES down for that channel, take the chord off, or move the sound to an engine that costs less.

The emulator's numbers are lower than a real FM-1's. Watch the readout on the device, and tell the maker what you see.

---

## 13. Troubleshooting

If you hear no sound, turn MASTER up, check the channel isn't muted (the tonearm is lifted and the deck says MUTE), and check PRINT: with it on, the first pass is silent on purpose.

If the loop doesn't start, press PLAY. It lights while the loop runs.

If the installer doesn't find the FM-1, use Chrome or Edge, and allow MIDI when the browser asks. Close any other programs that use the FM-1's MIDI port.

If the FM-1 doesn't start after an install, it starts in SAFE MODE after two failed starts. There's no sound, but USB works, so the web installer can reach it. Install again, or put the stock firmware back from the same page. Press PLAY to try starting the firmware again. If even safe mode fails twice, the FM-1 drops into the chip's own update mode.

To put the FM-1 in update mode, hold REC while you switch it on. If you installed m-bootloader with the web installer, the installer can reach the FM-1 from there, and holding PLAY instead opens m-bootloader's recovery menu. Without m-bootloader, REC starts the chip's own update mode, which only the rescue can reach. For details, see felucca-bsp's `tools/fm1_rescue.sh`.
