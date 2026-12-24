// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tetris_engine.h"
#include <string.h>

static const tetris_piece_cell_t base_shapes[TETRIS_PIECE_COUNT]
                                               [TETRIS_PIECE_CELLS] = {
    [TETRIS_PIECE_I] = {{0, 1}, {1, 1}, {2, 1}, {3, 1}},
    [TETRIS_PIECE_O] = {{1, 0}, {2, 0}, {1, 1}, {2, 1}},
    [TETRIS_PIECE_T] = {{1, 0}, {0, 1}, {1, 1}, {2, 1}},
    [TETRIS_PIECE_S] = {{1, 0}, {2, 0}, {0, 1}, {1, 1}},
    [TETRIS_PIECE_Z] = {{0, 0}, {1, 0}, {1, 1}, {2, 1}},
    [TETRIS_PIECE_J] = {{0, 0}, {0, 1}, {1, 1}, {2, 1}},
    [TETRIS_PIECE_L] = {{2, 0}, {0, 1}, {1, 1}, {2, 1}},
};

static bool valid_piece(tetris_piece_t piece) {
  return piece >= TETRIS_PIECE_I && piece < TETRIS_PIECE_COUNT;
}

void tetris_engine_get_piece_cells(
    tetris_piece_t piece, uint8_t rotation,
    tetris_piece_cell_t cells[TETRIS_PIECE_CELLS]) {
  if (!valid_piece(piece)) {
    memset(cells, 0, sizeof(*cells) * TETRIS_PIECE_CELLS);
    return;
  }

  for (uint8_t i = 0; i < TETRIS_PIECE_CELLS; i++) {
    int8_t x = base_shapes[piece][i].x;
    int8_t y = base_shapes[piece][i].y;
    uint8_t turns = piece == TETRIS_PIECE_O ? 0 : rotation % 4;
    while (turns-- > 0) {
      int8_t next_x = (int8_t)(3 - y);
      y = x;
      x = next_x;
    }
    cells[i] = (tetris_piece_cell_t){.x = x, .y = y};
  }
}

static bool can_place(const tetris_engine_t *game, int8_t x, int8_t y,
                      uint8_t rotation) {
  tetris_piece_cell_t cells[TETRIS_PIECE_CELLS];
  tetris_engine_get_piece_cells(game->current_piece, rotation, cells);

  for (uint8_t i = 0; i < TETRIS_PIECE_CELLS; i++) {
    int16_t board_x = (int16_t)x + cells[i].x;
    int16_t board_y = (int16_t)y + cells[i].y;
    if (board_x < 0 || board_x >= TETRIS_BOARD_WIDTH ||
        board_y >= TETRIS_BOARD_HEIGHT) {
      return false;
    }
    if (board_y >= 0 && game->board[board_y][board_x] != 0) {
      return false;
    }
  }
  return true;
}

static void spawn_piece(tetris_engine_t *game, tetris_piece_t following_piece) {
  game->current_piece = game->next_piece;
  game->next_piece = valid_piece(following_piece) ? following_piece
                                                   : TETRIS_PIECE_I;
  game->rotation = 0;
  game->piece_x = 3;
  game->piece_y = 0;
  if (!can_place(game, game->piece_x, game->piece_y, game->rotation)) {
    game->game_over = true;
  }
}

void tetris_engine_init(tetris_engine_t *game, tetris_piece_t current_piece,
                        tetris_piece_t next_piece) {
  memset(game, 0, sizeof(*game));
  game->current_piece = valid_piece(current_piece) ? current_piece
                                                    : TETRIS_PIECE_I;
  game->next_piece = valid_piece(next_piece) ? next_piece : TETRIS_PIECE_I;
  game->level = 1;
  game->piece_x = 3;
  game->piece_y = 0;
  if (!can_place(game, game->piece_x, game->piece_y, game->rotation)) {
    game->game_over = true;
  }
}

bool tetris_engine_move(tetris_engine_t *game, int8_t dx, int8_t dy) {
  if (game->game_over || !can_place(game, (int8_t)(game->piece_x + dx),
                                    (int8_t)(game->piece_y + dy),
                                    game->rotation)) {
    return false;
  }
  game->piece_x += dx;
  game->piece_y += dy;
  return true;
}

bool tetris_engine_rotate(tetris_engine_t *game) {
  if (game->game_over || game->current_piece == TETRIS_PIECE_O) {
    return false;
  }

  static const int8_t wall_kicks[] = {0, -1, 1, -2, 2};
  uint8_t rotated = (uint8_t)((game->rotation + 1) % 4);
  for (uint8_t i = 0; i < sizeof(wall_kicks) / sizeof(wall_kicks[0]); i++) {
    int8_t candidate_x = (int8_t)(game->piece_x + wall_kicks[i]);
    if (can_place(game, candidate_x, game->piece_y, rotated)) {
      game->piece_x = candidate_x;
      game->rotation = rotated;
      return true;
    }
  }
  return false;
}

static void lock_piece(tetris_engine_t *game) {
  tetris_piece_cell_t cells[TETRIS_PIECE_CELLS];
  tetris_engine_get_piece_cells(game->current_piece, game->rotation, cells);
  uint8_t cell_value = (uint8_t)(game->current_piece + 1);

  for (uint8_t i = 0; i < TETRIS_PIECE_CELLS; i++) {
    int16_t x = game->piece_x + cells[i].x;
    int16_t y = game->piece_y + cells[i].y;
    if (y < 0) {
      game->game_over = true;
      return;
    }
    if (y < TETRIS_BOARD_HEIGHT && x >= 0 && x < TETRIS_BOARD_WIDTH) {
      game->board[y][x] = cell_value;
    }
  }
}

static uint8_t clear_full_rows(tetris_engine_t *game) {
  uint8_t cleared = 0;
  for (int row = TETRIS_BOARD_HEIGHT - 1; row >= 0; row--) {
    bool full = true;
    for (int col = 0; col < TETRIS_BOARD_WIDTH; col++) {
      if (game->board[row][col] == 0) {
        full = false;
        break;
      }
    }
    if (!full) {
      continue;
    }

    for (int move_row = row; move_row > 0; move_row--) {
      memcpy(game->board[move_row], game->board[move_row - 1],
             sizeof(game->board[move_row]));
    }
    memset(game->board[0], 0, sizeof(game->board[0]));
    cleared++;
    row++; // re-check this row after the rows above have moved down
  }

  game->last_cleared_lines = cleared;
  if (cleared > 0) {
    static const uint16_t line_points[] = {0, 40, 100, 300, 1200};
    game->score += (uint32_t)line_points[cleared] * game->level;
    game->lines += cleared;
    game->level = (uint8_t)(game->lines / 10 + 1);
  }
  return cleared;
}

bool tetris_engine_step_down(tetris_engine_t *game,
                             tetris_piece_t following_piece) {
  if (game->game_over) {
    return false;
  }
  game->last_cleared_lines = 0;
  if (tetris_engine_move(game, 0, 1)) {
    return true;
  }

  lock_piece(game);
  if (game->game_over) {
    return false;
  }
  clear_full_rows(game);
  spawn_piece(game, following_piece);
  return !game->game_over;
}