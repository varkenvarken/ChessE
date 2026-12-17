#include "eval.h"
#include "bitmap.h"

// note that we have made all piece arrays too long, also in Board, because we mistakenly reserve space for PIECE_NONE

int piece_values[7] = {100,300,320,500,900,30000,0};

int eval_position(const Board *board)
{
    // very naive, piece count only evaluation routine
    // we probably can keep tract of this in the board state when we make_move/undo_move, bit that's for later
    side_t ourside = board->side_to_move;
    side_t theirside = ourside ^ 1;

    int material_value = 0;
    for (piece_t piece = PIECE_PAWN; piece < PIECE_KING; piece++)
    {
        material_value += piece_values[piece]*(count(board->pieces[ourside][piece]) - count(board->pieces[theirside][piece]));
    }

    return material_value;
}
