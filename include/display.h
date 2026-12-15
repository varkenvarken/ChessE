#ifndef DISPLAY_H
#define DISPLAY_H

#include "chess.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>

/* Stream to a caller-owned FILE (never closed here); return false on invalid input or I/O error. */
bool bitmap2text(FILE *output, uint64_t bitmap);
bool bitmap2svg(FILE *output, const uint64_t *bitmaps, int nbitmaps,
                const char *const *labels);
bool chessboard2text(FILE *output, const Board *board);
bool chessboard2svg(FILE *output, const Board *board);
bool text2svg(FILE *output, const char *text);

#endif
