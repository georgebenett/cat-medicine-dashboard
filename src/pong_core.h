#pragma once
/* Pong's rules, without LVGL so `make test` can play it. Pixels and ms. */
#define PONG_W      1280
#define PONG_H      720
#define PONG_FACE   64            /* a paddle's hitting face, from its own edge */
#define PONG_PW     24
#define PONG_R      14            /* ball */
#define PONG_ORB_R  34
#define PONG_BALLS  3
#define PONG_SWING  170           /* A swings for this long; meet the ball in it to smash */
#define PONG_SUPER  350           /* the same for L2 + R2, once charged: four times the speed */
#define PONG_FULL   100           /* charge */
#define P_BOTH      (P_SL | P_SR)

enum { ORB_MULTI, ORB_BIG, ORB_SHIELD, ORB_ICE, N_ORBS };
enum { PE_HIT, PE_SMASH, PE_SAVE, PE_GOAL, PE_ORB, PE_BLOCK, PE_WALL, PE_SUPER, PE_READY, N_PE };  /* SAVE: a smash was returned */

typedef struct { float x, y, vx, vy, spin; int on, last, smash; } pball_t;      /* centre; last = hitter or -1; smash 2 = super */
typedef struct {
    float y, h, v;                /* top, length, speed */
    float tilt;                   /* in: speed asked for by an analog stick, -1..1; 0 = go by the buttons */
    int   swing, cool, big, ice;  /* ms left */
    int   super, charge;          /* ms left of the super swing; 0..PONG_FULL, spent when it lands */
    int   shield, pts, score;
} ppad_t;
typedef struct {
    pball_t  b[PONG_BALLS];
    ppad_t   p[2];
    int      orb, orb_ms;         /* kind, or -1; ms until it goes or the next comes */
    float    ox, oy;
    int      serve_ms, stop_ms, rally, best_rally, cpu, slow;
    float pace;                   /* of the balls: glides between 1 and slow */
    unsigned seed;
    int      n_ev;
    struct { int type, p; float x, y; } ev[16];       /* what happened in the last step */
} pong_t;

void pong_init(pong_t *g, int cpu, unsigned seed);    /* cpu: the Pi plays the right side */
/* The clock counts whole ms and a 60 Hz refresh is 16.67: steps of 16, 17, 17
 * make a fast ball shiver. Near a whole number of refreshes, it was exactly that. */
static inline float frame_ms(int dt)
{
    float whole = (int)(dt * 0.06f + 0.5f) / 0.06f;
    return whole > 0 && dt - whole < 2 && whole - dt < 2 ? whole : dt;
}
int  pong_step(pong_t *g, const unsigned held[2], const unsigned taps[2], float dt);   /* 1 = over */
/* Sound for a speaker that plays `lead` ms late: what will be heard is what the
 * game is about to do. Runs the match ahead and reports each thing once. */
typedef struct { int type, p; float x, t; } pong_heard_t;                /* t: ms from now */
typedef struct { pong_heard_t said[32]; int n; } pong_ears_t;
int  pong_hear(pong_ears_t *e, const pong_t *g, float dt, float lead, pong_heard_t out[16], int *rally);
int  pong_match_point(const pong_t *g);               /* player one point from winning, or -1 */
