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
float    pads_tilt(int p);         /* the stick, -1 (up) .. 1, raw; 0 while the arrows are in use */
unsigned pads_arrows(int p);       /* pads_held, but only the arrows: not the stick */
void     pads_pack(void);          /* a lone second pad becomes player 1 */
unsigned pads_taps(int p);         /* pressed since the last call */
void     pads_rumble(int p, int strength, int ms);   /* strength 0..100; nothing if the pad cannot */

/* A stick's reading as -1..1; what is done with it is up to tune.h. */
static inline float tilt_of(int v, int lo, int hi)
{
    float t = hi > lo ? (2.0f * v - lo - hi) / (hi - lo) : 0;
    return t < -1 ? -1 : t > 1 ? 1 : t;
}
