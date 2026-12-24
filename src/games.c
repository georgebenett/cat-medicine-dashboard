/* Snake, Tetris and Pong for one or two controllers.
 *
 * One full-screen object draws everything, and each step invalidates only the
 * cells that changed: a full redraw is far too slow for this Pi. */
#include "games.h"
#include "pads.h"
#include "tetris_engine.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

LV_FONT_DECLARE(gb_r24);
LV_FONT_DECLARE(gb_num48);
LV_FONT_DECLARE(gb_num120);

#define C_FIELD 0x181818
#define C_GREY  0x8C8E8C
#define C_WHITE 0xFFFFFF
#define C_FOOD  0x04DE71

static const uint32_t P_COL[2] = { C_P1, C_P2 };
static lv_obj_t *arena, *panel, *lbl_score[2], *lbl_mid, *lbl_count;
static enum { COUNT, PLAY, PAUSED, OVER } state;
static int      game, np, state_ms, best[N_GAMES];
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

/* --- pong ----------------------------------------------------------- */
#define PW 24
#define PH 150
#define BALL 28
#define PONG_TO 7
static float pad_y[2], bx, by, vx, vy;
static int   pts[2], serve_ms;

static int pad_x(int p) { return p ? 1280 - 40 - PW : 40; }
static void ball_dirty(void) { dirty((int)bx - 1, (int)by - 1, BALL + 3, BALL + 3); }
static void pong_serve(int toward)
{
    ball_dirty();
    bx = (1280 - BALL) / 2;
    by = 120 + rnd(720 - 240);
    vx = toward ? 0.45f : -0.45f;
    vy = (rnd(61) - 30) / 100.0f;
    serve_ms = 900;
    ball_dirty();
}
static void pong_start(void)
{
    pts[0] = pts[1] = 0;
    pad_y[0] = pad_y[1] = (720 - PH) / 2;
    pong_serve(rnd(2));
}
static int pong_play(int dt)
{
    for (int p = 0; p < 2; p++) {
        float want = 0;
        if (p < np) {
            unsigned h = pads_held(p);
            pads_taps(p);
            want = (h & P_UP ? -0.8f : h & P_DOWN ? 0.8f : 0) * dt;
        } else {                                     /* the Pi plays, a little too slowly to be perfect */
            float off = by + BALL / 2 - (pad_y[p] + PH / 2);
            if (vx > 0 && (off > 20 || off < -20)) want = (off > 0 ? 0.38f : -0.38f) * dt;
        }
        int was = (int)pad_y[p];
        pad_y[p] = LV_CLAMP(8, pad_y[p] + want, 720 - 8 - PH);
        int now = (int)pad_y[p];
        if (now != was) dirty(pad_x(p), LV_MIN(was, now), PW, PH + LV_ABS(now - was));
    }
    if ((serve_ms -= dt) > 0) return 0;

    ball_dirty();
    float ox = bx;
    bx += vx * dt;
    by += vy * dt;
    if (by < 0)          { by = 0;          vy = -vy; }
    if (by > 720 - BALL) { by = 720 - BALL; vy = -vy; }
    int p = vx > 0;
    /* Did the leading edge cross the paddle's face in this step? */
    float face = p ? pad_x(1) - BALL : pad_x(0) + PW;
    if ((p ? ox <= face && bx >= face : ox >= face && bx <= face) &&
        by + BALL > pad_y[p] && by < pad_y[p] + PH) {
        float hit = (by + BALL / 2 - pad_y[p] - PH / 2) / (PH / 2);      /* -1 .. 1 along it */
        float v = LV_MIN(LV_ABS(vx) * 1.07f, 1.1f);
        bx = face;
        vx = p ? -v : v;
        vy = hit * v * 0.8f;
    }
    ball_dirty();
    if (bx < -BALL || bx > 1280) {
        int winner = bx < 0;
        if (++pts[winner] >= PONG_TO) return 1;
        pong_serve(!winner);
    }
    return 0;
}
static void pong_draw(lv_draw_ctx_t *dc)
{
    for (int y = 12; y < 720; y += 48) rect(dc, 636, y, 8, 24, 0x303030, 0);
    for (int p = 0; p < 2; p++) rect(dc, pad_x(p), (int)pad_y[p], PW, PH, P_COL[p], 12);
    rect(dc, (int)bx, (int)by, BALL, BALL, C_WHITE, LV_RADIUS_CIRCLE);
}

/* --- shared --------------------------------------------------------- */
static void draw_cb(lv_event_t *e)
{
    lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
    if (game == G_SNAKE) snake_draw(dc);
    else if (game == G_TETRIS) tetris_draw(dc);
    else pong_draw(dc);
}

static int score(int p)
{
    return game == G_SNAKE ? sn[p].score : game == G_TETRIS ? (int)tg[p].score : pts[p];
}
/* Labels redraw when set, so only set them when the text differs. */
static void put(lv_obj_t *l, const char *s)
{
    if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s);
}
static void scores_show(void)
{
    char s[24];
    for (int p = 0; p < (game == G_PONG ? 2 : np); p++) {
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
static void pause_game(const char *why)
{
    lv_obj_add_flag(lbl_count, LV_OBJ_FLAG_HIDDEN);
    for (int p = 0; p < PADS; p++) pads_taps(p);     /* or the press that paused also resumes */
    set_state(PAUSED);
    panel_open("PAUSED", C_WHITE, why, "Continue");
}
static void again_cb(lv_event_t *e)
{
    (void)e;
    if (state == OVER) { round_start(); return; }
    panel_close();
    for (int p = 0; p < PADS; p++) pads_taps(p);
    set_state(COUNT);
}
static void round_over(void)
{
    char title[24], sub[64] = "";
    int w = -1;                                      /* -1 = draw */
    scores_show();
    if (np == 2 || game == G_PONG) {
        int a = score(0), b = score(1);
        if (game == G_TETRIS) { a = !tg[0].game_over; b = !tg[1].game_over; }   /* last one standing */
        if (a != b) w = b > a;
        snprintf(sub, sizeof sub, "%d - %d", score(0), score(1));
        if (w < 0) snprintf(title, sizeof title, "IT'S A DRAW");
        else if (w >= np) snprintf(title, sizeof title, "THE PI WINS");
        else snprintf(title, sizeof title, np == 1 ? "YOU WIN" : "PLAYER %d WINS", w + 1);
    } else {
        int s = score(0), record = s > best[game];
        if (record) best[game] = s;
        snprintf(title, sizeof title, "%d POINTS", s);
        snprintf(sub, sizeof sub, record ? "Best so far tonight" : "Best so far: %d", best[game]);
    }
    set_state(OVER);
    panel_open(title, w < 0 ? C_WHITE : P_COL[w], sub, "Play again");
}

static void tap_cb(lv_event_t *e)
{
    (void)e;
    if (state == PLAY || state == COUNT) pause_game("Start on the controller also pauses");
}

void games_start(lv_obj_t *parent, int which)
{
    games_stop();
    game = which;
    pads_pack();
    np = pads_connected(0) && pads_connected(1) ? 2 : 1;
    arena = box(parent, 0, 0, 1280, 720, 0x000000, 0);
    lv_obj_add_event_cb(arena, draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(arena, tap_cb, LV_EVENT_CLICKED, NULL);

    int pong = which == G_PONG, tet = which == G_TETRIS;
    for (int p = 0; p < 2; p++) {
        lbl_score[p] = text(arena, 0, 0, "", pong ? &gb_num120 : &gb_num48, P_COL[p]);
        if (pong)     lv_obj_align(lbl_score[p], LV_ALIGN_TOP_MID, p ? 160 : -160, 24);
        else if (tet) lv_obj_set_pos(lbl_score[p], next_x(p), TY + 170);
        else          lv_obj_align(lbl_score[p], p ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, p ? -SX : SX, 24);
    }
    for (int p = 0; tet && p < np; p++) {
        text(arena, next_x(p), TY + 8, "Next", &gb_r24, C_GREY);
        text(arena, next_x(p), TY + 136, "Score", &gb_r24, C_GREY);
    }
    lbl_mid = text(arena, 0, 0, "", &gb_num48, C_WHITE);
    lv_obj_align(lbl_mid, LV_ALIGN_TOP_MID, 0, 24);
    lbl_count = text(arena, 0, 0, "", &gb_num120, C_WHITE);
    lv_obj_align(lbl_count, LV_ALIGN_CENTER, 0, 0);
    last_tick = lv_tick_get();
    round_start();
}

void games_stop(void)
{
    if (!arena) return;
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

    if (state == PAUSED || state == OVER) {
        unsigned t = pads_taps(0) | pads_taps(1);
        if (state == OVER && state_ms < 1000) return;            /* still mashing buttons */
        if (t & P_MENU) games_stop();
        else if (t & (P_START | P_A)) again_cb(NULL);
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

    int over = game == G_SNAKE ? snake_play(dt) : game == G_TETRIS ? tetris_play(dt) : pong_play(dt);
    if (over) round_over();
    else scores_show();
}
