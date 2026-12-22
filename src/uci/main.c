/** @file
 * @brief UCI input loop, search worker lifecycle, and interactive history.
 */
#define _POSIX_C_SOURCE 200809L /**< Request POSIX.1-2008 interfaces. */

#include "chess.h"
#include "command.h"
#include "eval.h"
#include "fen.h"
#include "opening_book.h"
#include "search.h"

#include <readline/history.h>
#include <readline/readline.h>

#include <pthread.h>
#include <fcntl.h>
#include <limits.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <unistd.h>

#define UCI_HISTORY_FILE "./.uci_history" /**< Interactive history path relative to the working directory. */

// main implementation section
/** @brief Independent board snapshot and limits owned by a search worker. */
typedef struct
{
    Board board;         /**< Position searched by the worker. */
    SearchLimits limits; /**< Search limits and cancellation flag. */
} Worker;

static pthread_t worker_thread;
static atomic_bool stop_requested;
static bool worker_running;

/** @brief Search a worker-owned position, report the result, and free the worker. */
static void *run_search(void *arg)
{
    Worker *worker = arg;
    SearchResult result = search_position(&worker->board, worker->limits);
    char move[8];
    Move_to_Text(&worker->board, &result.best_move, sizeof(move), move);
    if (result.depth)
    {
        if (result.score > 29900)
            printf("info depth %u score mate %d nodes %llu pv", result.depth,
                   (30000 - result.score + 1) / 2, (unsigned long long)result.nodes);
        else if (result.score < -29900)
            printf("info depth %u score mate %d nodes %llu pv", result.depth,
                   -(30000 + result.score + 1) / 2, (unsigned long long)result.nodes);
        else
            printf("info depth %u score cp %d nodes %llu pv", result.depth, result.score,
                   (unsigned long long)result.nodes);
        Board pv_board = worker->board;
        for (unsigned i = 0; i < result.pv_length; ++i)
        {
            char pv_move[8];
            Move_to_Text(&pv_board, &result.pv[i], sizeof(pv_move), pv_move);
            printf(" %s", pv_move);
            Undo undo;
            make_move(&pv_board, &result.pv[i], &undo);
        }
        putchar('\n');
    }
    printf("bestmove %s\n", move);
    fflush(stdout);
    free(worker);
    return NULL;
}

/** @brief Request cancellation and join the active search worker, if any. */
static void stop_worker(void)
{
    if (!worker_running)
        return;
    atomic_store(&stop_requested, true);
    (void)pthread_join(worker_thread, NULL);
    worker_running = false;
}

/** @brief Parse a non-negative UCI integer, rejecting malformed or overflowing values. */
static bool parse_uci_number(const char *text, uint64_t *value)
{
    if (!text || *text < '0' || *text > '9')
        return false;
    char *end;
    errno = 0;
    unsigned long long parsed = strtoull(text, &end, 10);
    if (*end || errno == ERANGE)
        return false;
    *value = parsed;
    return true;
}

/** @brief Validate search limits and report a book move or start a search worker. */
static void handle_go(Board *board, char *line)
{
    Worker *worker = calloc(1, sizeof(*worker));
    if (!worker)
    {
        puts("info string unable to allocate search worker");
        return;
    }

    worker->board = *board;
    worker->limits.depth = 64;
    worker->limits.stop = &stop_requested;
    char copy[4096];
    (void)snprintf(copy, sizeof(copy), "%s", line);
    char *save = NULL;
    (void)strtok_r(copy, " \t\r\n", &save);
    char *token;
    uint64_t own_time = 0, increment = 0;
    bool own_time_set = false;
    while ((token = strtok_r(NULL, " \t\r\n", &save)) != NULL)
    {
        if (strcmp(token, "depth") == 0 || strcmp(token, "nodes") == 0 || strcmp(token, "movetime") == 0)
        {
            char *kind = token;
            token = strtok_r(NULL, " \t\r\n", &save);
            uint64_t value;
            if (!parse_uci_number(token, &value) || (strcmp(kind, "depth") == 0 && (value == 0 || value > UINT_MAX)) ||
                (strcmp(kind, "movetime") == 0 && value > UINT_MAX))
            {
                free(worker);
                puts("info string invalid go limit");
                return;
            }
            if (strcmp(kind, "depth") == 0)
                worker->limits.depth = (unsigned)value;
            else if (strcmp(kind, "nodes") == 0)
                worker->limits.nodes = value;
            else
                worker->limits.movetime_ms = (unsigned)value;
        }
        else if (strcmp(token, "wtime") == 0 || strcmp(token, "btime") == 0)
        {
            bool is_our_time = (board->side_to_move == WHITE && strcmp(token, "wtime") == 0) ||
                               (board->side_to_move == BLACK && strcmp(token, "btime") == 0);
            token = strtok_r(NULL, " \t\r\n", &save);
            uint64_t value;
            if (!parse_uci_number(token, &value))
            {
                free(worker);
                puts("info string invalid go limit");
                return;
            }
            if (is_our_time)
            {
                own_time = value;
                own_time_set = true;
            }
        }
        else if (strcmp(token, "winc") == 0 || strcmp(token, "binc") == 0)
        {
            char *kind = token;
            token = strtok_r(NULL, " \t\r\n", &save);
            uint64_t value;
            if (!parse_uci_number(token, &value))
            {
                free(worker);
                puts("info string invalid go limit");
                return;
            }
            if ((board->side_to_move == WHITE && strcmp(kind, "winc") == 0) ||
                (board->side_to_move == BLACK && strcmp(kind, "binc") == 0))
                increment = value;
        }
    }
    if (!worker->limits.movetime_ms && own_time_set)
    {
        uint64_t base = own_time / 30;
        uint64_t budget = increment > UINT64_MAX - base ? UINT64_MAX : base + increment;
        if (budget > own_time / 2)
            budget = own_time / 2;
        if (!budget)
            budget = 1;
        worker->limits.movetime_ms = budget > UINT_MAX ? UINT_MAX : (unsigned)budget;
    }
    Move book_move;
    if (opening_book_move(board, &book_move))
    {
        char text[8];
        Move_to_Text(board, &book_move, sizeof(text), text);
        printf("info string book move %s\nbestmove %s\n", text, text);
        free(worker);
        return;
    }
    atomic_store(&stop_requested, false);
    worker->limits.stop = &stop_requested;
    if (pthread_create(&worker_thread, NULL, run_search, worker) != 0)
    {
        free(worker);
        puts("info string unable to start search thread");
        return;
    }
    worker_running = true;
}

/** @brief Run the UCI command loop and clean up workers, books, and terminal history.
 * @param argc Number of command-line arguments.
 * @param argv Command-line arguments, including optional --pN=VALUE weights.
 * @return EXIT_SUCCESS on normal shutdown, or EXIT_FAILURE on invalid arguments or initialization errors.
 */
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
    {
        const char *arg = argv[i];
        if (strncmp(arg, "--p", 3) != 0 || arg[3] < '0' || arg[3] > '9' ||
            arg[4] != '=' || (arg[5] != '-' && arg[5] != '+' &&
                              (arg[5] < '0' || arg[5] > '9')))
        {
            fprintf(stderr, "invalid tuning argument: %s\n", arg);
            return EXIT_FAILURE;
        }
        const char *value_text = arg + 5;
        const char *digits = value_text + (*value_text == '-' || *value_text == '+');
        if (*digits == '\0' || strspn(digits, "0123456789") != strlen(digits))
        {
            fprintf(stderr, "invalid tuning argument: %s\n", arg);
            return EXIT_FAILURE;
        }
        char *end;
        errno = 0;
        long value = strtol(value_text, &end, 10);
        if (errno == ERANGE || *end != '\0' || value < INT_MIN || value > INT_MAX ||
            arg[3] - '0' >= TUNING_PARAMETER_COUNT)
        {
            fprintf(stderr, "invalid tuning argument: %s\n", arg);
            return EXIT_FAILURE;
        }
        tuning_parameters[arg[3] - '0'] = (int)value;
    }

    Board board;
    set_start_position(&board);
    char line[4096];
    bool interactive = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
    int initial_history_length = 0;

    if (interactive)
    {
        using_history();
        int history_error = read_history(UCI_HISTORY_FILE);
        if (history_error != 0 && history_error != ENOENT)
        {
            printf("info string cannot read history '%s': %s\n",
                   UCI_HISTORY_FILE, strerror(history_error));
            fflush(stdout);
        }
        initial_history_length = history_length;
        rl_initialize();
        if (rl_bind_keyseq("\033]B", rl_get_next_history) != 0)
        {
            fputs("info string unable to initialize terminal history\n", stderr);
            return EXIT_FAILURE;
        }
    }

    for (;;)
    {
        if (interactive)
        {
            char *input = readline(NULL);
            if (input == NULL)
                break;
            size_t length = strlen(input);
            if (length >= sizeof(line))
            {
                free(input);
                puts("info string command too long");
                fflush(stdout);
                continue;
            }
            if (length > 0)
                add_history(input);
            memcpy(line, input, length + 1);
            free(input);
        }
        else if (fgets(line, sizeof(line), stdin) == NULL)
            break;

        char command[64] = {0};
        (void)sscanf(line, "%63s", command);
        if (strcmp(command, "go") == 0)
        {
            stop_worker();
            handle_go(&board, line);
        }
        else if (strcmp(command, "stop") == 0)
            stop_worker();
        else if (!handle_command(&board, line, stop_worker))
            break;
        fflush(stdout);
    }
    stop_worker();
    opening_book_clear();
    if (interactive)
    {
        int new_entries = history_length - initial_history_length;
        if (new_entries > 0)
        {
            int fd = open(UCI_HISTORY_FILE, O_WRONLY | O_CREAT | O_APPEND, 0600);
            int history_error = 0;
            if (fd < 0)
                history_error = errno;
            else if (close(fd) != 0)
                history_error = errno;
            else
                history_error = append_history(new_entries, UCI_HISTORY_FILE);
            if (history_error != 0)
                printf("info string cannot write history '%s': %s\n",
                       UCI_HISTORY_FILE, strerror(history_error));
        }
        clear_history();
    }
    return EXIT_SUCCESS;
}
