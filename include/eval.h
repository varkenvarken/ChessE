#ifndef EVAL_H
#define EVAL_H

#include "chess.h"

/* Evaluates board without mutation and returns centipawns from side-to-move's view. */
int eval_position(const Board *board);

extern int piece_values[7];

#endif
