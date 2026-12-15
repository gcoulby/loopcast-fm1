# LOOPCAST

LOOPCAST turns the M-VAVE FM-1 into a four-channel loop synth that sits next to an MPC. Build one looping scene with five engines, patterns, scale lock, chords and effects, print it over USB audio as a mix or four stems, and make the beat on the MPC. It makes melodic and harmonic samples, and nothing else.

![LOOPCAST's screen: four record decks with a ring of steps each, and the knobs for the channel](manual/img/playing.png "LOOPCAST on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

- [Try it in the browser](emu/). Play it right here, with sound. It runs the same code as the FM-1, so you don't
  need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB. M-Flasher works too: the manual's first section has the steps.
- The [Manual](manual/) is a tutorial: your first loop, the engines, patterns, effects and printing to an MPC.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- The [Source](https://github.com/gcoulby/loopcast-fm1) is under MPL-2.0. It's built on fm1-base and
  felucca-bsp, which come from Felucca by Leo Kuroshita, Hügelton Instruments.

M-VAVE and FM-1 are trademarks of their owners. LOOPCAST is not affiliated with M-VAVE.
