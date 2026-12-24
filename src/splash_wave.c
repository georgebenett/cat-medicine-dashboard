// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* The Dual Pro's boot animation (gb_remote_dual_pro splash_wave.c), scaled up
 * for this panel: three phase currents flow, then become the logo's slashes. */
#include "splash_wave.h"
#include <math.h>
#include <string.h>

#define PI 3.14159265f
#define SEGMENTS 80
#define SUBROWS 4 // vertical antialiasing

#define FLOW_START_MS SPLASH_WAVE_START_MS
#define SPLIT_MS 650 // one line until here, then three phases
#define MORPH_START_MS 1200
#define MORPH_MS (SPLASH_WAVE_MS - MORPH_START_MS)

#define PX ((float)SPLASH_WAVE_SCALE) // the remote's pixel, on this panel
#define WAVE_Y (41.0f * PX)
#define WAVE_AMP (25.0f * PX)
#define WAVE_HALF_WIDTH (0.75f * PX)
#define WAVE_K (2.2f * PI / (172 * PX)) // the remote's wavelength: two waves across this panel

/* The slashes in gb_engineering.png, relative to this image. */
#define SLASH_X (SPLASH_WAVE_W / 2 - 21.35f * PX) // bottom centre of the first one
#define SLASH_PITCH (14.25f * PX)
#define SLASH_BOTTOM (73.0f * PX)
#define SLASH_LEAN (14.25f * PX)
#define SLASH_HEIGHT (34.2f * PX)
#define SLASH_HALF_WIDTH (5.7f * PX)

typedef struct { float x, y; } pt_t;

static const splash_box_t EMPTY = {SPLASH_WAVE_W, SPLASH_WAVE_H, 0, 0};
static splash_box_t drawn = {SPLASH_WAVE_W, SPLASH_WAVE_H, 0, 0}; // this frame so far

static float clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }

/** CSS-style cubic-bezier(x1, y1, x2, y2), clamped to 0..1. */
static float bezier(float t, float x1, float y1, float x2, float y2) {
  if (t <= 0) return 0;
  if (t >= 1) return 1;
  float lo = 0, hi = 1, u = t;
  for (int i = 0; i < 14; i++) {
    float v = 1 - u;
    if (3 * v * v * u * x1 + 3 * v * u * u * x2 + u * u * u < t) lo = u;
    else hi = u;
    u = (lo + hi) / 2;
  }
  float v = 1 - u;
  return 3 * v * v * u * y1 + 3 * v * u * u * y2 + u * u * u;
}

/** Soft start, quick middle, long settle. */
static float ease(float t) { return bezier(t, 0.6f, 0.0f, 0.25f, 1.0f); }

/** Wave phase: speeds up from rest, then eases to a stop during the morph. */
static float flow(float ms) {
  float t = fmaxf(ms - FLOW_START_MS, 0) / 1000;
  float t0 = (MORPH_START_MS - FLOW_START_MS) / 1000.0f;
  if (t <= t0) return 2 * PI * 0.62f * t * t;
  float dur = MORPH_MS / 1000.0f, u = clamp01((t - t0) / dur);
  return 2 * PI * 0.62f * (t0 * t0 + 2 * t0 * dur * (u - u * u / 2));
}

/** Add one ribbon segment's coverage; neighbours sum without a seam. */
static void add_quad(uint8_t *cov, const pt_t q[4]) {
  float top = q[0].y, bottom = q[0].y;
  for (int i = 1; i < 4; i++) {
    top = fminf(top, q[i].y);
    bottom = fmaxf(bottom, q[i].y);
  }
  int s0 = (int)ceilf(fmaxf(top, 0) * SUBROWS - 0.5f);
  int s1 = (int)ceilf(fminf(bottom, SPLASH_WAVE_H) * SUBROWS - 0.5f);
  for (int s = s0; s < s1; s++) {
    float y = (s + 0.5f) / SUBROWS, l = SPLASH_WAVE_W, r = 0;
    for (int i = 0; i < 4; i++) {
      pt_t a = q[i], b = q[(i + 1) % 4];
      if ((a.y <= y) == (b.y <= y)) continue;
      float x = a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
      l = fminf(l, x);
      r = fmaxf(r, x);
    }
    l = fmaxf(l, 0);
    r = fminf(r, SPLASH_WAVE_W);
    if (l >= r) continue;
    int row_y = s / SUBROWS;
    if ((int)l < drawn.x0) drawn.x0 = (int)l;
    if ((int)ceilf(r) > drawn.x1) drawn.x1 = (int)ceilf(r);
    if (row_y < drawn.y0) drawn.y0 = row_y;
    if (row_y >= drawn.y1) drawn.y1 = row_y + 1;
    uint8_t *row = cov + row_y * SPLASH_WAVE_W;
    for (int x = (int)l; x < r; x++) {
      float part = fminf(r, x + 1) - fmaxf(l, x);
      int v = row[x] + (int)(part * (256.0f / SUBROWS) + 0.5f);
      row[x] = v > 255 ? 255 : v;
    }
  }
}

/** Paint the coverage in one colour and clear it for the next ribbon. */
static void blend(uint16_t *px, uint8_t *cov, const float rgb[3]) {
  for (int y = drawn.y0; y < drawn.y1; y++)
  for (int i = y * SPLASH_WAVE_W + drawn.x0; i < y * SPLASH_WAVE_W + drawn.x1; i++) {
    if (!cov[i]) continue;
    float a = cov[i] / 255.0f, b = 1 - a;
    int r = (px[i] >> 11) * b + rgb[0] * 31 * a + 0.5f;
    int g = ((px[i] >> 5) & 63) * b + rgb[1] * 63 * a + 0.5f;
    int bl = (px[i] & 31) * b + rgb[2] * 31 * a + 0.5f;
    px[i] = r << 11 | g << 5 | bl;
    cov[i] = 0;
  }
}

splash_box_t splash_wave_render(uint16_t *px, uint8_t *cov, int ms) {
  static const float orange[3] = {1.0f, 0.384f, 0.122f};
  static const float start[3][3] = {
      {0.59f, 0.23f, 0.07f}, {1.0f, 0.384f, 0.122f}, {1, 0.98f, 0.95f}};

  float t = (float)(ms - MORPH_START_MS) / MORPH_MS;
  float move = ease(t);
  float thick = ease((t - 0.2f) / 0.8f);
  float intro = clamp01((ms - FLOW_START_MS) / 200.0f);
  /* The ripple dies faster than the wave shrinks, or it would crumple. */
  float calm = WAVE_AMP * powf(1 - move, 2.2f);
  float draw = ease((ms - FLOW_START_MS) / 650.0f);
  float half = WAVE_HALF_WIDTH +
               (SLASH_HALF_WIDTH - WAVE_HALF_WIDTH) * thick * thick;
  float span = (1 - move) * (SPLASH_WAVE_W + 12 * PX) + move * SLASH_LEAN;
  float phase = flow(ms);

  splash_box_t was = drawn;
  for (int y = was.y0; y < was.y1; y++)
    memset(px + y * SPLASH_WAVE_W + was.x0, 0, (was.x1 - was.x0) * sizeof(*px));
  drawn = EMPTY;
  if (intro <= 0) return was;
  for (int i = 0; i < 3; i++) {
    pt_t l0 = {0}, r0 = {0};
    for (int k = 0; k <= SEGMENTS; k++) {
      float u = (float)k / SEGMENTS;
      float x = SPLASH_WAVE_W / 2.0f + (SPLASH_WAVE_W + 12 * PX) * (u - 0.5f) * draw;
      /* The split spreads from the centre outwards. */
      float amp = calm * bezier((ms - SPLIT_MS - fabsf(x - SPLASH_WAVE_W / 2.0f) *
                                 600 / SPLASH_WAVE_W) / 600, 0.5f, 0, 0.2f, 1);
      float a = x * WAVE_K - phase - i * 2 * PI / 3;
      float slope = (amp * cosf(a) * WAVE_K * (SPLASH_WAVE_W + 12 * PX) -
                     move * SLASH_HEIGHT) / span;
      float cx = x + (SLASH_X + i * SLASH_PITCH + SLASH_LEAN * u - x) * move;
      float cy = WAVE_Y + (SLASH_BOTTOM - SLASH_HEIGHT * u - WAVE_Y) * move +
                 amp * sinf(a);
      /* Edges turn from square to the wave to the slash's level cut. */
      float turn = atan2f(1, -slope) * (1 - thick * thick * thick);
      float dx = half * cosf(turn), dy = half * sinf(turn);
      pt_t l = {cx + dx, cy + dy}, r = {cx - dx, cy - dy};
      if (k) add_quad(cov, (pt_t[]){l0, l, r, r0});
      l0 = l;
      r0 = r;
    }
    float rgb[3];
    for (int c = 0; c < 3; c++)
      rgb[c] = (start[i][c] + (orange[c] - start[i][c]) * move) * intro;
    blend(px, cov, rgb);
  }
  return (splash_box_t){was.x0 < drawn.x0 ? was.x0 : drawn.x0, was.y0 < drawn.y0 ? was.y0 : drawn.y0,
                        was.x1 > drawn.x1 ? was.x1 : drawn.x1, was.y1 > drawn.y1 ? was.y1 : drawn.y1};
}
