#ifndef COMMAND_H
#define COMMAND_H

#include "chess.h"

#include <stdbool.h>

typedef void (*command_stop_fn)(void);

bool handle_command(Board *board, char *line, command_stop_fn stop_worker);

#endif
