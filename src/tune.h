#pragma once
/* What each player sets for their own Pong racket, and what the stick makes of
 * it. Without LVGL so `make test` can check it. Top speed is the same for all:
 * the leaderboard stays fair. */
#include <stdio.h>
#include <string.h>
enum { T_SENS, T_CURVE, T_DEAD, T_INERTIA, T_RUMBLE, N_TUNE };
typedef struct { int v[N_TUNE]; } tune_t;
static const struct { const char *key, *name, *unit, *hint; int lo, hi, step, def; } TUNES[N_TUNE] = {
    { "sensitivity", "Sensitivity", "%",   "Speed for the same tilt, up to the limit.", 40, 250,  5, 100 },
    { "curve",       "Curve",       "%",   "More: finer control near the middle.",                0, 100,  5,   0 },
    { "deadzone",    "Dead zone",   "%",   "How far the stick moves before the racket does.",     3,  40,  1,  12 },
    { "inertia",     "Inertia",     " ms", "Time to pick up speed, and to stop.",                 0, 250,  5,  35 },
    { "rumble",      "Rumble",      "%",   "How hard the controller shakes.",                     0, 100, 10, 100 },
};
static inline void tune_set(tune_t *t, int i, int v) { t->v[i] = v < TUNES[i].lo ? TUNES[i].lo : v > TUNES[i].hi ? TUNES[i].hi : v; }
static inline void tune_reset(tune_t *t) { for (int i = 0; i < N_TUNE; i++) t->v[i] = TUNES[i].def; }

/* Stick -1..1 to speed -1..1. A worn stick stops short of the end, so 90% is all of it. */
static inline float tune_out(const tune_t *t, float stick)
{
    float dead = t->v[T_DEAD] / 100.0f, c = t->v[T_CURVE] / 100.0f;
    float a = ((stick < 0 ? -stick : stick) - dead) / (0.9f - dead);
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    a = ((1 - c) * a + c * a * a * a) * t->v[T_SENS] / 100;
    if (a > 1) a = 1;
    return stick < 0 ? -a : a;
}
/* One "p1_inertia=35" a line; anything else is skipped, anything too big is cut. */
static inline void tune_line(tune_t t[2], const char *s)
{
    int p, v;
    char key[16];
    if (sscanf(s, "p%d_%15[a-z]=%d", &p, key, &v) != 3 || p < 1 || p > 2) return;
    for (int i = 0; i < N_TUNE; i++) if (!strcmp(key, TUNES[i].key)) tune_set(&t[p - 1], i, v);
}
