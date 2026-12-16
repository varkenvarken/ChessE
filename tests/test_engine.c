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

static void test_ray_tables(void)
{
    assert(rays[0][DIR_N] == (a2 | a3 | a4 | a5 | a6 | a7 | a8));
    assert(rays[63][DIR_N] == 0);
    for (unsigned square = 0; square < 64; ++square)
    {
        for (dir_t direction = DIR_N; direction <= DIR_NW; ++direction)
        {
            uint64_t origin = UINT64_C(1) << square;
            assert((rays[square][direction] & origin) == 0);
            assert(rays_self[square][direction] ==
                   (rays[square][direction] | origin));
        }
    }
}

static void test_pop_lsb(void)
{
    uint64_t bits = a1 | d4 | h8;
    assert(pop_lsb(&bits) == 0);
    assert(bits == (d4 | h8));
    assert(pop_lsb(&bits) == 27);
    assert(bits == h8);
    assert(pop_lsb(&bits) == 63);
    assert(bits == 0);
    assert(pop_lsb(&bits) == -1);
    assert(bits == 0);

    for (int index = 0; index < 64; ++index)
    {
        bits = UINT64_C(1) << index;
        assert(pop_lsb(&bits) == index);
        assert(bits == 0);
    }
}

static void test_sliding_attacks(void)
{
    assert(sliding_attacks(27, 0, 0, DIR_N) == (d5 | d6 | d7 | d8));
    assert(sliding_attacks(27, d6, d7, DIR_N) == d5);
    assert(sliding_attacks(27, d7, d6, DIR_N) == (d5 | d6));
    assert(sliding_attacks(27, 0, d6 | d7, DIR_N) == (d5 | d6));
    assert(sliding_attacks(8, a1, 0, DIR_S) == 0);
    assert(sliding_attacks(8, 0, a1, DIR_S) == a1);
}

static void test_pawn_attacks(void)
{
    const struct {
        side_t side;
        uint64_t pawn;
        uint64_t attacks;
    } cases[] = {
        {WHITE, a4, b5},
        {WHITE, h4, g5},
        {WHITE, e4, d5 | f5},
        {BLACK, a5, b4},
        {BLACK, h5, g4},
        {BLACK, e5, d4 | f4},
        {WHITE, a8, 0},
        {BLACK, a1, 0},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Board board = {0};
        board.pieces[cases[i].side][PIECE_PAWN] = cases[i].pawn;
        recompute_derived_state(&board);
        assert(board.attacked_by[cases[i].side] == cases[i].attacks);
        assert(board.attacked_by[1 - cases[i].side] == 0);
    }

    Board board = {0};
    board.pieces[WHITE][PIECE_PAWN] = a4 | e4;
    board.pieces[BLACK][PIECE_PAWN] = a5 | h5;
    recompute_derived_state(&board);
    assert(board.attacked_by[WHITE] == (b5 | d5 | f5));
    assert(board.attacked_by[BLACK] == (b4 | g4));
}

static void test_rank_masks(void)
{
    assert((e4 & rank4) == e4);
    assert((~rank1) == ~UINT64_C(0xff));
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
    assert(memcmp(actual->attacked_by, expected->attacked_by,
                  sizeof(actual->attacked_by)) == 0);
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

static void test_pawn_attacks_after_undo(void)
{
    Board board = {0};
    board.pieces[WHITE][PIECE_PAWN] = a4;
    recompute_derived_state(&board);
    Board original = board;
    Move move = {.from = a4, .to = a5, .promotion = PIECE_NONE, .type = MOVE_REGULAR};
    Undo undo;
    make_move(&board, &move, &undo);
    assert(board.attacked_by[WHITE] == b6);
    undo_move(&board, &undo);
    assert_board_restored(&board, &original);
    assert(board.attacked_by[WHITE] == b5);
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
    test_ray_tables();
    test_pop_lsb();
    test_sliding_attacks();
    test_pawn_attacks();
    test_rank_masks();
    test_fen_round_trip();
    test_invalid_fen_preserves_position();
    test_pawn_attacks_after_undo();
    test_undo_restores_board();
    puts("all current engine tests passed");
    return 0;
}
