// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* Boot animation: the three motor phase currents flow, then become the three
 * slashes of the logo. Pure drawing. */
#pragma once
#include <stdint.h>

#define SPLASH_WAVE_SCALE 4 // the remote draws it at 172x83
#define SPLASH_WAVE_W (172 * SPLASH_WAVE_SCALE)
#define SPLASH_WAVE_H (83 * SPLASH_WAVE_SCALE) // covers the slashes, stops above the wordmark
#define SPLASH_WAVE_MS 3000
#define SPLASH_WAVE_START_MS 300 // the line appears, and the sound starts

/** Draw the frame at `ms` as RGB565. `cov` is scratch, one byte per pixel. */
void splash_wave_render(uint16_t *px, uint8_t *cov, int ms);
