#ifndef EVAL_H
#define EVAL_H

#include "chess.h"

/* Evaluates board without mutation and returns centipawns from side-to-move's view. */
int eval_position(const Board *board);

extern int piece_values[7];

/* Sum piece-square values in centipawns from the side-to-move perspective.
 * board must be valid and is not modified. Uses the middlegame king table. */
int piece_square_values(const Board *board);

/** @brief Evaluate pawn structure.
 * @param board Valid position; not modified.
 * @return Pawn structure score in centipawns, relative to the side to move.
 */
int pawn_structure_score(const Board *board);

/** @brief Evaluate mobility.
 * @param board Valid position; not modified.
 * @return Mobility score in centipawns, relative to the side to move.
 */
int mobility_score(const Board *board);

/* Generated piece-square declarations. */
#define PAWN_UNIQUE_PS_VALUES 9
extern const int pawn_ps_values[PAWN_UNIQUE_PS_VALUES];
extern const uint64_t pawn_piece_square_tables[2][PAWN_UNIQUE_PS_VALUES];

#define KNIGHT_UNIQUE_PS_VALUES 8
extern const int knight_ps_values[KNIGHT_UNIQUE_PS_VALUES];
extern const uint64_t knight_piece_square_tables[2][KNIGHT_UNIQUE_PS_VALUES];

#define BISHOP_UNIQUE_PS_VALUES 4
extern const int bishop_ps_values[BISHOP_UNIQUE_PS_VALUES];
extern const uint64_t bishop_piece_square_tables[2][BISHOP_UNIQUE_PS_VALUES];

#define ROOK_UNIQUE_PS_VALUES 3
extern const int rook_ps_values[ROOK_UNIQUE_PS_VALUES];
extern const uint64_t rook_piece_square_tables[2][ROOK_UNIQUE_PS_VALUES];

#define QUEEN_UNIQUE_PS_VALUES 4
extern const int queen_ps_values[QUEEN_UNIQUE_PS_VALUES];
extern const uint64_t queen_piece_square_tables[2][QUEEN_UNIQUE_PS_VALUES];

#define KING_MIDDLEGAME_UNIQUE_PS_VALUES 8
extern const int king_middlegame_ps_values[KING_MIDDLEGAME_UNIQUE_PS_VALUES];
extern const uint64_t king_middlegame_piece_square_tables[2][KING_MIDDLEGAME_UNIQUE_PS_VALUES];

#define KING_ENDGAME_UNIQUE_PS_VALUES 8
extern const int king_endgame_ps_values[KING_ENDGAME_UNIQUE_PS_VALUES];
extern const uint64_t king_endgame_piece_square_tables[2][KING_ENDGAME_UNIQUE_PS_VALUES];

/* End generated piece-square declarations. */

#endif
