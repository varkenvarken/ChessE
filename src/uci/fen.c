
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>

#include "bitmap.h"
#include "fen.h"
#include "chess.h"
#include "search.h"

void set_start_position(Board *board)
{
    Fen start = {.state = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"};
    (void)parse_fen(board, &start);
}

bool parse_fen(Board *board, const Fen *fen)
{
    if (!board || !fen)
        return false;

    Board parsed;
    memset(&parsed, 0, sizeof(parsed));
    parsed.fullmove_number = 1;

    // parse piece position definition
    const char *p = fen->state;
    int rank = 7, file = 0;
    while (*p && *p != ' ')
    {
        if (*p == '/')
        {
            if (file != 8 || rank == 0)
                return false;
            --rank;
            file = 0;
            ++p;
            continue;
        }
        if (isdigit((unsigned char)*p))
        {
            int n = *p++ - '0';
            if (n < 1 || n > 8 || file + n > 8)
                return false;
            file += n;
            continue;
        }
        int type = 0;
        int side = isupper(*p) ? WHITE : BLACK;
        switch ((unsigned char)tolower((unsigned char)*p))
        {
        case 'p':
            type = PIECE_PAWN;
            break;
        case 'n':
            type = PIECE_KNIGHT;
            break;
        case 'b':
            type = PIECE_BISHOP;
            break;
        case 'r':
            type = PIECE_ROOK;
            break;
        case 'q':
            type = PIECE_QUEEN;
            break;
        case 'k':
            type = PIECE_KING;
            break;
        default:
            return false;
        }
        if (file >= 8)
            return false;
        set_piece(&parsed, type, side, rank, file++);
        ++p;
    }

    // check if piece positions and empty squares were all specified
    if (rank != 0 || file != 8 || *p++ != ' ')
        return false;

    // parse side to move
    if (*p == 'w')
        parsed.side_to_move = WHITE;
    else if (*p == 'b')
        parsed.side_to_move = BLACK;
    else
        return false;
    ++p;

    // parse castling rights if present (don't accept double entries)
    if (*p++ != ' ')
        return false;
    if (*p == ' ' || *p == '\0')
        return false;
    if (*p == '-')
        ++p;
    else
    {
        while (*p && *p != ' ')
        {
            switch (*p++)
            {
            case 'K':
                if (parsed.king_castling[WHITE])
                    return false;
                parsed.king_castling[WHITE] = true;
                break;
            case 'Q':
                if (parsed.queen_castling[WHITE])
                    return false;
                parsed.queen_castling[WHITE] = true;
                break;
            case 'k':
                if (parsed.king_castling[BLACK])
                    return false;
                parsed.king_castling[BLACK] = true;
                break;
            case 'q':
                if (parsed.queen_castling[BLACK])
                    return false;
                parsed.queen_castling[BLACK] = true;
                break;
            default:
                return false;
            }
        }
    }

    // parse en passant square if present
    if (*p++ != ' ')
        return false;
    if (*p == ' ' || *p == '\0')
        return false;
    if (*p != '-')
    {
        if (p[0] < 'a' || p[0] > 'h' || p[1] < '1' || p[1] > '8')
            return false;
        parsed.ep_square = 1ULL << ((int8_t)((p[1] - '1') * 8 + p[0] - 'a'));
        // check if ep square is valid
        if ((parsed.side_to_move == WHITE && p[1] != '6') ||
            (parsed.side_to_move == BLACK && p[1] != '3'))
            return false;
        // Verify the target is empty and the opposing pawn is on the captured square.
        uint64_t captured_pawn_square = (parsed.side_to_move == WHITE) ? parsed.ep_square >> 8 : parsed.ep_square << 8;

        recompute_derived_state(&parsed);
        if ((parsed.ep_square & (parsed.occupied[WHITE] | parsed.occupied[BLACK])) != 0 ||
            ((parsed.pieces[parsed.side_to_move ^ 1][PIECE_PAWN] & captured_pawn_square) == 0))
            return false;
        p += 2;
    }
    else
    {
        parsed.ep_square = 0ULL;
        ++p;
    }

    recompute_derived_state(&parsed);

    // parse half move number (ply)
    if (*p++ != ' ')
        return false;
    if (*p < '0' || *p > '9')
        return false;
    char *end = NULL;
    unsigned long half = strtoul(p, &end, 10);
    if (end == p || half > UINT16_MAX || *end != ' ')
        return false;
    p = end + 1;

    // parse full move number
    if (*p < '0' || *p > '9')
        return false;
    unsigned long full = strtoul(p, &end, 10);
    if (end == p || full == 0 || full > UINT16_MAX)
        return false;
    while (*end && isspace((unsigned char)*end))
        ++end;
    if (*end)
        return false;

    parsed.halfmove_number = (uint16_t)half;
    parsed.fullmove_number = (uint16_t)full;

    // check that each side has exactly one king
    if (count(parsed.pieces[WHITE][PIECE_KING]) != 1 || count(parsed.pieces[BLACK][PIECE_KING]) != 1)
        return false;

    recompute_derived_state(&parsed);
    *board = parsed;
    return true;
}

bool write_fen(const Board *board, char *out, size_t capacity)
{
    if (!board || !out || !capacity)
        return false;
    if (capacity < 2)
        return false;

    size_t used = 0;
#define FEN_APPEND_CHAR(character) \
    do                             \
    {                              \
        if (used + 1 >= capacity)  \
            return false;          \
        out[used++] = (character); \
    } while (0)

#define FEN_APPEND_FORMAT(...)                                            \
    do                                                                    \
    {                                                                     \
        int written = snprintf(out + used, capacity - used, __VA_ARGS__); \
        if (written < 0 || (size_t)written >= capacity - used)            \
            return false;                                                 \
        used += (size_t)written;                                          \
    } while (0)

    // traverse all squares
    for (int rank = 7; rank >= 0; --rank)
    {
        int empty = 0;
        for (int file = 0; file < 8; ++file)
        {
            side_t side;
            piece_t piece = get_piece(board, rank, file, &side);
            if (piece == PIECE_NONE)
            {
                ++empty;
                continue;
            }
            if (empty)
            {
                FEN_APPEND_FORMAT("%d", empty);
                empty = 0;
            }
            static const char chars[] = "pnbrqk";
            char c = chars[piece > PIECE_KING ? 0 : piece];
            if (side == WHITE)
                c = (char)toupper((unsigned char)c);
            FEN_APPEND_CHAR(c);
        }
        if (empty)
            FEN_APPEND_CHAR((char)('0' + empty));
        if (rank)
            FEN_APPEND_CHAR('/');
    }

    // add side to move
    FEN_APPEND_FORMAT(" %c ", board->side_to_move == BLACK ? 'b' : 'w');

    // add castling rights if any
    if (!(board->king_castling[WHITE] ||
          board->king_castling[BLACK] ||
          board->queen_castling[WHITE] ||
          board->queen_castling[BLACK]))
        FEN_APPEND_CHAR('-');
    else
    {
        if (board->king_castling[WHITE])
            FEN_APPEND_CHAR('K');
        if (board->queen_castling[WHITE])
            FEN_APPEND_CHAR('Q');
        if (board->king_castling[BLACK])
            FEN_APPEND_CHAR('k');
        if (board->queen_castling[BLACK])
            FEN_APPEND_CHAR('q');
    }
    FEN_APPEND_CHAR(' ');

    // add en passant square if present
    if (board->ep_square == 0)
        FEN_APPEND_CHAR('-');
    else
    {
        int index = lsb_index(board->ep_square);
        FEN_APPEND_CHAR((char)('a' + (index & 7)));
        FEN_APPEND_CHAR((char)('1' + (index >> 3)));
    }

    // and finally the move counters
    FEN_APPEND_FORMAT(" %u %u", board->halfmove_number, board->fullmove_number);
    out[used] = '\0';
#undef FEN_APPEND_FORMAT
#undef FEN_APPEND_CHAR
    return true;
}

// convert a field index to file+rank, e.g. 9 -> "b2". return false if field was outside the range 0 .. 63
bool field(int index, int capacity, char *output)
{
    if (index < 0 || index > 63)
        return false;
    if (capacity < 3)
        return false;
    int rank = index >> 3;
    int file = index & 7;
    output[0] = (char)('a' + file);
    output[1] = (char)('1' + rank);
    output[2] = '\0';
    return true;
}

// convert a internal move presentation to an uci move string
void Move_to_Text(Board *board, Move *move, int capacity, char *out)
{
    int from = lsb_index(move->from);
    int to = lsb_index(move->to);
    char from_s[3], to_s[3];
    field(from, sizeof(from_s), from_s);
    field(to, sizeof(to_s), to_s);
    static const char chars[] = "pnbrqk";
    char c;

    switch (move->type)
    {
    case MOVE_NULL:
        strncpy(out, "0000", capacity);
        break;
    case MOVE_KING_CASTLE:
        strncpy(out, board->side_to_move == WHITE ? "e1g1" : "e8g8", capacity);
        break;
    case MOVE_QUEEN_CASTLE:
        strncpy(out, board->side_to_move == WHITE ? "e1c1" : "e8c8", capacity);
        break;
    case MOVE_PROMOTION:
        c = chars[move->promotion > PIECE_KING ? 0 : move->promotion];
        snprintf(out, capacity, "%s%s%c", from_s, to_s, c);
        break;
    case MOVE_REGULAR:
    case MOVE_CAPTURE:
    case MOVE_EN_PASSANT:
        snprintf(out, capacity, "%s%s", from_s, to_s);
        break;
    default:
        strncpy(out, "????", capacity);
        break;
    }
}

// Parse coordinate notation; the board determines the final move type.
bool parse_uci_move(const char *text, Move *move)
{
    if (text == NULL || move == NULL)
        return false;
    size_t length = strlen(text);
    if (length != 4 && length != 5)
        return false;
    move->from = move->to = 0ULL;
    move->promotion = PIECE_NONE;
    move->type = MOVE_NULL;

    if (strcmp(text, "e1g1") == 0)
    { // white king castle
        move->from = set_bit(INDEX('e', '1'));
        move->to = set_bit(INDEX('g', '1'));
        move->type = MOVE_KING_CASTLE;
    }
    else if (strcmp(text, "e8g8") == 0)
    { // black king castle
        move->from = set_bit(INDEX('e', '8'));
        move->to = set_bit(INDEX('g', '8'));
        move->type = MOVE_KING_CASTLE;
    }
    else if (strcmp(text, "e1c1") == 0)
    { // white queen castle
        move->from = set_bit(INDEX('e', '1'));
        move->to = set_bit(INDEX('c', '1'));
        move->type = MOVE_QUEEN_CASTLE;
    }
    else if (strcmp(text, "e8c8") == 0)
    { // black queen castle
        move->from = set_bit(INDEX('e', '8'));
        move->to = set_bit(INDEX('c', '8'));
        move->type = MOVE_QUEEN_CASTLE;
    }
    else
    {
        if (text[0] < 'a' || text[0] > 'h')
            return false;
        if (text[1] < '1' || text[1] > '8')
            return false;
        if (text[2] < 'a' || text[2] > 'h')
            return false;
        if (text[3] < '1' || text[3] > '8')
            return false;

        move->from = set_bit(INDEX(text[0], text[1]));
        move->to = set_bit(INDEX(text[2], text[3]));

        if (length == 5)
        {
            static const char chars[] = "nbrq";
            const char *p = strchr(chars, text[4]);
            if (p == NULL)
                return false;
            move->promotion = (piece_t)(PIECE_KNIGHT + (p - chars));
        }
        return true;
    }
    return true;
}

// return false if it was not a legal move; move would still contain the parsed fields
bool Text_to_Move(Board *board, const char *text, Move *move)
{
    if (!text || strlen(text) < 4 || strlen(text) > 5)
        return false;

    MoveList list;
    generate_legal_moves(board, &list);

    if (!parse_uci_move(text, move))
        return false;

    // printf("%s:%d move %s not checked to see if it is illegal\n", __FILE__,__LINE__, text);
    for (size_t i = 0; i < list.length; ++i)
    {
        if (MovesAreEqual(list.moves + i, move))
        {
            *move = list.moves[i];
            printf("info %s:%d move %s is legal\n", __FILE__, __LINE__, text);
            return true;
        }
    }
    printf("info %s:%d move %s is illegal\n", __FILE__, __LINE__, text);
    return false;
}
