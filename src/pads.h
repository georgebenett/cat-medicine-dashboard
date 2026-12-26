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

/* The Switch Pro Controller's own rumble report (id 0x10): the same four bytes
 * for each side, at 320 and 160 Hz. The strength scale inside is logarithmic,
 * so 1..100 lands in its upper part, where a motor can be felt. */
static inline void pro_rumble(unsigned char m[10], int seq, int strength)
{
    int n = strength <= 0 ? 0 : strength >= 100 ? 100 : 40 + strength * 3 / 5;
    m[0] = 0x10;
    m[1] = seq & 15;
    m[2] = m[6] = 0;
    m[3] = m[7] = 1 + 2 * n;
    m[4] = m[8] = 0x40 + (n & 1) * 0x80;
    m[5] = m[9] = 0x40 + n / 2;
}

/* A stick's reading as -1..1; what is done with it is up to tune.h. */
static inline float tilt_of(int v, int lo, int hi)
{
    float t = hi > lo ? (2.0f * v - lo - hi) / (hi - lo) : 0;
    return t < -1 ? -1 : t > 1 ? 1 : t;
}
