#ifndef FEN_H
#define FEN_H

// fen deals with conversions between external and internal representaions of positions and moves

#include "chess.h"

/** @brief Caller-owned buffer containing a FEN position string. */
typedef struct 
{
    char state[256]; /**< Null-terminated FEN text. */
} Fen;

#define INDEX(file,rank) ((file - 'a') + 8 * (rank - '1'))

void set_start_position(Board *board);
bool parse_fen(Board *board, const Fen *fen);
bool write_fen(const Board *board, char *out, size_t capacity);
/* Parse coordinate notation into caller-owned move; return false for malformed text.
 * Ordinary move types are resolved against a board by Text_to_Move. */
bool parse_uci_move(const char *text, Move *move);
bool field(int index, int capacity, char *output);
/* Resolve a legal coordinate move for board into caller-owned move.
 * Returns false if malformed or illegal; board is restored before returning. */
bool Text_to_Move(Board *board, const char *text, Move *move);
void Move_to_Text(Board *board, Move *move, int capacity, char *out);

#endif