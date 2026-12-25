#pragma once
/* Bluetooth game controllers, through evdev. Player 0 is whichever connected first. */
enum { P_LEFT = 1, P_RIGHT = 2, P_UP = 4, P_DOWN = 8,
       P_A = 16,             /* any face button */
       P_DROP = 32,          /* any shoulder button */
       P_START = 64, P_MENU = 128,
       P_SL = 256, P_SR = 512 };      /* which side the shoulder button is on */
#define PADS 2
void     pads_poll(void);          /* every pass of the main loop */
int      pads_connected(int p);
unsigned pads_held(int p);
float    pads_tilt(int p);         /* the stick, -1 (up) .. 1; 0 at rest, or while the arrows are in use */
void     pads_pack(void);          /* a lone second pad becomes player 1 */
unsigned pads_taps(int p);         /* pressed since the last call */
void     pads_rumble(int p, int strength, int ms);   /* strength 0..100; nothing if the pad cannot */

/* A stick's reading as -1..1. Worn sticks rest off centre and stop short of the end: slack at both. */
static inline float tilt_of(int v, int lo, int hi)
{
    if (hi <= lo) return 0;
    float t = (2.0f * v - lo - hi) / (hi - lo), a = ((t < 0 ? -t : t) - 0.12f) / (0.9f - 0.12f);
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return t < 0 ? -a : a;
}
