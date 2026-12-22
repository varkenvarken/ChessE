/** @file
 * @brief Material and piece-square evaluation from the side-to-move perspective.
 */
#include "eval.h"
#include "bitmap.h"

// note that we have made all piece arrays too long, also in Board, because we mistakenly reserve space for PIECE_NONE

/** @brief Material values in centipawns, indexed by piece type. */
int piece_values[7] = {100, 300, 320, 500, 900, 30000, 0};

/** @var const int pawn_ps_values[PAWN_UNIQUE_PS_VALUES]
 * @brief Distinct pawn piece-square scores in centipawns.
 */
/** @var const uint64_t pawn_piece_square_tables[2][PAWN_UNIQUE_PS_VALUES]
 * @brief Pawn square masks indexed by side and score.
 */
/** @var const int knight_ps_values[KNIGHT_UNIQUE_PS_VALUES]
 * @brief Distinct knight piece-square scores in centipawns.
 */
/** @var const uint64_t knight_piece_square_tables[2][KNIGHT_UNIQUE_PS_VALUES]
 * @brief Knight square masks indexed by side and score.
 */
/** @var const int bishop_ps_values[BISHOP_UNIQUE_PS_VALUES]
 * @brief Distinct bishop piece-square scores in centipawns.
 */
/** @var const uint64_t bishop_piece_square_tables[2][BISHOP_UNIQUE_PS_VALUES]
 * @brief Bishop square masks indexed by side and score.
 */
/** @var const int rook_ps_values[ROOK_UNIQUE_PS_VALUES]
 * @brief Distinct rook piece-square scores in centipawns.
 */
/** @var const uint64_t rook_piece_square_tables[2][ROOK_UNIQUE_PS_VALUES]
 * @brief Rook square masks indexed by side and score.
 */
/** @var const int queen_ps_values[QUEEN_UNIQUE_PS_VALUES]
 * @brief Distinct queen piece-square scores in centipawns.
 */
/** @var const uint64_t queen_piece_square_tables[2][QUEEN_UNIQUE_PS_VALUES]
 * @brief Queen square masks indexed by side and score.
 */
/** @var const int king_middlegame_ps_values[KING_MIDDLEGAME_UNIQUE_PS_VALUES]
 * @brief Distinct middlegame king piece-square scores in centipawns.
 */
/** @var const uint64_t king_middlegame_piece_square_tables[2][KING_MIDDLEGAME_UNIQUE_PS_VALUES]
 * @brief Middlegame king square masks indexed by side and score.
 */
/** @var const int king_endgame_ps_values[KING_ENDGAME_UNIQUE_PS_VALUES]
 * @brief Distinct endgame king piece-square scores in centipawns.
 */
/** @var const uint64_t king_endgame_piece_square_tables[2][KING_ENDGAME_UNIQUE_PS_VALUES]
 * @brief Endgame king square masks indexed by side and score.
 */

 int tuning_parameters[TUNING_PARAMETER_COUNT] = {10,0,0,0,0,0,0,0,0,0};

/// @brief Sum material and piece-square values from the side-to-move perspective.
/// @param board Valid position; not modified.
/// @return Material plus piece-square score in centipawns, relative to the side to move.
int eval_position(const Board *board)
{
    // we probably can keep tract of this in the board state when we make_move/undo_move, bit that's for later
    side_t ourside = board->side_to_move;
    side_t theirside = ourside ^ 1;

    int material_value = 0;
    for (piece_t piece = PIECE_PAWN; piece < PIECE_KING; piece++)
    {
        material_value += piece_values[piece] * (count(board->pieces[ourside][piece]) - count(board->pieces[theirside][piece]));
    }

    // Pawn structure is not currently included in evaluation.
    // Keep tuned evaluations outside the search's mate-score range.
    int64_t score = (int64_t)material_value + piece_square_values(board) +
                    (int64_t)tuning_parameters[0] * mobility_score(board);
    if (score > 29900)
        return 29900;
    if (score < -29900)
        return -29900;
    return (int)score;
}

/* Generated piece-square definitions. */
#pragma region piece square definition
const int pawn_ps_values[PAWN_UNIQUE_PS_VALUES] = {-20, -10, -5, 5, 10, 20, 25, 30, 50};
const uint64_t pawn_piece_square_tables[2][PAWN_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x0000000000001800),
        UINT64_C(0x0000000000240000),
        UINT64_C(0x0000000000420000),
        UINT64_C(0x000000c300818100),
        UINT64_C(0x0000c32400006600),
        UINT64_C(0x0000240018000000),
        UINT64_C(0x0000001800000000),
        UINT64_C(0x0000180000000000),
        UINT64_C(0x00ff000000000000),
    },
    {
        UINT64_C(0x0018000000000000),
        UINT64_C(0x0000240000000000),
        UINT64_C(0x0000420000000000),
        UINT64_C(0x00818100c3000000),
        UINT64_C(0x0066000024c30000),
        UINT64_C(0x0000001800240000),
        UINT64_C(0x0000000018000000),
        UINT64_C(0x0000000000180000),
        UINT64_C(0x000000000000ff00),
    },
};

const int knight_ps_values[KNIGHT_UNIQUE_PS_VALUES] = {-50, -40, -30, -20, 5, 10, 15, 20};
const uint64_t knight_piece_square_tables[2][KNIGHT_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x4281000000008142),
        UINT64_C(0x3c0081818181003c),
        UINT64_C(0x0042000000004200),
        UINT64_C(0x0000004200421800),
        UINT64_C(0x0000240000240000),
        UINT64_C(0x0000182424180000),
        UINT64_C(0x0000001818000000),
    },
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x4281000000008142),
        UINT64_C(0x3c0081818181003c),
        UINT64_C(0x0042000000004200),
        UINT64_C(0x0018420042000000),
        UINT64_C(0x0000240000240000),
        UINT64_C(0x0000182424180000),
        UINT64_C(0x0000001818000000),
    },
};

const int bishop_ps_values[BISHOP_UNIQUE_PS_VALUES] = {-20, -10, 5, 10};
const uint64_t bishop_piece_square_tables[2][BISHOP_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x7e8181818181817e),
        UINT64_C(0x0000246600004200),
        UINT64_C(0x000018183c7e0000),
    },
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x7e8181818181817e),
        UINT64_C(0x0042000066240000),
        UINT64_C(0x00007e3c18180000),
    },
};

const int rook_ps_values[ROOK_UNIQUE_PS_VALUES] = {-5, 5, 10};
const uint64_t rook_piece_square_tables[2][ROOK_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x0000818181818100),
        UINT64_C(0x0081000000000018),
        UINT64_C(0x007e000000000000),
    },
    {
        UINT64_C(0x0081818181810000),
        UINT64_C(0x1800000000008100),
        UINT64_C(0x0000000000007e00),
    },
};

const int queen_ps_values[QUEEN_UNIQUE_PS_VALUES] = {-20, -10, -5, 5};
const uint64_t queen_piece_square_tables[2][QUEEN_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x6681810000818166),
        UINT64_C(0x1800008180000018),
        UINT64_C(0x00003c3c3c3e0400),
    },
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x6681810000818166),
        UINT64_C(0x1800008081000018),
        UINT64_C(0x00043e3c3c3c0000),
    },
};

const int king_middlegame_ps_values[KING_MIDDLEGAME_UNIQUE_PS_VALUES] = {-50, -40, -30, -20, -10, 10, 20, 30};
const uint64_t king_middlegame_piece_square_tables[2][KING_MIDDLEGAME_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x1818181800000000),
        UINT64_C(0x6666666618000000),
        UINT64_C(0x8181818166000000),
        UINT64_C(0x00000000817e0000),
        UINT64_C(0x0000000000810000),
        UINT64_C(0x0000000000000024),
        UINT64_C(0x000000000000c381),
        UINT64_C(0x0000000000000042),
    },
    {
        UINT64_C(0x0000000018181818),
        UINT64_C(0x0000001866666666),
        UINT64_C(0x0000006681818181),
        UINT64_C(0x00007e8100000000),
        UINT64_C(0x0000810000000000),
        UINT64_C(0x2400000000000000),
        UINT64_C(0x81c3000000000000),
        UINT64_C(0x4200000000000000),
    },
};

const int king_endgame_ps_values[KING_ENDGAME_UNIQUE_PS_VALUES] = {-50, -40, -30, -20, -10, 20, 30, 40};
const uint64_t king_endgame_piece_square_tables[2][KING_ENDGAME_UNIQUE_PS_VALUES] = {
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x4200000000000000),
        UINT64_C(0x248181818181c37e),
        UINT64_C(0x1842000000000000),
        UINT64_C(0x0024424242420000),
        UINT64_C(0x0000240000240000),
        UINT64_C(0x0000182424180000),
        UINT64_C(0x0000001818000000),
    },
    {
        UINT64_C(0x8100000000000081),
        UINT64_C(0x0000000000000042),
        UINT64_C(0x7ec3818181818124),
        UINT64_C(0x0000000000004218),
        UINT64_C(0x0000424242422400),
        UINT64_C(0x0000240000240000),
        UINT64_C(0x0000182424180000),
        UINT64_C(0x0000001818000000),
    },
};

/* End generated piece-square definitions. */
#pragma endregion

#pragma region partial evaluation functions
/** @brief Sum the difference in piece-square values for two piece bitboards.
 * @param us Friendly pieces of one type.
 * @param them Opposing pieces of the same type.
 * @param size Number of value and mask entries.
 * @param values Centipawn value of each mask.
 * @param our_masks Masks oriented for the friendly side.
 * @param their_masks Masks oriented for the opposing side.
 * @return Relative piece-square score in centipawns.
 */
static int piece_square_score(uint64_t us, uint64_t them, int size,
                              const int values[], const uint64_t our_masks[],
                              const uint64_t their_masks[])
{
    int score = 0;
    for (int i = 0; i < size; ++i)
        score += values[i] * (count(our_masks[i] & us) - count(their_masks[i] & them));
    return score;
}

/** @brief Evaluate piece placement using the middlegame king table.
 * @param board Valid position; not modified.
 * @return Piece-square score in centipawns, relative to the side to move.
 */
int piece_square_values(const Board *board)
{
    side_t us = board->side_to_move;
    side_t them = us ^ 1;
    return piece_square_score(board->pieces[us][PIECE_PAWN], board->pieces[them][PIECE_PAWN],
                              PAWN_UNIQUE_PS_VALUES, pawn_ps_values,
                              pawn_piece_square_tables[us], pawn_piece_square_tables[them]) +
           piece_square_score(board->pieces[us][PIECE_KNIGHT], board->pieces[them][PIECE_KNIGHT],
                              KNIGHT_UNIQUE_PS_VALUES, knight_ps_values,
                              knight_piece_square_tables[us], knight_piece_square_tables[them]) +
           piece_square_score(board->pieces[us][PIECE_BISHOP], board->pieces[them][PIECE_BISHOP],
                              BISHOP_UNIQUE_PS_VALUES, bishop_ps_values,
                              bishop_piece_square_tables[us], bishop_piece_square_tables[them]) +
           piece_square_score(board->pieces[us][PIECE_ROOK], board->pieces[them][PIECE_ROOK],
                              ROOK_UNIQUE_PS_VALUES, rook_ps_values,
                              rook_piece_square_tables[us], rook_piece_square_tables[them]) +
           piece_square_score(board->pieces[us][PIECE_QUEEN], board->pieces[them][PIECE_QUEEN],
                              QUEEN_UNIQUE_PS_VALUES, queen_ps_values,
                              queen_piece_square_tables[us], queen_piece_square_tables[them]) +
           piece_square_score(board->pieces[us][PIECE_KING], board->pieces[them][PIECE_KING],
                              KING_MIDDLEGAME_UNIQUE_PS_VALUES, king_middlegame_ps_values,
                              king_middlegame_piece_square_tables[us], king_middlegame_piece_square_tables[them]);
}

/** @brief Evaluate pawn structure.
 * @param board Valid position; not modified.
 * @return Pawn structure score in centipawns, relative to the side to move.
 */
int pawn_structure_score(const Board *board)
{
    // we currently only look at whether pawns support each other
    side_t us = board->side_to_move;
    side_t them = us ^ 1;

    int covered[2] = {};
    for (side_t side = WHITE; side <= BLACK; side++)
    {
        uint64_t pawns = board->pieces[side][PIECE_PAWN];
        uint64_t pawns_right = pawns & ~hfile;
        uint64_t pawns_left = pawns & ~afile;

        if (side == WHITE)
        {
            // Evaluate white pawn structure
            pawns_right >>= 9;
            pawns_left >>= 7;
        }
        else
        {
            // Evaluate black pawn structure
            pawns_right <<= 7;
            pawns_left <<= 9;
        }
        covered[side] = 10 * count(pawns & (pawns_right | pawns_left));
    }
    return covered[us] - covered[them];
}

/** @brief Evaluate mobility.
 * @param board Valid position; not modified.
 * @return Mobility score in centipawns, relative to the side to move.
 */
int mobility_score(const Board *board)
{
    // we currently use the number of squares we can attack as a proxy for the mobility
    side_t us = board->side_to_move;
    side_t them = us ^ 1;
    return (count(board->attacked_by[us]) - count(board->attacked_by[them]));
}
#pragma endregion