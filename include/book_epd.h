#ifndef BOOK_EPD_H
#define BOOK_EPD_H

#include "chess.h"

/* Returns true when an EPD record matches and supplies a legal bm move. */
bool book_epd_lookup(const char *path, Board *board, Move *move);

#endif
