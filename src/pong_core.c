/* First to 7, two clear, 11 at most.
 *
 * Every return is faster than the last. A swing timed right smashes the ball;
 * a paddle moving as it hits makes it curve. Every return charges the super
 * smash, and the fancier the return the more: see hit(). Orbs in the middle go to whoever
 * last hit the ball that takes them. */
#include "pong_core.h"
#include "pads.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int rnd(pong_t *g, int n) { return rand_r(&g->seed) % n; }
static float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void event(pong_t *g, int type, int p, float x, float y)
{
    if (g->n_ev == (int)(sizeof g->ev / sizeof g->ev[0])) return;
    g->ev[g->n_ev].type = type;
    g->ev[g->n_ev].p = p;
    g->ev[g->n_ev].x = x;
    g->ev[g->n_ev++].y = y;
}

static int wins(int a, int b) { return (a >= 7 && a - b >= 2) || a >= 11; }
int pong_match_point(const pong_t *g)
{
    for (int p = 0; p < 2; p++)
        if (wins(g->p[p].pts + 1, g->p[!p].pts)) return p;
    return -1;
}

static void serve(pong_t *g, int toward)
{
    memset(g->b, 0, sizeof g->b);
    pball_t *b = &g->b[0];
    b->on = 1;
    b->last = -1;
    b->x = PONG_W / 2;
    b->y = 160 + rnd(g, PONG_H - 320);
    b->vx = toward ? 0.5f : -0.5f;
    b->vy = (rnd(g, 61) - 30) / 100.0f;
    g->serve_ms = 900;
    g->rally = 0;
}

void pong_init(pong_t *g, int cpu, unsigned seed)
{
    memset(g, 0, sizeof *g);
    g->cpu = cpu;
    g->seed = seed;
    g->orb = -1;
    g->orb_ms = 5000;
    g->pace = 1;
    for (int p = 0; p < 2; p++) {
        g->p[p].h = 150;
        g->p[p].y = (PONG_H - 150) / 2;
    }
    serve(g, rnd(g, 2));
}

/* The Pi watches the nearest ball coming its way, and sharpens up as it falls behind. */
static void cpu_play(pong_t *g, unsigned *held, unsigned *taps, float *speed, int dt)
{
    const pball_t *t = NULL;
    for (int i = 0; i < PONG_BALLS; i++)
        if (g->b[i].on && g->b[i].vx > 0 && (!t || g->b[i].x > t->x)) t = &g->b[i];
    int behind = g->p[0].pts - g->p[1].pts;
    *speed = clamp(0.46f + 0.04f * behind, 0.38f, 0.66f);
    *held = *taps = 0;
    if (!t) return;
    float off = t->y - (g->p[1].y + g->p[1].h / 2);
    *speed = clamp((fabsf(off) - 24) * 0.02f, 0, *speed);         /* ease into place, not stop and go */
    if (off > 24) *held = P_DOWN;
    if (off < -24) *held = P_UP;
    if (PONG_W - PONG_FACE - t->x < t->vx * 90) {       /* chances per ms, whatever the frame rate */
        if (rnd(g, 1000) < dt * 5 / 2) *taps = P_A;
        if (g->p[1].charge >= PONG_FULL && rnd(g, 1000) < dt * 2) { *held |= P_BOTH; *taps |= P_BOTH; }
    }
}

static void paddle_step(pong_t *g, int p, unsigned held, unsigned taps, float speed, float dt)
{
    ppad_t *d = &g->p[p];
    if (d->swing > 0) d->swing -= dt;
    if (d->cool > 0)  d->cool -= dt;
    if (d->super > 0) d->super -= dt;
    if (d->ice > 0)   d->ice -= dt;
    if (d->big > 0)   d->big -= dt;
    float grow = clamp((d->big > 0 ? 240 : 150) - d->h, -0.45f * dt, 0.45f * dt);
    d->y -= grow / 2;
    d->h += grow;
    if ((taps & P_A) && d->cool <= 0) { d->swing = PONG_SWING; d->cool = 480; }
    /* Mistimed, it costs nothing: the charge goes when it hits. */
    if ((held & P_BOTH) == P_BOTH && (taps & P_BOTH) && d->charge >= PONG_FULL) d->super = PONG_SUPER;
    if (d->ice > 0) speed *= 0.4f;
    /* Up to speed, and to a stop, over a few frames: smooth, but not felt as lag. */
    float go = d->tilt ? d->tilt : held & P_UP ? -1 : held & P_DOWN ? 1 : 0;
    d->v += (go * speed - d->v) * clamp(dt / 35, 0, 1);
    if (fabsf(d->v) < 0.02f) d->v = 0;
    d->y = clamp(d->y + d->v * dt, 8, PONG_H - 8 - d->h);
}

static void hit(pong_t *g, pball_t *b, int p)
{
    ppad_t *d = &g->p[p];
    float at = clamp((b->y - d->y - d->h / 2) / (d->h / 2), -1, 1);
    int smash = d->super > 0 ? 2 : d->swing > 0, saved = b->smash, slide = fabsf(d->v) > 0.3f;     /* a third of full speed */
    if (++g->rally > g->best_rally) g->best_rally = g->rally;
    float v = 0.55f + 0.04f * g->rally;
    if (v > 1.25f) v = 1.25f;
    if (smash == 1) v *= 1.5f;
    if (smash == 2) v = clamp(v * 4, 3, 4.5f);          /* across the court in about a third of a second */
    if (smash == 2) d->charge = 0;
    else if (d->charge < PONG_FULL) {
        d->charge += smash && slide ? 35 : smash ? 25 : slide ? 18 : 10;
        if (d->charge >= PONG_FULL) { d->charge = PONG_FULL; event(g, PE_READY, p, b->x, b->y); }
    }
    b->vx = (p ? -v : v) * cosf(at * 0.85f);
    b->vy = v * sinf(at * 0.85f);
    b->spin = d->v * 0.0007f;
    b->smash = smash;
    b->last = p;
    d->swing = d->super = 0;
    d->score += 10 + 2 * g->rally + (smash ? 25 : 0) + (saved ? 25 : 0);
    /* The harder the hit, the longer the world holds its breath. */
    g->stop_ms = smash == 2 ? 170 : smash ? 60 + 5 * (g->rally < 12 ? g->rally : 12) : 0;
    event(g, smash == 2 ? PE_SUPER : smash ? PE_SMASH : saved ? PE_SAVE : PE_HIT, p, b->x, b->y);
}

static void take_orb(pong_t *g, const pball_t *b)
{
    int p = b->last;
    pball_t copy = *b;
    event(g, PE_ORB, p, g->ox, g->oy);
    g->p[p].score += 50;
    if (g->orb == ORB_BIG)    g->p[p].big = 9000;
    if (g->orb == ORB_SHIELD) g->p[p].shield = 1;
    if (g->orb == ORB_ICE)    g->p[!p].ice = 3500;
    if (g->orb == ORB_MULTI)
        for (int i = 0, s = 1; i < PONG_BALLS; i++) {
            if (g->b[i].on) continue;
            g->b[i] = copy;
            g->b[i].vy = copy.vy + s * 0.28f;
            g->b[i].smash = 0;
            s = -s;
        }
    g->orb = -1;
    g->orb_ms = 5000 + rnd(g, 4000);
}

static int ball_step(pong_t *g, pball_t *b, float dt)       /* 1 = that goal won the match */
{
    float ox = b->x;
    b->vy += b->spin * dt;
    b->x += b->vx * dt;
    b->y += b->vy * dt;
    if (b->y < PONG_R || b->y > PONG_H - PONG_R) event(g, PE_WALL, b->last, b->x, b->y < PONG_R ? 0 : PONG_H);
    if (b->y < PONG_R)          { b->y = PONG_R;          b->vy = fabsf(b->vy);  b->spin = 0; }
    if (b->y > PONG_H - PONG_R) { b->y = PONG_H - PONG_R; b->vy = -fabsf(b->vy); b->spin = 0; }

    int p = b->vx > 0;
    float face = p ? PONG_W - PONG_FACE - PONG_R : PONG_FACE + PONG_R;
    if ((p ? ox <= face && b->x >= face : ox >= face && b->x <= face) &&
        b->y + PONG_R > g->p[p].y && b->y - PONG_R < g->p[p].y + g->p[p].h) {
        b->x = face;
        hit(g, b, p);
        return 0;
    }
    if (g->orb >= 0 && b->last >= 0) {
        /* The nearest the ball came in this step, or a smash flies through it. */
        float dx = b->x - g->ox, dy = b->y - g->oy, back = ox - b->x;
        if (back * -dx > 0) dx = fabsf(dx) < fabsf(back) ? 0 : dx + back;
        if (dx * dx + dy * dy < (PONG_ORB_R + PONG_R) * (PONG_ORB_R + PONG_R)) take_orb(g, b);
    }
    if (b->x > -PONG_R && b->x < PONG_W + PONG_R) return 0;

    float edge = p ? PONG_W - PONG_R : PONG_R;
    if (g->p[p].shield) {
        g->p[p].shield = 0;
        b->x = edge;
        b->vx = -b->vx;
        b->smash = 0;
        event(g, PE_BLOCK, p, edge, b->y);
        return 0;
    }
    b->on = 0;
    g->rally = 0;
    g->p[!p].pts++;
    g->p[!p].score += 100;
    event(g, PE_GOAL, !p, edge, b->y);
    if (!wins(g->p[!p].pts, g->p[p].pts)) return 0;
    g->p[!p].score += 300;
    return 1;
}

int pong_step(pong_t *g, const unsigned held[2], const unsigned taps[2], float dt)
{
    unsigned h[2] = { held[0], held[1] }, t[2] = { taps[0], taps[1] };
    float speed[2] = { 0.9f, 0.9f };
    g->n_ev = 0;
    if (g->cpu) cpu_play(g, &h[1], &t[1], &speed[1], dt);
    if (g->stop_ms > 0) {
        g->stop_ms -= dt;
        for (int p = 0; p < 2; p++) paddle_step(g, p, h[p] & P_BOTH, t[p], 0, 0);      /* a swing now still counts */
        return 0;
    }
    for (int p = 0; p < 2; p++) paddle_step(g, p, h[p], t[p], speed[p], dt);
    if (g->serve_ms > 0) { g->serve_ms -= dt; return 0; }

    /* Match point, and the ball is nearly past them: half speed. */
    int mp = pong_match_point(g);
    g->slow = 0;
    for (int i = 0; mp >= 0 && i < PONG_BALLS; i++) {
        float left = mp ? g->b[i].x - PONG_FACE : PONG_W - PONG_FACE - g->b[i].x;
        if (g->b[i].on && (g->b[i].vx < 0) == mp && left > 0 && left < 260) g->slow = 1;
    }

    g->pace += clamp((g->slow ? 0.5f : 1) - g->pace, -0.006f * dt, 0.006f * dt);

    int balls = 0, served_to = 0;
    for (int i = 0; i < PONG_BALLS; i++) {
        if (!g->b[i].on) continue;
        /* A super smash goes 75 px a frame: in one step it would pass the end of a paddle that had it. */
        int n = g->b[i].smash == 2 ? 6 : 1;
        for (int k = 0; k < n && g->b[i].on && g->stop_ms <= 0; k++)
            if (ball_step(g, &g->b[i], dt * g->pace / n)) return 1;
        balls += g->b[i].on;
        if (!g->b[i].on) served_to = g->b[i].vx > 0;
    }
    if (!balls) serve(g, served_to);                 /* to whoever let it in */

    if ((g->orb_ms -= dt) <= 0) {
        if (g->orb >= 0) { g->orb = -1; g->orb_ms = 4000; }
        else {
            g->orb = rnd(g, N_ORBS);
            g->ox = PONG_W / 2 - 200 + rnd(g, 401);
            g->oy = 220 + rnd(g, 340);
            g->orb_ms = 9000;
        }
    }
    return 0;
}

/* --- hearing ahead --------------------------------------------------- */
#define SURE 0.35f                /* px per ms a player is trusted to still move to reach the ball */

/* 1 = not reported before. A hit already heard as plain may turn out a smash:
 * the button comes last. Then the smash is heard on top. */
static int hear(pong_ears_t *e, int type, int p, float x, float t, pong_heard_t *out)
{
    int hit = type == PE_HIT || type == PE_SAVE || type == PE_SMASH || type == PE_SUPER, big = type == PE_SMASH || type == PE_SUPER;
    for (int i = 0; i < e->n; i++) {
        pong_heard_t *s = &e->said[i];
        int s_big = s->type == PE_SMASH || s->type == PE_SUPER, s_hit = s_big || s->type == PE_HIT || s->type == PE_SAVE;
        if (s->p != p || (hit ? !s_hit : s->type != type) || fabsf(s->t - t) > 160 || fabsf(s->x - x) > 200) continue;
        s->t = t;
        s->x = x;
        if (!big || s_big) return 0;
        s->type = type;
        *out = *s;
        return 1;
    }
    if (e->n == (int)(sizeof e->said / sizeof *e->said)) memmove(e->said, e->said + 1, --e->n * sizeof *e->said);
    *out = e->said[e->n++] = (pong_heard_t){ type, p, x, t };
    return 1;
}

/* Each paddle of the copy goes to where its ball will arrive. */
static float chase(const pong_t *g, int p)
{
    const pball_t *t = NULL;
    float left = 0;
    for (int i = 0; i < PONG_BALLS; i++) {
        const pball_t *b = &g->b[i];
        if (!b->on || (b->vx > 0) != p) continue;
        float ms = (p ? PONG_W - PONG_FACE - PONG_R - b->x : b->x - PONG_FACE - PONG_R) / fabsf(b->vx);
        if (ms >= 0 && (!t || ms < left)) { t = b; left = ms; }
    }
    if (!t) return 0;
    float lo = PONG_R, hi = PONG_H - PONG_R, y = fmodf(t->y + t->vy * left - lo, 2 * (hi - lo));
    if (y < 0) y += 2 * (hi - lo);
    if (y > hi - lo) y = 2 * (hi - lo) - y;                  /* off the walls */
    float off = y + lo - g->p[p].y - g->p[p].h / 2;
    return off > g->p[p].h / 2 - 4 ? 1 : off < 4 - g->p[p].h / 2 ? -1 : 0;
}

int pong_hear(pong_ears_t *e, const pong_t *g, float dt, float lead, pong_heard_t out[16], int *rally)
{
    int n = 0, k = 0;
    for (int i = 0; i < e->n; i++)
        if ((e->said[i].t -= dt) > -250) e->said[k++] = e->said[i];
    e->n = k;
    *rally = g->rally;
    for (int i = 0; i < g->n_ev && n < 16; i++) n += hear(e, g->ev[i].type, g->ev[i].p, g->ev[i].x, 0, &out[n]);

    static const unsigned none[2];
    pong_t c = *g;
    c.cpu = 0;
    c.orb_ms += lead;                                        /* no new orbs: that is chance */
    for (float t = 0; t < lead; ) {
        for (int p = 0; p < 2; p++) c.p[p].tilt = chase(&c, p);
        int over = pong_step(&c, none, none, 1000 / 60.0f);
        t += 1000 / 60.0f;
        for (int i = 0; i < c.n_ev; i++) {
            int type = c.ev[i].type, p = c.ev[i].p;
            if (type == PE_HIT || type == PE_SAVE || type == PE_SMASH || type == PE_SUPER) {
                float went = c.p[p].y - g->p[p].y, v = g->p[p].v;
                if (fabsf(went) > 12 + SURE * t && !(fabsf(v) > 0.25f && (v > 0) == (went > 0))) return n;       /* may well miss: wait and see */
            }
            if (n < 16 && hear(e, type, p, c.ev[i].x, t, &out[n])) { *rally = c.rally; n++; }
            if (type == PE_GOAL) return n;                   /* even at full speed nobody gets there */
        }
        if (over) return n;
    }
    return n;
}
