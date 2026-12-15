/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* The core's maths: plain C99, no FM-1 and no OS, so it compiles for the device and natively for the host tests.
 * Single-precision floats only (the AC79 has no double FPU), no libm (its own sine and exponential), no allocation,
 * and the same output for the same input every time (randomness from a counter-based hash). */
#ifndef DSP_H
#define DSP_H

#include <stdint.h>

#define DSP_RATE 44100.0f            /* fm1-base renders at 44.1 kHz */

void dsp_init(void);                 /* fills the sine table: call once before any other core call */
float dsp_sin(float cycles);         /* sin(2 pi x), from a table: no libm */
float dsp_exp2(float x);             /* 2^x */
float dsp_mtof(float note);          /* MIDI note to Hz */
uint32_t dsp_rand(uint32_t seed, uint32_t id, uint32_t stream, uint32_t index);   /* stateless, counter-based */

#endif
