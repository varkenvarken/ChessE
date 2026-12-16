#include "command.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static unsigned clock_calls;
static unsigned perft_calls;
static unsigned stop_calls;

int __wrap_clock_gettime(clockid_t clock_id, struct timespec *time)
{
    static const struct timespec times[] = {
        {0, 0}, {0, 100000000},
        {1, 0}, {1, 200000000},
        {2, 0}, {2, 700000000},
    };
    assert(clock_id == CLOCK_MONOTONIC);
    assert(clock_calls < sizeof(times) / sizeof(times[0]));
    *time = times[clock_calls++];
    return 0;
}

uint64_t __wrap_chess_perft(Board *board, unsigned depth)
{
    assert(depth == ++perft_calls);
    assert(board->moved == UINT64_C(0x1234));
    board->moved = 0;
    return depth * UINT64_C(100);
}

static void stop_worker(void)
{
    ++stop_calls;
}

int main(void)
{
    Board board = {.moved = UINT64_C(0x1234)};
    char command[] = "perft 3";
    FILE *capture = tmpfile();
    assert(capture != NULL);
    assert(fflush(stdout) == 0);
    int saved_stdout = dup(STDOUT_FILENO);
    assert(saved_stdout >= 0);
    assert(dup2(fileno(capture), STDOUT_FILENO) >= 0);

    assert(handle_command(&board, command, stop_worker));
    assert(fflush(stdout) == 0);
    assert(dup2(saved_stdout, STDOUT_FILENO) >= 0);
    assert(close(saved_stdout) == 0);
    assert(fseek(capture, 0, SEEK_SET) == 0);

    const char *expected[] = {
        "info perft depth 1 nodes 100\n",
        "info perft depth 2 nodes 200\n",
        "info perft depth 3 nodes 300\n",
        "info perft NPS 6.0e+02\n",
    };
    char line[128];
    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
    {
        assert(fgets(line, sizeof(line), capture) != NULL);
        assert(strcmp(line, expected[i]) == 0);
    }
    assert(fgets(line, sizeof(line), capture) == NULL);
    assert(!ferror(capture));
    assert(fclose(capture) == 0);
    assert(stop_calls == 1 && perft_calls == 3 && clock_calls == 6);
    assert(board.moved == UINT64_C(0x1234));
    return 0;
}
