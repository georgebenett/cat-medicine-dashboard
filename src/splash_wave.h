// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* Boot animation: the three motor phase currents flow, then become the three
 * slashes of the logo. Pure drawing. */
#pragma once
#include <stdint.h>

#define SPLASH_WAVE_SCALE 4 // the remote draws it at 172x83
#define SPLASH_WAVE_W 1280 // edge to edge
#define SPLASH_WAVE_H (83 * SPLASH_WAVE_SCALE) // covers the slashes, stops above the wordmark
#define SPLASH_WAVE_MS 3000
#define SPLASH_WAVE_START_MS 300 // the line appears, and the sound starts

typedef struct { int x0, y0, x1, y1; } splash_box_t; // x1, y1 exclusive

/** Draw the frame at `ms` as RGB565. `cov` is scratch, one byte per pixel; both
 * start zeroed and stay the caller's between frames. Returns what changed. */
splash_box_t splash_wave_render(uint16_t *px, uint8_t *cov, int ms);
