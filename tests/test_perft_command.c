#include "command.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static unsigned clock_calls;
static unsigned perft_calls;
static unsigned stop_calls;
typedef enum { CLOCK_NORMAL, CLOCK_FAIL_START, CLOCK_FAIL_END,
               CLOCK_BACKWARDS, CLOCK_ZERO } clock_mode_t;
static clock_mode_t clock_mode;

int __wrap_clock_gettime(clockid_t clock_id, struct timespec *time)
{
    static const struct timespec times[] = {
        {0, 0}, {0, 100000000},
        {1, 0}, {1, 200000000},
        {2, 0}, {2, 700000000},
    };
    assert(clock_id == CLOCK_MONOTONIC);
    unsigned call = clock_calls++;
    if ((clock_mode == CLOCK_FAIL_START && call == 0) ||
        (clock_mode == CLOCK_FAIL_END && call == 1))
        return -1;
    if (clock_mode == CLOCK_BACKWARDS || clock_mode == CLOCK_ZERO)
    {
        *time = (struct timespec){clock_mode == CLOCK_BACKWARDS && call == 0 ? 1 : 0, 0};
        return 0;
    }
    if (clock_mode == CLOCK_FAIL_END)
    {
        *time = (struct timespec){0, 0};
        return 0;
    }
    assert(call < sizeof(times) / sizeof(times[0]));
    *time = times[call];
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

static void test_clock_error(clock_mode_t mode, const char *expected)
{
    clock_mode = mode;
    clock_calls = perft_calls = stop_calls = 0;
    Board board = {.moved = UINT64_C(0x1234)};
    char command[] = "perft 1";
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
    char output[256];
    size_t length = fread(output, 1, sizeof(output) - 1, capture);
    output[length] = '\0';
    assert(!ferror(capture));
    assert(strstr(output, expected) != NULL);
    assert(strstr(output, "info perft NPS") == NULL);
    assert(stop_calls == 1);
    assert(perft_calls == (mode == CLOCK_FAIL_START ? 0u : 1u));
    assert(clock_calls == (mode == CLOCK_FAIL_START ? 1u : 2u));
    assert(board.moved == UINT64_C(0x1234));
    assert(fclose(capture) == 0);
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
    test_clock_error(CLOCK_FAIL_START, "info string unable to read perft clock\n");
    test_clock_error(CLOCK_FAIL_END, "info string unable to read perft clock\n");
    test_clock_error(CLOCK_BACKWARDS, "info string invalid perft clock interval\n");
    test_clock_error(CLOCK_ZERO, "info string perft clock resolution too low\n");
    return 0;
}
