#include "book_epd.h"
#include "config.h"
#include "search.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_perft(void) {
    Board board;
    set_start_position(&board);
    assert(chess_perft(&board, 1) == 20);
    assert(chess_perft(&board, 2) == 400);
    assert(chess_perft(&board, 3) == 8902);
    assert(chess_parse_fen(&board, "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R w KQkq - 0 1"));
    assert(chess_perft(&board, 1) == 44);
    assert(chess_perft(&board, 2) == 1903);
    assert(chess_parse_fen(&board, "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"));
    assert(chess_perft(&board, 1) == 14);
    assert(chess_perft(&board, 2) == 191);
    assert(chess_parse_fen(&board, "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1"));
    assert(chess_perft(&board, 1) == 6);
    assert(chess_perft(&board, 2) == 264);
}

static void test_state_restore(void) {
    Board board, original;
    set_start_position(&board);
    original = board;
    MoveList moves;
    chess_generate_legal(&board, &moves);
    for (size_t i = 0; i < moves.count; ++i) {
        Undo undo;
        chess_make(&board, moves.moves[i], &undo);
        chess_unmake(&board, moves.moves[i], &undo);
        assert(board.hash == original.hash);
        assert(board.history_count == original.history_count);
        assert(board.history_head == original.history_head);
        assert(memcmp(board.history, original.history, sizeof(board.history)) == 0);
        assert(memcmp(board.squares, original.squares, sizeof(board.squares)) == 0);
        assert(memcmp(board.pieces, original.pieces, sizeof(board.pieces)) == 0);
        assert(board.occupied == original.occupied);
    }
}

static void assert_derived_state_matches(const Board *board) {
    Board rebuilt = *board;
    chess_recompute_derived_state(&rebuilt);
    assert(board->hash == rebuilt.hash);
    assert(memcmp(board->pieces, rebuilt.pieces, sizeof(board->pieces)) == 0);
    assert(board->occupied == rebuilt.occupied);
}

static void assert_board_state_matches(const Board *board, const Board *expected) {
    assert(board->side_to_move == expected->side_to_move);
    assert(board->castling == expected->castling);
    assert(board->ep_square == expected->ep_square);
    assert(board->halfmove_clock == expected->halfmove_clock);
    assert(board->fullmove_number == expected->fullmove_number);
    assert(board->hash == expected->hash);
    assert(board->history_count == expected->history_count);
    assert(board->history_head == expected->history_head);
    assert(memcmp(board->squares, expected->squares, sizeof(board->squares)) == 0);
    assert(memcmp(board->pieces, expected->pieces, sizeof(board->pieces)) == 0);
    assert(board->occupied == expected->occupied);
    assert(memcmp(board->history, expected->history, sizeof(board->history)) == 0);
}

static void assert_incremental_moves(Board *board, unsigned required_flags,
                                     bool require_promotion) {
    Board original = *board;
    MoveList moves;
    chess_generate_legal(board, &moves);
    unsigned observed_flags = 0;
    bool observed_promotion = false;
    for (size_t i = 0; i < moves.count; ++i) {
        Move move = moves.moves[i];
        Undo undo;
        observed_flags |= move.flags;
        observed_promotion |= move.promotion != 0;
        chess_make(board, move, &undo);
        assert_derived_state_matches(board);
        chess_unmake(board, move, &undo);
        assert_board_state_matches(board, &original);
    }
    assert((observed_flags & required_flags) == required_flags);
    assert(observed_promotion == require_promotion);
}

static void test_incremental_derived_state(void) {
    Board board;
    set_start_position(&board);
    assert_incremental_moves(&board, MOVE_PAWN_DOUBLE, false);

    assert(chess_parse_fen(&board,
        "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R w KQkq - 0 1"));
    assert_incremental_moves(&board, MOVE_CAPTURE | MOVE_CASTLE, false);

    assert(chess_parse_fen(&board, "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1"));
    assert_incremental_moves(&board, MOVE_CASTLE, false);

    assert(chess_parse_fen(&board, "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    assert_incremental_moves(&board, MOVE_EN_PASSANT, false);

    assert(chess_parse_fen(&board, "4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1"));
    assert_incremental_moves(&board, MOVE_EN_PASSANT, false);

    assert(chess_parse_fen(&board, "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1"));
    assert_incremental_moves(&board, MOVE_CAPTURE, true);

    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1"));
    assert_incremental_moves(&board, MOVE_CAPTURE, true);
}

static bool reference_square_attacked(const Board *board, int square, int by_side) {
    int file = square & 7, rank = square >> 3;
    int pawn_rank = rank + (by_side == WHITE ? -1 : 1);
    for (int file_delta = -1; file_delta <= 1; file_delta += 2) {
        int pawn_file = file + file_delta;
        if (pawn_file >= 0 && pawn_file < 8 && pawn_rank >= 0 && pawn_rank < 8 &&
            board->squares[pawn_rank * 8 + pawn_file] ==
                (by_side == WHITE ? PIECE_PAWN : -PIECE_PAWN))
            return true;
    }

    static const int knight_offsets[8][2] = {
        {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}
    };
    for (int i = 0; i < 8; ++i) {
        int knight_file = file + knight_offsets[i][0];
        int knight_rank = rank + knight_offsets[i][1];
        if (knight_file >= 0 && knight_file < 8 &&
            knight_rank >= 0 && knight_rank < 8 &&
            board->squares[knight_rank * 8 + knight_file] ==
                (by_side == WHITE ? PIECE_KNIGHT : -PIECE_KNIGHT))
            return true;
    }

    for (int file_delta = -1; file_delta <= 1; ++file_delta) {
        for (int rank_delta = -1; rank_delta <= 1; ++rank_delta) {
            if (!file_delta && !rank_delta) continue;
            int target_file = file + file_delta;
            int target_rank = rank + rank_delta;
            int distance = 1;
            while (target_file >= 0 && target_file < 8 &&
                   target_rank >= 0 && target_rank < 8) {
                int8_t piece = board->squares[target_rank * 8 + target_file];
                if (piece) {
                    if ((piece > 0) == (by_side == WHITE)) {
                        int type = piece < 0 ? -piece : piece;
                        if (distance == 1 && type == PIECE_KING) return true;
                        if (type == PIECE_QUEEN ||
                            ((file_delta == 0 || rank_delta == 0) && type == PIECE_ROOK) ||
                            ((file_delta != 0 && rank_delta != 0) && type == PIECE_BISHOP))
                            return true;
                    }
                    break;
                }
                target_file += file_delta;
                target_rank += rank_delta;
                ++distance;
            }
        }
    }
    return false;
}

static uint64_t reference_slider_attacks(const Board *board, int square,
                                         bool diagonal, bool orthogonal) {
    uint64_t attacks = 0;
    int file = square & 7, rank = square >> 3;
    for (int file_delta = -1; file_delta <= 1; ++file_delta) {
        for (int rank_delta = -1; rank_delta <= 1; ++rank_delta) {
            if (!file_delta && !rank_delta) continue;
            bool is_diagonal = file_delta != 0 && rank_delta != 0;
            if ((is_diagonal && !diagonal) || (!is_diagonal && !orthogonal)) continue;
            int target_file = file + file_delta, target_rank = rank + rank_delta;
            while (target_file >= 0 && target_file < 8 &&
                   target_rank >= 0 && target_rank < 8) {
                int target = target_rank * 8 + target_file;
                attacks |= UINT64_C(1) << target;
                if (board->squares[target]) break;
                target_file += file_delta;
                target_rank += rank_delta;
            }
        }
    }
    return attacks;
}

static void test_slider_attacks_all_ray_blockers(void) {
    static const int file_deltas[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    static const int rank_deltas[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    for (int square = 0; square < 64; ++square) {
        int file = square & 7, rank = square >> 3;
        for (int direction = 0; direction < 8; ++direction) {
            int ray_squares[7], ray_length = 0;
            int target_file = file + file_deltas[direction];
            int target_rank = rank + rank_deltas[direction];
            while (target_file >= 0 && target_file < 8 &&
                   target_rank >= 0 && target_rank < 8) {
                ray_squares[ray_length++] = target_rank * 8 + target_file;
                target_file += file_deltas[direction];
                target_rank += rank_deltas[direction];
            }
            for (unsigned subset = 0; subset < (1u << ray_length); ++subset) {
                Board board = {0};
                board.ep_square = -1;
                board.fullmove_number = 1;
                for (int i = 0; i < ray_length; ++i) {
                    if (subset & (1u << i))
                        board.squares[ray_squares[i]] =
                            (i & 1) ? PIECE_PAWN : -PIECE_PAWN;
                }
                chess_recompute_derived_state(&board);
                assert(chess_piece_attacks(&board, square, PIECE_BISHOP, WHITE) ==
                       reference_slider_attacks(&board, square, true, false));
                assert(chess_piece_attacks(&board, square, PIECE_ROOK, WHITE) ==
                       reference_slider_attacks(&board, square, false, true));
                assert(chess_piece_attacks(&board, square, PIECE_QUEEN, WHITE) ==
                       reference_slider_attacks(&board, square, true, true));
            }
        }
    }
}

static void assert_attack_map_matches_queries(const Board *board) {
    for (int side = WHITE; side <= BLACK; ++side) {
        uint64_t attacks = chess_attack_map(board, side);
        for (int square = 0; square < 64; ++square) {
            bool expected = reference_square_attacked(board, square, side);
            bool actual = (attacks & (UINT64_C(1) << square)) != 0;
            assert(chess_square_attacked(board, square, side) == expected);
            assert(actual == expected);
        }
    }
}

static void test_attack_maps(void) {
    static const char *fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R w KQkq - 0 1",
        "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1",
        "7k/2p5/3p4/3P4/8/5K2/8/8 w - - 0 1",
        "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1",
    };
    Board board;
    for (size_t i = 0; i < sizeof(fens) / sizeof(fens[0]); ++i) {
        assert(chess_parse_fen(&board, fens[i]));
        assert_attack_map_matches_queries(&board);
    }
}

static void test_evaluation_regression_scores(void) {
    static const char *fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQ1BPPP/R1B1K2R b KQkq - 0 1",
        "7k/2p5/3p4/3P4/8/5K2/8/8 w - - 0 1",
        "4k3/8/8/8/3N4/2B5/8/4K2R b - - 0 1",
    };
    static const int expected_scores[] = {0, -116, 116, -26, -1385};
    EvalConfig eval;
    eval_default_config(&eval);
    Board board;
    for (size_t i = 0; i < sizeof(fens) / sizeof(fens[0]); ++i) {
        assert(chess_parse_fen(&board, fens[i]));
        assert(eval_position(&board, &eval) == expected_scores[i]);
    }
}

static void test_fen_and_eval(void) {
    Board board;
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1"));
    char fen[128];
    assert(chess_write_fen(&board, fen, sizeof(fen)));
    char short_fen[8];
    assert(!chess_write_fen(&board, short_fen, sizeof(short_fen)));
    Board rebuilt = board;
    rebuilt.squares[28] = PIECE_PAWN;
    rebuilt.squares[37] = PIECE_NONE;
    chess_recompute_derived_state(&rebuilt);
    assert(rebuilt.pieces[WHITE][PIECE_PAWN] &
           (UINT64_C(1) << 28));
    assert(!(rebuilt.pieces[WHITE][PIECE_BISHOP] &
             (UINT64_C(1) << 37)));
    assert(rebuilt.occupied & (UINT64_C(1) << 28));
    assert(!(rebuilt.occupied & (UINT64_C(1) << 37)));
    EvalConfig eval;
    eval_default_config(&eval);
    int with_pair = eval_position(&board, &eval);
    eval.bishop_pair_bonus = 0;
    int without_pair = eval_position(&board, &eval);
    assert(with_pair - without_pair == 30);
    assert(!chess_parse_fen(&board, "invalid fen"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - - 0 1 garbage"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w  - 0 1"));
    assert(!chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - d6 0 1"));
}

static void test_configuration(void) {
    EvalConfig eval;
    eval_default_config(&eval);
    FILE *file = fopen("/tmp/chessd-test-config.json", "w");
    assert(file);
    assert(fputs("{\"pawn\": 125, \"bishop_pair_bonus\": 41}", file) >= 0);
    assert(fclose(file) == 0);
    assert(config_load_json("/tmp/chessd-test-config.json", &eval));
    assert(eval.piece_values[PIECE_PAWN] == 125);
    assert(eval.bishop_pair_bonus == 41);
    file = fopen("/tmp/chessd-test-config.json", "w");
    assert(file);
    assert(fputs("{\"passed_pawn_bonus\": 7, \"endgame_knight\": 410, \"phase_queen\": 3}", file) >= 0);
    assert(fclose(file) == 0);
    assert(config_load_json("/tmp/chessd-test-config.json", &eval));
    assert(eval.passed_pawn_bonus == 7);
    assert(eval.endgame_piece_values[PIECE_KNIGHT] == 410);
    assert(eval.phase_piece_weights[PIECE_QUEEN] == 3);
    file = fopen("/tmp/chessd-test-config.json", "w");
    assert(file);
    assert(fputs("{\"pawn\": 01}", file) >= 0);
    assert(fclose(file) == 0);
    assert(!config_load_json("/tmp/chessd-test-config.json", &eval));
    (void)remove("/tmp/chessd-test-config.json");
}

static void disable_evaluation_features(EvalConfig *eval) {
    for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
        eval->piece_values[piece] = 0;
        eval->endgame_piece_values[piece] = 0;
    }
    eval->doubled_pawn_penalty = 0;
    eval->isolated_pawn_penalty = 0;
    eval->bishop_pair_bonus = 0;
    eval->passed_pawn_bonus = 0;
    eval->mobility_weight = 0;
    eval->piece_square_weight = 0;
    eval->king_safety_weight = 0;
}

static void test_evaluation_features(void) {
    Board board;
    EvalConfig eval;
    eval_default_config(&eval);
    disable_evaluation_features(&eval);

    eval.piece_square_weight = 1;
    assert(chess_parse_fen(&board, "7k/8/8/8/8/8/8/1N2K3 w - - 0 1"));
    int knight_edge = eval_position(&board, &eval);
    assert(chess_parse_fen(&board, "7k/8/8/8/3N4/8/8/4K3 w - - 0 1"));
    int knight_center = eval_position(&board, &eval);
    assert(knight_center > knight_edge);

    eval.piece_square_weight = 0;
    eval.mobility_weight = 1;
    assert(chess_parse_fen(&board, "7k/8/8/8/8/8/8/1N2K3 w - - 0 1"));
    int edge_mobility = eval_position(&board, &eval);
    assert(chess_parse_fen(&board, "7k/8/8/8/3N4/8/8/4K3 w - - 0 1"));
    assert(eval_position(&board, &eval) > edge_mobility);

    eval.mobility_weight = 0;
    eval.passed_pawn_bonus = 2;
    assert(chess_parse_fen(&board, "7k/8/8/8/8/8/4P3/K7 w - - 0 1"));
    int pawn_start = eval_position(&board, &eval);
    assert(chess_parse_fen(&board, "7k/8/4P3/8/8/8/8/K7 w - - 0 1"));
    assert(eval_position(&board, &eval) > pawn_start);

    eval.passed_pawn_bonus = 0;
    eval.king_safety_weight = 10;
    assert(chess_parse_fen(&board, "r5k1/8/8/8/8/8/5PPP/6K1 w - - 0 1"));
    int shielded = eval_position(&board, &eval);
    assert(chess_parse_fen(&board, "r5k1/8/8/8/8/8/8/6K1 w - - 0 1"));
    assert(shielded > eval_position(&board, &eval));

    eval.king_safety_weight = 0;
    eval.piece_values[PIECE_KNIGHT] = 100;
    eval.endgame_piece_values[PIECE_KNIGHT] = 500;
    assert(chess_parse_fen(&board, "7k/8/8/8/8/8/8/1N2K3 w - - 0 1"));
    int tapered = eval_position(&board, &eval);
    assert(tapered >= 480 && tapered <= 490);
}

static void test_castling_attacks(void) {
    Board board;
    assert(chess_parse_fen(&board, "4kr2/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    MoveList moves;
    chess_generate_legal(&board, &moves);
    bool king_side = false, queen_side = false;
    for (size_t i = 0; i < moves.count; ++i) {
        king_side |= (moves.moves[i].flags & MOVE_CASTLE) && moves.moves[i].to == 6;
        queen_side |= (moves.moves[i].flags & MOVE_CASTLE) && moves.moves[i].to == 2;
    }
    assert(!king_side && queen_side);
    assert(chess_parse_fen(&board, "4r1k1/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    chess_generate_legal(&board, &moves);
    for (size_t i = 0; i < moves.count; ++i) assert(!(moves.moves[i].flags & MOVE_CASTLE));
}

static void test_en_passant(void) {
    Board board, original;
    assert(chess_parse_fen(&board, "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    original = board;
    Move move;
    assert(chess_parse_uci_move(&board, "e5d6", &move));
    assert(move.flags & MOVE_EN_PASSANT);
    Undo undo;
    chess_make(&board, move, &undo);
    assert(board.squares[35] == 0);
    chess_unmake(&board, move, &undo);
    assert(board.hash == original.hash);
    assert(memcmp(board.squares, original.squares, sizeof(board.squares)) == 0);
    assert(chess_parse_fen(&board, "k3r3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
    assert(!chess_parse_uci_move(&board, "e5d6", &move));
}

static void test_search_and_book(void) {
    Board board;
    set_start_position(&board);
    EvalConfig eval;
    eval_default_config(&eval);
    atomic_bool stop = false;
    SearchLimits limits = {2, 0, 0, &stop};
    SearchResult result = search_position(&board, &eval, limits);
    assert(result.depth == 2);
    assert(result.pv_length > 0);
    assert(chess_parse_fen(&board, "7k/5Q2/6K1/8/8/8/8/8 w - - 0 1"));
    limits.depth = 1;
    result = search_position(&board, &eval, limits);
    assert(result.score > 29000);
    set_start_position(&board);
    char fen[128];
    chess_write_fen(&board, fen, sizeof(fen));
    char *counter = strrchr(fen, ' ');
    assert(counter);
    *counter = '\0';
    counter = strrchr(fen, ' ');
    assert(counter);
    *counter = '\0';
    FILE *book = fopen("/tmp/chessd-test-book.epd", "w");
    assert(book);
    assert(fprintf(book, "%s bm e4 d2d4;\n", fen) > 0);
    assert(fclose(book) == 0);
    Move move;
    assert(book_epd_lookup("/tmp/chessd-test-book.epd", &board, &move));
    char uci[6];
    chess_move_to_uci(move, uci);
    assert(strcmp(uci, "e2e4") == 0 || strcmp(uci, "d2d4") == 0);
    assert(!book_epd_lookup("/tmp/chessd-no-such-book.epd", &board, &move));
    book = fopen("/tmp/chessd-test-book.epd", "w");
    assert(book);
    assert(fprintf(book, "%s bm a1a8;\n", fen) > 0);
    assert(fclose(book) == 0);
    assert(!book_epd_lookup("/tmp/chessd-test-book.epd", &board, &move));
    (void)remove("/tmp/chessd-test-book.epd");
}

static void test_draw_rules(void) {
    Board board;
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/6Q1/4K3 w - - 0 1"));
    const char *cycle[] = {"g2h2", "e8f8", "h2g2", "f8e8"};
    for (int repeat = 0; repeat < 2; ++repeat) {
        for (size_t i = 0; i < sizeof(cycle) / sizeof(cycle[0]); ++i) {
            Move move;
            assert(chess_parse_uci_move(&board, cycle[i], &move));
            Undo undo;
            chess_make(&board, move, &undo);
        }
    }
    EvalConfig eval;
    eval_default_config(&eval);
    SearchLimits limits = {1, 0, 0, NULL};
    SearchResult result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/6Q1/4K3 w - - 100 51"));
    result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    result = search_position(&board, &eval, limits);
    assert(result.score == 0);
    assert(chess_parse_fen(&board, "7k/6Q1/5K2/8/8/8/8/8 b - - 100 1"));
    result = search_position(&board, &eval, limits);
    assert(result.score < -29000);
}

int main(void) {
    test_perft();
    test_state_restore();
    test_incremental_derived_state();
    test_slider_attacks_all_ray_blockers();
    test_attack_maps();
    test_evaluation_regression_scores();
    test_fen_and_eval();
    test_configuration();
    test_evaluation_features();
    test_castling_attacks();
    test_en_passant();
    test_search_and_book();
    test_draw_rules();
    puts("all engine tests passed");
    return 0;
}
