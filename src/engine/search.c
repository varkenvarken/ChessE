/** @file
 * @brief Legal move generation, iterative deepening, and alpha-beta search.
 */
#include "search.h"
#include "chess.h"
#include "eval.h"
#include "bitmap.h"
#include "options.h"

#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define TT_SIZE 65536u /**< Number of slots in a search transposition table. */

/** @brief Meaning of a stored transposition-table score. */
typedef enum
{
    TT_EXACT, /**< Exact score. */
    TT_LOWER, /**< Lower bound on the score. */
    TT_UPPER  /**< Upper bound on the score. */
} TTBound;

/** @brief One transposition-table entry, verified by its full position key. */
struct TTEntry
{
    uint64_t key;   /**< Full key identifying the stored position. */
    Move best_move; /**< Best move stored for ordering and principal variation. */
    int score;      /**< Stored search score. */
    int depth;      /**< Search depth associated with the score. */
    TTBound bound;  /**< Whether the score is exact, a lower bound, or an upper bound. */
};

/** @brief Select the table slot for a key, or a dummy slot if allocation failed. */
static struct TTEntry *tt_entry(SearchContext *context, uint64_t key)
{
    if (!context->tt)
    {
        static struct TTEntry dummy;
        return &dummy;
    }
    return &context->tt[key & (TT_SIZE - 1u)];
}

/** @brief Return monotonic time in milliseconds for search deadlines. */
static uint64_t now_ms(void)
{
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/** @brief Test the caller's stop flag, node budget, and wall-clock deadline. */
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

/** @brief Score captures and promotions for move ordering, not position evaluation. */
static int move_score(const Board *board, Move move)
{
    int score = 0;
    if (move.type & (MOVE_CAPTURE | MOVE_EN_PASSANT))
    {
        piece_t victim = PIECE_NONE;
        if (move.type & MOVE_EN_PASSANT)
            victim = PIECE_PAWN;
        else
        {
            side_t victim_side;
            int to_rank = lsb_index(move.to) >> 3;
            int to_file = lsb_index(move.to) & 7;
            victim = get_piece(board, to_rank, to_file, &victim_side);
        }

        side_t aggressor_side;
        int from_rank = lsb_index(move.from) >> 3;
        int from_file = lsb_index(move.from) & 7;
        piece_t aggressor = get_piece(board, from_rank, from_file, &aggressor_side);
        if (victim != PIECE_NONE)
            score = piece_values[victim] * 10 - piece_values[aggressor];
    }
    if (move.type & MOVE_PROMOTION)
        score += piece_values[move.promotion] * 10;
    return score;
}

/** @brief Extend tactical play at a search leaf with alpha-beta pruning.
 * @param board Position restored before returning.
 * @param context Search limits and node counter.
 * @param alpha Lower bound for the score window.
 * @param beta Upper bound for the score window.
 * @param ply Distance from the root, used to score mate.
 * @return Score from the side-to-move perspective, or zero when stopped.
 * @note Searches all evasions in check; otherwise searches captures and promotions.
 */
static int quiescence(Board *board, SearchContext *context, int alpha, int beta,
                      int ply)
{
    ++context->nodes;
    if (search_stopped(context))
        return 0;

    bool checked = in_check(board, board->side_to_move);
    MoveList moves;
    generate_legal_moves(board, &moves);
    if (!moves.length)
        return checked ? -MATE_SCORE + ply : 0;
    if (board->halfmove_number >= 100)
        return 0;

    int stand_pat = eval_position(board);
    if (!checked)
    {
        if (stand_pat >= beta)
            return beta;
        if (stand_pat > alpha)
            alpha = stand_pat;
    }

    for (size_t i = 0; i < moves.length; ++i)
    {
        size_t best = i;
        for (size_t j = i + 1; j < moves.length; ++j)
            if (move_score(board, moves.moves[j]) >
                move_score(board, moves.moves[best]))
                best = j;
        Move tmp = moves.moves[i];
        moves.moves[i] = moves.moves[best];
        moves.moves[best] = tmp;
        Move move = moves.moves[i];
        if (!checked && !(move.type & (MOVE_CAPTURE | MOVE_EN_PASSANT | MOVE_PROMOTION)))
            continue;

        Undo undo;
        make_move(board, &move, &undo);
        int score = -quiescence(board, context, -beta, -alpha, ply + 1);
        undo_move(board, &undo);
        if (search_stopped(context))
            return 0;
        if (score > alpha)
            alpha = score;
        if (alpha >= beta)
            break;
    }
    return alpha;
}

/** @brief Search a position with negamax, alpha-beta bounds, and a transposition table.
 * @param board Position restored before returning.
 * @param context Search limits, counters, and transposition table.
 * @param depth Remaining full-width plies before quiescence.
 * @param alpha Lower bound for the score window.
 * @param beta Upper bound for the score window.
 * @param ply Distance from the root, used to score mate.
 * @param[out] pv Caller-owned array of 64 moves for the principal variation.
 * @return Score from the side-to-move perspective, or zero when stopped.
 */
static int negamax(Board *board, SearchContext *context, int depth, int alpha, int beta, int ply,
                   Move pv[64])
{
    ++context->nodes;
    if (search_stopped(context))
        return 0;

    int original_alpha = alpha;
    int original_beta = beta;
    struct TTEntry *tt = tt_entry(context, board->zobrist_key);
    if (tt->key == board->zobrist_key && tt->depth >= depth)
    {
        if (tt->bound == TT_EXACT)
        {
            pv[0] = tt->best_move;
            return tt->score;
        }
        if (tt->bound == TT_LOWER && tt->score >= beta)
        {
            pv[0] = tt->best_move;
            return tt->score;
        }
        if (tt->bound == TT_UPPER && tt->score <= alpha)
        {
            pv[0] = tt->best_move;
            return tt->score;
        }
    }

    bool checked = in_check(board, board->side_to_move);
    if (board->halfmove_number >= 100)
    {
        MoveList terminal_moves;
        generate_legal_moves(board, &terminal_moves);
        if (!terminal_moves.length)
        {
            return checked ? -MATE_SCORE + ply : 0;
        }
        return 0;
    }
    if (depth <= 0)
    {
        pv[0] = (Move){.from = 0, .to = 0, .promotion = PIECE_NONE, .type = MOVE_NULL};
        return quiescence(board, context, alpha, beta, ply);
    }

    MoveList moves;
    generate_legal_moves(board, &moves);
    if (!moves.length)
        return in_check(board, board->side_to_move) ? -MATE_SCORE + ply : 0;

    Move best_move = moves.moves[0];
    Move child_pv[64];
    pv[0] = moves.moves[0];
    for (size_t i = 0; i < moves.length; ++i)
    {
        size_t best = i;
        if (tt->key == board->zobrist_key &&
            MovesAreEqual(&moves.moves[i], &tt->best_move))
            best = i;
        else
        {
            for (size_t j = i + 1; j < moves.length; ++j)
            {
                if (MovesAreEqual(&moves.moves[j], &tt->best_move))
                {
                    best = j;
                    break;
                }
                if (move_score(board, moves.moves[j]) >
                    move_score(board, moves.moves[best]))
                    best = j;
            }
        }
        Move tmp = moves.moves[i];
        moves.moves[i] = moves.moves[best];
        moves.moves[best] = tmp;
        Undo undo;
        make_move(board, moves.moves + i, &undo);
        memset(child_pv, 0, sizeof(child_pv));
        int score = -negamax(board, context, depth - 1, -beta, -alpha, ply + 1, child_pv);
        undo_move(board, &undo);
        if (search_stopped(context))
            return 0;
        if (score > alpha)
        {
            alpha = score;
            best_move = moves.moves[i];
            pv[0] = best_move;
            for (int j = 0; j < 64 - 1 && j < depth - 1; ++j)
                pv[j + 1] = child_pv[j];
        }
        if (alpha >= beta)
            break;
    }
    tt_entry(context, board->zobrist_key)->key = board->zobrist_key;
    tt_entry(context, board->zobrist_key)->best_move = best_move;
    tt_entry(context, board->zobrist_key)->score = alpha;
    tt_entry(context, board->zobrist_key)->depth = depth;
    tt_entry(context, board->zobrist_key)->bound =
        alpha <= original_alpha ? TT_UPPER : alpha >= original_beta ? TT_LOWER
                                                                    : TT_EXACT;
    return alpha;
}

/** @brief Search using iterative deepening and retain the last completed result.
 * @param board Valid position with current derived state; restored before returning.
 * @param limits Depth, node and wall-clock limits, and optional caller-owned stop flag.
 * @return Best move, score, node count, completed depth, and principal variation.
 * If stopped before the first iteration, a legal fallback move is returned when
 * available. If transposition-table allocation fails, search continues without it.
 */
SearchResult search_position(Board *board, SearchLimits limits)
{
    SearchResult result = {
        .best_move = {.from = 0, .to = 0, .promotion = PIECE_NONE, .type = MOVE_NULL},
        .depth = 0,
        .nodes = 0,
        .score = 0,
        .pv_length = 0};

    SearchContext context;
    memset(&context, 0, sizeof(context));
    context.node_limit = limits.nodes;
    context.stop_flag = limits.stop;
    context.deadline_ms = limits.movetime_ms ? now_ms() + limits.movetime_ms : 0;
    context.tt = calloc(TT_SIZE, sizeof(*context.tt));
    if (limits.depth == 0)
        limits.depth = 64;
    if (search_stopped(&context))
    {
        context.nodes = 1;
        result.nodes = context.nodes;
        result.best_move = (Move){.from = 0, .to = 0, .promotion = PIECE_NONE, .type = MOVE_NULL};
        MoveList legal;
        generate_legal_moves(board, &legal);
        if (legal.length)
            result.best_move = legal.moves[0];
        free(context.tt);
        return result;
    }

    // check if side to move is mated
    MoveList legal;
    generate_legal_moves(board, &legal);
    if (!legal.length)
    {
        if (in_check(board, board->side_to_move))
            result.score = -MATE_SCORE;
        free(context.tt);
        return result;
    }

    result.best_move = legal.moves[0];
    for (unsigned iteration = 1; iteration <= limits.depth && !search_stopped(&context); ++iteration)
    {
        Move iteration_pv[64] = {0};
        Move iteration_best = result.best_move;
        int iteration_alpha = -MATE_SCORE;
        int iteration_score = -MATE_SCORE;
        for (size_t move_i = 0; move_i < legal.length; ++move_i)
        {
            Move move = legal.moves[move_i];
            Undo undo;
            make_move(board, &move, &undo);
            Move child_pv[64] = {0};
            int score = -negamax(board, &context, (int)iteration - 1,
                                 -MATE_SCORE, -iteration_alpha, 1, child_pv);
            undo_move(board, &undo);
            if (search_stopped(&context))
                break;
            if (score > iteration_alpha)
            {
                iteration_alpha = score;
                iteration_score = score;
                iteration_best = move;
                /* A replacement line can be shorter than the previous one. */
                memset(iteration_pv, 0, sizeof(iteration_pv));
                iteration_pv[0] = move;
                for (unsigned j = 0; j + 1 < 64; ++j)
                {
                    if (child_pv[j].type == MOVE_NULL)
                        break;
                    iteration_pv[j + 1] = child_pv[j];
                }
            }
        }
        if (search_stopped(&context))
            break;
        result.depth = iteration;
        result.score = iteration_score;
        result.best_move = iteration_best;
        result.pv_length = 0;
        for (unsigned i = 0; i < 64; ++i)
        {
            if (iteration_pv[i].type == MOVE_NULL)
                break;
            result.pv[result.pv_length++] = iteration_pv[i];
        }
    }
    result.nodes = context.nodes;
    free(context.tt);

    return result;
}

/** @brief Convert a square index to a two-character algebraic square name.
 * @param index Square index, with a1 = 0 and h8 = 63.
 * @param[out] fieldlabel Buffer of at least three bytes; empty for invalid indices.
 * @return True for an index in [0, 63].
 */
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

/** @brief Print moves as UCI-style debug information on standard output.
 * @param moves Move list to display.
 * @param label Text identifying the list.
 */
void print_moves(const MoveList *moves, const char *label)
{
    printf("\ninfo %s\n", label);

    static char *pieces = "pnbrqk";
    for (int i = 0; i < moves->length; i++)
    {
        Move move = moves->moves[i];
        char from[3] = {}, to[3] = {};
        (void)index2fieldlabel(lsb_index(move.from), from);
        (void)index2fieldlabel(lsb_index(move.to), to);
        printf("info move %2d %s%s%c\n", i + 1, from, to, move.promotion != PIECE_NONE ? pieces[move.promotion] : ' ');
    }
}

/** @brief Append a pawn move, expanding promotions into four choices. */
static void add_pawn_move(MoveList *moves, uint64_t from, uint64_t to, bool capture)
{
    if (to & (rank1 | rank8))
    {
        const piece_t promotions[] = {
            PIECE_QUEEN, PIECE_ROOK, PIECE_BISHOP, PIECE_KNIGHT};
        for (size_t i = 0; i < sizeof(promotions) / sizeof(promotions[0]); ++i)
            moves->moves[moves->length++] = (Move){
                .from = from, .to = to, .promotion = promotions[i], .type = MOVE_PROMOTION};
    }
    else
        moves->moves[moves->length++] = (Move){
            .from = from, .to = to, .promotion = PIECE_NONE, .type = capture ? MOVE_CAPTURE : MOVE_REGULAR};
}

/** @brief Append pseudo-legal pawn moves, including promotions and en passant.
 * @param board Position with current occupancy and en-passant state.
 * @param[in,out] moves List to append to, with sufficient capacity.
 */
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
            add_pawn_move(moves, 1ULL << from_index, push_to, true);
        }
        while (from_a)
        {
            int from_index = pop_lsb(&from_a);
            uint64_t push_to = 1ULL << (from_index + 7);
            add_pawn_move(moves, 1ULL << from_index, push_to, true);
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
            add_pawn_move(moves, 1ULL << from_index, push_to, true);
        }
        while (from_a)
        {
            int from_index = pop_lsb(&from_a);
            uint64_t push_to = 1ULL << (from_index - 9);
            add_pawn_move(moves, 1ULL << from_index, push_to, true);
        }
    }
#pragma endregion

#pragma region en passant
    if (board->ep_square && !(board->ep_square & occupied))
    {
        uint64_t captured = board->side_to_move == WHITE ? board->ep_square >> 8 : board->ep_square << 8;
        uint64_t neighbors = board->side_to_move == WHITE ? ((board->ep_square & ~afile) >> 9) | ((board->ep_square & ~hfile) >> 7) : ((board->ep_square & ~afile) << 7) | ((board->ep_square & ~hfile) << 9);
        neighbors &= pawns;
        if (!(captured & board->pieces[board->side_to_move ^ 1][PIECE_PAWN]))
            neighbors = 0;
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

        add_pawn_move(moves, 1ULL << push_from_index, push_to, false);
    }

#pragma endregion

#pragma region double push
    // Only pawns on their starting rank can advance two squares.
    destinations &= board->side_to_move == WHITE ? rank3 : rank6;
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

/** @brief Append pseudo-legal knight moves for the side to move.
 * @param board Position with current occupancy.
 * @param[in,out] moves List to append to, with sufficient capacity.
 */
void generate_knight_moves(const Board *board, MoveList *moves)
{
    uint64_t knights = board->pieces[board->side_to_move][PIECE_KNIGHT];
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

/** @brief Append pseudo-legal bishop moves for the side to move.
 * @param board Position with current occupancy.
 * @param[in,out] moves List to append to, with sufficient capacity.
 */
void generate_bishop_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_BISHOP];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        uint64_t attacks = bishop_attacks(from_index, occupied_our_side, occupied_opposition);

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

/** @brief Append pseudo-legal rook moves for the side to move.
 * @param board Position with current occupancy.
 * @param[in,out] moves List to append to, with sufficient capacity.
 */
void generate_rook_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_ROOK];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        uint64_t attacks = rook_attacks(from_index, occupied_our_side, occupied_opposition);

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

/** @brief Append pseudo-legal queen moves for the side to move.
 * @param board Position with current occupancy.
 * @param[in,out] moves List to append to, with sufficient capacity.
 */
void generate_queen_moves(const Board *board, MoveList *moves)
{
    uint64_t pieces = board->pieces[board->side_to_move][PIECE_QUEEN];
    uint64_t occupied_opposition = board->occupied[board->side_to_move ^ 1];
    uint64_t occupied_our_side = board->occupied[board->side_to_move];
    while (pieces)
    {
        int from_index = pop_lsb(&pieces);
        uint64_t attacks = bishop_attacks(from_index, occupied_our_side, occupied_opposition) |
                           rook_attacks(from_index, occupied_our_side, occupied_opposition);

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

/** @brief Append king moves and castling candidates for the side to move.
 * @param board Position with current occupancy, attack maps, and castling state.
 * @param[in,out] moves List to append to, with sufficient capacity.
 * @note Ordinary king destinations are checked for safety by legal move filtering.
 */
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
                if (from_index == 4 && (board->pieces[WHITE][PIECE_ROOK] & h1) &&
                    !((board->moved & (e1 | h1)) || (occupied & (f1 | g1)) || (board->attacked_by[board->side_to_move ^ 1] & (e1 | f1 | g1))))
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
                if (from_index == 60 && (board->pieces[BLACK][PIECE_ROOK] & h8) &&
                    !((board->moved & (e8 | h8)) || (occupied & (f8 | g8)) || (board->attacked_by[board->side_to_move ^ 1] & (e8 | f8 | g8))))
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
                if (from_index == 4 && (board->pieces[WHITE][PIECE_ROOK] & a1) &&
                    !((board->moved & (e1 | a1)) || (occupied & (b1 | c1 | d1)) || (board->attacked_by[board->side_to_move ^ 1] & (e1 | d1 | c1))))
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
                if (from_index == 60 && (board->pieces[BLACK][PIECE_ROOK] & a8) &&
                    !((board->moved & (e8 | a8)) || (occupied & (b8 | c8 | d8)) || (board->attacked_by[board->side_to_move ^ 1] & (e8 | d8 | c8))))
                { // ... then we may castle.
                    moves->moves[moves->length].from = e8;
                    moves->moves[moves->length].to = c8;
                    moves->moves[moves->length].promotion = PIECE_NONE;
                    moves->moves[moves->length].type = MOVE_QUEEN_CASTLE;
                    moves->length++;
                }
            }
        }

#pragma endregion
    }
}

/** @brief Replace a move list with pseudo-legal candidates for the side to move.
 * @param board Position with current derived state.
 * @param[out] moves Caller-owned list to populate.
 * @note King safety is checked separately by generate_legal_moves(). Debug logging
 * may print the list to standard output.
 */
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

/** @brief Test king safety under hypothetical occupancy without modifying the board.
 * @param board Position with current occupancy.
 * @param move Pseudo-legal candidate, including its special-move type.
 * @return True if the moving side's king is not attacked after the move.
 * @note En-passant captures and castling rook movement alter hypothetical occupancy.
 */
static bool king_safe_after_move(const Board *board, const Move *move)
{
    side_t us = board->side_to_move;
    side_t them = us ^ 1;
    uint64_t occupied = (board->occupied[WHITE] | board->occupied[BLACK]) & ~move->from;
    uint64_t removed = move->to;
    occupied |= move->to;

    if (move->type == MOVE_EN_PASSANT)
    {
        uint64_t pawn = us == WHITE ? move->to >> 8 : move->to << 8;
        occupied &= ~pawn;
        removed |= pawn;
    }
    else if (move->type == MOVE_KING_CASTLE)
    {
        occupied &= ~(us == WHITE ? h1 : h8);
        occupied |= us == WHITE ? f1 : f8;
    }
    else if (move->type == MOVE_QUEEN_CASTLE)
    {
        occupied &= ~(us == WHITE ? a1 : a8);
        occupied |= us == WHITE ? d1 : d8;
    }

    uint64_t kings = board->pieces[us][PIECE_KING];
    if (kings & move->from)
        kings = (kings & ~move->from) | move->to;

    const uint64_t *enemy = board->pieces[them];
    while (kings)
    {
        int square = pop_lsb(&kings);
        uint64_t king = UINT64_C(1) << square;
        // Reverse pawn attacks locate attackers rather than pawn destinations.
        uint64_t pawn_origins = them == WHITE ? ((king & ~afile) >> 9) | ((king & ~hfile) >> 7) : ((king & ~afile) << 7) | ((king & ~hfile) << 9);
        if ((pawn_origins & enemy[PIECE_PAWN] & ~removed) ||
            (knight_destination[square] & enemy[PIECE_KNIGHT] & ~removed) ||
            (king_destination[square] & enemy[PIECE_KING] & ~removed))
            return false;

        // Passing all occupancy as opposing retains the first blocker.
        uint64_t diagonal = (enemy[PIECE_BISHOP] | enemy[PIECE_QUEEN]) & ~removed;
        uint64_t straight = (enemy[PIECE_ROOK] | enemy[PIECE_QUEEN]) & ~removed;
        if ((diagonal && (bishop_attacks(square, 0, occupied) & diagonal)) ||
            (straight && (rook_attacks(square, 0, occupied) & straight)))
            return false;
    }
    return true;
}

/** @brief Replace a move list with legal moves for the side to move.
 * @param board Valid position with current derived state; not modified.
 * @param[out] moves Caller-owned list to populate.
 * @note Filters pseudo-legal candidates for king safety. Debug logging may print
 * the list to standard output.
 */
void generate_legal_moves(Board *board, MoveList *moves)
{
    MoveList pseudo = {.length = 0};
    generate_pseudo_legal_moves(board, &pseudo);

    moves->length = 0;
    for (int i = 0; i < pseudo.length; i++)
    {
        if (king_safe_after_move(board, pseudo.moves + i))
        {
            moves->moves[moves->length++] = pseudo.moves[i];
        }
    }
    if (atomic_load_explicit(&loglevel, memory_order_relaxed) >= LOGLEVEL_DEBUG)
        print_moves(moves, "legal moves");
}