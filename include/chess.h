#ifndef CHESS_H
#define CHESS_H

/* Chess deals with the internal representation of board and move only, see fen.h for conversions */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <assert.h>

#define MAXMOVES 256

typedef enum { WHITE = 0, BLACK = 1 } side_t;
typedef enum { PIECE_NONE=255, PIECE_PAWN=0, PIECE_KNIGHT, PIECE_BISHOP, PIECE_ROOK, PIECE_QUEEN, PIECE_KING } piece_t;

typedef uint8_t move_t;

enum {
    MOVE_NULL          = 0u,
    MOVE_REGULAR       = 1u << 0,
    MOVE_CAPTURE       = 1u << 1,
    MOVE_EN_PASSANT    = 1u << 2,
    MOVE_KING_CASTLE   = 1u << 3,
    MOVE_QUEEN_CASTLE  = 1u << 4,
    MOVE_PROMOTION     = 1u << 5,
};

/* Compile-time guard: ensure all flags fit within render_flags_t */
static_assert(sizeof(move_t) * 8u >= 4u, "move_t too small");

typedef struct {
    uint64_t from, to;
    piece_t promotion;
    move_t type;
} Move;

typedef struct{
    // core board state
    uint64_t pieces[2][7];
    uint64_t ep_square;
    uint64_t moved;
    uint16_t fullmove_number;
    uint16_t halfmove_number;
    bool king_castling[2];
    bool queen_castling[2];
    side_t side_to_move;
    // derived state
    uint64_t occupied[2];
    uint64_t attacked_by[2];
    // move
    Move move;
} Undo;

typedef struct {
    uint16_t length;
    Move moves[MAXMOVES];
} MoveList;

typedef struct {
    // derived state
    uint64_t occupied[2];
    uint64_t attacked_by[2];
    // core data
    uint64_t pieces[2][7];
    uint64_t ep_square;
    uint64_t moved;
    uint16_t fullmove_number;
    uint16_t halfmove_number;
    bool king_castling[2];
    bool queen_castling[2];
    side_t side_to_move;
} Board;

/* Apply a generated legal move to board, saving all reversible state in undo.
 * The move type must identify castling and en passant; no legality check is made. */
void make_move(Board *board, const Move *move, Undo *undo);
void undo_move(Board *, const Undo *);
piece_t get_piece(const Board *, int rank, int file, side_t *);
void set_piece(Board *, piece_t, side_t, int rank, int file);
void recompute_derived_state(Board *);
bool MovesAreEqual(const Move *a, const Move *b);
uint64_t chess_perft(Board *board, unsigned depth);
bool in_check(const Board *, side_t);
#endif
