#ifndef FEN_H
#define FEN_H

// fen deals with conversions between external and internal representaions of positions and moves

#include "chess.h"

typedef struct 
{
    char state[256];
} Fen;

#define INDEX(file,rank) ((file - 'a') + 8 * (rank - '1'))

void set_start_position(Board *board);
bool parse_fen(Board *board, const Fen *fen);
bool write_fen(const Board *board, char *out, size_t capacity);
bool parse_uci_move(const char *text, Move *move);
bool field(int index, int capacity, char *output);
bool Text_to_Move(Board *board, const char *text, Move *move);
void Move_to_Text(Board *board, Move *move, int capacity, char *out);

#endif