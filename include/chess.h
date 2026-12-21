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

/** @brief Internal move represented by single-bit origin and destination squares. */
typedef struct {
    uint64_t from; /**< Origin square bitboard. */
    uint64_t to; /**< Destination square bitboard. */
    piece_t promotion; /**< Promoted piece, or PIECE_NONE. */
    move_t type; /**< Move type flags. */
} Move;

/** @brief Fixed-capacity list of generated moves. */
typedef struct {
    uint16_t length; /**< Number of valid entries in moves. */
    Move moves[MAXMOVES]; /**< Caller-owned move storage. */
} MoveList;

/** @brief Complete chess position and its derived occupancy, attacks, and key. */
typedef struct {
    // derived state
    uint64_t occupied[2]; /**< Occupied squares by side. */
    uint64_t attacked_by[2]; /**< Attack maps by side. */
    uint64_t zobrist_key; /**< Position and halfmove-count key for search. */
    // core data
    uint64_t pieces[2][7]; /**< Piece bitboards indexed by side and piece type. */
    uint64_t ep_square; /**< En-passant target square, or zero. */
    uint64_t moved; /**< Squares recorded as move origins, used for castling. */
    uint16_t fullmove_number; /**< FEN fullmove number, starting at one. */
    uint16_t halfmove_number; /**< Plies since the last pawn move or capture. */
    bool king_castling[2]; /**< Kingside castling rights by side. */
    bool queen_castling[2]; /**< Queenside castling rights by side. */
    side_t side_to_move; /**< Side whose turn it is. */
} Board;

typedef Board Undo;

/* Apply a generated legal move to board, saving all reversible state in undo.
 * The board's occupancy must match its piece bitboards on entry; call
 * recompute_derived_state after setup with set_piece. Both occupancy and attack
 * maps are current on return. The move type must identify castling and en
 * passant; no legality check is made. */
void make_move(Board *board, const Move *move, Undo *undo);
void undo_move(Board *, const Undo *);
piece_t get_piece(const Board *, int rank, int file, side_t *);
void set_piece(Board *, piece_t, side_t, int rank, int file);
void recompute_derived_state(Board *);
bool MovesAreEqual(const Move *a, const Move *b);
uint64_t chess_perft(Board *board, unsigned depth);
bool in_check(const Board *, side_t);
#endif
