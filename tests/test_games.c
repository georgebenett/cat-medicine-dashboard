/* Self-check for Pong's rules and the leaderboard: `make test`. */
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include "src/pads.h"
#include "src/pong_core.h"
#include "src/scores.h"

/* Follows the ball, sometimes badly, and swings now and then. */
static unsigned bot(const pong_t *g, int p, unsigned *seed)
{
    const pball_t *t = NULL;
    for (int i = 0; i < PONG_BALLS; i++)
        if (g->b[i].on && (g->b[i].vx > 0) == p && (!t || (p ? g->b[i].x > t->x : g->b[i].x < t->x))) t = &g->b[i];
    if (!t || rand_r(seed) % 5 == 0) return 0;
    float off = t->y - g->p[p].y - g->p[p].h / 2;
    return off > 20 ? P_DOWN : off < -20 ? P_UP : 0;
}

int main(void)
{
    unsigned char m[10];                                  /* the rumble report: quiet and full */
    pro_rumble(m, 17, 0);
    assert(!memcmp(m, "\x10\x01\x00\x01\x40\x40\x00\x01\x40\x40", 10));
    pro_rumble(m, 0, 100);
    assert(!memcmp(m + 2, "\x00\xc9\x40\x72\x00\xc9\x40\x72", 8));

    int seen[N_PE] = { 0 }, longest = 0;
    for (int m = 0; m < 300; m++) {
        pong_t g;
        unsigned s = m;
        int over = 0, ms = 0, dt = 10 + m % 31;
        pong_init(&g, m % 3 == 0, m);
        while (!over) {
            unsigned h[2] = { bot(&g, 0, &s), bot(&g, 1, &s) };
            unsigned t[2] = { rand_r(&s) % 12 ? 0 : P_A, rand_r(&s) % 12 ? 0 : P_A };
            for (int p = 0; p < 2; p++) if (rand_r(&s) % 12 == 0) { h[p] |= P_BOTH; t[p] |= P_BOTH; }
            int a = g.p[0].pts + g.p[1].pts;
            over = pong_step(&g, h, t, dt);
            for (int i = 0; i < g.n_ev; i++) seen[g.ev[i].type]++;
            assert(g.p[0].pts + g.p[1].pts - a <= PONG_BALLS);
            for (int p = 0; p < 2; p++) assert(g.p[p].y >= 7.9f && g.p[p].y + g.p[p].h <= PONG_H - 7.9f);
            for (int i = 0; i < PONG_BALLS; i++)
                if (g.b[i].on) assert(g.b[i].y >= PONG_R && g.b[i].y <= PONG_H - PONG_R && fabsf(g.b[i].vx) > 0.2f);
            assert((ms += dt) < 30 * 60 * 1000);
        }
        int hi = g.p[0].pts > g.p[1].pts ? g.p[0].pts : g.p[1].pts, lo = g.p[0].pts + g.p[1].pts - hi;
        assert((hi >= 7 && hi - lo >= 2) || hi == 11);
        if (g.best_rally > longest) longest = g.best_rally;
    }
    for (int i = 0; i < N_PE; i++) assert(seen[i]);

    /* Hearing ahead: nothing is missed or told twice, and most hits come early. */
    int real[N_PE] = { 0 }, told[N_PE] = { 0 }, early = 0, hits = 0, walls = 0, wall_early = 0;
    for (int m = 0; m < 200; m++) {
        pong_t g;
        pong_ears_t e = { .n = 0 };
        unsigned s = m;
        pong_init(&g, 1, m);
        for (int over = 0; !over; ) {
            unsigned h[2] = { bot(&g, 0, &s), 0 }, t[2] = { rand_r(&s) % 40 ? 0 : P_A, 0 };
            pong_heard_t out[16];
            int rally;
            over = pong_step(&g, h, t, 1000 / 60.0f);
            for (int i = 0; i < g.n_ev; i++) real[g.ev[i].type]++;
            for (int i = pong_hear(&e, &g, 1000 / 60.0f, 270, out, &rally); i-- > 0; ) {
                told[out[i].type]++;
                if (out[i].type == PE_WALL) { walls++; wall_early += out[i].t > 200; }
                if (out[i].type == PE_HIT || out[i].type == PE_SAVE) { hits++; early += out[i].t > 200; }
            }
        }
    }
    int returns = real[PE_HIT] + real[PE_SAVE] + real[PE_SMASH] + real[PE_SUPER];
    printf("ahead: %d hits, %d told, %d%% on time; walls %d, told %d, %d%%; goals %d, told %d; smashes %d, told %d\n", returns, hits, early * 100 / hits,
           real[PE_WALL], told[PE_WALL], wall_early * 100 / walls, real[PE_GOAL], told[PE_GOAL], real[PE_SMASH], told[PE_SMASH]);
    assert(told[PE_GOAL] > real[PE_GOAL] * 0.85f && told[PE_GOAL] < real[PE_GOAL] * 1.05f);
    assert(early > hits * 0.8f && hits < returns * 1.15f);

    pong_t g = { .p = { { .pts = 6 }, { .pts = 6 } } };
    assert(pong_match_point(&g) == -1);              /* 7-6 is not two clear */
    g.p[1].pts = 7;
    assert(pong_match_point(&g) == 1);
    g.p[0].pts = 10; g.p[1].pts = 9;
    assert(pong_match_point(&g) == 0);

    /* Whole ms from the clock, even steps for the ball; anything odd is left alone. */
    assert(frame_ms(15) == frame_ms(16) && frame_ms(16) == frame_ms(17) && fabsf(frame_ms(17) - 16.667f) < 0.01f);
    assert(fabsf(frame_ms(33) - 33.333f) < 0.01f && frame_ms(5) == 5 && frame_ms(25) == 25 && frame_ms(40) == 40 && !frame_ms(0));

    /* The stick. */
    assert(tilt_of(255, 0, 255) == 1 && tilt_of(0, 0, 255) == -1 && !tilt_of(0, -32767, 32767) && !tilt_of(5, 0, 0));
    assert(!stick_speed(tilt_of(127, 0, 255)) && !stick_speed(0.1f) && stick_speed(0.92f) == 1 && stick_speed(-1) == -1);
    for (int k = 0; k < 2; k++) {                            /* half a tilt is half the speed */
        unsigned no[2] = { 0, 0 };
        pong_init(&g, 0, 1);
        g.serve_ms = 9999;
        g.p[0].tilt = k ? 1 : 0.5f;
        g.p[1].tilt = -g.p[0].tilt;
        for (int f = 0; f < 15; f++) pong_step(&g, no, no, 16.667f);
        assert(fabsf(g.p[0].v - (k ? 0.9f : 0.45f)) < 0.01f && fabsf(g.p[1].v + g.p[0].v) < 0.001f);
    }

    /* Nothing jumps: a paddle picks up speed and stops over a few frames, and grows into a big one. */
    unsigned none_[2] = { 0, 0 }, down[2] = { P_DOWN, 0 };
    pong_init(&g, 0, 1);
    g.serve_ms = 9999;
    float was = g.p[0].y, step = 0;
    for (int k = 0; k < 24; k++) {
        pong_step(&g, k < 12 ? down : none_, none_, 16.667f);
        float now = g.p[0].y - was;
        assert(fabsf(now - step) < 8 && now >= 0);
        if (k == 11) assert(now > 14.9f);                    /* full speed is still full speed */
        step = now; was = g.p[0].y;
    }
    assert(step == 0);
    float mid = g.p[1].y + g.p[1].h / 2, len = g.p[1].h;
    g.p[1].big = 9000;
    for (int k = 0; k < 20; k++) {
        pong_step(&g, none_, none_, 16.667f);
        assert(g.p[1].h - len < 8 && fabsf(g.p[1].y + g.p[1].h / 2 - mid) < 0.1f);
        len = g.p[1].h;
    }
    assert(len == 240);

    /* The super smash: what charges it, and that only both buttons fire it. */
    static const struct { unsigned held, taps; int gain; } C[] = {
        { 0, 0, 10 }, { P_DOWN, 0, 18 }, { 0, P_A, 25 }, { P_DOWN, P_A, 35 },
        { P_BOTH, P_BOTH, 10 } };                    /* not charged: an ordinary return */
    float plain = 0;
    for (int i = 0; i < 8; i++) {
        int full = i >= 5;
        unsigned h[2] = { full ? i == 5 ? P_SL : P_BOTH : C[i].held, 0 };
        unsigned t[2] = { full ? i == 7 ? 0 : h[0] : C[i].taps, 0 };          /* 5: one button, 6: both, 7: held since before */
        pong_init(&g, 0, 1);
        g.serve_ms = 0;
        g.p[0].charge = full ? PONG_FULL : 0;
        g.b[0] = (pball_t){ .x = PONG_FACE + PONG_R + 5, .y = g.p[0].y + 75, .vx = -0.5f, .on = 1, .last = 1 };
        pong_step(&g, h, t, 17);
        assert(g.b[0].last == 0);
        float v = hypotf(g.b[0].vx, g.b[0].vy);
        if (!i) plain = v;
        if (!full) assert(g.p[0].charge == C[i].gain);
        else assert(g.p[0].charge == (i == 6 ? 0 : PONG_FULL) && fabsf(v - (i == 6 ? 3 : plain)) < 0.01f);     /* 3: the least a super does */
    }
    /* At full speed and a steep angle, it still meets a paddle that is in its way. */
    for (int x = 0; x < 80; x++) {
        unsigned none[2] = { 0, 0 };
        pong_init(&g, 0, 1);
        g.serve_ms = 0;
        g.b[0] = (pball_t){ .x = PONG_W - 300 - x, .vx = 2.97f, .vy = 3.38f, .on = 1, .last = 0, .smash = 2 };
        float face = PONG_W - PONG_FACE - PONG_R;
        g.b[0].y = g.p[1].y + g.p[1].h - 10 - (face - g.b[0].x) / 2.97f * 3.38f;       /* 10 px inside the far end */
        for (int k = 0; k < 20 && g.b[0].last == 0 && g.b[0].on; k++) pong_step(&g, none, none, 17);
        assert(g.b[0].last == 1);
    }

    score_t all[8], top[3];
    const char *lines[] = { "2026-12-25T21:00,pong,100,George,beat Anna 7-3\n", "2026-12-25T21:00,pong,300,Anna,\n",
        "2026-12-25T21:10,pong,500,george,vs the Pi 7-0\n", "2026-12-25T21:20,snake,999,Bo,solo\n",
        "2026-12-25T21:30,pong,300,Bo\n", "2026-12-25T21:40,pong,200,George,x\n", "2026-12-25T21:50,pong,400,Cy,x\n" };
    for (int i = 0; i < 7; i++) assert(score_parse(lines[i], &all[i]));
    assert(!score_parse("rubbish", &all[7]) && !score_parse("", &all[7]) && !score_parse("a,b,c,d", &all[7]));
    char out[160];
    score_line(out, sizeof out, &all[0]);
    assert(!strcmp(out, lines[0]));
    assert(score_board(all, 7, "pong", top, 3) == 3);
    assert(top[0].pts == 500 && !strcmp(top[1].name, "Cy") && !strcmp(top[2].name, "Anna"));   /* before Bo: first to 300 */
    assert(score_board(all, 7, "tetris", top, 3) == 0);
    char names[3][24];
    assert(score_names(all, 7, names, 3) == 3 && !strcmp(names[0], "Cy") && !strcmp(names[1], "George"));

    char n[24] = "";
    char ring[4] = "\xC3\xA5", z[2] = "z";
    key_upper(ring);
    key_upper(z);
    assert(!strcmp(ring, "\xC3\x85") && !strcmp(z, "Z"));
    const char *typed[] = { " ", ring, "s", "a", " ", " ", "\xC3\x96", "\xC3\xA4" };
    for (int i = 0; i < 8; i++) name_add(n, typed[i], 10);
    assert(!strcmp(n, "\xC3\x85sa \xC3\x96\xC3\xA4"));
    assert(name_chars(n) == 6);
    name_del(n);
    assert(name_chars(n) == 5 && strlen(n) == 7);
    for (int i = 0; i < 20; i++) name_add(n, "\xC3\x85", 10);
    assert(name_chars(n) == 10 && strlen(n) < 24);
    for (int i = 0; i < 20; i++) name_del(n);
    assert(!n[0]);

    printf("games: all checks passed (longest rally %d)\n", longest);
    return 0;
}
