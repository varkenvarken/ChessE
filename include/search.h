#ifndef SEARCH_H
#define SEARCH_H

#include "chess.h"
#include <stdatomic.h>

typedef struct {
    unsigned depth;          /* Maximum completed iteration; zero selects 64. */
    uint64_t nodes;          /* Node budget; zero means unlimited. */
    unsigned movetime_ms;    /* Wall-clock budget in milliseconds; zero is unlimited. */
    atomic_bool *stop;       /* Optional caller-owned cancellation flag. */
} SearchLimits;

typedef struct {
    Move best_move;
    int score;
    uint64_t nodes;
    unsigned depth;
    Move pv[64];
    unsigned pv_length;
 } SearchResult;

typedef struct {
    uint64_t nodes;
    uint64_t node_limit;
    uint64_t deadline_ms;
    atomic_bool *stop_flag;
    struct TTEntry *tt;
} SearchContext;

#define MATE_SCORE 30000

/* Searches board in place but restores it before returning. */
SearchResult search_position(Board *board, SearchLimits limits);

void generate_legal_moves(Board *board, MoveList *moves);
    
#endif
