#include "chess.h"
#include "bitmap.h"
#include "eval.h"
#include "fen.h"
#include "search.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

void generate_pseudo_legal_moves(const Board *board, MoveList *moves);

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

static void test_piece_square_values(void)
{
    Board board;
    set_start_position(&board);
    assert(piece_square_values(&board) == 0);

    board = (Board){0};
    board.pieces[WHITE][PIECE_PAWN] = a7 | b7;
    board.pieces[WHITE][PIECE_ROOK] = a3 | d1;
    board.pieces[WHITE][PIECE_KNIGHT] = d4;
    board.pieces[BLACK][PIECE_PAWN] = a2;
    board.pieces[BLACK][PIECE_ROOK] = d2;
    board.pieces[BLACK][PIECE_KNIGHT] = a8;
    board.side_to_move = WHITE;
    recompute_derived_state(&board);
    assert(piece_square_values(&board) == 110);
    assert(mobility_score(&board) == 16);
    assert(eval_position(&board) == 870);
    tuning_parameters[0] = INT_MAX;
    assert(eval_position(&board) == 29900);
    tuning_parameters[0] = INT_MIN;
    assert(eval_position(&board) == -29900);
    tuning_parameters[0] = 10;
    board.side_to_move = BLACK;
    recompute_derived_state(&board);
    assert(piece_square_values(&board) == -110);
    assert(mobility_score(&board) == -16);
    assert(eval_position(&board) == -870);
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

    static const int df[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static const int dr[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    for (int square = 0; square < 64; ++square)
    {
        for (int direction = 0; direction < 8; ++direction)
        {
            int squares[7], length = 0;
            int file = square % 8 + df[direction];
            int rank = square / 8 + dr[direction];
            while (file >= 0 && file < 8 && rank >= 0 && rank < 8)
            {
                squares[length++] = rank * 8 + file;
                file += df[direction];
                rank += dr[direction];
            }
            int combinations = 1;
            for (int i = 0; i < length; ++i)
                combinations *= 3;
            for (int combination = 0; combination < combinations; ++combination)
            {
                int colors = combination;
                uint64_t us = 0, them = 0, expected = 0;
                bool blocked = false;
                for (int i = 0; i < length; ++i)
                {
                    uint64_t bit = UINT64_C(1) << squares[i];
                    int color = colors % 3;
                    colors /= 3;
                    if (color == 1)
                        us |= bit;
                    if (color == 2)
                        them |= bit;
                    if (!blocked && color != 1)
                        expected |= bit;
                    if (color != 0)
                        blocked = true;
                }
                uint64_t actual = sliding_attacks(square, us, them, direction);
                if (actual != expected)
                {
                    fprintf(stderr, "slider square=%d direction=%d case=%d\n",
                            square, direction, combination);
                    assert(actual == expected);
                }
            }
        }
    }
}

static void test_whole_slider_attacks(void)
{
    for (int square = 0; square < 64; ++square)
    {
        for (int diagonal = 0; diagonal < 2; ++diagonal)
        {
            uint64_t ray = 0;
            for (int d = diagonal; d < 8; d += 2)
                ray |= rays[square][d];
            uint64_t subset = 0;
            do
            {
                for (int pattern = 0; pattern < 2; ++pattern)
                {
                    uint64_t us = subset & (pattern ? UINT64_C(0x55aa55aa55aa55aa)
                                                    : UINT64_C(0xaa55aa55aa55aa55));
                    uint64_t them = subset & ~us;
                    if (pattern)
                        us |= UINT64_C(0x8421421884214218) & ~ray & ~(UINT64_C(1) << square);
                    uint64_t expected = 0;
                    for (int d = diagonal; d < 8; d += 2)
                        expected |= sliding_attacks(square, us, them, d);
                    uint64_t actual = diagonal ? bishop_attacks(square, us, them)
                                               : rook_attacks(square, us, them);
                    if (actual != expected)
                    {
                        fprintf(stderr, "whole slider square=%d diagonal=%d occupancy=%llx pattern=%d\n",
                                square, diagonal, (unsigned long long)subset, pattern);
                        assert(actual == expected);
                    }
                }
                subset = (subset - ray) & ray;
            } while (subset);
        }
    }
}

static void test_pawn_attacks(void)
{
    const struct
    {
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

static void test_fen_input_boundaries(void)
{
    const char *invalid[] = {
        "4k2/8/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K2 w - - 0 1",
        "8/8/8/8/8/8/8/8/4K2k w - - 0 1",
        "9/8/8/8/8/8/8/4K2k w - - 0 1",
        "4x3/8/8/8/8/8/8/4K2k w - - 0 1",
        "8k/8/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 x - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 ww - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w  - - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w KK - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w QQ - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w kk - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w qq - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w X - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w -  - 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - ",
        "4k3/8/8/8/8/8/8/4K3 w - -0 1",
        "4k3/8/8/8/8/8/8/4K3 w - i6 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - e3 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - e6 0 1",
        "4k3/8/3N4/3p4/8/8/8/4K3 w - d6 0 1",
        "4k3/8/8/8/8/8/8/4K3 w - - -1 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 65536 1",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 x",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 0",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 65536",
        "4k3/8/8/8/8/8/8/4K3 w - - 0 1 extra",
        "8/8/8/8/8/8/8/4K3 w - - 0 1",
    };
    Board board;
    set_start_position(&board);
    Board original = board;
    assert(!parse_fen(NULL, &(Fen){0}));
    assert(!parse_fen(&board, NULL));
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", invalid[i]);
        assert(!parse_fen(&board, &fen));
        assert_board_restored(&board, &original);
    }

    Fen fen = {.state = "4k3/8/8/8/4P3/8/8/4K3 b - e3 65535 65535"};
    assert(parse_fen(&board, &fen));
    char output[256];
    size_t length = strlen(fen.state);
    assert(!write_fen(NULL, output, sizeof(output)));
    assert(!write_fen(&board, NULL, sizeof(output)));
    for (size_t capacity = 0; capacity <= length; ++capacity)
        assert(!write_fen(&board, output, capacity));
    assert(write_fen(&board, output, length + 1));
    assert(strcmp(output, fen.state) == 0);
}

static void test_uci_move_conversion(void)
{
    char square[3];
    assert(!field(-1, sizeof(square), square));
    assert(!field(64, sizeof(square), square));
    assert(!field(0, 2, square));
    assert(field(63, sizeof(square), square));
    assert(strcmp(square, "h8") == 0);
    const struct
    {
        const char *text;
        move_t type;
    } castles[] = {
        {"e1g1", MOVE_KING_CASTLE},
        {"e8g8", MOVE_KING_CASTLE},
        {"e1c1", MOVE_QUEEN_CASTLE},
        {"e8c8", MOVE_QUEEN_CASTLE},
    };
    Move move;
    for (size_t i = 0; i < sizeof(castles) / sizeof(castles[0]); ++i)
    {
        assert(parse_uci_move(castles[i].text, &move));
        assert(move.type == castles[i].type);
        Board board = {.side_to_move = castles[i].text[1] == '1' ? WHITE : BLACK};
        char text[8];
        Move_to_Text(&board, &move, sizeof(text), text);
        assert(strcmp(text, castles[i].text) == 0);
    }
    const char *promotions[] = {"a7a8n", "a7a8b", "a7a8r", "a7a8q"};
    for (size_t i = 0; i < sizeof(promotions) / sizeof(promotions[0]); ++i)
    {
        assert(parse_uci_move(promotions[i], &move));
        assert(move.promotion == PIECE_KNIGHT + i);
        move.type = MOVE_PROMOTION;
        char text[8];
        Board board = {0};
        Move_to_Text(&board, &move, sizeof(text), text);
        assert(strcmp(text, promotions[i]) == 0);
    }
    const char *invalid[] = {"", "e2e", "e2e4qq", "i2e4", "e0e4",
                             "e2i4", "e2e9", "e7e8k"};
    assert(!parse_uci_move(NULL, &move));
    assert(!parse_uci_move("e2e4", NULL));
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
        assert(!parse_uci_move(invalid[i], &move));

    Board board;
    set_start_position(&board);
    Board original = board;
    assert(!Text_to_Move(&board, NULL, &move));
    assert(!Text_to_Move(&board, "i2e4", &move));
    assert(!Text_to_Move(&board, "e2e5", &move));
    assert(Text_to_Move(&board, "e2e4", &move));
    assert(move.type == MOVE_REGULAR);
    assert_board_restored(&board, &original);

    char text[8];
    move.type = MOVE_NULL;
    Move_to_Text(&board, &move, sizeof(text), text);
    assert(strcmp(text, "0000") == 0);
    move.type = (move_t)0x80;
    Move_to_Text(&board, &move, sizeof(text), text);
    assert(strcmp(text, "????") == 0);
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
    const struct
    {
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
        assert(memcmp(undo.occupied, original.occupied, sizeof undo.occupied) == 0);
        assert(memcmp(undo.attacked_by, original.attacked_by, sizeof undo.attacked_by) == 0);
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

static bool has_move(const MoveList *moves, uint64_t from, uint64_t to,
                     piece_t promotion)
{
    for (size_t i = 0; i < moves->length; ++i)
        if (moves->moves[i].from == from && moves->moves[i].to == to &&
            moves->moves[i].promotion == promotion)
            return true;
    return false;
}

static void test_move_occupancy_and_attacks(void)
{
    const struct
    {
        const char *fen;
        uint64_t from, to, removed, rook_from, rook_to;
        piece_t promotion;
    } cases[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", e2, e4, 0, 0, 0, PIECE_NONE},
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", e7, e5, 0, 0, 0, PIECE_NONE},
        {"4k3/8/8/3p4/4P3/8/8/4K3 w - - 5 10", e4, d5, d5, 0, 0, PIECE_NONE},
        {"4k3/8/8/8/4p3/3P4/8/4K3 b - - 5 10", e4, d3, d3, 0, 0, PIECE_NONE},
        {"4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2", e5, d6, d5, 0, 0, PIECE_NONE},
        {"4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 2", e4, d3, d4, 0, 0, PIECE_NONE},
        {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", e1, g1, 0, h1, f1, PIECE_NONE},
        {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", e1, c1, 0, a1, d1, PIECE_NONE},
        {"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", e8, g8, 0, h8, f8, PIECE_NONE},
        {"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", e8, c8, 0, a8, d8, PIECE_NONE},
        {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", a1, a8, a8, 0, 0, PIECE_NONE},
        {"1r5k/P7/8/8/8/8/8/4K3 w - - 0 1", a7, a8, 0, 0, 0, PIECE_KNIGHT},
        {"1r5k/P7/8/8/8/8/8/4K3 w - - 0 1", a7, b8, b8, 0, 0, PIECE_QUEEN},
        {"7k/8/8/8/8/8/1p6/R3K3 b - - 0 1", b2, b1, 0, 0, 0, PIECE_ROOK},
        {"7k/8/8/8/8/8/1p6/R3K3 b - - 0 1", b2, a1, a1, 0, 0, PIECE_BISHOP},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", cases[i].fen);
        Board board;
        assert(parse_fen(&board, &fen));
        Board original = board;
        MoveList moves;
        generate_legal_moves(&board, &moves);
        size_t promotions = cases[i].promotion == PIECE_NONE ? 1 : 4;
        for (size_t p = 0; p < promotions; ++p)
        {
            piece_t promotion = promotions == 1 ? PIECE_NONE : PIECE_KNIGHT + p;
            size_t j = 0;
            while (j < moves.length &&
                   (moves.moves[j].from != cases[i].from || moves.moves[j].to != cases[i].to ||
                    moves.moves[j].promotion != promotion))
                ++j;
            if (j == moves.length)
                fprintf(stderr, "missing occupancy test move %zu promotion %d: %s\n",
                        i, promotion, cases[i].fen);
            assert(j < moves.length);
            side_t us = board.side_to_move, them = us ^ 1;
            uint64_t expected_us = (board.occupied[us] & ~(cases[i].from | cases[i].rook_from)) |
                                   cases[i].to | cases[i].rook_to;
            uint64_t expected_them = board.occupied[them] & ~cases[i].removed;
            Undo undo;
            make_move(&board, &moves.moves[j], &undo);
            assert(board.occupied[us] == expected_us);
            assert(board.occupied[them] == expected_them);
            Board rebuilt = board;
            recompute_derived_state(&rebuilt);
            assert_board_restored(&board, &rebuilt);
            undo_move(&board, &undo);
            assert_board_restored(&board, &original);
        }
    }
}

static void reference_legal_moves(Board *board, MoveList *legal)
{
    MoveList pseudo;
    generate_pseudo_legal_moves(board, &pseudo);
    legal->length = 0;
    side_t side = board->side_to_move;
    for (size_t i = 0; i < pseudo.length; ++i)
    {
        Undo undo;
        make_move(board, &pseudo.moves[i], &undo);
        if (!in_check(board, side))
            legal->moves[legal->length++] = pseudo.moves[i];
        undo_move(board, &undo);
    }
}

static void test_legality_probe_against_reference(void)
{
    static const char *starts[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "1r5k/P7/8/8/8/8/8/4K3 w - - 0 1",
        "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
        "k7/8/8/r4pPK/8/8/8/8 w - f6 0 1",
        "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1",
    };
    const uint32_t seed = UINT32_C(0x619c7a2d);
    uint32_t random = seed;
    for (size_t start = 0; start < sizeof(starts) / sizeof(starts[0]); ++start)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", starts[start]);
        Board board;
        assert(parse_fen(&board, &fen));
        Move history[80];
        size_t ply = 0;
        for (; ply < sizeof(history) / sizeof(history[0]); ++ply)
        {
            Board before = board;
            MoveList actual, expected;
            generate_legal_moves(&board, &actual);
            assert_board_restored(&board, &before);
            reference_legal_moves(&board, &expected);
            assert_board_restored(&board, &before);
            bool equal = actual.length == expected.length;
            for (size_t i = 0; equal && i < actual.length; ++i)
                equal = actual.moves[i].from == expected.moves[i].from &&
                        actual.moves[i].to == expected.moves[i].to &&
                        actual.moves[i].promotion == expected.moves[i].promotion &&
                        actual.moves[i].type == expected.moves[i].type;
            if (!equal)
            {
                fprintf(stderr, "legality mismatch seed=%u FEN=%s ply=%zu\n",
                        seed, starts[start], ply);
                for (size_t i = 0; i < ply; ++i)
                    fprintf(stderr, " %d-%d=%d", lsb_index(history[i].from),
                            lsb_index(history[i].to), history[i].promotion);
                fputc('\n', stderr);
                assert(equal);
            }
            if (!actual.length)
                break;
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            history[ply] = actual.moves[random % actual.length];
            Undo undo;
            make_move(&board, &history[ply], &undo);
            Board recomputed = board;
            recompute_derived_state(&recomputed);
            assert_board_restored(&board, &recomputed);
            undo_move(&board, &undo);
            assert_board_restored(&board, &before);
            make_move(&board, &history[ply], &undo);
        }
    }
}

static int reference_quiescence(Board *board, int ply)
{
    bool checked = in_check(board, board->side_to_move);
    MoveList moves;
    generate_legal_moves(board, &moves);
    if (!moves.length)
        return checked ? -MATE_SCORE + ply : 0;
    if (board->halfmove_number >= 100)
        return 0;

    int best = checked ? -MATE_SCORE : eval_position(board);
    for (size_t i = 0; i < moves.length; ++i)
    {
        Move move = moves.moves[i];
        if (!checked && !(move.type & (MOVE_CAPTURE | MOVE_EN_PASSANT | MOVE_PROMOTION)))
            continue;
        Undo undo;
        make_move(board, &move, &undo);
        int score = -reference_quiescence(board, ply + 1);
        undo_move(board, &undo);
        if (score > best)
            best = score;
    }
    return best;
}

static int reference_search(Board *board, unsigned depth, int ply)
{
    bool checked = in_check(board, board->side_to_move);
    MoveList moves;
    generate_legal_moves(board, &moves);
    if (!moves.length)
        return checked ? -MATE_SCORE + ply : 0;
    if (depth == 0)
        return reference_quiescence(board, ply);

    int best = -MATE_SCORE;
    for (size_t i = 0; i < moves.length; ++i)
    {
        Undo undo;
        make_move(board, &moves.moves[i], &undo);
        int score = -reference_search(board, depth - 1, ply + 1);
        undo_move(board, &undo);
        if (score > best)
            best = score;
    }
    return best;
}

static void test_search_against_reference(void)
{
    const struct
    {
        Fen fen;
        unsigned depth;
    } cases[] = {
        {{.state = "7k/8/8/8/8/q7/8/R3K3 w - - 0 1"}, 2},
        {{.state = "4k3/8/8/3p4/4P3/8/8/4K3 b - - 5 10"}, 3},
        {{.state = "8/8/8/8/8/4k3/8/4K2R b K - 8 20"}, 2},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Board board;
        assert(parse_fen(&board, &cases[i].fen));
        Board original = board;
        int expected = reference_search(&board, cases[i].depth, 0);
        assert_board_restored(&board, &original);
        MoveList legal;
        generate_legal_moves(&board, &legal);
        SearchResult result = search_position(&board, (SearchLimits){.depth = cases[i].depth});
        assert(result.score == expected);
        if (i == 0)
        {
            assert(expected == 585);
            assert(result.best_move.from == a1 && result.best_move.to == a3);
        }
        assert(result.depth == cases[i].depth);
        assert(result.nodes > 0);
        assert(result.pv_length > 0);
        assert(MovesAreEqual(&result.pv[0], &result.best_move));
        assert(has_move(&legal, result.best_move.from, result.best_move.to,
                        result.best_move.promotion));
        assert_board_restored(&board, &original);
        Undo undo;
        make_move(&board, &result.best_move, &undo);
        assert(-reference_search(&board, cases[i].depth - 1, 1) == expected);
        undo_move(&board, &undo);
        assert_board_restored(&board, &original);
    }
}

static void test_search_terminal_positions(void)
{
    const struct
    {
        Fen fen;
        int score;
    } cases[] = {
        {{.state = "7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"}, -MATE_SCORE},
        {{.state = "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"}, 0},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Board board;
        assert(parse_fen(&board, &cases[i].fen));
        Board original = board;
        SearchResult result = search_position(&board, (SearchLimits){.depth = 2});
        assert(result.score == cases[i].score);
        assert(result.best_move.type == MOVE_NULL);
        assert(result.nodes == 0);
        assert_board_restored(&board, &original);
    }

    Fen fen = {.state = "7k/8/5KQ1/8/8/8/8/8 w - - 0 1"};
    Board board;
    assert(parse_fen(&board, &fen));
    Board original = board;
    for (unsigned depth = 1; depth <= 2; ++depth)
    {
        SearchResult result = search_position(&board, (SearchLimits){.depth = depth});
        assert(result.score >= MATE_SCORE - 1);
        Undo undo;
        make_move(&board, &result.best_move, &undo);
        MoveList replies;
        generate_legal_moves(&board, &replies);
        assert(in_check(&board, board.side_to_move));
        assert(replies.length == 0);
        undo_move(&board, &undo);
        assert_board_restored(&board, &original);
    }
}

static void test_search_pv_legality(void)
{
    const struct
    {
        const char *fen;
        unsigned depth;
    } cases[] = {
        {"r1b1k2r/2Q2n2/p7/5p1p/1b3P1N/2p3P1/P1P4P/2KRq3 b - - 3 18", 4},
        {"7k/8/5KQ1/8/8/8/8/8 w - - 0 1", 4},
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", cases[i].fen);
        Board board;
        assert(parse_fen(&board, &fen));
        Board original = board;
        SearchResult result = search_position(&board, (SearchLimits){.depth = cases[i].depth});
        assert(result.depth == cases[i].depth);
        assert(result.pv_length > 0 && result.pv_length <= result.depth);
        assert(MovesAreEqual(&result.pv[0], &result.best_move));
        assert_board_restored(&board, &original);
        for (unsigned ply = 0; ply < result.pv_length; ++ply)
        {
            MoveList legal;
            generate_legal_moves(&board, &legal);
            bool found = false;
            for (size_t j = 0; j < legal.length; ++j)
                if (MovesAreEqual(&legal.moves[j], &result.pv[ply]) &&
                    legal.moves[j].type == result.pv[ply].type)
                    found = true;
            if (!found)
                fprintf(stderr, "illegal PV move at ply %u for %s\n", ply, cases[i].fen);
            assert(found);
            Undo undo;
            make_move(&board, &result.pv[ply], &undo);
        }
    }
}

static void test_fifty_move_rule(void)
{
    Fen fen = {.state = "7k/8/8/8/8/8/8/K7 b - - 100 51"};
    Board board;
    assert(parse_fen(&board, &fen));
    Board original = board;
    SearchResult result = search_position(&board, (SearchLimits){.depth = 2});
    assert(result.score == 0);
    assert_board_restored(&board, &original);
}

static void test_zobrist_make_unmake(void)
{
    Board board;
    set_start_position(&board);
    uint64_t initial_key = board.zobrist_key;
    MoveList moves;
    generate_legal_moves(&board, &moves);
    Move move = {0};
    for (size_t i = 0; i < moves.length; ++i)
    {
        if (MovesAreEqual(&moves.moves[i],
                          &(Move){.from = e2, .to = e4, .promotion = PIECE_NONE}))
        {
            move = moves.moves[i];
            break;
        }
    }
    assert(move.type != MOVE_NULL);
    Undo undo;
    make_move(&board, &move, &undo);
    assert(board.zobrist_key != initial_key);
    undo_move(&board, &undo);
    assert(board.zobrist_key == initial_key);
}

static void test_search_move_ordering(void)
{
    Fen fen = {.state = "7k/8/8/8/8/8/q7/R3K3 w - - 0 1"};
    Board board;
    assert(parse_fen(&board, &fen));
    Board original = board;
    SearchResult result = search_position(&board, (SearchLimits){.depth = 1});
    assert(result.best_move.from == a1 && result.best_move.to == a2);
    assert(result.best_move.type & MOVE_CAPTURE);
    assert_board_restored(&board, &original);
}

static void test_quiescence_search(void)
{
    Fen fen = {.state = "7k/8/8/8/8/8/q7/R3K3 w - - 0 1"};
    Board board;
    assert(parse_fen(&board, &fen));
    Board original = board;
    SearchResult result = search_position(&board, (SearchLimits){.depth = 1});
    assert(result.best_move.from == a1 && result.best_move.to == a2);
    assert(result.score == 605);
    assert(result.score == reference_search(&board, 1, 0));
    assert(result.nodes > 1);
    assert_board_restored(&board, &original);
}

static void test_search_cancellation(void)
{
    Board board;
    set_start_position(&board);
    Board original = board;
    MoveList legal;
    generate_legal_moves(&board, &legal);

    atomic_bool stop = false;
    SearchResult result = search_position(&board, (SearchLimits){
                                                      .depth = 4, .nodes = 5, .movetime_ms = 100000, .stop = &stop});
    assert(result.nodes == 5);
    assert(has_move(&legal, result.best_move.from, result.best_move.to,
                    result.best_move.promotion));
    assert_board_restored(&board, &original);

    atomic_store(&stop, true);
    result = search_position(&board, (SearchLimits){.depth = 0, .stop = &stop});
    assert(result.nodes == 1);
    assert(has_move(&legal, result.best_move.from, result.best_move.to,
                    result.best_move.promotion));
    assert_board_restored(&board, &original);
}

static void test_special_move_generation(void)
{
    Board board;
    MoveList moves;
    Fen fen = {.state = "7k/8/8/8/4P3/8/8/K7 w - - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(has_move(&moves, e4, e5, PIECE_NONE));
    assert(!has_move(&moves, e4, e6, PIECE_NONE));
    assert(moves.length == 4);

    fen = (Fen){.state = "7k/8/8/8/8/8/BB6/K7 w - - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, b2, b3, PIECE_NONE));
    assert(moves.length == 16);

    fen = (Fen){.state = "1r5k/P7/8/8/8/8/8/4K3 w - - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, a7, b8, PIECE_NONE));
    assert(has_move(&moves, a7, b8, PIECE_QUEEN));
    assert(has_move(&moves, a7, b8, PIECE_ROOK));
    assert(has_move(&moves, a7, b8, PIECE_BISHOP));
    assert(has_move(&moves, a7, b8, PIECE_KNIGHT));
    assert(moves.length == 13);

    fen = (Fen){.state = "7k/8/8/8/8/8/1p6/R3K3 b - - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, b2, a1, PIECE_NONE));
    assert(has_move(&moves, b2, a1, PIECE_QUEEN));
    assert(has_move(&moves, b2, a1, PIECE_ROOK));
    assert(has_move(&moves, b2, a1, PIECE_BISHOP));
    assert(has_move(&moves, b2, a1, PIECE_KNIGHT));

    fen = (Fen){.state = "r3k2r/8/8/8/8/8/8/4K3 b kq - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(has_move(&moves, e8, c8, PIECE_NONE));
    assert(has_move(&moves, e8, g8, PIECE_NONE));
    assert(!has_move(&moves, e1, c1, PIECE_NONE));

    fen = (Fen){.state = "4kr2/8/8/8/8/8/8/4K2R w K - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, e1, g1, PIECE_NONE));

    fen = (Fen){.state = "4k3/8/8/8/8/8/8/4K3 w K - 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, e1, g1, PIECE_NONE));

    fen = (Fen){.state = "k7/8/8/r4pPK/8/8/8/8 w - f6 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(!has_move(&moves, g5, f6, PIECE_NONE));

    fen = (Fen){.state = "4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 1"};
    assert(parse_fen(&board, &fen));
    generate_legal_moves(&board, &moves);
    assert(has_move(&moves, e4, d3, PIECE_NONE));

    fen = (Fen){.state = "7k/8/8/4P3/8/8/8/K7 w - d6 0 1"};
    assert(!parse_fen(&board, &fen));
    fen = (Fen){.state = "7k/8/3N4/3pP3/8/8/8/K7 w - d6 0 1"};
    assert(!parse_fen(&board, &fen));
}

static void test_post_move_king_safety(void)
{
    const struct
    {
        const char *fen;
        uint64_t from, to;
        bool legal;
    } cases[] = {
        {"4r2k/8/8/8/8/8/4n3/4K3 w - - 0 1", e1, e2, false},
        {"7k/8/8/8/8/8/4n3/4K3 w - - 0 1", e1, e2, true},
        {"7k/8/8/3pP3/4K3/8/8/8 w - d6 0 1", e5, d6, true},
        {"k7/8/8/r4pPK/8/8/8/8 w - f6 0 1", g5, f6, false},
        {"k6b/8/8/3pP3/8/2K5/8/8 w - d6 0 1", e5, d6, false},
        {"8/8/2k5/8/3Pp3/8/8/K6B b - d3 0 1", e4, d3, false},
        {"8/8/8/4k3/3Pp3/8/8/K7 b - d3 0 1", e4, d3, true},
        {"4r2k/8/8/8/8/8/4R3/4K3 w - - 0 1", e2, d2, false},
        {"4r2k/8/8/8/8/8/4R3/4K3 w - - 0 1", e2, e8, true},
        {"4r2k/8/8/8/1b6/8/8/4K2R w K - 0 1", e1, g1, false},
        {"k7/8/8/8/8/8/5r2/4K2R w K - 0 1", e1, g1, false},
        {"k7/8/8/8/8/8/6r1/4K2R w K - 0 1", e1, g1, false},
        {"k7/8/8/8/8/8/8/4K2R w K - 0 1", e1, g1, true},
        {"4k3/8/8/8/3Pp3/4K3/8/8 b - d3 0 1", e4, d3, true},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", cases[i].fen);
        Board board;
        assert(parse_fen(&board, &fen));
        Board before = board;
        MoveList moves;
        generate_legal_moves(&board, &moves);
        if (has_move(&moves, cases[i].from, cases[i].to, PIECE_NONE) != cases[i].legal)
            fprintf(stderr, "king safety case %zu: %s\n", i, cases[i].fen);
        assert(has_move(&moves, cases[i].from, cases[i].to, PIECE_NONE) == cases[i].legal);
        assert_board_restored(&board, &before);
    }
}

static void test_move_state_updates(void)
{
    Board board;
    set_start_position(&board);
    Move white = {.from = e2, .to = e4, .promotion = PIECE_NONE, .type = MOVE_REGULAR};
    Move black = {.from = g8, .to = f6, .promotion = PIECE_NONE, .type = MOVE_REGULAR};
    Undo undo;
    make_move(&board, &white, &undo);
    assert(board.halfmove_number == 0 && board.fullmove_number == 1);
    make_move(&board, &black, &undo);
    assert(board.halfmove_number == 1 && board.fullmove_number == 2);

    Fen fen = {.state = "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 7 10"};
    assert(parse_fen(&board, &fen));
    Move capture = {.from = a1, .to = a8, .promotion = PIECE_NONE, .type = MOVE_CAPTURE};
    make_move(&board, &capture, &undo);
    assert(!board.queen_castling[WHITE] && board.king_castling[WHITE]);
    assert(!board.queen_castling[BLACK] && board.king_castling[BLACK]);
    assert(board.halfmove_number == 0 && board.fullmove_number == 10);
}

static void test_perft_positions(void)
{
    const struct
    {
        const char *fen;
        uint64_t nodes[4];
        unsigned depth;
    } cases[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
         {20, 400, 8902, 197281},
         4},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
         {48, 2039, 97862, 4085603},
         4},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
         {14, 191, 2812},
         3},
        {"1r5k/P7/8/8/8/8/8/4K3 w - - 0 1", {13, 140, 1466}, 3},
        {"4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", {7, 38, 276}, 3},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        Fen fen;
        snprintf(fen.state, sizeof(fen.state), "%s", cases[i].fen);
        Board board;
        assert(parse_fen(&board, &fen));
        Board original = board;
        MoveList moves;
        generate_legal_moves(&board, &moves);
        assert_board_restored(&board, &original);
        for (size_t j = 0; j < moves.length; ++j)
        {
            Undo undo;
            make_move(&board, &moves.moves[j], &undo);
            Board rebuilt = board;
            recompute_derived_state(&rebuilt);
            assert_board_restored(&board, &rebuilt);
            undo_move(&board, &undo);
            assert_board_restored(&board, &original);
        }
        for (unsigned depth = 1; depth <= cases[i].depth; ++depth)
        {
            uint64_t actual = chess_perft(&board, depth);
            if (actual != cases[i].nodes[depth - 1])
                fprintf(stderr, "perft case %zu depth %u: got %llu, expected %llu\n",
                        i, depth, (unsigned long long)actual,
                        (unsigned long long)cases[i].nodes[depth - 1]);
            assert(actual == cases[i].nodes[depth - 1]);
            assert_board_restored(&board, &original);
        }
    }
}

int main(void)
{
    test_start_position();
    test_piece_square_values();
    test_ray_tables();
    test_pop_lsb();
    test_sliding_attacks();
    test_whole_slider_attacks();
    test_pawn_attacks();
    test_rank_masks();
    test_fen_round_trip();
    test_invalid_fen_preserves_position();
    test_fen_input_boundaries();
    test_uci_move_conversion();
    test_pawn_attacks_after_undo();
    test_undo_restores_board();
    test_move_occupancy_and_attacks();
    test_special_move_generation();
    test_post_move_king_safety();
    test_legality_probe_against_reference();
    test_move_state_updates();
    test_search_against_reference();
    test_search_terminal_positions();
    test_search_pv_legality();
    test_fifty_move_rule();
    test_zobrist_make_unmake();
    test_search_move_ordering();
    test_quiescence_search();
    test_search_cancellation();
    test_perft_positions();
    puts("all current engine tests passed");
    return 0;
}
