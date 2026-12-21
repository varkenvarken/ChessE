#ifndef OPENING_BOOK_H
#define OPENING_BOOK_H

#include "chess.h"

#include <stdbool.h>
#include <stddef.h>

/* Load a ZIP archive into memory, replacing the current book only on success.
 * path names the archive; error points to a buffer of error_size bytes.
 * Returns false and writes an error when the archive cannot be used.
 * Requires the unzip executable. Call only when no book operation is running. */
bool opening_book_load(const char *path, char *error, size_t error_size);
/* Release the loaded book; no book operation may be running. */
void opening_book_clear(void);
/* Enable or disable book lookup without unloading the book. */
void opening_book_enable(bool enabled);
/* Select a legal, positive-weight move through ply six without changing board.
 * Returns true and writes move on a hit, false on a miss or when disabled. */
bool opening_book_move(const Board *board, Move *move);

#endif