/** @file
 * @brief UCI command dispatch, position setup, options, and debug output.
 */
#include "command.h"

#include "display.h"
#include "fen.h"
#include "opening_book.h"
#include "options.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define GET_MAX_TOKENS 6                     /**< Maximum tokens accepted by the get command. */
#define BITMAP_MAP_COUNT 2                   /**< Number of side-specific bitmaps. */
#define FEN_FIELD_COUNT 6                    /**< Number of fields in a FEN position. */
#define DEFAULT_TEXT_FILENAME "out.txt"      /**< Default redirected text output path. */
#define DEFAULT_SVG_FILENAME "out.svg"       /**< Default SVG output path. */
#define DEFAULT_PERFT_DEPTH 5                /**< Default perft depth in plies. */
#define NANOSECONDS_PER_SECOND 1000000000.0L /**< Nanoseconds per second for perft timing. */

/** @brief Target of the non-standard get command. */
typedef enum
{
    GET_BOARD,  /**< Render the board. */
    GET_BITMAP, /**< Render a pair of bitmaps. */
    GET_FEN     /**< Render the FEN position. */
} get_kind;

/** @brief Derived bitmap selection for the get command. */
typedef enum
{
    BM_DONTCARE,    /**< The selected bitmap uses a piece type instead. */
    BM_OCCUPIED,    /**< Occupancy by side. */
    BM_ATTACKED_BY, /**< Attack map by side. */
} bitmap_t;

/** @brief Mapping from a get-command bitmap name to board data and labels. */
typedef struct
{
    const char *name;                     /**< Accepted bitmap name. */
    piece_t piece;                        /**< Piece type for piece-specific bitboards. */
    bitmap_t bitmap_type;                 /**< Derived bitmap selector, when applicable. */
    const char *labels[BITMAP_MAP_COUNT]; /**< Output labels for each side. */
} bitmap_kind;

static const bitmap_kind BITMAP_KINDS[] = {
    {"occupied", PIECE_NONE, BM_OCCUPIED, {"occupied white", "occupied black"}},
    {"pawn", PIECE_PAWN, BM_DONTCARE, {"pawn white", "pawn black"}},
    {"knight", PIECE_KNIGHT, BM_DONTCARE, {"knight white", "knight black"}},
    {"bishop", PIECE_BISHOP, BM_DONTCARE, {"bishop white", "bishop black"}},
    {"rook", PIECE_ROOK, BM_DONTCARE, {"rook white", "rook black"}},
    {"queen", PIECE_QUEEN, BM_DONTCARE, {"queen white", "queen black"}},
    {"king", PIECE_KING, BM_DONTCARE, {"king white", "king black"}},
    {"attacked_by", PIECE_NONE, BM_ATTACKED_BY, {"attacked_by white", "attacked_by black"}},
};

/** @brief Report a get-command error as a UCI info string. */
static void report_get_error(const char *format, ...)
{
    fputs("info string ", stdout);
    va_list args;
    va_start(args, format);
    vfprintf(stdout, format, args);
    va_end(args);
    fputc('\n', stdout);
}

/** @brief Split a mutable command into at most max_tokens whitespace-delimited tokens. */
static bool split_whitespace_inplace(char *line, char **tokens,
                                     size_t max_tokens, size_t *token_count)
{
    size_t count = 0;
    char *p = line;

    while (*p != '\0')
    {
        while (*p != '\0' && isspace((unsigned char)*p))
            p++;
        if (*p == '\0')
            break;

        if (count == max_tokens)
            return false;
        tokens[count++] = p;

        while (*p != '\0' && !isspace((unsigned char)*p))
            p++;
        if (*p != '\0')
        {
            *p = '\0';
            p++;
        }
    }

    *token_count = count;
    return true;
}

/** @brief Parse the non-standard set loglevel command and report invalid input. */
static void handle_set(char *line)
{
    char *tokens[3];
    size_t count = 0;
    if (!split_whitespace_inplace(line, tokens, 3, &count) || count < 2)
    {
        puts("info string usage: set loglevel <level>");
        return;
    }
    if (strcmp(tokens[1], "loglevel") != 0)
    {
        printf("info string unknown set option: %s\n", tokens[1]);
        return;
    }
    if (count != 3)
    {
        puts("info string usage: set loglevel <level>");
        return;
    }

    static const struct
    {
        const char *name; /**< Accepted log-level name. */
        loglevel_t level; /**< Corresponding shared logging level. */
    } levels[] = {
        {"NONE", LOGLEVEL_NONE},
        {"CRITICAL", LOGLEVEL_CRITICAL},
        {"ERROR", LOGLEVEL_ERROR},
        {"WARNING", LOGLEVEL_WARNING},
        {"INFO", LOGLEVEL_INFO},
        {"DEBUG", LOGLEVEL_DEBUG},
        {"TRACE", LOGLEVEL_TRACE},
    };
    for (size_t i = 0; i < sizeof(levels) / sizeof(levels[0]); ++i)
    {
        if (strcasecmp(tokens[2], levels[i].name) == 0)
        {
            atomic_store_explicit(&loglevel, levels[i].level, memory_order_relaxed);
            return;
        }
    }
    printf("info string invalid loglevel: %s\n", tokens[2]);
}

/** @brief Find a supported bitmap name, or return NULL. */
static const bitmap_kind *find_bitmap_kind(const char *name)
{
    for (size_t i = 0; i < sizeof(BITMAP_KINDS) / sizeof(BITMAP_KINDS[0]); ++i)
    {
        if (strcmp(BITMAP_KINDS[i].name, name) == 0)
            return &BITMAP_KINDS[i];
    }
    return NULL;
}

/** @brief Write labeled side-specific bitmaps to a caller-owned stream. */
static bool write_bitmap_text(FILE *output, const uint64_t *bitmaps,
                              const bitmap_kind *kind)
{
    for (int color = 0; color < BITMAP_MAP_COUNT; ++color)
    {
        if (fprintf(output, "%s\n", kind->labels[color]) < 0 ||
            !bitmap2text(output, bitmaps[color]))
            return false;
        if (color + 1 < BITMAP_MAP_COUNT && fputc('\n', output) == EOF)
            return false;
    }
    return true;
}

/** @brief Render the selected board view as text or SVG to a caller-owned stream. */
static bool render_get_output(FILE *output, const Board *board, get_kind kind,
                              const bitmap_kind *bitmap, bool svg)
{
    switch (kind)
    {
    case GET_BOARD:
        return svg ? chessboard2svg(output, board) : chessboard2text(output, board);
    case GET_BITMAP:
    {
        uint64_t bitmaps[BITMAP_MAP_COUNT];
        if (bitmap->piece == PIECE_NONE)
        {
            switch (bitmap->bitmap_type)
            {
            case BM_ATTACKED_BY:
                bitmaps[WHITE] = board->attacked_by[WHITE];
                bitmaps[BLACK] = board->attacked_by[BLACK];
                break;
            case BM_OCCUPIED:
                [[fallthrough]];
            default:
                bitmaps[WHITE] = board->occupied[WHITE];
                bitmaps[BLACK] = board->occupied[BLACK];
                break;
            }
        }
        else
        {
            bitmaps[WHITE] = board->pieces[WHITE][bitmap->piece];
            bitmaps[BLACK] = board->pieces[BLACK][bitmap->piece];
        }
        return svg ? bitmap2svg(output, bitmaps, BITMAP_MAP_COUNT, bitmap->labels) : write_bitmap_text(output, bitmaps, bitmap);
    }
    case GET_FEN:
    {
        Fen fen = {0};
        if (!write_fen(board, fen.state, sizeof(fen.state)))
            return false;
        if (svg)
            return text2svg(output, fen.state);
        return fprintf(output, "%s\n", fen.state) >= 0;
    }
    }
    return false;
}

/** @brief Parse get options and write the requested board view or an error. */
static void handle_get(Board *board, char *line)
{
    if (line == NULL)
    {
        return;
    }

    char *tokens[GET_MAX_TOKENS];
    size_t token_count = 0;
    if (!split_whitespace_inplace(line, tokens, GET_MAX_TOKENS, &token_count))
    {
        report_get_error("too many arguments to get command");
        return;
    }
    if (token_count < 2 || strcmp(tokens[0], "get") != 0)
    {
        report_get_error("usage: get <board|bitmap|bitboard|fen> "
                         "[<bitmap>] [--svg] [>] [<file>]");
        return;
    }

    get_kind kind;
    if (strcmp(tokens[1], "board") == 0)
        kind = GET_BOARD;
    else if (strcmp(tokens[1], "fen") == 0)
        kind = GET_FEN;
    else if (strcmp(tokens[1], "bitmap") == 0 ||
             strcmp(tokens[1], "bitboard") == 0)
        kind = GET_BITMAP;
    else
    {
        report_get_error("unknown get target: %s", tokens[1]);
        return;
    }

    size_t next = 2;
    const bitmap_kind *bitmap = &BITMAP_KINDS[0];
    if (next < token_count && strcmp(tokens[next], "--svg") != 0 &&
        strcmp(tokens[next], ">") != 0)
    {
        bitmap = find_bitmap_kind(tokens[next]);
        if (bitmap == NULL)
        {
            report_get_error("unknown bitmap: %s", tokens[next]);
            return;
        }
        ++next;
    }

    bool svg = false;
    if (next < token_count && strcmp(tokens[next], "--svg") == 0)
    {
        svg = true;
        ++next;
    }

    bool redirected = false;
    const char *filename = NULL;
    if (next < token_count && strcmp(tokens[next], ">") == 0)
    {
        redirected = true;
        ++next;
        if (next < token_count)
            filename = tokens[next++];
    }
    if (next != token_count)
    {
        report_get_error("invalid get command options");
        return;
    }

    bool write_to_file = svg || redirected;
    if (filename == NULL)
        filename = svg ? DEFAULT_SVG_FILENAME : DEFAULT_TEXT_FILENAME;

    FILE *output = stdout;
    if (write_to_file)
    {
        output = fopen(filename, "w");
        if (output == NULL)
        {
            report_get_error("cannot open '%s': %s", filename, strerror(errno));
            return;
        }
    }

    bool written = render_get_output(output, board, kind, bitmap, svg);
    bool closed = !write_to_file || fclose(output) == 0;
    if (!written || !closed)
        report_get_error("failed to write get output");
    else if (svg)
        printf("info wrote %s ok\n", filename);
}

/** @brief Apply a validated position command transactionally to the board. */
static void handle_position(Board *board, char *line)
{
    char *save = NULL;
    char *token = strtok_r(line, " \t\r\n", &save);
    token = strtok_r(NULL, " \t\r\n", &save);
    if (!token)
    {
        puts("info error invalid position command");
        return;
    }
    Board next;
    if (strcmp(token, "startpos") == 0)
        set_start_position(&next);
    else if (strcmp(token, "fen") == 0)
    {
        Fen fen;
        size_t used = 0;
        for (int i = 0; i < FEN_FIELD_COUNT; ++i)
        {
            token = strtok_r(NULL, " \t\r\n", &save);
            if (!token)
            {
                puts("info string invalid FEN");
                return;
            }
            size_t length = strlen(token);
            size_t separator = i ? 1u : 0u;
            if (used + separator + length >= sizeof(fen.state))
            {
                puts("info string invalid FEN");
                return;
            }
            if (separator)
                fen.state[used++] = ' ';
            memcpy(fen.state + used, token, length + 1);
            used += length;
        }
        if (!parse_fen(&next, &fen))
        {
            puts("info string invalid FEN");
            return;
        }
    }
    else
    {
        puts("info error invalid position command");
        return;
    }
    token = strtok_r(NULL, " \t\r\n", &save);
    if (token && strcmp(token, "moves") != 0)
    {
        puts("info error invalid position command");
        return;
    }
    if (token)
    {
        while ((token = strtok_r(NULL, " \t\r\n", &save)) != NULL)
        {
            Move move;
            if (!Text_to_Move(&next, token, &move))
            {
                puts("info string illegal move");
                return;
            }
            Undo undo;
            make_move(&next, &move, &undo);
        }
    }
    *board = next;
}

/** @brief Run and report perft counts and elapsed wall-clock throughput. */
static void handle_perft(const Board *board, char *line)
{
    char *save = NULL;
    (void)strtok_r(line, " \t\r\n", &save);
    char *token = strtok_r(NULL, " \t\r\n", &save);
    unsigned max_depth = DEFAULT_PERFT_DEPTH;
    if (token)
    {
        char *end;
        errno = 0;
        unsigned long parsed = strtoul(token, &end, 10);
        if (*token < '0' || *token > '9' || *end != '\0' ||
            errno == ERANGE || parsed > UINT_MAX ||
            strtok_r(NULL, " \t\r\n", &save) != NULL)
        {
            puts("info string invalid perft depth");
            return;
        }
        max_depth = (unsigned)parsed;
    }

    long double total_nodes = 0;
    long double total_seconds = 0;
    unsigned depth = max_depth == 0 ? 0 : 1;
    for (;; ++depth)
    {
        Board position = *board;
        struct timespec start, end;
        if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
        {
            puts("info string unable to read perft clock");
            return;
        }
        uint64_t nodes = chess_perft(&position, depth);
        if (clock_gettime(CLOCK_MONOTONIC, &end) != 0)
        {
            puts("info string unable to read perft clock");
            return;
        }
        long double elapsed = (long double)end.tv_sec - (long double)start.tv_sec +
                              ((long double)end.tv_nsec - (long double)start.tv_nsec) /
                                  NANOSECONDS_PER_SECOND;
        if (elapsed < 0)
        {
            puts("info string invalid perft clock interval");
            return;
        }
        total_seconds += elapsed;
        total_nodes += (long double)nodes;
        printf("info perft depth %u nodes %" PRIu64 "\n", depth, nodes);
        fflush(stdout);
        if (depth == max_depth)
            break;
    }
    if (total_seconds == 0 && total_nodes != 0)
    {
        puts("info string perft clock resolution too low");
        return;
    }
    long double nps = total_seconds > 0 ? total_nodes / total_seconds : 0;
    printf("info perft NPS %.1Le\n", nps);
}

/** @brief Update book options after stopping any active worker. */
static void handle_setoption(char *line, command_stop_fn stop_worker)
{
    char *save = NULL;
    (void)strtok_r(line, " \t\r\n", &save);
    char *name_keyword = strtok_r(NULL, " \t\r\n", &save);
    char *name = strtok_r(NULL, " \t\r\n", &save);
    char *value_keyword = strtok_r(NULL, " \t\r\n", &save);
    if (!name_keyword || strcmp(name_keyword, "name") != 0 || !name ||
        !value_keyword || strcmp(value_keyword, "value") != 0)
    {
        puts("info string invalid setoption command");
        return;
    }
    if (strcmp(name, "OwnBook") == 0)
    {
        char *value = strtok_r(NULL, " \t\r\n", &save);
        if (!value || (strcasecmp(value, "true") != 0 && strcasecmp(value, "false") != 0) ||
            strtok_r(NULL, " \t\r\n", &save))
        {
            puts("info string invalid OwnBook value");
            return;
        }
        stop_worker();
        opening_book_enable(strcasecmp(value, "true") == 0);
    }
    else if (strcmp(name, "BookFile") == 0)
    {
        while (*save && isspace((unsigned char)*save))
            ++save;
        size_t length = strlen(save);
        while (length && isspace((unsigned char)save[length - 1]))
            save[--length] = '\0';
        if (!length)
        {
            puts("info string invalid BookFile value");
            return;
        }
        stop_worker();
        if (strcmp(save, "<empty>") == 0)
            opening_book_clear();
        else
        {
            char error[128];
            if (!opening_book_load(save, error, sizeof(error)))
                printf("info string book: %s\n", error);
        }
    }
    else
        puts("info string unknown option");
}

/** @brief Dispatch a UCI or supported diagnostic command.
 * @param board Caller-owned position, updated by position and ucinewgame.
 * @param line Mutable command text; parsing may overwrite it.
 * @param stop_worker Callback to stop and join an active search before mutation.
 * @return False for quit, true for all other commands.
 * @note Responses and errors are written to standard output.
 */
bool handle_command(Board *board, char *line, command_stop_fn stop_worker)
{
    char command[64] = {0};
    (void)sscanf(line, "%63s", command);
    if (strcmp(command, "uci") == 0)
    {
        printf("id name ChessE\nid author varkenvarken\n");
        puts("option name OwnBook type check default false");
        puts("option name BookFile type string default <empty>");
        puts("uciok");
    }
    else if (strcmp(command, "isready") == 0)
        puts("readyok");
    else if (strcmp(command, "position") == 0)
    {
        stop_worker();
        handle_position(board, line);
    }
    else if (strcmp(command, "perft") == 0)
    {
        stop_worker();
        handle_perft(board, line);
    }
    else if (strcmp(command, "ucinewgame") == 0)
    {
        stop_worker();
        set_start_position(board);
    }
    else if (strcmp(command, "setoption") == 0)
        handle_setoption(line, stop_worker);
    else if (strcmp(command, "set") == 0)
        handle_set(line);
    else if (strcmp(command, "get") == 0)
    {
        stop_worker();
        handle_get(board, line);
    }
    else if (strcmp(command, "quit") == 0)
    {
        stop_worker();
        return false;
    }
    return true;
}
