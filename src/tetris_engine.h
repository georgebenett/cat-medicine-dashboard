// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef TETRIS_ENGINE_H
#define TETRIS_ENGINE_H

#include <stdbool.h>
#include <stdint.h>

#define TETRIS_BOARD_WIDTH 10
#define TETRIS_BOARD_HEIGHT 20
#define TETRIS_PIECE_CELLS 4

typedef enum {
  TETRIS_PIECE_I = 0,
  TETRIS_PIECE_O,
  TETRIS_PIECE_T,
  TETRIS_PIECE_S,
  TETRIS_PIECE_Z,
  TETRIS_PIECE_J,
  TETRIS_PIECE_L,
  TETRIS_PIECE_COUNT
} tetris_piece_t;

typedef struct {
  int8_t x;
  int8_t y;
} tetris_piece_cell_t;

typedef struct {
  uint8_t board[TETRIS_BOARD_HEIGHT][TETRIS_BOARD_WIDTH];
  tetris_piece_t current_piece;
  tetris_piece_t next_piece;
  uint8_t rotation;
  int8_t piece_x;
  int8_t piece_y;
  uint32_t score;
  uint16_t lines;
  uint8_t level;
  uint8_t last_cleared_lines;
  bool game_over;
} tetris_engine_t;

void tetris_engine_init(tetris_engine_t *game, tetris_piece_t current_piece,
                        tetris_piece_t next_piece);
void tetris_engine_get_piece_cells(tetris_piece_t piece, uint8_t rotation,
                                   tetris_piece_cell_t cells[TETRIS_PIECE_CELLS]);
bool tetris_engine_move(tetris_engine_t *game, int8_t dx, int8_t dy);
bool tetris_engine_rotate(tetris_engine_t *game);
/* Advance one row; when blocked, lock, clear rows, and spawn a new piece. */
bool tetris_engine_step_down(tetris_engine_t *game,
                             tetris_piece_t following_piece);

#endif