#define _POSIX_C_SOURCE 200809L

#include "chess.h"
#include "fen.h"
#include "search.h"
#include "display.h"

#include <pthread.h>
#include <limits.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// handling of non standard uci extension get xxxx
#define MAX_TOKENS 64

typedef int (*get_handler_fn)(Board *, int nargs, char **args);

typedef struct
{
    const char *name;
    get_handler_fn handler;
} get_command_entry;

static int get_board(Board *board, int nargs, char **args)
{
    char buffer[1024*200];
    int len = chessboard2svg(board, buffer, sizeof(buffer));
    FILE *fout = fopen("out.svg", "w");
    fwrite(buffer, 1, len, fout);
    fclose(fout);
    return 0;
}

static int get_fen(Board *board, int nargs, [[maybe_unused]] char **args)
{
    char buffer[256];
    if (nargs > 0)
        puts("get fen does not take any arguments (ignored)");
    write_fen(board, buffer, sizeof(buffer));
    printf("\n%s\n", buffer);
    return 0;
}

static int get_bitmap(Board *board, int nargs, char **args)
{
    bool svg = false;
    char *filename = "out.txt";
    bool out = false;
    char *bitmap_name = "occupied";

    for (int i = 0; i < nargs; i++)
    {
        if (out)
            filename = args[i];
        else if (!strcmp(args[i], "--svg"))
        {
            svg = true;
            filename = "out.svg";
        }
        else if (!strcmp(args[i], ">"))
        {
            out = true;
        }
        else
        {
            bitmap_name = args[i];
        }
    }

    if (!svg)
    {
        char buffer[2][256];
        if (!strcmp(bitmap_name, "occupied"))
        {
            (void)bitmap2str(board->occupied[0], buffer[0], sizeof(buffer[0]));
            (void)bitmap2str(board->occupied[1], buffer[1], sizeof(buffer[1]));
            if (out)
            {
                FILE *fout = fopen(filename, "w");
                if (fout == NULL)
                {
                    perror("");
                }
                else
                {
                    fprintf(fout, "\n%s white\n\n%s\n%s black\n\n%s\n", bitmap_name, buffer[0], bitmap_name, buffer[1]);
                    fclose(fout);
                }
            }
            else
                printf("\n%s white\n\n%s\n%s black\n\n%s\n", bitmap_name, buffer[0], bitmap_name, buffer[1]);
        }
        else
            puts("unknown bitmap name");
    }
    else
    {
        char buffer[1024 * 200];
        if (!strcmp(bitmap_name, "occupied"))
        {
            // --svg implies an output file
            FILE *fout = fopen(filename, "w");
            if (fout == NULL)
            {
                perror("");
            }
            else
            {
                const char *labels[2] = {"occupied white", "occupied black"};
                bitmap2svg(board->occupied, 2, labels, 30, buffer, sizeof(buffer));
                // bitmap2svg(board->occupied[0], 30, buffer, sizeof(buffer));
                fprintf(fout, "%s", buffer);
                fclose(fout);
            }
        }
        else
            puts("unknown bitmap name");
    }
    return 0;
}

static const get_command_entry GET_DISPATCH_TABLE[] = {
    {"board", get_board},
    {"fen", get_fen},
    {"bitmap", get_bitmap},
    {"bitboard", get_bitmap},
};

static size_t split_whitespace_inplace(char *line, char **tokens, size_t max_tokens)
{
    size_t count = 0;
    char *p = line;

    while (*p != '\0' && count < max_tokens)
    {
        while (*p != '\0' && isspace((unsigned char)*p))
        {
            p++;
        }
        if (*p == '\0')
        {
            break;
        }

        tokens[count++] = p;

        while (*p != '\0' && !isspace((unsigned char)*p))
        {
            p++;
        }
        if (*p != '\0')
        {
            *p = '\0';
            p++;
        }
    }

    return count;
}

static get_handler_fn find_get_handler(const char *subcommand)
{
    size_t table_len = sizeof(GET_DISPATCH_TABLE) / sizeof(GET_DISPATCH_TABLE[0]);
    for (size_t i = 0; i < table_len; i++)
    {
        if (strcmp(GET_DISPATCH_TABLE[i].name, subcommand) == 0)
        {
            return GET_DISPATCH_TABLE[i].handler;
        }
    }
    return NULL;
}

void handle_get(Board *board, char *line)
{
    if (line == NULL)
    {
        return;
    }

    char *tokens[MAX_TOKENS];
    size_t ntokens = split_whitespace_inplace(line, tokens, MAX_TOKENS);

    if (ntokens == 0 || strcmp(tokens[0], "get") != 0)
    {
        return;
    }

    if (ntokens < 2)
    {
        printf("get <missing> not found\n");
        return;
    }

    const char *subcmd = tokens[1];
    get_handler_fn handler = find_get_handler(subcmd);
    if (handler == NULL)
    {
        printf("get %s not found\n", subcmd);
        return;
    }

    int nargs = (int)(ntokens - 2);
    char **args = (nargs > 0) ? &tokens[2] : NULL;
    (void)handler(board, nargs, args);
}

// main implementation section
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
        else if (strcmp(command, "get") == 0)
        {
            stop_worker();
            handle_get(&board, line);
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
