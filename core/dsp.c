/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
#include "dsp.h"

float dsp_sin_tab[DSP_TAB + 1];
static int sin_ready;

/* the table from a recurrence (no libm): a rotation by 2 pi / TAB, renormalised every step */
static void sin_fill(void)
{
    const float c = 0.99998117528260111f, s = 0.00613588464915447536f;   /* cos and sin of 2 pi / 1024 */
    float x = 1.0f, y = 0.0f;
    int i;
    for (i = 0; i <= DSP_TAB; i++) {
        float nx, m;
        dsp_sin_tab[i] = y;
        nx = x * c - y * s;
        y = x * s + y * c;
        x = nx;
        m = 1.5f - 0.5f * (x * x + y * y);   /* one Newton step towards length 1 */
        x *= m;
        y *= m;
    }
    sin_ready = 1;
}

void dsp_init(void)
{
    if (!sin_ready)
        sin_fill();
}
