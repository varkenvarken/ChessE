#include "chess.h"
#include "bitmap.h"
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

static void assert_board_restored(const Board *actual, const Board *expected)
{
    assert(memcmp(actual->pieces, expected->pieces, sizeof(actual->pieces)) == 0);
    assert(memcmp(actual->occupied, expected->occupied, sizeof(actual->occupied)) == 0);
    assert(actual->ep_square == expected->ep_square);
    assert(actual->moved == expected->moved);
    assert(actual->halfmove_number == expected->halfmove_number);
    assert(actual->fullmove_number == expected->fullmove_number);
    assert(memcmp(actual->king_castling, expected->king_castling,
                  sizeof(actual->king_castling)) == 0);
    assert(memcmp(actual->queen_castling, expected->queen_castling,
                  sizeof(actual->queen_castling)) == 0);
    assert(actual->side_to_move == expected->side_to_move);
}

static void test_undo_restores_board(void)
{
    const struct {
        Fen fen;
        Move move;
    } cases[] = {
        {{.state = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"},
         {.from = e2, .to = e4, .promotion = PIECE_NONE, .type = MOVE_REGULAR}},
        {{.state = "4k3/8/8/3p4/4P3/8/8/4K3 w - - 5 10"},
         {.from = e4, .to = d5, .promotion = PIECE_NONE, .type = MOVE_CAPTURE}},
        {{.state = "4k3/P7/8/8/8/8/8/4K3 w - - 0 1"},
         {.from = a7, .to = a8, .promotion = PIECE_QUEEN, .type = MOVE_PROMOTION}},
        {{.state = "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"},
         {.from = e1, .to = g1, .promotion = PIECE_NONE, .type = MOVE_KING_CASTLE}},
        {{.state = "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2"},
         {.from = e5, .to = d6, .promotion = PIECE_NONE, .type = MOVE_EN_PASSANT}},
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Board board;
        assert(parse_fen(&board, &cases[i].fen));
        board.moved = b1 | g8;
        Board original = board;
        Undo undo;
        make_move(&board, &cases[i].move, &undo);
        undo_move(&board, &undo);
        assert_board_restored(&board, &original);
    }

    Board board;
    set_start_position(&board);
    Board original = board;
    Move first = {.from = e2, .to = e4, .promotion = PIECE_NONE, .type = MOVE_REGULAR};
    Move second = {.from = e7, .to = e5, .promotion = PIECE_NONE, .type = MOVE_REGULAR};
    Undo first_undo, second_undo;
    make_move(&board, &first, &first_undo);
    Board after_first = board;
    make_move(&board, &second, &second_undo);
    undo_move(&board, &second_undo);
    assert_board_restored(&board, &after_first);
    undo_move(&board, &first_undo);
    assert_board_restored(&board, &original);
}

int main(void)
{
    test_start_position();
    test_fen_round_trip();
    test_invalid_fen_preserves_position();
    test_undo_restores_board();
    puts("all current engine tests passed");
    return 0;
}
