#pragma once
#include <lvgl/lvgl.h>
enum { G_SNAKE, G_TETRIS, G_PONG, N_GAMES };
/* Full screen over parent. One player per connected controller, at least one. */
void games_start(lv_obj_t *parent, int which);
void games_board(lv_obj_t *parent, int which);     /* just the leaderboard */
void games_rules(lv_obj_t *parent, int which);     /* how to play */
void games_tune(lv_obj_t *parent);                 /* each player's Pong racket */
void games_stop(void);
int  games_active(void);
void games_tick(void);             /* every pass of the main loop */
#define C_P1 0xFF621F              /* player colours: tell apart without red/green */
#define C_P2 0x39B6FF
