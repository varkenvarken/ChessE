#ifndef SEARCH_H
#define SEARCH_H

#include "chess.h"
#include <stdatomic.h>

/** @brief Caller-supplied limits for an iterative search. */
typedef struct {
    unsigned depth;          /**< Maximum completed iteration; zero selects 64. */
    uint64_t nodes;          /**< Node budget; zero means unlimited. */
    unsigned movetime_ms;    /**< Wall-clock budget in milliseconds; zero is unlimited. */
    atomic_bool *stop;       /**< Optional caller-owned cancellation flag. */
} SearchLimits;

/** @brief Result of the last completed search iteration, or a fallback move. */
typedef struct {
    Move best_move; /**< Selected move, or a null move if none is available. */
    int score; /**< Search score from the root side-to-move perspective. */
    uint64_t nodes; /**< Total visited search nodes. */
    unsigned depth; /**< Depth of the last completed iteration. */
    Move pv[64]; /**< Principal variation moves. */
    unsigned pv_length; /**< Number of valid moves in pv. */
 } SearchResult;

/** @brief Mutable state shared by calls within one search. */
typedef struct {
    uint64_t nodes; /**< Visited search nodes. */
    uint64_t node_limit; /**< Node budget, or zero for no limit. */
    uint64_t deadline_ms; /**< Monotonic deadline in milliseconds, or zero. */
    atomic_bool *stop_flag; /**< Optional caller-owned cancellation flag. */
    struct TTEntry *tt; /**< Search-owned transposition table, or NULL. */
} SearchContext;

#define MATE_SCORE 30000

/* Searches board in place but restores it before returning. */
SearchResult search_position(Board *board, SearchLimits limits);

void generate_legal_moves(Board *board, MoveList *moves);
    
#endif
