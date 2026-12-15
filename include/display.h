#ifndef DISPLAY_H
#define DISPLAY_H

#include "chess.h"
#include <stdint.h>

int bitmap2str(uint64_t bitmap, char *str, int capacity);
int bitmap2svg(const uint64_t *bitmaps, int nbitmaps, const char *const *labels,
               int square_size, char *str, int capacity);
int chessboard2svg(const Board *board, char *str, int capacity);
#endif
