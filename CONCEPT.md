mvaveFM1 concept
15 Dec 2026 @Graham
Concept
mvaveFM1 is a four-channel loop synth that sits next to an MPC and exists to make melodic and harmonic samples. You build one scene, record it over USB audio into the MPC, then build the beat there.
It is not a beat machine and not a studio in a box. There is no song timeline or arranger. The scene is the whole project, in the spirit of a scene editor: set up a loop, make it sound good, print it.
Channels
Four channels, each fully independent. A channel has:
• One instrument: an engine plus all its parameters
• Its own effects chain
• Its own bank of patterns
• Its own level, pan and mute
Channels can play together for a mix print, or one at a time for stem prints. Because channels are independent, a stem pass of channel 2 sounds identical to channel 2 in the mix.
The firmware runs on both cores, with probably two instruments per core.
Engines
Each instrument is highly configurable and picks one engine. The engine list is the main scope risk, so each one should be done properly rather than all of them thinly.
Engine
What it covers
Typical sounds
FM
Multi-operator FM with selectable algorithms
Electric piano, bells, FM bass, a piano-ish patch
Wavetable
Scannable tables with morphing
Pads, evolving leads, textures
Subtractive
Oscillators, filter, envelopes, LFOs
Basses, leads, plucks, strings
Additive
Harmonic level control per partial
Organ, choirs, glassy keys
Wave shaping multi-osc
Several oscillators blended and run through a shaper
Raw tone mixes such as sine plus triangle, gritty basses, buzzy leads
The piano is accepted as FM-flavoured rather than a true piano.
Polyphony
Every channel is polyphonic, so chords and held pads work. The limit is a voice budget, not a design rule: how many voices the hardware can run depends on the engine, since additive and multi-oscillator patches cost far more per voice than a basic FM or subtractive patch.
Proposed approach:
• One voice pool per core, shared by the two channels on that core and allocated on demand
• A per-channel voice cap, so a pad cannot starve the bass
• Oldest-note stealing when the pool runs out
• A polyphony readout on screen, so the limit is visible before it causes dropped notes
The pool size is a firmware question to settle once the engines are costed on the real hardware.
Patterns and sequencing
Each channel holds multiple patterns, so a scene can carry variations such as A and B parts. Patterns are not chained into a song. You pick which pattern each channel plays, and the scene loops.
• Parameter locks per step, so short loops sound played rather than programmed
• Scale lock, so every note lands in key
• Chord mode, so one pad can trigger a full chord
• Several pattern variants per channel, chosen per scene
Recording to the MPC
Audio goes over USB, either as one mix pass or as four stem passes, one per channel. That is a limit of the connection and the design accepts it.
• Record on sound is handled on the MPC side, so the synth needs no trigger-record logic
• Loop tails wrap: reverb and delay tails from the end of the loop are folded onto the start, so the sample loops cleanly with no click and no dead tail
• Each pass records the scene looping, whether it is the full mix or a single channel
Out of scope and open questions
Out of scope: song timelines, pattern chaining, drum or beat programming, and sample playback.
Open questions:
[ ] Voice pool size, once each engine is costed on the hardware
[ ] How many patterns per channel
[ ] How many effects per channel, and which
[ ] Clock sync between the synth and the MPC
[ ] Which channels share a core, and whether effects run on the same core as their instrument