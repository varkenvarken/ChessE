/** @file
 * @brief In-memory Polyglot book loading and legal weighted move selection.
 */
#include "opening_book.h"
#include "bitmap.h"
#include "search.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ; /**< Process environment passed to the unzip subprocess. */

#define BOOK_ENTRY_SIZE 16u                  /**< Size of one Polyglot entry in bytes. */
#define BOOK_MAX_BYTES (64u * 1024u * 1024u) /**< Maximum uncompressed book size in bytes. */

static const uint64_t polyglot_random[781] = {
#include "polyglot_random.inc"
};

static unsigned char *book_data;
static size_t book_entries;
static bool book_enabled;
static uint64_t random_state;

/** @brief Decode up to eight bytes as an unsigned big-endian integer. */
static uint64_t read_be(const unsigned char *bytes, size_t length)
{
    uint64_t value = 0;
    for (size_t index = 0; index < length; ++index)
        value = (value << 8) | bytes[index];
    return value;
}

/** @brief Extract an archive with unzip into a bounded allocated buffer.
 * @param path Archive path passed as an argument without shell interpretation.
 * @param[out] data Allocated bytes on success; caller frees them.
 * @param[out] length Number of uncompressed bytes.
 * @return True on success, false on process, allocation, I/O, or size errors.
 */
static bool unzip_book(const char *path, unsigned char **data, size_t *length)
{
    int output[2];
    if (pipe(output) != 0)
        return false;
    posix_spawn_file_actions_t actions;
    int status = posix_spawn_file_actions_init(&actions);
    if (status != 0)
    {
        close(output[0]);
        close(output[1]);
        return false;
    }
    status = posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
    if (status == 0)
        status = posix_spawn_file_actions_addclose(&actions, output[0]);
    if (status == 0)
        status = posix_spawn_file_actions_addclose(&actions, output[1]);
    if (status == 0)
        status = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (status == 0)
        status = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t child = -1;
    char *const arguments[] = {"unzip", "-p", "-P", "", "--", (char *)path, NULL};
    if (status == 0)
        status = posix_spawnp(&child, "unzip", &actions, NULL, arguments, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(output[1]);
    if (status != 0)
    {
        close(output[0]);
        return false;
    }

    size_t capacity = 0;
    bool ok = true;
    *data = NULL;
    *length = 0;
    for (;;)
    {
        unsigned char buffer[8192];
        ssize_t count = read(output[0], buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 || (count > 0 && (size_t)count > BOOK_MAX_BYTES - *length))
        {
            ok = false;
            break;
        }
        if (count == 0)
            break;
        size_t needed = *length + (size_t)count;
        if (needed > capacity)
        {
            size_t next = capacity ? capacity : sizeof(buffer);
            while (next < needed)
                next *= 2;
            unsigned char *grown = realloc(*data, next);
            if (!grown)
            {
                ok = false;
                break;
            }
            *data = grown;
            capacity = next;
        }
        memcpy(*data + *length, buffer, (size_t)count);
        *length = needed;
    }
    close(output[0]);
    int child_status;
    pid_t waited;
    do
    {
        waited = waitpid(child, &child_status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(child_status) || WEXITSTATUS(child_status) != 0)
        ok = false;
    if (!ok)
    {
        free(*data);
        *data = NULL;
        *length = 0;
    }
    return ok;
}

/** @brief Load a ZIP-compressed Polyglot book, replacing the current book on success.
 * @param path Archive path; requires unzip on PATH.
 * @param[out] error Caller-owned error buffer.
 * @param error_size Error buffer size in bytes.
 * @return True on success, false on extraction or validation failure.
 * @note Call when no other book operation is running. Failed loads preserve the previous book.
 */
bool opening_book_load(const char *path, char *error, size_t error_size)
{
    unsigned char *data = NULL;
    size_t length = 0;
    if (!unzip_book(path, &data, &length))
    {
        snprintf(error, error_size, "cannot extract book archive");
        return false;
    }
    if (length == 0 || length % BOOK_ENTRY_SIZE != 0)
    {
        free(data);
        snprintf(error, error_size, "invalid Polyglot book size");
        return false;
    }
    size_t entries = length / BOOK_ENTRY_SIZE;
    for (size_t index = 1; index < entries; ++index)
    {
        if (read_be(data + (index - 1) * BOOK_ENTRY_SIZE, 8) >
            read_be(data + index * BOOK_ENTRY_SIZE, 8))
        {
            free(data);
            snprintf(error, error_size, "Polyglot book keys are not sorted");
            return false;
        }
    }
    free(book_data);
    book_data = data;
    book_entries = entries;
    return true;
}

/** @brief Free the loaded book; no other book operation may be running. */
void opening_book_clear(void)
{
    free(book_data);
    book_data = NULL;
    book_entries = 0;
}

/** @brief Enable or disable lookups without unloading the book.
 * @param enabled Whether book moves may be selected.
 */
void opening_book_enable(bool enabled)
{
    book_enabled = enabled;
}

/** @brief Calculate the Polyglot position key, including capturable en passant. */
static uint64_t position_key(const Board *board)
{
    uint64_t key = 0;
    for (side_t side = WHITE; side <= BLACK; ++side)
    {
        for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; ++piece)
        {
            uint64_t squares = board->pieces[side][piece];
            while (squares)
            {
                int square = pop_lsb(&squares);
                key ^= polyglot_random[64 * (2 * piece + (side == WHITE)) + square];
            }
        }
    }
    if (board->king_castling[WHITE])
        key ^= polyglot_random[768];
    if (board->queen_castling[WHITE])
        key ^= polyglot_random[769];
    if (board->king_castling[BLACK])
        key ^= polyglot_random[770];
    if (board->queen_castling[BLACK])
        key ^= polyglot_random[771];
    /* Polyglot hashes an en-passant file only when a pawn can capture it,
     * even if that capture is illegal because the pawn is pinned. */
    if (board->ep_square)
    {
        uint64_t pawns = board->pieces[board->side_to_move][PIECE_PAWN];
        uint64_t targets = board->side_to_move == WHITE ? ((pawns & ~afile) << 7) | ((pawns & ~hfile) << 9) : ((pawns & ~afile) >> 9) | ((pawns & ~hfile) >> 7);
        if (targets & board->ep_square)
            key ^= polyglot_random[772 + (lsb_index(board->ep_square) & 7)];
    }
    if (board->side_to_move == WHITE)
        key ^= polyglot_random[780];
    return key;
}

/** @brief Draw an unbiased pseudorandom integer below a positive limit. */
static uint64_t random_below(uint64_t limit)
{
    if (!random_state)
    {
        struct timespec now = {0};
        (void)clock_gettime(CLOCK_MONOTONIC, &now);
        random_state = (uint64_t)now.tv_sec ^ ((uint64_t)now.tv_nsec << 32) ^ (uint64_t)getpid();
        if (!random_state)
            random_state = UINT64_C(0x9e3779b97f4a7c15);
    }
    uint64_t value;
    uint64_t threshold = (uint64_t)(-limit) % limit;
    do
    {
        random_state ^= random_state >> 12;
        random_state ^= random_state << 25;
        random_state ^= random_state >> 27;
        value = random_state * UINT64_C(2685821657736338717);
    } while (value < threshold);
    return value % limit;
}

/** @brief Select a legal, positive-weight book move through ply six.
 * @param board Position to inspect; not modified.
 * @param[out] move Selected caller-owned move on success.
 * @return True for a book hit, false when disabled, out of range, or no move matches.
 */
bool opening_book_move(const Board *board, Move *move)
{
    if (!book_enabled || !book_data || board->fullmove_number == 0 ||
        2u * ((unsigned)board->fullmove_number - 1u) + (board->side_to_move == BLACK) > 6u)
        return false;
    uint64_t key = position_key(board);
    size_t left = 0, right = book_entries;
    while (left < right)
    {
        size_t middle = left + (right - left) / 2;
        if (read_be(book_data + middle * BOOK_ENTRY_SIZE, 8) < key)
            left = middle + 1;
        else
            right = middle;
    }
    if (left == book_entries || read_be(book_data + left * BOOK_ENTRY_SIZE, 8) != key)
        return false;
    Board position = *board;
    MoveList legal;
    generate_legal_moves(&position, &legal);
    uint64_t total = 0;
    bool found = false;
    for (size_t index = left; index < book_entries; ++index)
    {
        const unsigned char *entry = book_data + index * BOOK_ENTRY_SIZE;
        if (read_be(entry, 8) != key)
            break;
        unsigned encoded = (unsigned)read_be(entry + 8, 2);
        unsigned from = (encoded >> 6) & 63u, to = encoded & 63u;
        unsigned promotion = (encoded >> 12) & 7u;
        if (promotion > 4 || (encoded & 0x8000u))
            continue;
        /* Polyglot encodes castling as the king moving to the rook's square. */
        if ((board->pieces[board->side_to_move][PIECE_KING] & (UINT64_C(1) << from)) &&
            (from == 4u || from == 60u))
        {
            if (to == from + 3u)
                to = from + 2u;
            else if (to == from - 4u)
                to = from - 2u;
        }
        piece_t promoted = promotion ? (piece_t)(PIECE_KNIGHT + promotion - 1u) : PIECE_NONE;
        for (size_t candidate = 0; candidate < legal.length; ++candidate)
        {
            Move possible = legal.moves[candidate];
            if (possible.from != (UINT64_C(1) << from) || possible.to != (UINT64_C(1) << to) ||
                possible.promotion != promoted)
                continue;
            unsigned weight = (unsigned)read_be(entry + 10, 2);
            if (!weight)
                break;
            total += weight;
            if (random_below(total) < weight)
            {
                *move = possible;
                found = true;
            }
            break;
        }
    }
    return found;
}