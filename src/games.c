/* Snake, Tetris and Pong for one or two controllers.
 *
 * One full-screen object draws everything, and each step invalidates only the
 * cells that changed: a full redraw is far too slow for this Pi. */
#include "games.h"
#include "pads.h"
#include "pong_core.h"
#include "scores.h"
#include "tune.h"
#include "tetris_engine.h"
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

LV_FONT_DECLARE(gb_r24);
LV_FONT_DECLARE(gb_b32);
LV_FONT_DECLARE(gb_num48);
LV_FONT_DECLARE(gb_num120);
LV_FONT_DECLARE(gb_num300);

#define C_FIELD 0x181818
#define C_GREY  0x8C8E8C
#define C_WHITE 0xFFFFFF
#define C_FOOD  0x04DE71

static const uint32_t P_COL[2] = { C_P1, C_P2 };
static lv_obj_t *arena, *panel, *lbl_score[2], *lbl_mid, *lbl_count;
static enum { COUNT, PLAY, PAUSED, OVER, SIGN, BOARD, RULES, TUNE } state;
static int      game, np, state_ms;
static uint32_t last_tick;
static unsigned seed;

static int rnd(int n) { return rand_r(&seed) % n; }

/* --- drawing -------------------------------------------------------- */
static void rect(lv_draw_ctx_t *dc, int x, int y, int w, int h, uint32_t col, int radius)
{
    lv_area_t a = { x, y, x + w - 1, y + h - 1 }, clip;
    if (!_lv_area_intersect(&clip, &a, dc->clip_area)) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(col);
    d.radius = radius;
    lv_draw_rect(dc, &d, &a);
}
static void dirty(int x, int y, int w, int h)
{
    lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    lv_obj_invalidate_area(arena, &a);
}

static void label(lv_draw_ctx_t *dc, int x, int y, int w, const char *s, const lv_font_t *f, uint32_t col, lv_text_align_t al)
{
    lv_area_t a = { x, y, x + w - 1, y + lv_font_get_line_height(f) - 1 }, clip;
    if (!_lv_area_intersect(&clip, &a, dc->clip_area)) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = lv_color_hex(col);
    d.align = al;
    lv_draw_label(dc, &d, &a, s, NULL);
}

/* Labels redraw when set, so only set them when the text differs. */
static void put(lv_obj_t *l, const char *s)
{
    if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}

/* --- snake ----------------------------------------------------------
 * Built for small kids: the edges wrap and a crash costs two apples and a
 * short wait, so nobody sits out. Most apples when the clock runs out wins. */
#define SW 38
#define SH 19
#define SC 32
#define SX 32
#define SY 96
#define SNAKE_STEP_MS 125
#define SNAKE_SECS    120
#define APPLES        4
typedef struct { int8_t x, y; } cell_t;
static struct {
    cell_t c[SW * SH];              /* head first */
    int len, grow, dir, next, wait, score;
} sn[2];
static cell_t apple[APPLES];
static int    sn_acc, sn_left;
static const int DX[4] = { -1, 1, 0, 0 }, DY[4] = { 0, 0, -1, 1 };   /* same order as the P_ bits */

static int same(cell_t a, cell_t b) { return a.x == b.x && a.y == b.y; }
static void cell_dirty(cell_t c) { dirty(SX + c.x * SC, SY + c.y * SC, SC, SC); }
static int snake_at(cell_t c)
{
    for (int p = 0; p < np; p++)
        for (int i = 0; i < sn[p].len; i++)
            if (same(sn[p].c[i], c)) return 1;
    return 0;
}
static void apple_place(int k)
{
    for (int tries = 0; tries < 500; tries++) {
        cell_t c = { rnd(SW), rnd(SH) };
        int used = snake_at(c);
        for (int i = 0; i < APPLES; i++) used |= i != k && same(apple[i], c);
        if (used) continue;
        apple[k] = c;
        cell_dirty(c);
        return;
    }
}
/* Player 1 enters from the left heading right, player 2 the mirror image, on
 * the first row that is free for the snake and the run ahead of it. */
static void snake_spawn(int p)
{
    int row = SH / 2;
    for (int r = 0; r < SH; r++) {
        int y = (SH / 2 + (p ? -r : r) + SH) % SH, used = 0;
        for (int i = 0; i < 9; i++) used |= snake_at((cell_t){ p ? SW - 1 - i : i, y });
        if (!used) { row = y; break; }
    }
    sn[p].len = 3;
    sn[p].grow = sn[p].wait = 0;
    sn[p].dir = sn[p].next = p ? 0 : 1;
    for (int i = 0; i < 3; i++) {
        sn[p].c[i] = (cell_t){ p ? SW - 3 + i : 2 - i, row };
        cell_dirty(sn[p].c[i]);
    }
}
static void snake_start(void)
{
    memset(sn, 0, sizeof sn);
    for (int k = 0; k < APPLES; k++) apple[k] = (cell_t){ -1, -1 };
    for (int p = 0; p < np; p++) snake_spawn(p);
    for (int k = 0; k < APPLES; k++) apple_place(k);
    sn_acc = 0;
    sn_left = SNAKE_SECS * 1000;
}
static void snake_step(void)
{
    cell_t head[2];
    int crash[2] = { 0 };
    for (int p = 0; p < np; p++) {
        if (!sn[p].len) continue;
        sn[p].dir = sn[p].next;
        head[p] = (cell_t){ (sn[p].c[0].x + DX[sn[p].dir] + SW) % SW,
                            (sn[p].c[0].y + DY[sn[p].dir] + SH) % SH };
    }
    /* Everyone moves at once: the tails leave first, then the heads land. */
    for (int p = 0; p < np; p++) {
        if (!sn[p].len) continue;
        if (sn[p].grow && sn[p].len < SW * SH) sn[p].grow--;
        else cell_dirty(sn[p].c[--sn[p].len]);
    }
    for (int p = 0; p < np; p++)
        if (sn[p].len) crash[p] = snake_at(head[p]);
    if (np == 2 && sn[0].len && sn[1].len && same(head[0], head[1])) crash[0] = crash[1] = 1;
    for (int p = 0; p < np; p++) {
        if (!sn[p].len) continue;
        if (crash[p]) {
            for (int i = 0; i < sn[p].len; i++) cell_dirty(sn[p].c[i]);
            sn[p].len = 0;
            sn[p].wait = 1200;
            sn[p].score = LV_MAX(0, sn[p].score - 2);
            continue;
        }
        cell_dirty(sn[p].c[0]);                      /* the old head loses its eyes */
        memmove(sn[p].c + 1, sn[p].c, sn[p].len * sizeof(cell_t));
        sn[p].c[0] = head[p];
        sn[p].len++;
        cell_dirty(head[p]);
        for (int k = 0; k < APPLES; k++)
            if (same(apple[k], head[p])) { sn[p].score++; sn[p].grow += 2; apple_place(k); }
    }
}
static int snake_play(int dt)                        /* 1 = over */
{
    for (int p = 0; p < np; p++) {
        unsigned t = pads_taps(p);
        for (int d = 0; d < 4; d++)
            if (t >> d & 1 && d != (sn[p].dir ^ 1)) sn[p].next = d;
        if (!sn[p].len && (sn[p].wait -= dt) <= 0) snake_spawn(p);
    }
    for (sn_acc += dt; sn_acc >= SNAKE_STEP_MS; sn_acc -= SNAKE_STEP_MS) snake_step();
    return (sn_left -= dt) <= 0;
}
static void snake_draw(lv_draw_ctx_t *dc)
{
    rect(dc, SX, SY, SW * SC, SH * SC, C_FIELD, 0);
    for (int k = 0; k < APPLES; k++)
        rect(dc, SX + apple[k].x * SC + 3, SY + apple[k].y * SC + 3, SC - 6, SC - 6,
             C_FOOD, LV_RADIUS_CIRCLE);
    for (int p = 0; p < np; p++)
        for (int i = sn[p].len - 1; i >= 0; i--) {
            int x = SX + sn[p].c[i].x * SC, y = SY + sn[p].c[i].y * SC;
            rect(dc, x + 1, y + 1, SC - 2, SC - 2, P_COL[p], i ? 8 : 12);
            if (i) continue;
            int up = sn[p].dir >= 2, cx = x + 13 + DX[sn[p].dir] * 6, cy = y + 13 + DY[sn[p].dir] * 6;
            for (int s = -7; s <= 7; s += 14)
                rect(dc, cx + (up ? s : 0), cy + (up ? 0 : s), 6, 6, 0x000000, 0);
        }
}

/* --- tetris ---------------------------------------------------------
 * The remote's engine, one board each. Two or more rows at once push rows
 * with a hole up from the other player's floor. */
#define TC 32
#define TY 56
#define GREY_CELL (TETRIS_PIECE_COUNT + 1)
#define GHOST     (TETRIS_PIECE_COUNT + 2)
static tetris_engine_t tg[2];
static uint8_t shown[2][TETRIS_BOARD_HEIGHT][TETRIS_BOARD_WIDTH];
static int fall_ms[2], side_ms[2], soft_ms[2];
static const uint32_t T_COL[] = { 0, 0x39B6FF, 0xFFD200, 0xB46BFF, 0x04DE71, 0xFF3B30,
                                  0x4C6FFF, 0xFF8A1F, 0x6B6D6B, 0x303030 };

static int board_x(int p) { return np == 1 ? 480 : p ? 800 : 160; }
static int next_x(int p)  { return np == 1 ? 832 : p ? 680 : 504; }

static void tetris_show(int p)
{
    uint8_t now[TETRIS_BOARD_HEIGHT][TETRIS_BOARD_WIDTH];
    tetris_piece_cell_t c[TETRIS_PIECE_CELLS];
    memcpy(now, tg[p].board, sizeof now);
    if (!tg[p].game_over) {
        tetris_engine_t g = tg[p];
        while (tetris_engine_move(&g, 0, 1)) { }
        tetris_engine_get_piece_cells(g.current_piece, g.rotation, c);
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < TETRIS_PIECE_CELLS; i++) {
                int x = tg[p].piece_x + c[i].x, y = (pass ? tg[p].piece_y : g.piece_y) + c[i].y;
                if (y >= 0) now[y][x] = pass ? tg[p].current_piece + 1 : GHOST;
            }
    }
    for (int y = 0; y < TETRIS_BOARD_HEIGHT; y++) {
        int a = TETRIS_BOARD_WIDTH, b = -1;
        for (int x = 0; x < TETRIS_BOARD_WIDTH; x++)
            if (now[y][x] != shown[p][y][x]) { a = LV_MIN(a, x); b = x; }
        if (b >= 0) dirty(board_x(p) + a * TC, TY + y * TC, (b - a + 1) * TC, TC);
    }
    memcpy(shown[p], now, sizeof now);
}
static void tetris_start(void)
{
    for (int p = 0; p < np; p++) {
        tetris_engine_init(&tg[p], rnd(TETRIS_PIECE_COUNT), rnd(TETRIS_PIECE_COUNT));
        fall_ms[p] = side_ms[p] = soft_ms[p] = 0;
        memset(shown[p], 0, sizeof shown[p]);
        tetris_show(p);
    }
}
static void tetris_garbage(int p, int rows)
{
    tetris_engine_t *g = &tg[p];
    int hole = rnd(TETRIS_BOARD_WIDTH);
    while (rows-- > 0) {
        memmove(g->board[0], g->board[1], sizeof g->board - sizeof g->board[0]);
        memset(g->board[TETRIS_BOARD_HEIGHT - 1], GREY_CELL, TETRIS_BOARD_WIDTH);
        g->board[TETRIS_BOARD_HEIGHT - 1][hole] = 0;
        g->piece_y--;                                /* so the rising floor cannot swallow it */
    }
}
static void tetris_down(int p)
{
    int next = rnd(TETRIS_PIECE_COUNT);
    if (next == (int)tg[p].next_piece) next = rnd(TETRIS_PIECE_COUNT);     /* fewer repeats */
    tetris_piece_t was = tg[p].next_piece;
    tetris_engine_step_down(&tg[p], next);
    fall_ms[p] = 0;
    if (np == 2 && tg[p].last_cleared_lines > 1) {
        tetris_garbage(!p, tg[p].last_cleared_lines - 1);
        tetris_show(!p);
    }
    if (was != tg[p].next_piece) dirty(next_x(p), TY + 48, 96, 48);
}
static int tetris_play(int dt)
{
    for (int p = 0; p < np; p++) {
        unsigned t = pads_taps(p), h = pads_held(p);
        int side = h & P_LEFT ? -1 : h & P_RIGHT ? 1 : 0;
        if (t & (P_LEFT | P_RIGHT)) {
            tetris_engine_move(&tg[p], t & P_LEFT ? -1 : 1, 0);
            side_ms[p] = -220;                       /* wait before a held button repeats */
        } else if (side && (side_ms[p] += dt) >= 60) {
            tetris_engine_move(&tg[p], side, 0);
            side_ms[p] = 0;
        }
        if (t & (P_A | P_UP)) tetris_engine_rotate(&tg[p]);
        if (t & P_DROP) {
            while (tetris_engine_move(&tg[p], 0, 1)) { }
            tetris_down(p);
        } else if (t & P_DOWN) {
            tetris_down(p);
            soft_ms[p] = -160;                       /* a new piece should not inherit the drop */
        } else if (h & P_DOWN && (soft_ms[p] += dt) >= 45) {
            tetris_down(p);
            soft_ms[p] = 0;
        }
        fall_ms[p] += dt;
        if (fall_ms[p] >= LV_MAX(100, 700 - 60 * (tg[p].level - 1))) tetris_down(p);
        tetris_show(p);
    }
    return tg[0].game_over || (np == 2 && tg[1].game_over);
}
static void tetris_draw(lv_draw_ctx_t *dc)
{
    for (int p = 0; p < np; p++) {
        int x0 = board_x(p);
        rect(dc, x0 - 4, TY - 4, 10 * TC + 8, 20 * TC + 8, P_COL[p], 6);
        rect(dc, x0, TY, 10 * TC, 20 * TC, C_FIELD, 0);
        for (int y = 0; y < TETRIS_BOARD_HEIGHT; y++)
            for (int x = 0; x < TETRIS_BOARD_WIDTH; x++)
                if (shown[p][y][x])
                    rect(dc, x0 + x * TC + 1, TY + y * TC + 1, TC - 2, TC - 2, T_COL[shown[p][y][x]], 4);
        tetris_piece_cell_t c[TETRIS_PIECE_CELLS];
        tetris_engine_get_piece_cells(tg[p].next_piece, 0, c);
        for (int i = 0; i < TETRIS_PIECE_CELLS; i++)
            rect(dc, next_x(p) + c[i].x * 24 + 1, TY + 48 + c[i].y * 24 + 1, 22, 22,
                 T_COL[tg[p].next_piece + 1], 3);
    }
}

/* --- pong: pong_core.c has the rules, this is the show ---------------
 * No screen shake: a full redraw takes 25 ms here, a normal frame 1. The hits
 * freeze, spark, kick the paddle and rumble the controller instead. */
#define TRAIL   7
#define SPARKS  40
#define LUNGE   12
#define GLOW    6
#define GOLD    0xFFD200
#define VIOLET  0xB46BFF             /* the super smash, and a paddle charged for it */
#define GC      20                   /* the court is a field of dots, lit by the ball */
#define GR      11
#define GX(c)   (32 + (c) * 64)
#define GY(r)   (40 + (r) * 64)
#define GLEVELS 6
#define C_DOT   0x3C3C3C
#define RINGS   5
#define RING_R  104                  /* centre circle */
static const uint32_t ORB_COL[N_ORBS] = { C_WHITE, 0x04DE71, 0xFFD200, 0x9FE8FF };
static pong_t pg;
static struct { float x, y, vx, vy; int ms; uint32_t col; } spark[SPARKS];
static struct { int16_t x, y; } trail[PONG_BALLS][TRAIL];     /* newest first; x = -999: none */
static struct { int x, y, h, look; } pad_was[2];
static int trail_ms, call_ms, orb_was;
static struct { float heat; uint8_t lvl; uint32_t col; } dots[GR][GC];
static struct { float x, y, r, far; uint32_t col; } ring[RINGS];      /* spreading from a hit; far 0: free */
static int pop_ms[2], pop_was[2], hurt_ms[2], hurt_on[2];         /* a score lighting up, a half that let one in */
static int kmh;
static float lunge[2], bar[2];       /* as drawn: they glide to where the game has them */
static uint32_t mid_col;

static tune_t tune[2];               /* each player's own racket */

static void buzz(int p, int strength, int ms) { if (tune[p].v[T_RUMBLE]) pads_rumble(p, strength * tune[p].v[T_RUMBLE] / 100, ms); }
static void racket_in(int p)
{
    ppad_t *d = &pg.p[p];
    d->tilt = tune_out(&tune[p], pads_tilt(p));
    d->tau = tune[p].v[T_INERTIA];
    d->top = LV_MIN(tune[p].v[T_SENS], 100) / 100.0f;
}

static void circle_dirty(int x, int y, int r) { dirty(x - r - 1, y - r - 1, 2 * r + 3, 2 * r + 3); }

static uint32_t fade(uint32_t c, int k, int of)
{
    return (c >> 16 & 255) * k / of << 16 | (c >> 8 & 255) * k / of << 8 | (c & 255) * k / of;
}
static uint32_t tint(uint32_t a, uint32_t b, int k, int of)         /* a, k/of of the way to b */
{
    return fade(a, of - k, of) + fade(b, k, of);
}
static void ripple(float x, float y, float far, uint32_t col)
{
    for (int i = 0; i < RINGS; i++) {
        if (ring[i].far > 0) continue;
        ring[i].x = x; ring[i].y = y; ring[i].r = 0; ring[i].far = far; ring[i].col = col;
        return;
    }
}
/* Each dot has a heat: the ball and passing ripples raise it, time cools it.
 * Only dots whose drawn level changed are redrawn. */
static void dots_step(int dt)
{
    for (int i = 0; i < RINGS; i++)
        if (ring[i].far > 0 && (ring[i].r += 1.1f * dt) > ring[i].far) ring[i].far = 0;
    for (int r = 0; r < GR; r++) for (int c = 0; c < GC; c++) {
        float h = dots[r][c].heat - dt / 480.0f;
        for (int i = 0; i < PONG_BALLS; i++) {
            const pball_t *b = &pg.b[i];
            float dx = b->x - GX(c), dy = b->y - GY(r), d2 = dx * dx + dy * dy;
            if (!b->on || d2 > 105 * 105) continue;
            float v = 0.4f * (1 - d2 / (105 * 105));        /* a hint: the ball is what to watch */
            if (v > h) { h = v; dots[r][c].col = b->smash ? b->smash == 2 ? VIOLET : GOLD : b->last < 0 ? C_WHITE : P_COL[b->last]; }
        }
        for (int i = 0; i < RINGS; i++) {
            if (ring[i].far <= 0) continue;
            float dx = ring[i].x - GX(c), dy = ring[i].y - GY(r), d2 = dx * dx + dy * dy;
            float in = LV_MAX(ring[i].r - 36, 0), out = ring[i].r + 36, v = 1 - 0.8f * ring[i].r / ring[i].far;
            if (d2 >= in * in && d2 <= out * out && v > h) { h = v; dots[r][c].col = ring[i].col; }
        }
        dots[r][c].heat = LV_MAX(h, 0);
        int l = (int)(dots[r][c].heat * GLEVELS + 0.5f);
        if (l == dots[r][c].lvl) continue;
        dots[r][c].lvl = l;
        dirty(GX(c) - 8, GY(r) - 8, 16, 16);
    }
}
static void speed_read(void)
{
    float v = 0;
    for (int i = 0; i < PONG_BALLS; i++)
        if (pg.b[i].on) v = LV_MAX(v, pg.b[i].vx * pg.b[i].vx + pg.b[i].vy * pg.b[i].vy);
    kmh = (int)(sqrtf(v) * 100 + 0.5f);
    dirty(540, 640, 200, 60);
}
/* A half that let one in flashes: four strips, one after the other from the
 * goal line, as lighting it all at once takes longer than a frame. */
#define STRIP   (PONG_W / 8)
#define HURT_MS 220
static int strip_x(int p, int k) { return p ? PONG_W - (k + 1) * STRIP : k * STRIP; }
static void hurt_step(int p, int dt)
{
    int on = 0;
    if (hurt_ms[p] > 0 && (hurt_ms[p] -= dt) > 0)
        for (int k = 0; k < 4; k++) {
            int t = HURT_MS - hurt_ms[p] - k * 34;
            if (t >= 0 && t < 85) on |= 1 << k;
        }
    for (int k = 0; k < 4; k++)
        if ((on ^ hurt_on[p]) >> k & 1) dirty(strip_x(p, k), 0, STRIP, PONG_H);
    hurt_on[p] = on;
}
/* The middle heats up with the rally, or takes the colour of whoever could win now. */
static uint32_t middle_col(void)
{
    int mp = pong_match_point(&pg);
    return pg.rally >= 14 ? 0xFF3B30 : pg.rally >= 9 ? C_P1 : pg.rally >= 5 ? GOLD : mp >= 0 ? P_COL[mp] : 0x4A4A4A;
}

static void burst(float x, float y, int n, float speed, uint32_t col)
{
    for (int i = 0; i < SPARKS && n; i++) {
        if (spark[i].ms > 0) continue;
        spark[i].x = x;
        spark[i].y = y;
        spark[i].vx = (rnd(201) - 100) / 100.0f * speed;
        spark[i].vy = (rnd(201) - 100) / 100.0f * speed;
        spark[i].ms = 250 + rnd(350);
        spark[i].col = col;
        n--;
    }
}
static void call_out(const char *s, uint32_t col, int ms)
{
    lv_obj_set_style_text_color(lbl_mid, lv_color_hex(col), 0);
    put(lbl_mid, s);
    call_ms = ms;
}

static int pong_look(int p)          /* what changes a paddle's picture, besides where it is */
{
    const ppad_t *d = &pg.p[p];
    int blink = (d->big > 0 && d->big < 1500 && d->big / 150 % 2) || (d->ice > 0 && d->ice < 900 && d->ice / 150 % 2);
    return (d->swing > 0) | (d->ice > 0) << 1 | d->shield << 2 | (d->cool > 0) << 3 | blink << 4 | (d->super > 0) << 5 | (int)bar[p] << 6;
}
static float glide(float at, float to, float step) { return at < to ? LV_MIN(at + step, to) : LV_MAX(at - step, to); }
static int pong_px(int p) { int k = (int)lunge[p]; return p ? PONG_W - PONG_FACE - k : PONG_FACE - PONG_PW + k; }
static void pong_moving_dirty(void)
{
    for (int i = 0; i < PONG_BALLS; i++) {
        if (pg.b[i].on) circle_dirty((int)pg.b[i].x, (int)pg.b[i].y, PONG_R + GLOW);
        for (int k = 0; k < TRAIL; k++)
            if (trail[i][k].x != -999) circle_dirty(trail[i][k].x, trail[i][k].y, PONG_R);
    }
    for (int i = 0; i < SPARKS; i++)
        if (spark[i].ms > 0) dirty((int)spark[i].x - 5, (int)spark[i].y - 5, 11, 11);
}

static void pong_start(void)
{
    pong_init(&pg, np == 1, seed);
    memset(spark, 0, sizeof spark);
    memset(pad_was, 0, sizeof pad_was);
    for (int i = 0; i < PONG_BALLS; i++) for (int k = 0; k < TRAIL; k++) trail[i][k].x = -999;
    memset(dots, 0, sizeof dots);
    memset(ring, 0, sizeof ring);
    call_ms = kmh = pop_ms[0] = pop_ms[1] = pop_was[0] = pop_was[1] = hurt_ms[0] = hurt_ms[1] = hurt_on[0] = hurt_on[1] = 0;
    mid_col = middle_col();
    lunge[0] = lunge[1] = bar[0] = bar[1] = 0;
    speed_read();
    orb_was = -1;
    put(lbl_mid, "");
    lv_obj_invalidate(arena);
}

static void pong_show_events(void)
{
    static const char *ORB_SAY[N_ORBS] = { "MULTIBALL!", "BIG PADDLE!", "SHIELD!", "FREEZE!" };
    for (int i = 0; i < pg.n_ev; i++) {
        int p = pg.ev[i].p;
        float x = pg.ev[i].x, y = pg.ev[i].y;
        switch (pg.ev[i].type) {
        case PE_HIT:
            burst(x, y, 4, 0.25f, P_COL[p]);
            ripple(x, y, 260, P_COL[p]);
            buzz(p, 25, 60);
            break;
        case PE_SMASH:
            burst(x, y, 16, 0.6f, GOLD);
            ripple(x, y, 620, GOLD);
            buzz(p, 100, 160);
            call_out("SMASH!", P_COL[p], 600);
            break;
        case PE_SUPER:
            burst(x, y, 30, 0.9f, VIOLET);
            ripple(x, y, 1100, VIOLET);
            buzz(p, 100, 350);
            call_out("SUPER SMASH!", VIOLET, 900);
            break;
        case PE_READY:
            buzz(p, 60, 250);
            call_out("SUPER READY: L2 + R2", P_COL[p], 1300);
            break;
        case PE_SAVE:
            burst(x, y, 10, 0.4f, C_WHITE);
            ripple(x, y, 420, C_WHITE);
            buzz(p, 60, 120);
            call_out("WHAT A SAVE!", P_COL[p], 900);
            break;
        case PE_ORB:
            burst(x, y, 16, 0.4f, ORB_COL[(orb_was + N_ORBS) % N_ORBS]);
            ripple(x, y, 480, ORB_COL[(orb_was + N_ORBS) % N_ORBS]);
            call_out(ORB_SAY[(orb_was + N_ORBS) % N_ORBS], P_COL[p], 1100);
            buzz(p, 50, 200);
            break;
        case PE_BLOCK:
            burst(x, y, 12, 0.4f, GOLD);
            ripple(x, y, 480, GOLD);
            call_out("BLOCKED!", P_COL[p], 900);
            break;
        case PE_GOAL:
            burst(x, y, 30, 0.7f, P_COL[p]);
            buzz(!p, 100, 350);
            ripple(x, y, 1500, P_COL[p]);
            call_out("GOAL!", P_COL[p], 800);
            pop_ms[p] = 900;
            hurt_ms[!p] = HURT_MS;
            break;
        case PE_WALL:
            burst(x, y, 3, 0.2f, C_WHITE);
            break;
        }
    }
}

static void rackets_move(float dt)
{
    for (int p = 0; p < 2; p++) {
        int out = pg.p[p].swing > 0;
        lunge[p] = glide(lunge[p], out ? LUNGE : 0, (out ? 0.4f : 0.12f) * dt);
        bar[p] = glide(bar[p], pg.p[p].charge, 0.15f * dt);
        int x = pong_px(p), y = (int)pg.p[p].y, ph = (int)pg.p[p].h, look = pong_look(p);
        if (x != pad_was[p].x || y != pad_was[p].y || ph != pad_was[p].h || look != pad_was[p].look) {
            dirty(pad_was[p].x - GLOW, pad_was[p].y - GLOW, PONG_PW + 2 * GLOW, pad_was[p].h + 2 * GLOW);
            dirty(x - GLOW, y - GLOW, PONG_PW + 2 * GLOW, ph + 2 * GLOW);
            if ((look ^ pad_was[p].look) & 4) dirty(p ? PONG_W - 16 : 0, 0, 16, PONG_H);
        }
        pad_was[p].x = x; pad_was[p].y = y; pad_was[p].h = ph; pad_was[p].look = look;
    }
}
static int pong_play(float dt)
{
    unsigned h[2] = { pads_held(0), pads_held(1) }, t[2] = { pads_taps(0), pads_taps(1) };
    orb_was = pg.orb;
    float ox = pg.ox, oy = pg.oy;
    pong_moving_dirty();

    for (int p = 0; p < np; p++) racket_in(p);
    int over = pong_step(&pg, h, t, dt);
    pong_show_events();
    dots_step(dt);
    if (pg.n_ev) speed_read();
    if (middle_col() != mid_col) {
        mid_col = middle_col();
        dirty(636, 0, 8, PONG_H);
        dirty(640 - RING_R, 360 - RING_R, 2 * RING_R, 2 * RING_R);
        dirty(540, 640, 200, 60);
    }
    for (int p = 0; p < 2; p++) {
        hurt_step(p, dt);
        pop_ms[p] = LV_MAX(pop_ms[p] - dt, 0);
        int k = (pop_ms[p] + 149) / 150;
        if (k != pop_was[p]) dirty(320 + p * 640 - 140, 200, 280, 250);
        pop_was[p] = k;
    }

    if ((trail_ms += dt) >= 16) {
        trail_ms = 0;
        for (int i = 0; i < PONG_BALLS; i++) {
            int show = pg.b[i].on && pg.serve_ms <= 0, x = (int)pg.b[i].x, y = (int)pg.b[i].y;
            /* A super smash outruns its trail: put one halfway too, or it is loose dots. */
            for (int half = show && pg.b[i].smash == 2 && trail[i][0].x != -999; half >= 0; half--) {
                memmove(&trail[i][1], &trail[i][0], sizeof trail[i] - sizeof trail[i][0]);
                trail[i][0].x = !show ? -999 : half ? (x + trail[i][1].x) / 2 : x;
                trail[i][0].y = half ? (y + trail[i][1].y) / 2 : y;
            }
        }
    }
    for (int i = 0; i < SPARKS; i++) {
        if (spark[i].ms <= 0) continue;
        spark[i].ms -= dt;
        spark[i].x += spark[i].vx * dt;
        spark[i].y += spark[i].vy * dt;
        spark[i].vy += 0.0012f * dt;
    }
    pong_moving_dirty();
    if (pg.orb != orb_was) {
        circle_dirty((int)ox, (int)oy, PONG_ORB_R);
        circle_dirty((int)pg.ox, (int)pg.oy, PONG_ORB_R);
    }
    rackets_move(dt);

    /* The middle: a call for a moment, else match point, else a long rally. */
    if ((call_ms -= dt) <= 0) {
        int mp = pong_match_point(&pg);
        char s[24] = "";
        if (pg.rally >= 5) snprintf(s, sizeof s, "RALLY %d", pg.rally);
        else if (mp >= 0) snprintf(s, sizeof s, "MATCH POINT");
        if (strcmp(s, lv_label_get_text(lbl_mid))) call_out(s, pg.rally < 5 && mp >= 0 ? P_COL[mp] : C_WHITE, 0);
        call_ms = 0;
    }
    return over;
}

static void orb_draw(lv_draw_ctx_t *dc, int orb, int x, int y)
{
    int r = PONG_ORB_R;
    uint32_t c = ORB_COL[orb];
    rect(dc, x - r, y - r, 2 * r, 2 * r, c, LV_RADIUS_CIRCLE);
    rect(dc, x - r + 5, y - r + 5, 2 * r - 10, 2 * r - 10, 0x101010, LV_RADIUS_CIRCLE);
    switch (orb) {
    case ORB_MULTI:                                  /* three balls */
        rect(dc, x - 6, y - 18, 13, 13, c, LV_RADIUS_CIRCLE);
        rect(dc, x - 17, y + 2, 13, 13, c, LV_RADIUS_CIRCLE);
        rect(dc, x + 5, y + 2, 13, 13, c, LV_RADIUS_CIRCLE);
        break;
    case ORB_BIG:    rect(dc, x - 5, y - 20, 10, 40, c, 5); break;       /* a paddle */
    case ORB_SHIELD:                                 /* a wall, and a ball kept out */
        rect(dc, x + 8, y - 17, 5, 34, c, 0);
        rect(dc, x - 16, y - 7, 14, 14, c, LV_RADIUS_CIRCLE);
        break;
    default:                                         /* pause bars: they stop */
        rect(dc, x - 13, y - 14, 9, 28, c, 2);
        rect(dc, x + 4, y - 14, 9, 28, c, 2);
    }
}
static void court_draw(lv_draw_ctx_t *dc)
{
    const lv_area_t *clip = dc->clip_area;
    char s[24];
    for (int p = 0; p < 2; p++) {
        int x = p * PONG_W / 2;
        for (int k = 0; k < 4; k++) rect(dc, strip_x(p, k), 0, STRIP, PONG_H, fade(P_COL[p], hurt_on[p] >> k & 1 ? 5 : 1, 12), 0);
        rect(dc, x, 0, PONG_W / 2, 4, fade(P_COL[p], 1, 2), 0);              /* the walls */
        rect(dc, x, PONG_H - 4, PONG_W / 2, 4, fade(P_COL[p], 1, 2), 0);
        snprintf(s, sizeof s, "%d", pg.p[p].pts);
        label(dc, x, 210, PONG_W / 2, s, &gb_num300, fade(P_COL[p], 6 + pop_was[p] * 2, 18), LV_TEXT_ALIGN_CENTER);
        label(dc, x, 660, PONG_W / 2, p && np == 1 ? "THE PI" : p ? "PLAYER 2" : "PLAYER 1", &gb_r24, fade(P_COL[p], 3, 5), LV_TEXT_ALIGN_CENTER);
    }
    int c0 = LV_MAX((clip->x1 - 40) / 64, 0), c1 = LV_MIN((clip->x2 + 32) / 64, GC - 1);
    int r0 = LV_MAX((clip->y1 - 48) / 64, 0), r1 = LV_MIN((clip->y2 + 24) / 64, GR - 1);
    for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) {
        int l = dots[r][c].lvl, w = 2 + l / 3;
        rect(dc, GX(c) - w, GY(r) - w, 2 * w, 2 * w, tint(C_DOT, dots[r][c].col, l, GLEVELS * 2), 0);
    }
    for (int y = 12; y < 620; y += 48)
        if (y + 24 <= 360 - RING_R || y >= 360 + RING_R) rect(dc, 636, y, 8, 24, mid_col, 0);
    lv_area_t a = { 640 - RING_R, 360 - RING_R, 640 + RING_R - 1, 360 + RING_R - 1 }, hit;
    if (_lv_area_intersect(&hit, &a, clip)) {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_opa = LV_OPA_TRANSP;
        d.border_width = 4;
        d.border_color = lv_color_hex(mid_col);
        d.radius = LV_RADIUS_CIRCLE;
        lv_draw_rect(dc, &d, &a);
    }
    if (kmh) {
        snprintf(s, sizeof s, "%d KM/H", kmh);
        label(dc, 540, 646, 200, s, &gb_num48, mid_col == 0x4A4A4A ? 0xB8BAB8 : mid_col, LV_TEXT_ALIGN_CENTER);
    }
}
static void paddle_draw(lv_draw_ctx_t *dc, int p)
{
    const ppad_t *d = &pg.p[p];
    int x = pong_px(p), y = (int)d->y, h = (int)d->h, look = pong_look(p);
    uint32_t c = look & 16 ? C_WHITE : d->ice > 0 ? 0x9FE8FF : P_COL[p];
    if (d->swing > 0) c = GOLD;
    if (d->super > 0) c = VIOLET;
    rect(dc, x - GLOW, y - GLOW, PONG_PW + 2 * GLOW, h + 2 * GLOW, fade(c, 1, 3), 12 + GLOW);
    rect(dc, x, y, PONG_PW, h, fade(c, 3, 5), 12);
    rect(dc, p ? x : x + 8, y, PONG_PW - 8, h, c, 8);                         /* the lit face */
    /* The core is the power: it grows with every return, and turns violet when
     * the super smash is ready. Dark while a normal smash recovers. */
    int core = 14 + (int)((h - 34) * bar[p] / PONG_FULL), full = bar[p] >= PONG_FULL;
    if (full) rect(dc, x + 6, y + (h - core) / 2 - 3, 12, core + 6, C_WHITE, 6);
    rect(dc, x + 9, y + (h - core) / 2, 6, core, full ? 0x7A2BE0 : d->cool > 0 ? fade(c, 1, 3) : C_WHITE, 3);
}
static void pong_draw(lv_draw_ctx_t *dc)
{
    static const uint32_t FIRE[TRAIL] = { GOLD, GOLD, 0xFFB000, 0xFF8A1F, C_P1, 0xD03A10, 0x8A2408 };
    court_draw(dc);
    if (pg.orb >= 0) orb_draw(dc, pg.orb, (int)pg.ox, (int)pg.oy);
    for (int p = 0; p < 2; p++) {
        if (pg.p[p].shield) rect(dc, p ? PONG_W - 12 : 4, 0, 8, PONG_H, GOLD, 0);
        paddle_draw(dc, p);
    }
    for (int i = 0; i < PONG_BALLS; i++) {
        const pball_t *b = &pg.b[i];
        uint32_t c = b->last < 0 ? C_WHITE : P_COL[b->last];
        int x = (int)b->x, y = (int)b->y;
        for (int k = TRAIL - 1; k > 0; k--) {
            int r = PONG_R * (TRAIL - k) / TRAIL;
            if (trail[i][k].x != -999)
                rect(dc, trail[i][k].x - r, trail[i][k].y - r, 2 * r, 2 * r, b->smash == 2 ? fade(VIOLET, TRAIL - k + 2, TRAIL + 1) : b->smash ? FIRE[k] : fade(c, TRAIL - k + 1, TRAIL + 2), LV_RADIUS_CIRCLE);
        }
        if (!b->on) continue;
        rect(dc, x - PONG_R - GLOW, y - PONG_R - GLOW, 2 * (PONG_R + GLOW), 2 * (PONG_R + GLOW), fade(b->smash == 2 ? VIOLET : b->smash ? GOLD : c, b->smash == 2 ? 4 : 2, 5), LV_RADIUS_CIRCLE);
        rect(dc, x - PONG_R, y - PONG_R, 2 * PONG_R, 2 * PONG_R, b->smash == 1 ? GOLD : b->smash ? C_WHITE : 0xE4E6E8, LV_RADIUS_CIRCLE);
        rect(dc, x - 8, y - 9, 9, 9, C_WHITE, LV_RADIUS_CIRCLE);               /* where the light hits it */
    }
    for (int i = 0; i < SPARKS; i++)
        if (spark[i].ms > 0) rect(dc, (int)spark[i].x - 4, (int)spark[i].y - 4, 8, 8, spark[i].col, 0);
}

/* --- tuning ----------------------------------------------------------
 * Both players at once, before a match or from its pause. The arrows pick and
 * change, so the stick is free to move the real racket at the screen's edge:
 * it runs on the game's own rules, in a match that never serves. */
#define TUNE_FILE  "pong_tune.txt"
#define TX(p)      (96 + (p) * 564)  /* 524 wide, clear of the rackets */
#define TROW(i)    (84 + (i) * 55)   /* the last row puts it all back */
#define TBAR_X     190
#define TBAR_W     230
#define TG_Y       462               /* the curve: stick across, speed up */
#define TG_W       300
#define TG_H       140
static pong_t   kept;                /* the paused match */
static int      tune_paused, tune_sel[2], tune_rep[2], tune_was[2];
static unsigned tune_held[2];

static void tune_load(void)
{
    static int loaded;
    char line[64];
    if (loaded++) return;
    for (int p = 0; p < 2; p++) tune_reset(&tune[p]);
    FILE *f = fopen(TUNE_FILE, "r");
    while (f && fgets(line, sizeof line, f)) tune_line(tune, line);
    if (f) fclose(f);
}
static void tune_save(void)
{
    FILE *f = fopen(TUNE_FILE ".tmp", "w");
    for (int k = 0; f && k < 2 * N_TUNE; k++) fprintf(f, "p%d_%s=%d\n", k / N_TUNE + 1, TUNES[k % N_TUNE].key, tune[k / N_TUNE].v[k % N_TUNE]);
    if (!f || fclose(f) || rename(TUNE_FILE ".tmp", TUNE_FILE)) perror(TUNE_FILE);
}
static void tune_row_dirty(int p, int i) { dirty(TX(p), TROW(i), 524, 50); }
static void tune_graph_dirty(int p) { dirty(TX(p), TG_Y, 524, TG_H); }
static void tune_pick(int p, int i)
{
    tune_row_dirty(p, tune_sel[p]);
    tune_sel[p] = i;
    tune_row_dirty(p, i);
    dirty(TX(p), 418, 524, 36);
}
static void tune_change(int p, int i, int v)
{
    int was = tune[p].v[i];
    tune_set(&tune[p], i, v);
    if (tune[p].v[i] == was) return;
    tune_row_dirty(p, i);
    tune_graph_dirty(p);
    if (i == T_RUMBLE) buzz(p, 100, 150);
}
static void tune_defaults(int p) { for (int i = 0; i < N_TUNE; i++) tune_change(p, i, TUNES[i].def); }

static void tune_draw(lv_draw_ctx_t *dc)
{
    rect(dc, 0, 0, 1280, 720, 0x000000, 0);
    for (int p = 0; p < 2; p++) {
        int x = TX(p), sel = tune_sel[p];
        char s[40];
        snprintf(s, sizeof s, "PLAYER %d", p + 1);
        label(dc, x, 22, 260, s, &gb_num48, P_COL[p], LV_TEXT_ALIGN_LEFT);
        label(dc, x + 224, 34, 300, pads_connected(p) ? "Arrows: set   Stick: try it" : "Controller off", &gb_r24, C_GREY, LV_TEXT_ALIGN_RIGHT);
        for (int i = 0; i <= N_TUNE; i++) {
            int y = TROW(i), on = i == sel;
            rect(dc, x, y, 524, 50, on ? 0x3A3C3A : 0x1C1C1C, 12);
            if (i == N_TUNE) { label(dc, x, y + 11, 524, "Back to standard (A)", &gb_r24, on ? C_WHITE : 0xB8BAB8, LV_TEXT_ALIGN_CENTER); break; }
            int w = TBAR_W * (tune[p].v[i] - TUNES[i].lo) / (TUNES[i].hi - TUNES[i].lo);
            label(dc, x + 16, y + 11, 170, TUNES[i].name, &gb_r24, on ? C_WHITE : 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
            rect(dc, x + TBAR_X, y + 21, TBAR_W, 8, 0x5A5C5A, 4);
            if (w) rect(dc, x + TBAR_X, y + 21, w, 8, P_COL[p], 4);
            rect(dc, x + TBAR_X + w - 11, y + 14, 22, 22, on ? C_WHITE : P_COL[p], LV_RADIUS_CIRCLE);
            snprintf(s, sizeof s, "%d%s", tune[p].v[i], TUNES[i].unit);
            label(dc, x + 424, y + 11, 88, s, &gb_r24, C_WHITE, LV_TEXT_ALIGN_RIGHT);
        }
        if (sel < N_TUNE) label(dc, x + 4, 422, 520, TUNES[sel].hint, &gb_r24, C_GREY, LV_TEXT_ALIGN_LEFT);

        rect(dc, x, TG_Y, TG_W, TG_H, 0x1C1C1C, 12);
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.width = 4;
        d.color = lv_color_hex(P_COL[p]);
        float t = pads_tilt(p), in = t < 0 ? -t : t;
        int gx = x + 16, gw = TG_W - 32, gy = TG_Y + TG_H - 16, gh = TG_H - 32;
        lv_point_t a = { gx, gy };
        for (int k = 1; k <= 40; k++) {
            lv_point_t b = { gx + gw * k / 40, gy - (int)(gh * tune_out(&tune[p], k / 40.0f)) };
            lv_draw_line(dc, &d, &a, &b);
            a = b;
        }
        rect(dc, gx + (int)(gw * in) - 9, gy - (int)(gh * tune_out(&tune[p], in)) - 9, 18, 18, C_WHITE, LV_RADIUS_CIRCLE);
        label(dc, x + 324, TG_Y + 10, 120, "Stick", &gb_r24, 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
        label(dc, x + 324, TG_Y + 52, 120, "Racket", &gb_r24, 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
        snprintf(s, sizeof s, "%d%%", (int)(in * 100 + 0.5f));
        label(dc, x + 424, TG_Y + 10, 88, s, &gb_r24, C_WHITE, LV_TEXT_ALIGN_RIGHT);
        snprintf(s, sizeof s, "%d%%", tune_was[p] % 1000);
        label(dc, x + 424, TG_Y + 52, 88, s, &gb_r24, C_WHITE, LV_TEXT_ALIGN_RIGHT);
        label(dc, x + 324, TG_Y + 96, 200, "of full speed", &gb_r24, C_GREY, LV_TEXT_ALIGN_LEFT);
        paddle_draw(dc, p);
    }
}

/* --- leaderboard ------------------------------------------------------
 * scores.csv, next to cat_log.csv. After a game whoever makes the top 8 signs
 * it, both players at once, each with their own controller (or by touch). */
#define ROWS       8
#define NAME_MAX_  12
#define NAMES      4                 /* offered to pick from, newest first */
#define SCORES_MAX 2000              /* ponytail: past this the oldest are not loaded; the file keeps them */
#define KEYS       33                /* QWERTY, three rows of 11 */
#define KEY_COLS   11
#define KEY_W      54
#define KEY_H      96
#define KEY_X      3
#define KEY_Y      270
static const char *GKEY[N_GAMES] = { "snake", "tetris", "pong" }, *GNAME[N_GAMES] = { "SNAKE", "TETRIS", "PONG" };
static const char *KEY[KEYS] = {
    "q","w","e","r","t","y","u","i","o","p","\xC3\xA5",
    "a","s","d","f","g","h","j","k","l","\xC3\xB6","\xC3\xA4",
    LV_SYMBOL_UP,"z","x","c","v","b","n","m","_",LV_SYMBOL_BACKSPACE,LV_SYMBOL_OK };
enum { K_SHIFT = 22, K_SPACE = 30, K_DEL, K_OK };
static score_t scores[SCORES_MAX], top[ROWS];
static int     n_scores, n_top, board_game, from_menu, winner;
static char    names[NAMES][24], last_name[PADS][24];
static int     n_names;
static enum { S_NONE, S_PICK, S_TYPE, S_DONE, S_SKIP } step[PADS];
static struct { int sel, rep, shift; unsigned held; long pts; char name[24]; } sg[PADS];

static void scores_load(void)
{
    static int loaded;
    char line[160];
    FILE *f;
    if (loaded++ || !(f = fopen("scores.csv", "r"))) return;
    while (fgets(line, sizeof line, f)) {
        if (n_scores == SCORES_MAX) memmove(scores, scores + 1, --n_scores * sizeof *scores);
        n_scores += score_parse(line, &scores[n_scores]);
    }
    fclose(f);
}
static void score_save(const score_t *s)
{
    char line[160];
    score_line(line, sizeof line, s);
    if (n_scores == SCORES_MAX) memmove(scores, scores + 1, --n_scores * sizeof *scores);
    scores[n_scores++] = *s;
    FILE *f = fopen("scores.csv", "a");
    if (!f || fputs(line, f) < 0 || fflush(f) || fsync(fileno(f))) perror("scores.csv");
    if (f) fclose(f);
}

static int sign_x(int p) { return step[!p] == S_NONE ? 340 : p ? 660 : 20; }     /* 600 wide, or centred if alone */
static int sign_rows(void) { return n_names + 2; }           /* the names, New name, Don't sign */

static void sign_dirty(int p) { dirty(sign_x(p), 0, 600, 720); }
static void sel_dirty(int p)
{
    int x = sign_x(p), i = sg[p].sel;
    if (step[p] == S_TYPE) dirty(x + KEY_X + i % KEY_COLS * KEY_W, KEY_Y + i / KEY_COLS * KEY_H, KEY_W, KEY_H);
    else dirty(x, 160 + i * 84, 600, 74);
}
static void sign_type(int p) { step[p] = S_TYPE; sg[p].sel = sg[p].shift = 0; sg[p].name[0] = 0; sign_dirty(p); }
static void sign_pick(int p)
{
    step[p] = S_PICK;
    sg[p].sel = 0;
    for (int i = 0; i < n_names; i++) if (!strcasecmp(names[i], last_name[p])) sg[p].sel = i;
    sign_dirty(p);
}
static void sign_done(int p)
{
    size_t l = strlen(sg[p].name);
    if (l && sg[p].name[l - 1] == ' ') sg[p].name[l - 1] = 0;
    if (!sg[p].name[0]) return;
    strcpy(last_name[p], sg[p].name);
    step[p] = S_DONE;
    sign_dirty(p);
}
static void sign_del(int p)
{
    if (!sg[p].name[0]) { sign_pick(p); return; }
    name_del(sg[p].name);
    dirty(sign_x(p), 160, 600, 84);
}
static const char *key_text(int p, int i, char ch[8])
{
    strcpy(ch, KEY[i]);
    if (sg[p].shift && i != K_SHIFT && i < K_SPACE) key_upper(ch);
    return ch;
}
static void sign_press(int p)
{
    int i = sg[p].sel;
    if (step[p] == S_PICK) {
        if (i < n_names) { strcpy(sg[p].name, names[i]); sign_done(p); }
        else if (i == n_names) sign_type(p);
        else { step[p] = S_SKIP; sign_dirty(p); }
    } else if (step[p] == S_TYPE) {
        if (i == K_OK) sign_done(p);
        else if (i == K_DEL) sign_del(p);
        else {
            char ch[8];
            int was = sg[p].shift;
            if (i != K_SHIFT) name_add(sg[p].name, i == K_SPACE ? " " : key_text(p, i, ch), NAME_MAX_);
            sg[p].shift = i == K_SHIFT && !was;      /* for one letter */
            dirty(sign_x(p), 160, 600, was != sg[p].shift ? KEY_Y + 3 * KEY_H - 160 : 84);
        }
    }
}
static void sign_move(int p, unsigned b)
{
    int i = sg[p].sel;
    sel_dirty(p);
    if (step[p] == S_PICK) {
        int n = sign_rows();
        i = (i + (b & P_DOWN ? 1 : b & P_UP ? n - 1 : 0)) % n;
    } else {
        int c = i % KEY_COLS, r = i / KEY_COLS;
        c = (c + (b & P_RIGHT ? 1 : b & P_LEFT ? KEY_COLS - 1 : 0)) % KEY_COLS;
        r = (r + (b & P_DOWN ? 1 : b & P_UP ? 2 : 0)) % 3;
        i = r * KEY_COLS + c;
    }
    sg[p].sel = i;
    sel_dirty(p);
}

/* Who won, in words, for the board: needs both names, so it waits for both. */
static void sign_store(void)
{
    for (int p = 0; p < PADS; p++) {
        if (step[p] != S_DONE) continue;
        score_t s = { .pts = sg[p].pts };
        time_t now = time(NULL);
        struct tm t = *localtime(&now);
        strftime(s.when, sizeof s.when, "%Y-%m-%dT%H:%M", &t);
        strcpy(s.game, GKEY[game]);
        strcpy(s.name, sg[p].name);
        if (np == 2 || game == G_PONG) {
            char other[24];
            if (np == 1) strcpy(other, "the Pi");
            else if (step[!p] == S_DONE) strcpy(other, sg[!p].name);
            else snprintf(other, sizeof other, "Player %d", !p + 1);
            int k = snprintf(s.note, sizeof s.note, "%s %s", winner < 0 ? "drew with" : winner == p ? "beat" : "lost to", other);
            if (game == G_PONG && k < (int)sizeof s.note) snprintf(s.note + k, sizeof s.note - k, " %d-%d", pg.p[p].pts, pg.p[!p].pts);
        }
        score_save(&s);
    }
    for (int p = 0; p < PADS; p++) step[p] = S_NONE;
}

static void board_open(int which)
{
    board_game = which;
    n_top = score_board(scores, n_scores, GKEY[which], top, ROWS);
    lv_obj_invalidate(arena);
}

/* Would this score make the board? */
static int makes_board(int which, long pts)
{
    score_t b[ROWS];
    int n = score_board(scores, n_scores, GKEY[which], b, ROWS);
    return pts > 0 && (n < ROWS || pts > b[ROWS - 1].pts);
}

static void sign_draw(lv_draw_ctx_t *dc)
{
    rect(dc, 0, 0, 1280, 720, 0x000000, 0);
    for (int p = 0; p < PADS; p++) {
        if (step[p] == S_NONE) continue;
        int x = sign_x(p);
        char s[64];
        snprintf(s, sizeof s, "%ld POINTS", sg[p].pts);
        label(dc, x, 32, 600, s, &gb_num48, P_COL[p], LV_TEXT_ALIGN_CENTER);
        label(dc, x, 96, 600, step[p] == S_PICK ? "You made the leaderboard! Who are you?" : step[p] == S_TYPE ? "Type your name" : "",
              &gb_r24, C_WHITE, LV_TEXT_ALIGN_CENTER);
        if (step[p] == S_PICK) {
            for (int i = 0; i < sign_rows(); i++) {
                int on = i == sg[p].sel;
                rect(dc, x, 160 + i * 84, 600, 74, on ? P_COL[p] : 0x303030, 20);
                label(dc, x + 28, 178 + i * 84, 544, i < n_names ? names[i] : i == n_names ? "New name" : "Don't sign",
                      &gb_b32, on ? 0x191A1D : i < n_names ? C_WHITE : 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
            }
        } else if (step[p] == S_TYPE) {
            rect(dc, x + 12, 164, 576, 76, 0x303030, 20);
            snprintf(s, sizeof s, "%s_", sg[p].name);
            label(dc, x + 12, 182, 576, s, &gb_b32, C_WHITE, LV_TEXT_ALIGN_CENTER);
            for (int i = 0; i < KEYS; i++) {
                int on = i == sg[p].sel, kx = x + KEY_X + i % KEY_COLS * KEY_W, ky = KEY_Y + i / KEY_COLS * KEY_H;
                rect(dc, kx + 3, ky + 3, KEY_W - 6, KEY_H - 6, on ? P_COL[p] : i == K_SHIFT && sg[p].shift ? 0x6B6D6B : 0x303030, 12);
                label(dc, kx, ky + 28, KEY_W, key_text(p, i, s), &gb_b32, on ? 0x191A1D : C_WHITE, LV_TEXT_ALIGN_CENTER);
            }
            label(dc, x, 600, 600, "Shoulder button: delete     Start: done", &gb_r24, C_GREY, LV_TEXT_ALIGN_CENTER);
        } else {
            label(dc, x, 300, 600, step[p] == S_DONE ? sg[p].name : "Not signed", &gb_b32, C_WHITE, LV_TEXT_ALIGN_CENTER);
            label(dc, x, 350, 600, "Waiting for the other player", &gb_r24, C_GREY, LV_TEXT_ALIGN_CENTER);
        }
    }
}

#define TAB_X(i) (744 + (i) * 168)
static void page_head(lv_draw_ctx_t *dc, const char *title)
{
    rect(dc, 0, 0, 1280, 720, 0x000000, 0);
    label(dc, 48, 34, 600, title, &gb_num48, C_WHITE, LV_TEXT_ALIGN_LEFT);
    for (int i = 0; i < N_GAMES; i++) {
        int on = i == board_game;
        rect(dc, TAB_X(i), 28, 156, 60, on ? C_P1 : 0x303030, 30);
        label(dc, TAB_X(i), 34, 156, GNAME[i], &gb_num48, on ? 0x191A1D : C_WHITE, LV_TEXT_ALIGN_CENTER);
    }
}
/* How to play: only ever opened by hand, from the games menu. */
static void rules_draw(lv_draw_ctx_t *dc)
{
    static const struct {
        const char *goal, *head;
        struct { const char *icon, *what, *how; } r[2][4];      /* left: the controls. An orb has no icon */
    } R[N_GAMES] = {
        { "Eat the most apples in 2 minutes.", "Good to know", {
            { { LV_SYMBOL_UP LV_SYMBOL_DOWN, "Steer", "With the arrows or the stick" } },
            { { "+1", "Eat", "Every apple makes you longer" },
              { "-2", "Crash", "Costs two apples, then you are back" },
              { LV_SYMBOL_LOOP, "Edges", "Out on one side, in on the other" } } } },
        { "Fill rows to clear them. With two players, the last one standing wins.", "Good to know", {
            { { LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, "Move", "Left and right. Down goes faster" },
              { "A", "Turn", "A, B, X or Y" },
              { "L R", "Drop", "A shoulder button drops it at once" } },
            { { LV_SYMBOL_EYE_OPEN, "Shadow", "Shows where the piece will land" },
              { LV_SYMBOL_UP, "Attack", "Clear 2 rows at once to lift their floor" } } } },
        { "First to 7, and 2 ahead. Every hit is faster, and charges your paddle.", "Orbs: hit one with the ball to win it", {
            { { LV_SYMBOL_UP LV_SYMBOL_DOWN, "Move", "Arrows or stick: tilt more, go faster" },
              { "A", "Smash", "Press A just as the ball arrives" },
              { LV_SYMBOL_REFRESH, "Slide", "Move as you hit: curves, charges more" },
              { "L2 R2", "Super smash", "Both, when charged: 4x the speed" } },
            { { NULL, "Three balls", "Two extra balls join in" },
              { NULL, "Big paddle", "Yours grows for 9 seconds" },
              { NULL, "Shield", "Stops one goal for you" },
              { NULL, "Freeze", "Slows the other player down" } } } },
    };
    page_head(dc, "HOW TO PLAY");
    label(dc, 48, 646, 290, "Start: pause   Select: leave", &gb_r24, C_GREY, LV_TEXT_ALIGN_LEFT);
    label(dc, 48, 108, 1184, R[board_game].goal, &gb_b32, C_WHITE, LV_TEXT_ALIGN_LEFT);
    for (int c = 0; c < 2; c++) {
        int x = 32 + c * 614;
        label(dc, x + 16, 162, 580, c ? R[board_game].head : "Controls", &gb_r24, C_GREY, LV_TEXT_ALIGN_LEFT);
        for (int i = 0; i < 4 && R[board_game].r[c][i].what; i++) {
            int y = 200 + i * 102;
            const char *icon = R[board_game].r[c][i].icon;
            rect(dc, x, y, 602, 92, 0x1C1C1C, 14);
            if (icon) label(dc, x, y + 26, 110, icon, &gb_b32, C_P1, LV_TEXT_ALIGN_CENTER);
            else orb_draw(dc, i, x + 55, y + 46);
            label(dc, x + 118, y + 10, 470, R[board_game].r[c][i].what, &gb_b32, C_WHITE, LV_TEXT_ALIGN_LEFT);
            label(dc, x + 118, y + 52, 470, R[board_game].r[c][i].how, &gb_r24, 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
        }
    }
}
static void board_draw(lv_draw_ctx_t *dc)
{
    static const char *MON[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char s[64], now[17];
    time_t t = time(NULL);
    strftime(now, sizeof now, "%Y-%m-%d", localtime(&t));
    page_head(dc, "LEADERBOARD");
    if (!n_top) label(dc, 0, 320, 1280, "Nobody yet. Play a game and be the first.", &gb_b32, C_GREY, LV_TEXT_ALIGN_CENTER);
    for (int i = 0; i < n_top; i++) {
        const score_t *r = &top[i];
        static const uint32_t MEDAL[3] = { 0xFFD200, 0xC8CCD0, 0xD08A4E };
        int y = 116 + i * 60, mo = 0, d = 0, yr = 0, fresh = r >= top && !from_menu &&
            (!strcasecmp(r->name, last_name[0]) || !strcasecmp(r->name, last_name[1])) && !strncmp(r->when, now, 10);
        rect(dc, 32, y, 1216, 54, fresh ? 0x3A3C3A : 0x1C1C1C, 14);
        snprintf(s, sizeof s, "%d", i + 1);
        label(dc, 48, y + 4, 60, s, &gb_num48, i < 3 ? MEDAL[i] : C_GREY, LV_TEXT_ALIGN_CENTER);
        label(dc, 128, y + 8, 330, r->name, &gb_b32, C_WHITE, LV_TEXT_ALIGN_LEFT);
        snprintf(s, sizeof s, "%ld", r->pts);
        label(dc, 440, y + 4, 180, s, &gb_num48, i < 3 ? MEDAL[i] : C_WHITE, LV_TEXT_ALIGN_RIGHT);
        label(dc, 660, y + 13, 350, r->note, &gb_r24, 0xB8BAB8, LV_TEXT_ALIGN_LEFT);
        sscanf(r->when, "%d-%d-%dT", &yr, &mo, &d);
        snprintf(s, sizeof s, "%d %s %d, %s", d, MON[LV_CLAMP(1, mo, 12) - 1], yr, r->when + 11);
        label(dc, 960, y + 13, 270, s, &gb_r24, 0xB8BAB8, LV_TEXT_ALIGN_RIGHT);
    }
}

/* --- shared --------------------------------------------------------- */
static void draw_cb(lv_event_t *e)
{
    lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
    if (state == SIGN) { sign_draw(dc); return; }
    if (state == BOARD) { board_draw(dc); return; }
    if (state == RULES) { rules_draw(dc); return; }
    if (state == TUNE) { tune_draw(dc); return; }
    if (game == G_SNAKE) snake_draw(dc);
    else if (game == G_TETRIS) tetris_draw(dc);
    else pong_draw(dc);
}

static int score(int p)
{
    return game == G_SNAKE ? sn[p].score : game == G_TETRIS ? (int)tg[p].score : pg.p[p].pts;
}
static void scores_show(void)
{
    char s[24];
    for (int p = 0; p < np && game != G_PONG; p++) {      /* Pong has them in the court */
        snprintf(s, sizeof s, "%d", score(p));
        put(lbl_score[p], s);
    }
    if (game == G_SNAKE) {
        int left = (LV_MAX(sn_left, 0) + 999) / 1000;
        snprintf(s, sizeof s, "%d:%02d", left / 60, left % 60);
        put(lbl_mid, s);
    }
}

static void again_cb(lv_event_t *e);
static void menu_cb(lv_event_t *e) { (void)e; games_stop(); }
static void panel_close(void)
{
    if (panel) lv_obj_del_async(panel);
    panel = NULL;
}
static void panel_open(const char *title, uint32_t col, const char *sub, const char *go)
{
    panel_close();
    panel = box(arena, 340, 190, 600, 340, 0x303030, 28);
    lv_obj_align(text(panel, 0, 0, title, &gb_num48, col), LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *l = text(panel, 0, 0, sub, &gb_r24, C_WHITE);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 108);
    vac_button(panel, 32, 224, 260, 84, C_P1, go, again_cb, 0, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(0x191A1D), 0);
    vac_button(panel, 308, 224, 260, 84, 0x4A4C4A, "Games menu", menu_cb, 0, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(C_WHITE), 0);
}

static void set_state(int s) { state = s; state_ms = 0; }
static void round_start(void)
{
    panel_close();
    seed ^= (unsigned)time(NULL) * 2654435761u ^ lv_tick_get();
    if (game == G_SNAKE) snake_start();
    else if (game == G_TETRIS) tetris_start();
    else pong_start();
    for (int p = 0; p < PADS; p++) pads_taps(p);
    scores_show();
    lv_obj_invalidate(arena);
    set_state(COUNT);
}
static void tune_cb(lv_event_t *e);
static void pause_game(const char *why)
{
    lv_obj_add_flag(lbl_count, LV_OBJ_FLAG_HIDDEN);
    for (int p = 0; p < PADS; p++) pads_taps(p);     /* or the press that paused also resumes */
    set_state(PAUSED);
    panel_open("PAUSED", C_WHITE, why, "Continue");
    if (game != G_PONG) return;
    lv_obj_t *l;
    lv_obj_set_pos(panel, 340, 140);
    lv_obj_set_height(panel, 440);
    vac_button(panel, 32, 324, 536, 84, 0x4A4C4A, "Tune rackets  (L)", tune_cb, 0, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(C_WHITE), 0);
}
/* The result, then the signing if anybody made the board, then the board. */
static void clear_labels(void)                       /* the game's, off a full page */
{
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(arena); i++) lv_obj_add_flag(lv_obj_get_child(arena, i), LV_OBJ_FLAG_HIDDEN);
}
static void to_page(int page)
{
    sign_store();
    panel_close();
    clear_labels();
    set_state(page);
    lv_obj_t *l;
    panel = box(arena, 340, 618, 600, 84, 0x000000, 0);
    vac_button(panel, from_menu ? 170 : 32, 0, 260, 84, C_P1, from_menu ? "Back" : "Play again", again_cb, 0, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(0x191A1D), 0);
    if (!from_menu) {
        vac_button(panel, 308, 0, 260, 84, 0x4A4C4A, "Games menu", menu_cb, 0, &l);
        lv_obj_set_style_text_color(l, lv_color_hex(C_WHITE), 0);
    }
    board_open(game);
}
static void tune_open(int paused)
{
    lv_obj_t *l;
    tune_paused = paused;
    if (paused) kept = pg;
    pong_init(&pg, 0, 1);
    lunge[0] = lunge[1] = bar[0] = bar[1] = 0;
    for (int p = 0; p < 2; p++) { pads_taps(p); tune_held[p] = ~0u; tune_sel[p] = tune_was[p] = 0; }
    panel_close();
    clear_labels();
    set_state(TUNE);
    panel = box(arena, 510, 618, 260, 84, 0x000000, 0);
    vac_button(panel, 0, 0, 260, 84, C_P1, "Done", again_cb, 0, &l);
    lv_obj_set_style_text_color(l, lv_color_hex(0x191A1D), 0);
    lv_obj_invalidate(arena);
}
static void tune_cb(lv_event_t *e) { (void)e; tune_open(1); }
static void tune_done(void)
{
    if (!tune_paused) { games_stop(); return; }      /* that saves too */
    tune_save();
    pg = kept;
    lunge[0] = lunge[1] = 0;
    for (int p = 0; p < 2; p++) { bar[p] = pg.p[p].charge; lv_obj_clear_flag(lbl_score[p], LV_OBJ_FLAG_HIDDEN); }
    lv_obj_clear_flag(lbl_mid, LV_OBJ_FLAG_HIDDEN);
    pause_game("Start: continue     Select: games menu");
    lv_obj_invalidate(arena);
}
static void tune_tick(int dt)
{
    static const unsigned none[2];
    unsigned a[2] = { 0, 0 }, all = 0;
    for (int p = 0; p < 2; p++) {
        unsigned h = pads_arrows(p), t = h & ~tune_held[p], b = pads_taps(p);
        int i = tune_sel[p];
        all |= b;
        if (h != tune_held[p]) { tune_held[p] = h; tune_rep[p] = 400; }
        else if (h && (tune_rep[p] -= dt) <= 0) { tune_rep[p] = 60; t = h & (P_LEFT | P_RIGHT); }
        if (t & (P_UP | P_DOWN)) tune_pick(p, (i + (t & P_DOWN ? 1 : N_TUNE)) % (N_TUNE + 1));
        else if (i < N_TUNE && (t & (P_LEFT | P_RIGHT))) tune_change(p, i, tune[p].v[i] + (t & P_LEFT ? -1 : 1) * TUNES[i].step);
        if (i == N_TUNE && (b & P_A)) tune_defaults(p);
        else a[p] = b & P_A;                         /* a swing, to feel that too */
        racket_in(p);
    }
    pg.serve_ms = 1000;
    pong_step(&pg, none, a, frame_ms(dt));
    rackets_move(frame_ms(dt));
    for (int p = 0; p < 2; p++) {
        float v = pg.p[p].v, t = pads_tilt(p);
        int now = (int)((t < 0 ? -t : t) * 100 + 0.5f) * 1000 + (int)((v < 0 ? -v : v) / 0.9f * 100 + 0.5f);
        if (now != tune_was[p]) { tune_was[p] = now; tune_graph_dirty(p); }
    }
    if (state_ms > 300 && (all & (P_START | P_MENU))) tune_done();
}
/* A finger on a slider drags it; the last row wants a proper tap. */
static void tune_touch(int x, int y, int tap)
{
    for (int p = 0; p < 2; p++) {
        int c = x - TX(p), i = (y - TROW(0)) / 55;
        if (c < 0 || c >= 524 || y < TROW(0) || i > N_TUNE) continue;
        if (i != tune_sel[p]) tune_pick(p, i);
        if (i == N_TUNE) { if (tap) tune_defaults(p); }
        else if (c >= TBAR_X - 24 && c < TBAR_X + TBAR_W + 24) {
            int n = (TUNES[i].hi - TUNES[i].lo) * LV_CLAMP(0, c - TBAR_X, TBAR_W) / TBAR_W;
            tune_change(p, i, TUNES[i].lo + (n + TUNES[i].step / 2) / TUNES[i].step * TUNES[i].step);
        }
    }
}
static void drag_cb(lv_event_t *e)
{
    lv_point_t at;
    (void)e;
    lv_indev_get_point(lv_indev_get_act(), &at);
    if (state == TUNE) tune_touch(at.x, at.y, 0);
}
static void to_sign(void)
{
    int any = 0;
    n_names = score_names(scores, n_scores, names, NAMES);
    for (int p = 0; p < PADS; p++) {
        sg[p].pts = game == G_PONG ? pg.p[p].score : score(p);
        sg[p].held = ~0u;
        any |= (step[p] = p < np && makes_board(game, sg[p].pts) ? S_PICK : S_NONE) != S_NONE;
    }
    if (!any) { to_page(BOARD); return; }
    panel_close();
    set_state(SIGN);
    clear_labels();
    for (int p = 0; p < PADS; p++) {
        pads_taps(p);
        if (step[p] == S_NONE) continue;
        if (n_names) sign_pick(p); else sign_type(p);
    }
    lv_obj_invalidate(arena);
}
static void sign_tick(int dt)
{
    for (int p = 0; p < PADS; p++) {
        unsigned h = pads_held(p), t = pads_taps(p), dir = P_LEFT | P_RIGHT | P_UP | P_DOWN;
        if (step[p] != S_PICK && step[p] != S_TYPE) continue;
        if (np == 2 && !pads_connected(p)) { step[p] = S_SKIP; sign_dirty(p); continue; }
        if (h != sg[p].held) { sg[p].held = h; sg[p].rep = 400; }
        else if ((h & dir) && (sg[p].rep -= dt) <= 0) { sg[p].rep = 110; t |= h & dir; }
        if (t & dir) sign_move(p, t);
        if (t & P_A) sign_press(p);
        else if (step[p] == S_TYPE && (t & P_DROP)) sign_del(p);
        else if (step[p] == S_TYPE && (t & P_START)) sign_done(p);
    }
    for (int p = 0; p < PADS; p++) if (step[p] == S_PICK || step[p] == S_TYPE) return;
    to_page(BOARD);
}
static void sign_tap(int x, int y)
{
    for (int p = 0; p < PADS; p++) {
        int c = x - sign_x(p), i = -1;
        if (c < 0 || c >= 600) continue;
        if (step[p] == S_PICK && y >= 160 && (y - 160) / 84 < sign_rows()) i = (y - 160) / 84;
        if (step[p] == S_TYPE && y >= KEY_Y && y < KEY_Y + 3 * KEY_H && c >= KEY_X && c < KEY_X + KEY_COLS * KEY_W)
            i = (y - KEY_Y) / KEY_H * KEY_COLS + (c - KEY_X) / KEY_W;
        if (i < 0) continue;
        sel_dirty(p);
        sg[p].sel = i;
        sel_dirty(p);
        sign_press(p);
    }
}

static void again_cb(lv_event_t *e)
{
    (void)e;
    if (state == OVER) { to_sign(); return; }
    if (state == TUNE) { tune_done(); return; }
    if (state == BOARD || state == RULES) {
        if (from_menu) games_stop();
        else games_start(lv_obj_get_parent(arena), game);    /* a second player may have joined */
        return;
    }
    panel_close();
    for (int p = 0; p < PADS; p++) pads_taps(p);
    set_state(COUNT);
}
static void round_over(void)
{
    char title[24], sub[64] = "";
    int w = -1;                                      /* -1 = draw */
    score_t b;
    scores_show();
    if (np == 2 || game == G_PONG) {
        int a = score(0), b = score(1);
        if (game == G_TETRIS) { a = !tg[0].game_over; b = !tg[1].game_over; }   /* last one standing */
        if (a != b) w = b > a;
        if (game == G_PONG) snprintf(sub, sizeof sub, "%d - %d     Longest rally %d", score(0), score(1), pg.best_rally);
        else snprintf(sub, sizeof sub, "%d - %d", score(0), score(1));
        if (w < 0) snprintf(title, sizeof title, "IT'S A DRAW");
        else if (w >= np) snprintf(title, sizeof title, "THE PI WINS");
        else snprintf(title, sizeof title, np == 1 ? "YOU WIN" : "PLAYER %d WINS", w + 1);
    } else {
        int s = score(0);
        snprintf(title, sizeof title, "%d POINTS", s);
        if (!score_board(scores, n_scores, GKEY[game], &b, 1)) strcpy(sub, "The first score on the board");
        else if (s > b.pts) strcpy(sub, "A new record!");
        else snprintf(sub, sizeof sub, "To beat: %ld by %s", b.pts, b.name);
    }
    winner = w;
    if (game == G_PONG) put(lbl_mid, "");
    set_state(OVER);
    int sign = 0;
    for (int p = 0; p < np; p++) sign |= makes_board(game, game == G_PONG ? pg.p[p].score : score(p));
    panel_open(title, w < 0 ? C_WHITE : P_COL[w], sub, sign ? "Sign the board" : "Leaderboard");
}

static void tap_cb(lv_event_t *e)
{
    lv_point_t at;
    (void)e;
    lv_indev_get_point(lv_indev_get_act(), &at);
    if (state == SIGN) sign_tap(at.x, at.y);
    if (state == TUNE) tune_touch(at.x, at.y, 1);
    for (int i = 0; (state == BOARD || state == RULES) && i < N_GAMES; i++)
        if (at.y < 104 && at.x >= TAB_X(i) && at.x < TAB_X(i) + 156) board_open(i);
    if (state == PLAY || state == COUNT) pause_game("Start on the controller also pauses");
}

static void open_arena(lv_obj_t *parent, int which)
{
    games_stop();
    scores_load();
    tune_load();
    game = which;
    pads_pack();
    np = pads_connected(0) && pads_connected(1) ? 2 : 1;
    arena = box(parent, 0, 0, 1280, 720, 0x000000, 0);
    lv_obj_add_event_cb(arena, draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(arena, tap_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(arena, drag_cb, LV_EVENT_PRESSING, NULL);

    int pong = which == G_PONG, tet = which == G_TETRIS;
    for (int p = 0; p < 2; p++) {
        lbl_score[p] = text(arena, 0, 0, "", &gb_num48, P_COL[p]);
        if (tet)      lv_obj_set_pos(lbl_score[p], next_x(p), TY + 170);
        else          lv_obj_align(lbl_score[p], p ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, p ? -SX : SX, 24);
    }
    for (int p = 0; tet && p < np; p++) {
        text(arena, next_x(p), TY + 8, "Next", &gb_r24, C_GREY);
        text(arena, next_x(p), TY + 136, "Score", &gb_r24, C_GREY);
    }
    lbl_mid = text(arena, 0, 0, "", &gb_num48, C_WHITE);
    lv_obj_align(lbl_mid, LV_ALIGN_TOP_MID, 0, pong ? 160 : 24);
    lbl_count = text(arena, 0, 0, "", &gb_num120, C_WHITE);
    lv_obj_align(lbl_count, LV_ALIGN_CENTER, 0, 0);
    last_tick = lv_tick_get();
}
void games_start(lv_obj_t *parent, int which)
{
    open_arena(parent, which);
    from_menu = 0;
    round_start();
}
void games_board(lv_obj_t *parent, int which)
{
    open_arena(parent, which);
    from_menu = 1;
    to_page(BOARD);
}
void games_rules(lv_obj_t *parent, int which)
{
    open_arena(parent, which);
    from_menu = 1;
    to_page(RULES);
}
void games_tune(lv_obj_t *parent)
{
    open_arena(parent, G_PONG);
    from_menu = 1;
    tune_open(0);
}

void games_stop(void)
{
    if (!arena) return;
    if (state == SIGN) sign_store();                 /* left early: keep what was signed */
    if (state == TUNE) tune_save();
    lv_obj_del_async(arena);                         /* often called from its own button */
    lv_obj_add_flag(arena, LV_OBJ_FLAG_HIDDEN);
    arena = panel = NULL;
    for (int p = 0; p < PADS; p++) pads_taps(p);     /* not a press in the menu too */
}
int games_active(void) { return arena != NULL; }

void games_tick(void)
{
    if (!arena) return;
    int dt = (int)lv_tick_elaps(last_tick);
    if (dt < 10) return;
    last_tick = lv_tick_get();
    dt = LV_MIN(dt, 40);                             /* a slow frame slows the game, not skips it */
    state_ms += dt;

    if (state == SIGN) { sign_tick(dt); return; }
    if (state == TUNE) { tune_tick(dt); return; }
    if (state == BOARD || state == RULES) {
        unsigned t = pads_taps(0) | pads_taps(1);
        if (state_ms < 600) return;
        if (t & (P_LEFT | P_RIGHT)) board_open((board_game + (t & P_LEFT ? N_GAMES - 1 : 1)) % N_GAMES);
        if (t & P_MENU) games_stop();
        else if (t & (P_START | P_A)) again_cb(NULL);
        return;
    }
    if (state == PAUSED || state == OVER) {
        unsigned t = pads_taps(0) | pads_taps(1);
        if (state == OVER && state_ms < 1000) return;            /* still mashing buttons */
        if (t & P_MENU) games_stop();
        else if (t & (P_START | P_A)) again_cb(NULL);
        else if (state == PAUSED && game == G_PONG && (t & P_DROP)) tune_open(1);
        return;
    }

    for (int p = 0; p < np; p++)
        if (!pads_connected(p) && (p || np == 2 || state == PLAY)) {
            char s[64];
            snprintf(s, sizeof s, "Controller %d is off. Press its Home button.", p + 1);
            pause_game(s);
            return;
        }

    if (state == COUNT) {
        static const char *N[] = { "3", "2", "1" };
        if (state_ms < 1800) {
            put(lbl_count, N[state_ms / 600]);
            lv_obj_clear_flag(lbl_count, LV_OBJ_FLAG_HIDDEN);
            return;
        }
        lv_obj_add_flag(lbl_count, LV_OBJ_FLAG_HIDDEN);
        for (int p = 0; p < PADS; p++) pads_taps(p);
        set_state(PLAY);
    }

    /* The play functions consume the taps, so look for Start and Select here. */
    static unsigned was;
    unsigned h = pads_held(0) | pads_held(1), t = h & ~was;
    was = h;
    if (t & (P_START | P_MENU)) { pause_game("Start: continue     Select: games menu"); return; }

    int over = game == G_SNAKE ? snake_play(dt) : game == G_TETRIS ? tetris_play(dt) : pong_play(frame_ms(dt));
    if (over) round_over();
    else scores_show();
}
