/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Graham Coulby */
/* Included first in each core unit (fm1.toml o2_include): the audio path runs from RAM, out of the flash cache's way. */
#include "plat.h"
#define HOT PLAT_RAM_CODE
#define FAR(fn) PLAT_FAR(fn)
