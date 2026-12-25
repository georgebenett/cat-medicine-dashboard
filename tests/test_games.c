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
    int seen[N_PE] = { 0 }, longest = 0;
    for (int m = 0; m < 300; m++) {
        pong_t g;
        unsigned s = m;
        int over = 0, ms = 0, dt = 10 + m % 31;
        pong_init(&g, m % 3 == 0, m);
        while (!over) {
            unsigned h[2] = { bot(&g, 0, &s), bot(&g, 1, &s) };
            unsigned t[2] = { rand_r(&s) % 12 ? 0 : P_A, rand_r(&s) % 12 ? 0 : P_A };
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

    pong_t g = { .p = { { .pts = 6 }, { .pts = 6 } } };
    assert(pong_match_point(&g) == -1);              /* 7-6 is not two clear */
    g.p[1].pts = 7;
    assert(pong_match_point(&g) == 1);
    g.p[0].pts = 10; g.p[1].pts = 9;
    assert(pong_match_point(&g) == 0);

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
