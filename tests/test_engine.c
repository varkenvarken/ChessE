#include "chess.h"
#include "fen.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_start_position(void)
{
    Board board;
    set_start_position(&board);

    assert(board.side_to_move == WHITE);
    assert(board.occupied[WHITE] == UINT64_C(0x000000000000ffff));
    assert(board.occupied[BLACK] == UINT64_C(0xffff000000000000));
    assert(board.pieces[WHITE][PIECE_PAWN] == UINT64_C(0x000000000000ff00));
    assert(board.pieces[BLACK][PIECE_PAWN] == UINT64_C(0x00ff000000000000));
    assert(board.king_castling[WHITE] && board.queen_castling[WHITE]);
    assert(board.king_castling[BLACK] && board.queen_castling[BLACK]);
    assert(board.ep_square == 0);
    assert(board.halfmove_number == 0);
    assert(board.fullmove_number == 1);
}

static void test_fen_round_trip(void)
{
    static const char start_fen[] =
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    Fen fen = {.state = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"};
    Board board;
    char output[sizeof(fen.state)];

    assert(parse_fen(&board, &fen));
    assert(write_fen(&board, output, sizeof(output)));
    assert(strcmp(output, start_fen) == 0);
    assert(!write_fen(&board, output, 1));
}

static void test_invalid_fen_preserves_position(void)
{
    Board board;
    set_start_position(&board);
    char before[256], after[256];
    assert(write_fen(&board, before, sizeof(before)));

    Fen invalid = {.state = "not a FEN"};
    assert(!parse_fen(&board, &invalid));
    assert(write_fen(&board, after, sizeof(after)));
    assert(strcmp(before, after) == 0);
}

int main(void)
{
    test_start_position();
    test_fen_round_trip();
    test_invalid_fen_preserves_position();
    puts("all current engine tests passed");
    return 0;
}
