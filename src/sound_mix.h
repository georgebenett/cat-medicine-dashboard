#pragma once
/* The sounds as notes, and the mixer. No audio device: `make test` listens to it.
 * Kept above 180 Hz, as a small speaker plays nothing below. */
#include "sound.h"
#include <math.h>
#include <stdint.h>
#include <string.h>
#define S_RATE   44100
#define S_VOICES 12

typedef struct { short f0, f1, ms, vol; } note_t;     /* slides f0 -> f1, Hz; f0 0 = noise; vol 0..100; ms 0 = the end */
static const note_t SOUND[N_SOUNDS][6] = {
    [S_HIT]   = { { 520, 440, 70, 55 } },
    [S_WALL]  = { { 300, 260, 45, 25 } },
    [S_SMASH] = { { 0, 0, 40, 60 }, { 900, 300, 170, 75 } },
    [S_SUPER] = { { 0, 0, 90, 80 }, { 1600, 200, 420, 95 } },
    [S_SAVE]  = { { 660, 660, 70, 55 }, { 990, 990, 130, 55 } },
    [S_READY] = { { 523, 523, 70, 50 }, { 659, 659, 70, 50 }, { 784, 784, 70, 50 }, { 1047, 1047, 200, 55 } },
    [S_ORB]   = { { 880, 880, 55, 50 }, { 1175, 1175, 55, 50 }, { 1760, 1760, 160, 45 } },
    [S_BLOCK] = { { 240, 200, 160, 75 } },
    [S_GOAL]  = { { 784, 784, 90, 65 }, { 523, 523, 90, 65 }, { 392, 200, 380, 75 } },
    [S_COUNT] = { { 440, 440, 120, 50 } },
    [S_GO]    = { { 880, 880, 320, 55 } },
    [S_WIN]   = { { 523, 523, 120, 60 }, { 659, 659, 120, 60 }, { 784, 784, 120, 60 }, { 1047, 1047, 240, 65 }, { 784, 784, 120, 60 }, { 1047, 1047, 500, 65 } },
    [S_LOSE]  = { { 440, 440, 200, 55 }, { 392, 392, 200, 55 }, { 330, 330, 200, 55 }, { 262, 220, 550, 60 } },
    [S_HELLO] = { { 659, 659, 120, 55 }, { 988, 988, 320, 55 } },
};

typedef struct { int on, id, note, at; float l, r, pitch, phase; } voice_t;      /* at = samples into the note */

static inline void voice_start(voice_t v[S_VOICES], int id, float pan, float pitch)
{
    int k = 0;
    for (int i = 0; i < S_VOICES; i++) {
        if (!v[i].on) { k = i; break; }
        if (v[i].note * 100000 + v[i].at > v[k].note * 100000 + v[k].at) k = i;     /* full: the oldest gives way */
    }
    v[k] = (voice_t){ .on = 1, .id = id, .l = pan > 0 ? 1 - pan : 1, .r = pan < 0 ? 1 + pan : 1, .pitch = pitch };
}

static inline void voices_mix(voice_t v[S_VOICES], int16_t *out, int frames)      /* stereo */
{
    static unsigned rnd = 1;
    for (int n = 0; n < frames; n++) {
        float l = 0, r = 0;
        for (int i = 0; i < S_VOICES; i++) {
            if (!v[i].on) continue;
            const note_t *t = &SOUND[v[i].id][v[i].note];
            int len = t->ms * S_RATE / 1000;
            float k = (float)v[i].at / len, s, env = (1 - k) * (1 - k);
            if (v[i].at < 88) env *= v[i].at / 88.0f;            /* 2 ms in, or it clicks */
            if (t->f0) {
                v[i].phase += (t->f0 + (t->f1 - t->f0) * k) * v[i].pitch / S_RATE;
                v[i].phase -= (int)v[i].phase;
                float a = 6.2831853f * v[i].phase;
                s = sinf(a) + 0.33f * sinf(3 * a);               /* towards a square wave, less harsh */
            } else {
                rnd = rnd * 1103515245u + 12345u;
                s = (int)(rnd >> 16 & 0x7FFF) / 16384.0f - 1;
            }
            s *= env * t->vol / 100;
            l += s * v[i].l;
            r += s * v[i].r;
            if (++v[i].at < len) continue;
            v[i].at = 0;
            if (++v[i].note == 6 || !SOUND[v[i].id][v[i].note].ms) v[i].on = 0;
        }
        out[2 * n]     = (int16_t)(32000 * l / (1 + fabsf(l)));  /* loud together bends, never wraps */
        out[2 * n + 1] = (int16_t)(32000 * r / (1 + fabsf(r)));
    }
}
