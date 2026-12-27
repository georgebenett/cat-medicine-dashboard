#pragma once
/* The games' instrument: sound effects, and a backing track that plays itself
 * and grows with the rally. No audio device here: `make test` listens to it.
 *
 * Everything is a part_t: one oscillator, a pitch slide, a loudness envelope
 * and a low-pass filter. An effect is a few of them at once, a drum is one or two.
 * Music and effects are both in A minor, so a hit is always in tune. */
#include "sound.h"
#include <math.h>
#include <stdint.h>
#include <string.h>
#define S_RATE   44100
#define S_FRAMES 441                     /* 10 ms */
#define S_VOICES 48
#define S_TICK   21                      /* samples between updates of pitch, loudness and filter */

enum { SINE, SAW, PULSE, NOISE };
typedef struct {
    short at;                            /* ms after the start */
    char  osc;
    float f0, f1, slide;                 /* Hz; slides to f1, most of the way in `slide` ms */
    float up, hold, down;                /* ms: rise, stay, die away */
    float vol, c0, c1, close;            /* low-pass, from c0 to c1 Hz in `close` ms */
    float wet;                           /* into the reverb */
} part_t;

#define PARTS 9
static const part_t FX[N_SOUNDS][PARTS] = {
    /* a racket: the knock, the string, the click */
    [S_HIT]   = { { 0, SINE, 880, 440, 12, 0.5, 5, 45, 0.75, 9000, 9000, 1, 0.15 }, { 0, PULSE, 440, 440, 1, 1, 10, 70, 0.22, 5000, 700, 40, 0.3 },
                  { 0, NOISE, 1, 1, 1, 0.3, 2, 9, 0.5, 8000, 3000, 8, 0.1 } },
    [S_WALL]  = { { 0, SINE, 420, 210, 15, 0.5, 2, 35, 0.4, 4000, 4000, 1, 0.3 }, { 0, NOISE, 1, 1, 1, 0.3, 1, 8, 0.18, 2500, 800, 10, 0.3 } },
    /* crack, boom, and a tail that tears away */
    [S_SMASH] = { { 0, NOISE, 1, 1, 1, 0.3, 12, 60, 0.9, 12000, 1500, 60, 0.5 }, { 0, SINE, 700, 70, 28, 0.5, 40, 130, 1.0, 9000, 9000, 1, 0.2 },
                  { 0, SAW, 1760, 220, 90, 1, 40, 160, 0.4, 9000, 500, 130, 0.6 }, { 0, SAW, 1318, 165, 90, 1, 40, 160, 0.3, 9000, 500, 130, 0.6 } },
    [S_SUPER] = { { 0, NOISE, 1, 1, 1, 0.3, 60, 260, 1.0, 14000, 600, 260, 0.8 }, { 0, SINE, 900, 48, 60, 0.5, 160, 320, 1.3, 9000, 9000, 1, 0.3 },
                  { 0, SAW, 3520, 110, 200, 1, 150, 350, 0.5, 12000, 400, 350, 0.8 }, { 0, SAW, 2637, 82, 210, 1, 150, 350, 0.45, 12000, 400, 350, 0.8 },
                  { 170, NOISE, 1, 1, 1, 90, 1, 350, 0.35, 600, 7000, 200, 0.9 } },
    [S_SAVE]  = { { 0, SINE, 990, 660, 12, 0.5, 5, 60, 0.8, 9000, 9000, 1, 0.3 }, { 0, NOISE, 1, 1, 1, 0.3, 5, 25, 0.6, 9000, 2000, 20, 0.3 },
                  { 0, SAW, 659, 659, 1, 2, 40, 120, 0.3, 6000, 900, 100, 0.6 }, { 70, SAW, 880, 880, 1, 2, 40, 200, 0.35, 7000, 900, 150, 0.7 } },
    [S_READY] = { { 0, PULSE, 440, 440, 1, 2, 40, 70, 0.3, 6000, 1500, 80, 0.5 }, { 60, PULSE, 523, 523, 1, 2, 40, 70, 0.3, 6000, 1500, 80, 0.5 },
                  { 120, PULSE, 659, 659, 1, 2, 40, 70, 0.3, 7000, 1500, 80, 0.5 }, { 180, SAW, 880, 880, 1, 2, 120, 300, 0.35, 9000, 1200, 300, 0.8 },
                  { 180, SAW, 1318, 1318, 1, 2, 120, 300, 0.25, 9000, 1200, 300, 0.8 }, { 0, NOISE, 1, 1, 1, 180, 5, 60, 0.25, 800, 9000, 150, 0.5 } },
    [S_ORB]   = { { 0, SINE, 880, 880, 1, 1, 20, 130, 0.45, 9000, 9000, 1, 0.8 }, { 55, SINE, 1318, 1318, 1, 1, 20, 130, 0.45, 9000, 9000, 1, 0.8 },
                  { 110, SINE, 1760, 1760, 1, 1, 20, 160, 0.4, 9000, 9000, 1, 0.8 }, { 165, SINE, 2637, 2637, 1, 1, 20, 300, 0.35, 9000, 9000, 1, 0.9 } },
    [S_BLOCK] = { { 0, SINE, 330, 130, 25, 0.5, 30, 120, 1.0, 9000, 9000, 1, 0.4 }, { 0, PULSE, 587, 580, 1, 0.5, 20, 240, 0.25, 7000, 1200, 200, 0.7 },
                  { 0, PULSE, 831, 822, 1, 0.5, 20, 200, 0.2, 7000, 1200, 200, 0.7 }, { 0, NOISE, 1, 1, 1, 0.3, 5, 30, 0.5, 9000, 2000, 20, 0.4 } },
    /* a horn section, and a crowd */
    [S_GOAL]  = { { 0, SINE, 300, 45, 45, 0.5, 90, 260, 1.2, 9000, 9000, 1, 0.3 }, { 0, SAW, 440, 440, 1, 6, 260, 220, 0.35, 5000, 900, 350, 0.6 },
                  { 0, SAW, 554, 554, 1, 6, 260, 220, 0.3, 5000, 900, 350, 0.6 }, { 0, SAW, 659, 659, 1, 6, 260, 220, 0.3, 5000, 900, 350, 0.6 },
                  { 0, SAW, 883, 883, 1, 6, 260, 220, 0.25, 5000, 900, 350, 0.6 }, { 40, NOISE, 1, 1, 1, 160, 400, 420, 0.4, 900, 2600, 300, 0.9 },
                  { 0, NOISE, 1, 1, 1, 0.3, 10, 120, 0.5, 12000, 2000, 100, 0.6 } },
    [S_COUNT] = { { 0, PULSE, 440, 440, 1, 1, 50, 60, 0.35, 5000, 1200, 80, 0.4 }, { 0, SINE, 220, 110, 20, 0.5, 20, 70, 0.8, 9000, 9000, 1, 0.2 } },
    [S_GO]    = { { 0, SAW, 880, 880, 1, 2, 160, 200, 0.35, 9000, 1200, 250, 0.7 }, { 0, SAW, 1318, 1318, 1, 2, 160, 200, 0.25, 9000, 1200, 250, 0.7 },
                  { 0, SINE, 500, 55, 35, 0.5, 60, 160, 1.0, 9000, 9000, 1, 0.3 }, { 0, NOISE, 1, 1, 1, 0.3, 20, 250, 0.4, 14000, 4000, 200, 0.7 } },
    [S_WIN]   = { { 0, SAW, 523, 523, 1, 3, 90, 60, 0.35, 7000, 1500, 100, 0.6 }, { 130, SAW, 523, 523, 1, 3, 90, 60, 0.35, 7000, 1500, 100, 0.6 },
                  { 260, SAW, 659, 659, 1, 3, 90, 60, 0.35, 7000, 1500, 100, 0.6 }, { 390, SAW, 784, 784, 1, 3, 230, 80, 0.4, 8000, 1500, 200, 0.6 },
                  { 650, SAW, 659, 659, 1, 3, 90, 60, 0.35, 7000, 1500, 100, 0.6 }, { 780, SAW, 1047, 1047, 1, 3, 600, 400, 0.38, 9000, 1200, 700, 0.8 },
                  { 780, SAW, 784, 784, 1, 3, 600, 400, 0.3, 9000, 1200, 700, 0.8 }, { 780, SAW, 659, 659, 1, 3, 600, 400, 0.3, 9000, 1200, 700, 0.8 },
                  { 780, NOISE, 1, 1, 1, 120, 700, 700, 0.4, 1200, 2800, 300, 0.9 } },
    [S_LOSE]  = { { 0, SAW, 440, 440, 1, 5, 180, 90, 0.35, 3000, 700, 200, 0.6 }, { 260, SAW, 392, 392, 1, 5, 180, 90, 0.35, 3000, 700, 200, 0.6 },
                  { 520, SAW, 349, 349, 1, 5, 180, 90, 0.35, 3000, 700, 200, 0.6 }, { 780, SAW, 330, 311, 300, 5, 600, 350, 0.4, 3000, 400, 600, 0.8 },
                  { 780, SAW, 262, 247, 300, 5, 600, 350, 0.3, 3000, 400, 600, 0.8 }, { 780, SINE, 165, 110, 200, 2, 400, 300, 0.7, 9000, 9000, 1, 0.3 } },
    [S_HELLO] = { { 0, SINE, 659, 659, 1, 2, 60, 200, 0.5, 9000, 9000, 1, 0.8 }, { 130, SINE, 988, 988, 1, 2, 80, 350, 0.5, 9000, 9000, 1, 0.8 },
                  { 130, SAW, 494, 494, 1, 10, 80, 300, 0.12, 3000, 700, 200, 0.8 } },
};
/* The drums. */
static const part_t KICK = { 0, SINE, 420, 52, 14, 0.5, 45, 70, 1.0, 9000, 9000, 1, 0.03 }, CLICK = { 0, NOISE, 1, 1, 1, 0.2, 1, 6, 0.25, 5000, 2000, 5, 0 },
    CLAP = { 0, NOISE, 1, 1, 1, 0.5, 14, 55, 0.42, 7000, 2200, 40, 0.35 }, BODY = { 0, SINE, 330, 190, 15, 0.5, 5, 50, 0.35, 9000, 9000, 1, 0.15 },
    HAT = { 0, NOISE, 1, 1, 1, 0.2, 2, 14, 0.16, 16000, 12000, 20, 0.02 }, OPEN = { 0, NOISE, 1, 1, 1, 0.5, 25, 55, 0.17, 16000, 11000, 60, 0.08 };

typedef struct {
    const part_t *k;                     /* what it plays; NULL = free */
    part_t own;                          /* a copy, for notes made on the fly */
    int   wait, t;                       /* samples until it starts; since */
    float l, r, pitch, phase, phase2, lo, band, vol;
    int   music;
} voice_t;

typedef struct {
    voice_t v[S_VOICES];
    float   comb[4][1700], low[4], ap[2][600];
    int     ci[4], ai[2];
    float   duck, music;                 /* the track makes room; and its volume, which fades */
    int     level, step, left, rest;     /* -1 = no track; 16ths played; samples to the next; steps to stay silent */
    int     late;                        /* where in this block the current 16th falls */
    float   bpm;
    unsigned rnd;
} synth_t;

static inline void synth_init(synth_t *s) { memset(s, 0, sizeof *s); s->level = -1; s->bpm = 112; s->rnd = 1; }

static inline void synth_part(synth_t *s, const part_t *k, float pan, float pitch, float vol, int late, int music)
{
    voice_t *v = NULL;
    for (int i = 0; i < S_VOICES && !v; i++) if (!s->v[i].k) v = &s->v[i];
    for (int i = 0, old = -1; i < S_VOICES && !v; i++)       /* full: the oldest note of the track gives way */
        if (i == S_VOICES - 1 || (s->v[i].music && s->v[i].t > S_RATE / 5 && s->v[i].t > old)) v = &s->v[i];
    memset(v, 0, sizeof *v);
    v->own = *k;
    v->k = &v->own;
    v->wait = k->at * (S_RATE / 1000) + late;
    v->l = pan > 0 ? 1 - pan : 1;
    v->r = pan < 0 ? 1 + pan : 1;
    v->pitch = pitch;
    v->vol = vol;
    v->music = music;
}
static inline void synth_fx(synth_t *s, int id, float pan, float pitch)
{
    for (int i = 0; i < PARTS && FX[id][i].vol > 0; i++) synth_part(s, &FX[id][i], pan, pitch, 1, 0, 0);
    if (id == S_SMASH || id == S_BLOCK || id == S_SAVE) s->duck = 0.5f;
    if (id == S_SUPER || id == S_GOAL || id == S_WIN || id == S_LOSE) s->duck = 1;
    /* A goal cuts the track off; it comes back at the start of a bar. */
    if (id == S_GOAL) { s->rest = 12; s->step = 0; }
}

/* --- the track ------------------------------------------------------- */
static inline float note_hz(int n) { return 440 * exp2f((n - 69) / 12.0f); }
static inline void tone(synth_t *s, int osc, int n, float hold, float down, float vol, float c0, float c1, float close, float wet, float pan)
{
    part_t k = { 0, osc, note_hz(n), note_hz(n), 1, 2, hold, down, vol, c0, c1, close, wet };
    synth_part(s, &k, pan, 1, 1, s->late, 1);
}
static inline void drum(synth_t *s, const part_t *k, float vol) { synth_part(s, k, 0, 1, vol, s->late, 1); }

/* One 16th. Am F C G, a bar each. Levels: 0 a pulse, 1 a beat, 2 a groove, 3 it
 * drives, 4 everything at once. */
static inline void track_step(synth_t *s)
{
    static const signed char ROOT[4] = { 45, 41, 48, 43 }, THIRD[4] = { 3, 4, 4, 4 };
    static const signed char HOOK[32] = { 81, 0, 0, 79, 0, 0, 76, 0, 74, 0, 76, 0, 0, 72, 74, 0, 81, 0, 0, 84, 0, 0, 83, 0, 79, 0, 76, 0, 79, 0, 81, 83 };
    int i = s->step % 16, bar = s->step / 16 % 4, lv = s->level, root = ROOT[bar], ch[4] = { 0, THIRD[bar], 7, 12 };
    float t16 = 15000 / s->bpm;                              /* ms */

    /* drums */
    int kick = lv == 0 ? i == 0 || i == 8 : i % 4 == 0;
    if (lv >= 2) kick |= i == 14 && bar % 2;
    if (lv >= 4) kick |= i == 6 || i == 10 || i == 14;
    if (kick) { drum(s, &KICK, lv ? 0.9f : 0.6f); drum(s, &CLICK, lv ? 1 : 0.4f); }
    if (lv >= 2 && i % 8 == 4) { drum(s, &CLAP, 0.9f); drum(s, &BODY, 1); }
    if (lv >= 3 && bar == 3 && i >= (lv == 4 ? 8 : 12)) drum(s, &CLAP, 0.3f + 0.05f * (i - 8));      /* a roll into the next round */
    if (lv >= 1 && i % 4 == 2) drum(s, &OPEN, 1);
    if (lv >= 2 && (lv >= 3 || i % 2 == 0)) drum(s, &HAT, i % 4 == 0 ? 1 : 0.6f);

    /* bass: high enough for a small speaker to have something to play */
    if (lv == 0 ? i % 8 == 0 || i == 6 : lv < 3 ? i % 2 == 0 && i % 4 : 1)
        tone(s, SAW, root + (lv >= 3 && i % 4 == 2 ? 24 : 12), t16 * (lv ? 0.7f : 2), 60, lv < 3 ? 0.42f : 0.34f, 500 + 500 * lv, 220, 90, 0, 0);

    if (lv <= 1 && i == 0)                                   /* a soft chord under it all */
        for (int k = 0; k < 3; k++) tone(s, SAW, root + 24 + ch[k], t16 * 13, 200, 0.10f, 900, 500, 900, 0.5f, k - 1);
    if (lv >= 2 && (lv >= 3 || i % 2 == 0)) {                /* the arpeggio */
        static const char ORDER[8] = { 0, 1, 2, 3, 2, 1, 3, 2 };
        int k = ORDER[(lv >= 3 ? i : i / 2) % 8];
        tone(s, PULSE, root + 24 + ch[k] + (lv == 4 && i % 8 > 3 ? 12 : 0), t16 * 0.4f, 70, 0.17f, 1800 + 900 * lv, 700, 70, 0.4f, i % 2 ? 0.5f : -0.5f);
    }
    if (lv >= 3 && (i == 0 || i == 3 || i == 6 || (lv == 4 && i == 11)))        /* stabs */
        for (int k = 0; k < 3; k++) tone(s, SAW, root + 24 + ch[k], t16, 60, 0.13f, 5000, 900, 90, 0.4f, (k - 1) * 0.6f);
    int h = HOOK[s->step % 32];
    if (lv >= 3 && h) {                                      /* the tune */
        tone(s, SAW, h, t16 * 1.2f, 120, 0.17f, 6000, 1800, 150, 0.6f, 0.2f);
        if (lv == 4) tone(s, PULSE, h + 12, t16, 90, 0.09f, 8000, 2500, 120, 0.6f, -0.3f);
    }
    s->step++;
}

/* --- the sound itself ------------------------------------------------ */
static inline float blep(float p, float d) { return p < d ? (p /= d, p + p - p * p - 1) : p > 1 - d ? (p = (p - 1) / d, p * p + p + p + 1) : 0; }
static inline float saw(float p, float d) { return 2 * p - 1 - blep(p, d); }

static inline void voice_run(synth_t *s, voice_t *v, float *l, float *r, float *wet, int n)
{
    const part_t *k = v->k;
    for (int i = 0; i < n; ) {
        if (v->wait > 0) { int w = v->wait < n - i ? v->wait : n - i; v->wait -= w; i += w; continue; }
        float ms = v->t * (1000.0f / S_RATE), after = ms - k->up - k->hold;
        float amp = ms < k->up ? ms / k->up : after < 0 ? 1 : expf(-after / k->down);
        if (after > 0 && amp < 0.002f) { v->k = NULL; return; }
        float d = (k->f1 + (k->f0 - k->f1) * expf(-ms / k->slide)) * v->pitch / S_RATE;
        float fc = k->c1 + (k->c0 - k->c1) * expf(-ms / k->close);
        float g = 6.2831853f * (fc < 6500 ? fc : 6500) / S_RATE, dry = fc >= 9000 ? 1 : 0;
        int m = n - i < S_TICK ? n - i : S_TICK;
        amp *= k->vol * v->vol;
        for (int j = 0; j < m; j++, i++) {
            float x;
            if (k->osc == NOISE) { s->rnd = s->rnd * 1103515245u + 12345u; x = (int)(s->rnd >> 16 & 0x7FFF) / 16384.0f - 1; }
            else if (k->osc == SINE) { float p = 2 * v->phase - 1; x = -4 * p * (1 - fabsf(p)); x += 0.225f * (x * fabsf(x) - x); }
            else if (k->osc == SAW) x = 0.5f * (saw(v->phase, d) + saw(v->phase2, d));         /* two, slightly apart: wide */
            else { float q = v->phase + 0.3f; x = 0.6f * (saw(v->phase, d) - saw(q >= 1 ? q - 1 : q, d)); }
            if ((v->phase += d) >= 1) v->phase -= 1;
            if ((v->phase2 += d * 1.007f) >= 1) v->phase2 -= 1;
            v->lo += g * v->band;
            float hi = x - v->lo - 0.9f * v->band;
            v->band += g * hi;
            /* A hat is only the top of the noise: what the filter lets go of. */
            x = (dry ? k->osc == NOISE && k->c1 > 9000 ? hi : x : v->lo) * amp;
            l[i] += x * v->l;
            r[i] += x * v->r;
            wet[i] += x * k->wet;
        }
        v->t += m;
    }
}

static inline float squash(float x) { x = x < -3 ? -3 : x > 3 ? 3 : x; return x * (27 + x * x) / (27 + 9 * x * x); }

static inline void synth_mix(synth_t *s, int16_t out[2 * S_FRAMES])
{
    static const float SPEED[5] = { 112, 120, 130, 142, 156 };
    static const int   LEN[4] = { 1557, 1617, 1491, 1422 }, AP[2] = { 556, 441 };
    float l[2][S_FRAMES] = { { 0 } }, r[2][S_FRAMES] = { { 0 } }, wet[2][S_FRAMES] = { { 0 } };

    if (s->level >= 0) {
        s->bpm += (SPEED[s->level] - s->bpm) * 0.01f;        /* a second to get there */
        for (; s->left < S_FRAMES; s->left += (int)(S_RATE * 15 / s->bpm)) {
            s->late = s->left;                               /* on time to the sample, or it limps */
            if (s->rest > 0) s->rest--; else track_step(s);
        }
        s->left -= S_FRAMES;
    } else s->step = s->left = s->rest = 0;
    s->music += ((s->level >= 0) - s->music) * 0.06f;
    s->duck *= 0.965f;

    for (int i = 0; i < S_VOICES; i++)
        if (s->v[i].k) voice_run(s, &s->v[i], l[s->v[i].music], r[s->v[i].music], wet[s->v[i].music], S_FRAMES);
    float m = 0.62f * s->music * (1 - 0.65f * s->duck);
    for (int n = 0; n < S_FRAMES; n++) {
        float in = (wet[0][n] + m * wet[1][n]) * 0.22f, a = 0, b = 0;
        for (int c = 0; c < 4; c++) {
            float *z = &s->comb[c][s->ci[c]], y = *z;
            s->low[c] = y * 0.7f + s->low[c] * 0.3f;
            *z = in + s->low[c] * 0.80f + 1e-18f;
            if (++s->ci[c] == LEN[c]) s->ci[c] = 0;
            a += y;
            b += c & 1 ? -y : y;                             /* the two sides differ, so it sounds like a room */
        }
        for (int c = 0; c < 2; c++) {
            float *z = &s->ap[c][s->ai[c]], y = *z - a * 0.5f;
            *z = a + y * 0.5f;
            if (++s->ai[c] == AP[c]) s->ai[c] = 0;
            a = y;
        }
        out[2 * n]     = (int16_t)(31000 * squash(0.75f * (l[0][n] + m * l[1][n] + a + 0.3f * b)));
        out[2 * n + 1] = (int16_t)(31000 * squash(0.75f * (r[0][n] + m * r[1][n] + a - 0.3f * b)));
    }
}
