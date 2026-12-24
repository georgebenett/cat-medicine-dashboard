#pragma once
/* Snow on a button or panel, without LVGL so `make test` can check it. Pixels, seconds.
 *
 * A pile is the snow depth over each 2px column of the top edge. It
 * settles as real snow does: where the surface is steeper than the angle of
 * repose the excess moves downhill, and what reaches the end falls off. On a
 * pill the rounded ends are too steep to hold any. Volume is conserved. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define COL     2
#define REPOSE  (COL * 0.40f)      /* tan 22 degrees: fresh snow would hold 40, but these
                                    * flakes are huge for the button and it came out spiky */
#define GRAVITY 1500.0f            /* true scale would be 40 times this: too fast to see */

typedef struct {
    int    n;                      /* columns */
    float *h, *top;                /* depth, and how far the bare edge has curved down */
    float  off[2];                 /* slid off the left and right end, px^2 */
    int    lo, hi;                 /* columns that look different since the caller reset them */
} pile_t;

static inline int pile_init(pile_t *p, int w, int hgt, int radius)
{
    int r = radius < w / 2 ? radius : w / 2;
    if (r > hgt / 2) r = hgt / 2;
    free(p->h);
    memset(p, 0, sizeof *p);
    if (w < COL || !(p->h = calloc(2 * (w / COL), sizeof(float)))) return -1;
    p->n = w / COL;
    p->top = p->h + p->n;
    p->lo = p->n;
    p->hi = -1;
    for (int i = 0; i < p->n; i++) {
        float x = (i + 0.5f) * COL, dx = r - (x < w - x ? x : w - x);
        p->top[i] = dx > 0 ? r - sqrtf((float)r * r - dx * dx) : 0;
    }
    return 0;
}

static inline float pile_volume(const pile_t *p)
{
    float v = 0;
    for (int i = 0; i < p->n; i++) v += p->h[i] * COL;
    return v;
}

static inline int pile_px(const pile_t *p, int i) { return (int)(p->h[i] + 0.5f); }
static inline void pile_change(pile_t *p, int i, float dh)
{
    int was = pile_px(p, i);
    p->h[i] += dh;
    if (pile_px(p, i) == was) return;
    if (i < p->lo) p->lo = i;
    if (i > p->hi) p->hi = i;
}

/* A clump of this volume lands: a mound about as wide as the clump. */
static inline void pile_add(pile_t *p, int i, float vol, int width)
{
    int half = width / COL / 2, n = 0;
    for (int k = i - half; k <= i + half; k++) n += k >= 0 && k < p->n;
    for (int k = i - half; n && k <= i + half; k++)
        if (k >= 0 && k < p->n) pile_change(p, k, vol / COL / n);
}

/* One pass; 1 while anything still slides. */
static inline int pile_settle(pile_t *p)
{
    int moved = 0;
    for (int i = 0; i + 1 < p->n; i++) {
        float d = (p->h[i] - p->top[i]) - (p->h[i + 1] - p->top[i + 1]);
        int from = d > 0 ? i : i + 1, to = d > 0 ? i + 1 : i;
        float move = (fabsf(d) - REPOSE) / 2;
        if (move > p->h[from]) move = p->h[from];
        if (move < 0.02f) continue;
        pile_change(p, from, -move);
        pile_change(p, to, move);
        moved = 1;
    }
    for (int s = 0; s < 2 && p->n; s++) {
        int e = s ? p->n - 1 : 0;
        if (p->h[e] < 0.02f) continue;
        p->off[s] += p->h[e] * COL;
        pile_change(p, e, -p->h[e]);
        moved = 1;
    }
    return moved;
}

/* Falling with quadratic drag: small clumps float down, big ones drop. */
static inline void fall(float *vx, float *vy, float d, float dt)
{
    float vt = 220 + 55 * d, k = GRAVITY / (vt * vt), v = sqrtf(*vx * *vx + *vy * *vy);
    float drag = k * v * dt;
    if (drag > 0.9f) drag = 0.9f;
    *vx -= *vx * drag;
    *vy += GRAVITY * dt - *vy * drag;
}
