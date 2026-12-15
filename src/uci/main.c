#define _POSIX_C_SOURCE 200809L

#include "chess.h"
#include "fen.h"
#include "search.h"

#include <pthread.h>
#include <limits.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

typedef struct
{
    Board board;
    SearchLimits limits;
} Worker;

static pthread_t worker_thread;
static atomic_bool stop_requested;
static bool worker_running;

static void *run_search(void *arg)
{
    Worker *worker = arg;
    SearchResult result = search_position(&worker->board, worker->limits);
    char move[8];
    Move_to_Text(&worker->board, &result.best_move, sizeof(move), move);
    if (result.depth)
    {
        if (result.score > 29900)
            printf("info depth %u score mate %d nodes %llu", result.depth,
                   (30000 - result.score + 1) / 2, (unsigned long long)result.nodes);
        else if (result.score < -29900)
            printf("info depth %u score mate %d nodes %llu", result.depth,
                   -(30000 + result.score + 1) / 2, (unsigned long long)result.nodes);
        else
            printf("info depth %u score cp %d nodes %llu", result.depth, result.score, (unsigned long long)result.nodes);
        putchar('\n');
    }
    printf("bestmove %s\n", move);
    fflush(stdout);
    free(worker);
    return NULL;
}

static void stop_worker(void)
{
    if (!worker_running)
        return;
    atomic_store(&stop_requested, true);
    (void)pthread_join(worker_thread, NULL);
    worker_running = false;
}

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

static void handle_position(Board *board, char *line)
{
    char *save = NULL;
    char *token = strtok_r(line, " \t\r\n", &save);
    token = strtok_r(NULL, " \t\r\n", &save);
    if (!token)
    {
        puts("info string invalid position command");
        return;
    }
    Board next;
    if (strcmp(token, "startpos") == 0)
        set_start_position(&next);
    else if (strcmp(token, "fen") == 0)
    {
        Fen fen;
        size_t used = 0;
        // a FEN position definition may span multiple lines
        for (int i = 0; i < 6; ++i)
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
        puts("info string invalid position command");
        return;
    }
    token = strtok_r(NULL, " \t\r\n", &save);
    if (token && strcmp(token, "moves") != 0)
    {
        puts("info string invalid position command");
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

int main()
{
    Board board;
    set_start_position(&board);
    char line[4096];

    while (fgets(line, sizeof(line), stdin))
    {
        char command[64] = {0};
        (void)sscanf(line, "%63s", command);
        if (strcmp(command, "uci") == 0)
        {
            printf("id name ChessE\nid author varkenvarken\n");
            puts("uciok");
        }
        else if (strcmp(command, "isready") == 0)
            puts("readyok");
        else if (strcmp(command, "position") == 0)
        {
            stop_worker();
            handle_position(&board, line);
        }
        else if (strcmp(command, "go") == 0)
        {
            stop_worker();
            handle_go(&board, line);
        }
        else if (strcmp(command, "stop") == 0)
            stop_worker();
        else if (strcmp(command, "ucinewgame") == 0)
        {
            stop_worker();
            set_start_position(&board);
        }
        else if (strcmp(command, "setoption") == 0)
        {
            ; // we simply ignore all setoption commands
        }
        else if (strcmp(command, "getposition") == 0)
        {
            char buffer[256];
            write_fen(&board, buffer, sizeof(buffer));
            printf("\n%s\n", buffer);
        }
        else if (strcmp(command, "quit") == 0)
        {
            stop_worker();
            break;
        }
        fflush(stdout);
    }
    stop_worker();
    return EXIT_SUCCESS;
}
