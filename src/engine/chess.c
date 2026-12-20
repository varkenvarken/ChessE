#include "chess.h"
#include "search.h"
#include "bitmap.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t chess_perft(Board *board, unsigned depth)
{
    if (!depth)
        return 1;
    MoveList moves;
    generate_legal_moves(board, &moves);
    uint64_t nodes = 0;
    for (size_t i = 0; i < moves.length; ++i)
    {
        Undo undo;
        make_move(board, moves.moves + i, &undo);
        nodes += chess_perft(board, depth - 1);
        undo_move(board, &undo);
    }
    return nodes;
}

bool MovesAreEqual(const Move *a, const Move *b)
{
    if (a->from != b->from)
        return false;
    if (a->to != b->to)
        return false;
    if (a->promotion != b->promotion)
        return false;
    // type is ignored because internal representation is richer and most of it is implicit in the other fields
    return true;
}

piece_t get_piece(const Board *board, int rank, int file, side_t *side)
{
    int field = rank * 8 + file;
    const uint64_t bitmap = set_bit(field);
    *side = WHITE;
    const uint64_t *pieces = board->pieces[*side];
    for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; piece++)
    {
        if (pieces[piece] & bitmap)
            return piece;
    }
    *side = BLACK;
    pieces = board->pieces[*side];
    for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; piece++)
    {
        if (pieces[piece] & bitmap)
            return piece;
    }
    return PIECE_NONE;
}

void set_piece(Board *board, piece_t piece, side_t side, int rank, int file)
{
    int field = rank * 8 + file;
    uint64_t bitmap = set_bit(field);
    uint64_t *pieces = board->pieces[side];
    pieces[piece] |= bitmap;
    // printf("set_piece %d %d %d %d\n",rank, file, piece, side);
}

static void recompute_attacks(Board *board)
{
    // TODO: (when our evaluation gets more sophisticated,) calculate defended_by (pieces 'attacked' by own color)

    #pragma region attacks
    board->attacked_by[WHITE] = 0ULL;
    board->attacked_by[BLACK] = 0ULL;
    uint64_t pieces;

    #pragma region sliding attacks
    // diagonals
    pieces = board->pieces[WHITE][PIECE_BISHOP] | board->pieces[WHITE][PIECE_QUEEN];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[WHITE] |= bishop_attacks(piece, board->occupied[WHITE], board->occupied[BLACK]);
    }    
    pieces = board->pieces[BLACK][PIECE_BISHOP] | board->pieces[BLACK][PIECE_QUEEN];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[BLACK] |= bishop_attacks(piece, board->occupied[BLACK], board->occupied[WHITE]);
    }    
    // orthogonal directions
    pieces = board->pieces[WHITE][PIECE_ROOK] | board->pieces[WHITE][PIECE_QUEEN];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[WHITE] |= rook_attacks(piece, board->occupied[WHITE], board->occupied[BLACK]);
    }    
    pieces = board->pieces[BLACK][PIECE_ROOK] | board->pieces[BLACK][PIECE_QUEEN];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[BLACK] |= rook_attacks(piece, board->occupied[BLACK], board->occupied[WHITE]);
    }    

    #pragma endregion

    #pragma region knight attacks
    pieces = board->pieces[WHITE][PIECE_KNIGHT];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[WHITE] |= knight_destination[piece] & ~board-> occupied[WHITE];
    }
    pieces = board->pieces[BLACK][PIECE_KNIGHT];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[BLACK] |= knight_destination[piece] & ~board-> occupied[BLACK];
    }
    #pragma endregion

    #pragma region king attacks
    pieces = board->pieces[WHITE][PIECE_KING];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[WHITE] |= king_destination[piece] & ~board-> occupied[WHITE];
    }
    pieces = board->pieces[BLACK][PIECE_KING];
    while(pieces){
        int piece = pop_lsb(&pieces);
        board->attacked_by[BLACK] |= king_destination[piece] & ~board-> occupied[BLACK];
    }
    #pragma endregion
    
    #pragma region pawn attacks

    pieces = board->pieces[WHITE][PIECE_PAWN];
    board->attacked_by[WHITE] |= (((pieces & ~hfile) << 9) | ((pieces & ~afile) << 7));
    pieces = board->pieces[BLACK][PIECE_PAWN];
    board->attacked_by[BLACK] |= (((pieces & ~hfile) >> 7) | ((pieces & ~afile) >> 9));

    #pragma endregion

    #pragma endregion
}

static uint64_t zobrist_piece[2][6][64];
static uint64_t zobrist_side;
static uint64_t zobrist_castling[2][2];
static uint64_t zobrist_ep[64];
static bool zobrist_initialized;

static uint64_t next_zobrist_random(uint64_t *state)
{
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 2685821657736338717ULL;
}

static void init_zobrist(void)
{
    if (zobrist_initialized)
        return;
    uint64_t state = 0x9e3779b97f4a7c15ULL;
    for (size_t side = 0; side < 2; ++side)
        for (size_t piece = 0; piece < 6; ++piece)
            for (size_t square = 0; square < 64; ++square)
                zobrist_piece[side][piece][square] = next_zobrist_random(&state);
    zobrist_side = next_zobrist_random(&state);
    for (size_t side = 0; side < 2; ++side)
        for (size_t right = 0; right < 2; ++right)
            zobrist_castling[side][right] = next_zobrist_random(&state);
    for (size_t square = 0; square < 64; ++square)
        zobrist_ep[square] = next_zobrist_random(&state);
    zobrist_initialized = true;
}

static void recompute_zobrist_key(Board *board)
{
    init_zobrist();
    uint64_t key = 0;
    for (side_t side = WHITE; side <= BLACK; ++side)
    {
        for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; ++piece)
        {
            uint64_t squares = board->pieces[side][piece];
            while (squares)
            {
                int square = pop_lsb(&squares);
                key ^= zobrist_piece[side][piece][square];
            }
        }
        if (board->king_castling[side])
            key ^= zobrist_castling[side][0];
        if (board->queen_castling[side])
            key ^= zobrist_castling[side][1];
    }
    if (board->ep_square)
        key ^= zobrist_ep[lsb_index(board->ep_square)];
    key ^= (uint64_t)board->halfmove_number * 0xA5A5A5A5A5A5A5A5ULL;
    if (board->side_to_move == BLACK)
        key ^= zobrist_side;
    board->zobrist_key = key;
}

void recompute_derived_state(Board *board)
{
    board->occupied[WHITE] = 0ULL;
    board->occupied[BLACK] = 0ULL;
    for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; piece++)
    {
        board->occupied[WHITE] |= board->pieces[WHITE][piece];
        board->occupied[BLACK] |= board->pieces[BLACK][piece];
    }
    recompute_attacks(board);
    recompute_zobrist_key(board);
}

bool in_check(const Board *board, side_t king_to_check)
{
    uint64_t king = board->pieces[king_to_check][PIECE_KING];
    uint64_t attack_map = board->attacked_by[king_to_check ^ 1];
    return (king & attack_map);
}

static void create_undo(const Board *board, Undo *undo)
{
    memcpy(undo, board, sizeof *undo);
}

// Undo saves the complete board, including its derived state.
void make_move(Board *board, const Move *move, Undo *undo)
{
    assert(board && move && undo);
    assert(move->from && !(move->from & (move->from - 1)));
    assert(move->to && !(move->to & (move->to - 1)));
    create_undo(board, undo);

    static uint64_t queenside_rook_from[2] = {a1, a8};
    static uint64_t kingside_rook_from[2] = {h1, h8};
    static uint64_t queenside_rook_to[2] = {d1, d8};
    static uint64_t kingside_rook_to[2] = {f1, f8};

    side_t piece_side, capture_side;
    
    // TODO: create variant for get_piece() that take an uint64_t as an argument
    int move_from = lsb_index(move->from);
    int move_to = lsb_index(move->to);

    piece_t piece = get_piece(board, move_from >> 3, move_from & 7, &piece_side);
    piece_t capture = get_piece(board, move_to >> 3, move_to & 7, &capture_side);
    assert(piece != PIECE_NONE && piece_side == board->side_to_move);
    assert(capture == PIECE_NONE || capture_side != piece_side);

    // Occupancy is valid on entry and follows the piece changes below.
    board->occupied[piece_side] = (board->occupied[piece_side] & ~move->from) | move->to;

    // printf("info %d -> %d piece: %d\n", move_from, move_to, piece);

    if (move->type == MOVE_QUEEN_CASTLE)
    { // queen side castling
        // move the king (no need to check for a capture as a castling never is)
        board->pieces[piece_side][piece] |= move->to;
        board->pieces[piece_side][piece] &= ~move->from;
        // move the rook
        board->pieces[piece_side][PIECE_ROOK] |= queenside_rook_to[piece_side];
        board->pieces[piece_side][PIECE_ROOK] &= ~queenside_rook_from[piece_side];
        board->occupied[piece_side] =
            (board->occupied[piece_side] & ~queenside_rook_from[piece_side]) |
            queenside_rook_to[piece_side];
        // remove castling rights
        board->queen_castling[piece_side] = false;
        board->king_castling[piece_side] = false;
        // reset en passant square
        board->ep_square = 0ULL;
    }
    else if (move->type == MOVE_KING_CASTLE)
    { // king side castling
        // move the king (no need to check for a capture as a castling never is)
        board->pieces[piece_side][piece] |= move->to;
        board->pieces[piece_side][piece] &= ~move->from;
        // move the rook
        board->pieces[piece_side][PIECE_ROOK] |= kingside_rook_to[piece_side];
        board->pieces[piece_side][PIECE_ROOK] &= ~kingside_rook_from[piece_side];
        board->occupied[piece_side] =
            (board->occupied[piece_side] & ~kingside_rook_from[piece_side]) |
            kingside_rook_to[piece_side];
        // remove castling rights
        board->queen_castling[piece_side] = false;
        board->king_castling[piece_side] = false;
        // reset en passant square
        board->ep_square = 0ULL;
    }
    else
    {
        // move the piece
        // to its destination, promoting it if indicated
        if (move->promotion == PIECE_NONE)
            board->pieces[piece_side][piece] |= move->to;
        else
            board->pieces[piece_side][move->promotion] |= move->to;
        // remove it from its origin
        board->pieces[piece_side][piece] &= ~move->from;

        // remove any captured piece
        if (capture != PIECE_NONE)
        {
            board->pieces[capture_side][capture] &= ~move->to;
            board->occupied[capture_side] &= ~move->to;
        }
        
        if(piece == PIECE_PAWN){
            if(move->type == MOVE_EN_PASSANT){
                uint64_t ep_pawn = piece_side ? board->ep_square << 8 : board->ep_square >> 8;
                board->pieces[piece_side ^1][PIECE_PAWN] &= ~ ep_pawn;
                board->occupied[piece_side ^ 1] &= ~ep_pawn;
                board->ep_square = 0ULL;
            }else{
                board->ep_square = 0ULL;
                // check for double push
                int from_rank = lsb_index(move->from) >> 3;
                int to_rank = lsb_index(move->to) >> 3;
                if(piece_side == WHITE){
                    if(from_rank == 1 && to_rank == 3){
                        board->ep_square = move->from << 8;
                    }
                }else{
                    if(from_rank == 6 && to_rank == 4){
                        board->ep_square = move->from >> 8;
                    }
                }
            }
        }else{
            board->ep_square = 0ULL;
        }
    }

    if (piece == PIECE_KING)
        board->king_castling[piece_side] = board->queen_castling[piece_side] = false;
    if (piece == PIECE_ROOK)
    {
        if (move->from == queenside_rook_from[piece_side])
            board->queen_castling[piece_side] = false;
        if (move->from == kingside_rook_from[piece_side])
            board->king_castling[piece_side] = false;
    }
    if (capture == PIECE_ROOK)
    {
        if (move->to == queenside_rook_from[capture_side])
            board->queen_castling[capture_side] = false;
        if (move->to == kingside_rook_from[capture_side])
            board->king_castling[capture_side] = false;
    }

    // update accumulated moved state. Only really relevant for rooks and kings as it affects their options to exercise their castling rights
    board->moved |= move->from;

    if (piece == PIECE_PAWN || capture != PIECE_NONE)
        board->halfmove_number = 0;
    else
        board->halfmove_number++;
    if (piece_side == BLACK)
        board->fullmove_number++;

    // invert side to move
    board->side_to_move ^= 1;

    recompute_derived_state(board);
}

void undo_move(Board *board, const Undo *undo)
{
    memcpy(board, undo, sizeof *board);
}