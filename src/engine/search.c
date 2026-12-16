#include "search.h"
#include "chess.h"
#include "eval.h"

#include <time.h>
#include <string.h>

static uint64_t now_ms(void)
{
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static bool search_stopped(const SearchContext *context)
{
    if (context->stop_flag && atomic_load(context->stop_flag))
        return true;
    if (context->node_limit && context->nodes >= context->node_limit)
        return true;
    if (context->deadline_ms && now_ms() >= context->deadline_ms)
        return true;
    return false;
}

// returns the value of a move. Initially this might be simply the sum of capture and promotion values
static int move_score(const Board *board, Move move)
{
    // TODO: implement
    return 0;
}

static int negamax(Board *board, SearchContext *context, int depth, int alpha, int beta, int ply)
{
    ++context->nodes;
    if (search_stopped(context))
        return 0;

    bool checked = in_check(board, board->side_to_move);
    if (depth <= 0)
    {
        if (!checked)
            return eval_position(board);

        MoveList evasions;
        generate_legal_moves(board, &evasions);
        if (!evasions.length)
            return -MATE_SCORE + ply;
        return eval_position(board);
    }

    int original_alpha = alpha;
    MoveList moves;
    generate_legal_moves(board, &moves);
    if (!moves.length)
        return in_check(board, board->side_to_move) ? -MATE_SCORE + ply : 0;

    Move best_move = moves.moves[0];
    int original_beta = beta;
    for (size_t i = 0; i < moves.length; ++i)
    {
        size_t best = i;
        for (size_t j = i + 1; j < moves.length; ++j)
            if (move_score(board, moves.moves[j]) > move_score(board, moves.moves[best]))
                best = j;
        Move tmp = moves.moves[i];
        moves.moves[i] = moves.moves[best];
        moves.moves[best] = tmp;
        Undo undo;
        make_move(board, moves.moves + i, &undo);
        int score = -negamax(board, context, depth - 1, -beta, -alpha, ply + 1);
        undo_move(board, &undo);
        if (search_stopped(context))
            return 0;
        if (score > alpha)
        {
            alpha = score;
            best_move = moves.moves[i];
        }
        if (alpha >= beta)
            break;
    }
    return alpha;
}

SearchResult search_position(Board *board, SearchLimits limits)
{
    SearchResult result = {
        .best_move = {.from = 0, .to = 0, .promotion = PIECE_NONE, .type = MOVE_NULL},
        .depth = 0,
        .nodes = 0,
        .score = 0};

    SearchContext context;
    memset(&context, 0, sizeof(context));
    context.node_limit = limits.nodes;
    context.stop_flag = limits.stop;
    context.deadline_ms = limits.movetime_ms ? now_ms() + limits.movetime_ms : 0;
    if (limits.depth == 0)
        limits.depth = 64;

    // check if side to move is mated
    MoveList legal;
    generate_legal_moves(board, &legal);
    if (!legal.length)
    {
        if (in_check(board, board->side_to_move))
            result.score = -MATE_SCORE;
        return result;
    }

    // TODO: order moves (necessay at root level?)

    // negamax with alpha-beta pruning
    // no iterative deepening yet

    result.best_move = legal.moves[0];
    result.score = negamax(board, &context, limits.depth, -MATE_SCORE, MATE_SCORE, 0);
    result.depth = limits.depth;
    result.nodes = context.nodes;
    if (search_stopped(&context))
        return result;

    for (int move_i = 0; move_i < legal.length; move_i++)
    {
        Move move = legal.moves[move_i];
        Undo undo;
        make_move(board, &move, &undo);
        int score = -negamax(board, &context, limits.depth - 1, -MATE_SCORE, MATE_SCORE, 0);
        undo_move(board, &undo);
        if (score > result.score)
        {
            result.score = score;
            result.best_move = move;
        }
    }
    result.nodes = context.nodes;

    return result;
}

void generate_pseudo_legal_moves(const Board *board, MoveList *moves)
{
    moves->length = 0;
}

void generate_legal_moves(Board *board, MoveList *moves)
{
    MoveList pseudo = {.length = 0};
    generate_pseudo_legal_moves(board, &pseudo);

    moves->length = 0;
}