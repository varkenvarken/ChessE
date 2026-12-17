#include "search.h"
#include "chess.h"
#include "eval.h"
#include "bitmap.h"
#include "options.h"

#include <time.h>
#include <string.h>
#include <stdio.h>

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

bool index2fieldlabel(int index, char fieldlabel[3])
{
    fieldlabel[0] = '\0';
    if (index < 0 || index > 63)
        return false;
    fieldlabel[0] = 'a' + (index % 8);
    fieldlabel[1] = '1' + (index / 8);
    fieldlabel[2] = '\0';
    return true;
}

void print_moves(const MoveList *moves, const char *label)
{
    printf("\ninfo %s\n", label);

    static char *pieces = "pbnrqk";
    for (int i = 0; i < moves->length; i++)
    {
        Move move = moves->moves[i];
        char from[3] = {}, to[3] = {};
        (void)index2fieldlabel(lsb_index(move.from), from);
        (void)index2fieldlabel(lsb_index(move.to), to);
        printf("info move %2d %s%s%c\n", i + 1, from, to, move.promotion != PIECE_NONE ? pieces[move.promotion] : ' ');
    }
}

void generate_pawn_moves(const Board *board, MoveList *moves)
{
    uint64_t pawns = board->pieces[board->side_to_move][PIECE_PAWN];
    uint64_t occupied = board->occupied[WHITE] | board->occupied[BLACK];

// TODO: refactor all regions below this so we check just a single time if (board->side_to_move == WHITE)
#pragma region captures
    uint64_t capture_towards_h, capture_towards_a, from_h, from_a;
    if (board->side_to_move == WHITE)
    {
        // determine what can be captured (occupied by opposite side, destination not outside board)
        capture_towards_h = ((pawns & ~hfile) << 9) & board->occupied[BLACK];
        capture_towards_a = ((pawns & ~afile) << 7) & board->occupied[BLACK];
        // recalculate capture move origins
        from_h = capture_towards_h >> 9;
        from_a = capture_towards_a >> 7;
        while (from_h)
        {
            int from_index = pop_lsb(&from_h);
            uint64_t push_to = 1ULL << (from_index + 9);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (from_a)
        {
            int from_index = pop_lsb(&from_a);
            uint64_t push_to = 1ULL << (from_index + 7);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
    }
    else
    {
        capture_towards_h = ((pawns & ~hfile) >> 7) & board->occupied[WHITE];
        capture_towards_a = ((pawns & ~afile) >> 9) & board->occupied[WHITE];
        // recalculate capture move origins
        from_h = capture_towards_h << 7;
        from_a = capture_towards_a << 9;
        while (from_h)
        {
            int from_index = pop_lsb(&from_h);
            uint64_t push_to = 1ULL << (from_index - 7);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (from_a)
        {
            int from_index = pop_lsb(&from_a);
            uint64_t push_to = 1ULL << (from_index - 9);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
    }
#pragma endregion

#pragma region en passant
    if (board->ep_square)
    {
        uint64_t neighbors = king_destination[lsb_index(board->ep_square)];
        if (board->side_to_move == WHITE)
            neighbors &= rank5;
        else
            neighbors &= rank4;
        neighbors &= pawns;
        while (neighbors)
        {
            int from_index = pop_lsb(&neighbors);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = board->ep_square;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_EN_PASSANT;
            moves->length++;
        }
    }
#pragma endregion

#pragma region single push
    // calculate possible destinations
    uint64_t push;
    if (board->side_to_move == WHITE)
    {
        push = pawns << 8;
    }
    else
    {
        push = pawns >> 8;
    }
    // filter out occupied ones
    uint64_t destinations = push & ~occupied;
    uint64_t push_from;
    // infer origins for those unoccupied ones
    if (board->side_to_move == WHITE)
    {
        push_from = destinations >> 8;
    }
    else
    {
        push_from = destinations << 8;
    }

    // retrieve the origin indices and construct regular pawn moves from those
    while (push_from)
    {
        int push_from_index = pop_lsb(&push_from);

        uint64_t push_to = 1ULL << push_from_index;
        if (board->side_to_move == WHITE)
        {
            push_to <<= 8;
        }
        else
        {
            push_to >>= 8;
            // printf("push_to: %ld   ",push_to);
        }

        // check for promotion
        int push_to_index = lsb_index(push_to);
        int push_to_rank = push_to_index / 8;
        // no need to check for black or white as the ranks themselves fully determine if this is a promotion
        if (push_to_rank == 0 || push_to_rank == 7)
        {
            moves->moves[moves->length].from = 1ULL << push_from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_QUEEN;
            moves->moves[moves->length].type = MOVE_PROMOTION;
            moves->length++;
            moves->moves[moves->length].from = 1ULL << push_from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_ROOK;
            moves->moves[moves->length].type = MOVE_PROMOTION;
            moves->length++;
            moves->moves[moves->length].from = 1ULL << push_from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_BISHOP;
            moves->moves[moves->length].type = MOVE_PROMOTION;
            moves->length++;
            moves->moves[moves->length].from = 1ULL << push_from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_KNIGHT;
            moves->moves[moves->length].type = MOVE_PROMOTION;
            moves->length++;
        }
        else
        { // promotions are mandatory under FIDE rules, so its either a promotion or a push
            moves->moves[moves->length].from = 1ULL << push_from_index;
            moves->moves[moves->length].to = push_to;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }
    }

#pragma endregion

#pragma region double push
    // push the filtered destinations one rank further
    if (board->side_to_move == WHITE)
    {
        push = destinations << 8;
    }
    else
    {
        push = destinations >> 8;
    }
    // filter out occupied ones
    destinations = push & ~occupied;
    // infer origins for those unoccupied ones
    if (board->side_to_move == WHITE)
    {
        push_from = destinations >> 16;
    }
    else
    {
        push_from = destinations << 16;
    }

    // retrieve the origin indices and construct regular pawn moves from those
    while (push_from)
    {
        int push_from_index = pop_lsb(&push_from);

        uint64_t push_to = 1ULL << push_from_index;
        if (board->side_to_move == WHITE)
        {
            push_to <<= 16;
        }
        else
        {
            push_to >>= 16;
        }

        moves->moves[moves->length].from = 1ULL << push_from_index;
        moves->moves[moves->length].to = push_to;
        moves->moves[moves->length].promotion = PIECE_NONE;
        moves->moves[moves->length].type = MOVE_REGULAR;
        moves->length++;
    }
#pragma endregion
}

void generate_knight_moves(const Board *board, MoveList *moves)
{
    uint64_t knights = board->pieces[board->side_to_move][PIECE_KNIGHT];
    uint64_t occupied = board->occupied[WHITE] | board->occupied[BLACK];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];

    while (knights)
    {
        int from_index = pop_lsb(&knights);
        uint64_t destinations = knight_destination[from_index] & ~board->occupied[board->side_to_move]; // not occupied by own side
        uint64_t captures = destinations & occupied_opposition;
        uint64_t silent = destinations & ~occupied_opposition;

        while (captures)
        {
            int to_index = pop_lsb(&captures);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (silent)
        {
            int to_index = pop_lsb(&silent);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }
    }
}

void generate_bishop_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_BISHOP];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    uint64_t attacks = 0ULL;
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_NE);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_SE);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_SW);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_NW);

        uint64_t captures = attacks & occupied_opposition;
        uint64_t silent = attacks & ~occupied_opposition;

        while (captures)
        {
            int to_index = pop_lsb(&captures);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (silent)
        {
            int to_index = pop_lsb(&silent);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }
    }
}

void generate_rook_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_ROOK];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    uint64_t attacks = 0ULL;
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_N);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_S);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_W);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_E);

        uint64_t captures = attacks & occupied_opposition;
        uint64_t silent = attacks & ~occupied_opposition;

        while (captures)
        {
            int to_index = pop_lsb(&captures);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (silent)
        {
            int to_index = pop_lsb(&silent);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }
    }
}

void generate_queen_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_QUEEN];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    uint64_t attacks = 0ULL;
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_NE);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_SE);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_SW);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_NW);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_N);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_S);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_W);
        attacks |= sliding_attacks(from_index, occupied_our_side, occupied_opposition, DIR_E);

        uint64_t captures = attacks & occupied_opposition;
        uint64_t silent = attacks & ~occupied_opposition;

        while (captures)
        {
            int to_index = pop_lsb(&captures);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (silent)
        {
            int to_index = pop_lsb(&silent);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }
    }
}

void generate_king_moves(const Board *board, MoveList *moves)
{
    uint64_t kings = board->pieces[board->side_to_move][PIECE_KING];
    uint64_t occupied = board->occupied[WHITE] | board->occupied[BLACK];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];

    if (kings)
    {
#pragma region regular moves and captures

        int from_index = pop_lsb(&kings);
        uint64_t destinations = king_destination[from_index] & ~board->occupied[board->side_to_move]; // not occupied by own side
        uint64_t captures = destinations & occupied_opposition;
        uint64_t silent = destinations & ~occupied_opposition;

        while (captures)
        {
            int to_index = pop_lsb(&captures);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_CAPTURE;
            moves->length++;
        }
        while (silent)
        {
            int to_index = pop_lsb(&silent);
            moves->moves[moves->length].from = 1ULL << from_index;
            moves->moves[moves->length].to = 1ULL << to_index;
            moves->moves[moves->length].promotion = PIECE_NONE;
            moves->moves[moves->length].type = MOVE_REGULAR;
            moves->length++;
        }

#pragma endregion

#pragma region castling

        // TODO: no need to check if king or rook has moved because otherwise we would have castling right anyway?
        if (board->king_castling[board->side_to_move]) // if we still have king castling rights ...
        {
            if (board->side_to_move == WHITE)
            { // ... and neither rook not king moved, nor is the path blocked are the in in check ...
                if (!((board->moved & (e1 | h1)) || (occupied & (f1 | g1)) || (board->attacked_by[board->side_to_move ^ 1] & (e1 | f1 | g1))))
                { // ... then we may castle.
                    moves->moves[moves->length].from = e1;
                    moves->moves[moves->length].to = g1;
                    moves->moves[moves->length].promotion = PIECE_NONE;
                    moves->moves[moves->length].type = MOVE_KING_CASTLE;
                    moves->length++;
                }
            }
            else
            { // ... and neither rook not king moved, nor is the path blocked are the in in check ...
                if (!((board->moved & (e8 | h8)) || (occupied & (f8 | g8)) || (board->attacked_by[board->side_to_move ^ 1] & (e8 | f8 | g8))))
                { // ... then we may castle.
                    moves->moves[moves->length].from = e8;
                    moves->moves[moves->length].to = g8;
                    moves->moves[moves->length].promotion = PIECE_NONE;
                    moves->moves[moves->length].type = MOVE_KING_CASTLE;
                    moves->length++;
                }
            }
        }
        if (board->queen_castling[board->side_to_move]) // if we still have queen castling rights ...
        {
            if (board->side_to_move == WHITE)
            { // ... and neither rook not king moved, nor is the path blocked are the in in check ...
                if (!((board->moved & (e1 | a1)) || (occupied & (b1 | c1 | d1)) || (board->attacked_by[board->side_to_move ^ 1] & (e1 | d1 | c1))))
                { // ... then we may castle.
                    moves->moves[moves->length].from = e1;
                    moves->moves[moves->length].to = c1;
                    moves->moves[moves->length].promotion = PIECE_NONE;
                    moves->moves[moves->length].type = MOVE_QUEEN_CASTLE;
                    moves->length++;
                }
            }
            else
            { // ... and neither rook not king moved, nor is the path blocked are the in in check ...
                if (!((board->moved & (e8 | a8)) || (occupied & (b8 | c8 | d8)) || (board->attacked_by[board->side_to_move ^ 1] & (e8 | d8 | c8))))
                { // ... then we may castle.
                    moves->moves[moves->length].from = e1;
                    moves->moves[moves->length].to = c1;
                    moves->moves[moves->length].promotion = PIECE_NONE;
                    moves->moves[moves->length].type = MOVE_QUEEN_CASTLE;
                    moves->length++;
                }
            }
        }

#pragma endregion
    }
}

void generate_pseudo_legal_moves(const Board *board, MoveList *moves)
{
    moves->length = 0;
    generate_pawn_moves(board, moves);
    generate_knight_moves(board, moves);
    generate_bishop_moves(board, moves);
    generate_rook_moves(board, moves);
    generate_queen_moves(board, moves);
    generate_king_moves(board, moves);

    if (atomic_load_explicit(&loglevel, memory_order_relaxed) >= LOGLEVEL_DEBUG)
        print_moves(moves, "pseudo legal moves");
}

void generate_legal_moves(Board *board, MoveList *moves)
{
    MoveList pseudo = {.length = 0};
    generate_pseudo_legal_moves(board, &pseudo);

    moves->length = 0;
    Undo undo;
    side_t side_attempting_the_move = board->side_to_move;
    for (int i = 0; i < pseudo.length; i++)
    {
        make_move(board, pseudo.moves + i, &undo);
        if (!in_check(board, side_attempting_the_move))
        {
            moves->moves[moves->length++] = pseudo.moves[i];
        }
        undo_move(board, &undo);
    }
    if (atomic_load_explicit(&loglevel, memory_order_relaxed) >= LOGLEVEL_DEBUG)
        print_moves(moves, "legal moves");
}