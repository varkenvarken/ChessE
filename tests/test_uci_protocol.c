#define _XOPEN_SOURCE 700

#include "command.h"
#include "fen.h"
#include "options.h"
#include "search.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define TEST_FILE_BUFFER_SIZE 8192
#define TEST_PATH_BUFFER_SIZE 4096
#ifndef TEST_ENGINE_BINARY
#define TEST_ENGINE_BINARY "chessd"
#endif
#ifndef TEST_TIMEOUT_MS
#define TEST_TIMEOUT_MS 8000
#endif

static unsigned set_stop_calls;

static void set_stop_worker(void) {
    ++set_stop_calls;
}

static int test_set_loglevel(void) {
    const struct {
        const char *command;
        loglevel_t expected;
    } cases[] = {
        {"set loglevel NONE", LOGLEVEL_NONE},
        {"set loglevel critical", LOGLEVEL_CRITICAL},
        {"set loglevel ErRoR", LOGLEVEL_ERROR},
        {"set loglevel warning", LOGLEVEL_WARNING},
        {"set loglevel INFO", LOGLEVEL_INFO},
        {"set loglevel debug", LOGLEVEL_DEBUG},
        {" \tset\tloglevel\tTrAcE \t", LOGLEVEL_TRACE},
    };
    Board board = {0};
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char command[64];
        snprintf(command, sizeof(command), "%s", cases[i].command);
        if (!handle_command(&board, command, set_stop_worker) ||
            loglevel != cases[i].expected || set_stop_calls != 0) {
            fprintf(stderr, "set loglevel failed: %s\n", cases[i].command);
            return 0;
        }
    }
    return 1;
}

static int send_command(int fd, const char *command) {
    size_t remaining = strlen(command);
    while (remaining > 0) {
        ssize_t written = write(fd, command, remaining);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return 0;
        command += written;
        remaining -= (size_t)written;
    }
    return 1;
}

static int read_line(int fd, char *line, size_t capacity) {
    size_t length = 0;
    for (;;) {
        struct pollfd descriptor = { .fd = fd, .events = POLLIN };
        int ready;
        do {
            ready = poll(&descriptor, 1, TEST_TIMEOUT_MS);
        } while (ready < 0 && errno == EINTR);
        if (ready <= 0) return 0;

        char character;
        ssize_t count = read(fd, &character, 1);
        if (count <= 0) return 0;
        if (character == '\n') {
            line[length] = '\0';
            return 1;
        } else if (length + 1 < capacity) {
            line[length++] = character;
        } else {
            return 0;
        }
    }
}

static int expect_line_match(int fd, const char *expected, int contains) {
    char line[TEST_FILE_BUFFER_SIZE * 2];
    while (read_line(fd, line, sizeof(line))) {
        if ((contains && strstr(line, expected) != NULL) ||
            (!contains && strcmp(line, expected) == 0)) return 1;
    }
    return 0;
}

static int expect_line(int fd, const char *expected) {
    return expect_line_match(fd, expected, 0);
}

static int expect_line_contains(int fd, const char *expected) {
    return expect_line_match(fd, expected, 1);
}

static int expect_legal_pv_and_bestmove(int fd, const Fen *fen) {
    char line[TEST_FILE_BUFFER_SIZE * 2];
    if (!read_line(fd, line, sizeof(line)) || strncmp(line, "info depth 4 ", 13) != 0)
        return 0;
    char *pv = strstr(line, " pv ");
    Board board;
    if (pv == NULL || !parse_fen(&board, fen)) return 0;
    char *save = NULL;
    char *token = strtok_r(pv + 4, " ", &save);
    char first[8] = {0};
    unsigned count = 0;
    while (token != NULL) {
        Move parsed;
        if (!parse_uci_move(token, &parsed)) return 0;
        MoveList legal;
        generate_legal_moves(&board, &legal);
        size_t i;
        for (i = 0; i < legal.length; ++i)
            if (MovesAreEqual(&parsed, &legal.moves[i])) break;
        if (i == legal.length) return 0;
        if (count++ == 0) snprintf(first, sizeof(first), "%s", token);
        Undo undo;
        make_move(&board, &legal.moves[i], &undo);
        token = strtok_r(NULL, " ", &save);
    }
    if (!count || !read_line(fd, line, sizeof(line))) return 0;
    char expected[32];
    snprintf(expected, sizeof(expected), "bestmove %s", first);
    return strcmp(line, expected) == 0;
}

static int file_contains_strings(const char *path, const char *first,
                                 const char *second) {
    FILE *file = fopen(path, "r");
    if (file == NULL) return 0;

    char content[TEST_FILE_BUFFER_SIZE];
    size_t length = fread(content, 1, sizeof(content) - 1, file);
    int passed = !ferror(file);
    content[length] = '\0';
    passed = passed && strstr(content, first) != NULL &&
             strstr(content, second) != NULL;
    if (fclose(file) != 0) passed = 0;
    return passed;
}

static int file_has_svg_timestamp_footer(const char *path) {
    FILE *file = fopen(path, "r");
    if (file == NULL) return 0;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return 0;
    }

    long file_length = ftell(file);
    if (file_length < 0) {
        fclose(file);
        return 0;
    }
    long tail_length = (long)(TEST_FILE_BUFFER_SIZE - 1);
    long start = file_length > tail_length ? file_length - tail_length : 0;
    if (fseek(file, start, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }

    char content[TEST_FILE_BUFFER_SIZE];
    size_t length = fread(content, 1, sizeof(content) - 1, file);
    int passed = !ferror(file);
    content[length] = '\0';
    char *timestamp = strstr(content, "generated ");
    char *closing_tag = strstr(content, "</svg>");
    passed = passed && timestamp != NULL && closing_tag != NULL &&
             timestamp < closing_tag;
    if (fclose(file) != 0) passed = 0;
    return passed;
}

static int expect_svg_success(int fd, const char *filename) {
    char expected[TEST_PATH_BUFFER_SIZE + 32];
    int length = snprintf(expected, sizeof(expected), "info wrote %s ok",
                          filename);
    return length > 0 && (size_t)length < sizeof(expected) &&
           expect_line(fd, expected);
}

static int expect_perft(int fd, unsigned depth) {
    char line[512];
    unsigned first = depth == 0 ? 0 : 1;
    for (unsigned expected = first;; ++expected) {
        unsigned actual;
        uint64_t nodes;
        int consumed = 0;
        if (!read_line(fd, line, sizeof(line)) ||
            sscanf(line, "info perft depth %u nodes %" SCNu64 "%n",
                   &actual, &nodes, &consumed) != 2 ||
            line[consumed] != '\0' || actual != expected ||
            (depth == 0 && nodes != 1))
            return 0;
        if (expected == depth) break;
    }
    const char prefix[] = "info perft NPS ";
    if (!read_line(fd, line, sizeof(line)) ||
        strncmp(line, prefix, sizeof(prefix) - 1) != 0)
        return 0;
    char *end;
    double nps = strtod(line + sizeof(prefix) - 1, &end);
    return end != line + sizeof(prefix) - 1 && *end == '\0' &&
           isfinite(nps) && nps >= 0;
}

static int test_terminal_history(const char *engine_path,
                                 const char *directory, int session) {
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0) {
        perror("open pseudo-terminal");
        if (master >= 0) close(master);
        return 0;
    }
    char *slave_name = ptsname(master);
    int slave = slave_name != NULL ? open(slave_name, O_RDWR | O_NOCTTY) : -1;
    if (slave < 0) {
        perror("open pseudo-terminal slave");
        close(master);
        return 0;
    }

    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        close(slave);
        close(master);
        return 0;
    }
    if (child == 0) {
        close(master);
        if (setsid() < 0 || ioctl(slave, TIOCSCTTY, 0) < 0 ||
            dup2(slave, STDIN_FILENO) < 0 ||
            dup2(slave, STDOUT_FILENO) < 0 ||
            setenv("TERM", "xterm", 1) != 0 ||
            setenv("INPUTRC", "/dev/null", 1) != 0 ||
            chdir(directory) != 0)
            _exit(126);
        close(slave);
        execl(engine_path, engine_path, (char *)NULL);
        _exit(127);
    }
    close(slave);

    const char *start_fen =
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    int passed;
    if (session == 1) {
        passed = send_command(master, "\033[A\033[A\n") &&
                 expect_line_contains(master, start_fen) &&
                 send_command(master, "isready\n") &&
                 expect_line_contains(master, "readyok");
    } else if (session == 2) {
        passed = expect_line_contains(master, "info string cannot read history") &&
                 send_command(master, "isready\n") &&
                 expect_line_contains(master, "readyok");
    } else {
        passed = send_command(master, "uci\n") &&
                 expect_line_contains(master, "uciok") &&
                 send_command(master, "get fen\n") &&
                 expect_line_contains(master, start_fen) &&
                 send_command(master, "\033[A\n") &&
                 expect_line_contains(master, start_fen) &&
                 send_command(master, "isready\n") &&
                 expect_line_contains(master, "readyok") &&
                 send_command(master, "\033[A\033[A\033[B\n") &&
                 expect_line_contains(master, "readyok") &&
                 send_command(master, "get fen\n") &&
                 expect_line_contains(master, start_fen) &&
                 send_command(master, "isready\n") &&
                 expect_line_contains(master, "readyok") &&
                 send_command(master, "\033[A\033[A\033]B\n") &&
                 expect_line_contains(master, "readyok") &&
                 send_command(master, "get fe\033[A\033[Bn\n") &&
                 expect_line_contains(master, start_fen);
        if (passed) {
            char long_command[4098];
            memset(long_command, 'x', sizeof(long_command) - 2);
            long_command[sizeof(long_command) - 2] = '\n';
            long_command[sizeof(long_command) - 1] = '\0';
            passed = send_command(master, long_command) &&
                     expect_line_contains(master, "info string command too long") &&
                     send_command(master, "\033[A\n") &&
                     expect_line_contains(master, start_fen);
        }
    }
    if (passed)
        passed = send_command(master, "quit\n");
    if (passed && session == 2)
        passed = expect_line_contains(master, "info string cannot write history");
    if (!passed) {
        fprintf(stderr, "UCI terminal history test failed\n");
        if (kill(child, SIGTERM) != 0 && errno != ESRCH)
            perror("terminate terminal engine");
    }
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            perror("waitpid");
            close(master);
            return 0;
        }
    }
    close(master);
    return passed && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(void) {
    if (!test_set_loglevel()) return 1;

    int input_pipe[2];
    int output_pipe[2];
    if (pipe(input_pipe) != 0 || pipe(output_pipe) != 0) {
        perror("pipe");
        return 1;
    }

    char engine_path[TEST_PATH_BUFFER_SIZE];
    char current_directory[TEST_PATH_BUFFER_SIZE];
    int engine_path_length = getcwd(current_directory, sizeof(current_directory)) == NULL ?
        -1 : snprintf(engine_path, sizeof(engine_path), "%s/build/%s",
                      current_directory, TEST_ENGINE_BINARY);
    if (engine_path_length <= 0 ||
        (size_t)engine_path_length >= sizeof(engine_path)) {
        perror("resolve engine path");
        return 1;
    }

    char temporary_directory[] = "/tmp/chessd-uci-test-XXXXXX";
    if (mkdtemp(temporary_directory) == NULL) {
        perror("mkdtemp");
        return 1;
    }
    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        rmdir(temporary_directory);
        return 1;
    }
    if (child == 0) {
        close(input_pipe[1]);
        close(output_pipe[0]);
        if (dup2(input_pipe[0], STDIN_FILENO) < 0 ||
            dup2(output_pipe[1], STDOUT_FILENO) < 0) {
            _exit(126);
        }
        close(input_pipe[0]);
        close(output_pipe[1]);
        if (chdir(temporary_directory) != 0) _exit(125);
        execl(engine_path, engine_path, (char *)NULL);
        _exit(127);
    }

    close(input_pipe[0]);
    close(output_pipe[1]);

    int passed = send_command(input_pipe[1], "uci\n") &&
                 expect_line(output_pipe[0], "uciok");
    if (passed) {
        passed = send_command(input_pipe[1], "isready\n") &&
                 expect_line(output_pipe[0], "readyok");
    }
    if (passed) {
        const Fen fen = {.state = "r1b1k2r/2Q2n2/p7/5p1p/1b3P1N/2p3P1/P1P4P/2KRq3 b - - 3 18"};
        loglevel_t previous = atomic_exchange(&loglevel, LOGLEVEL_NONE);
        passed = send_command(input_pipe[1],
                              "position fen r1b1k2r/2Q2n2/p7/5p1p/1b3P1N/2p3P1/P1P4P/2KRq3 b - - 3 18\n") &&
                 send_command(input_pipe[1], "go depth 4\n") &&
                 expect_legal_pv_and_bestmove(output_pipe[0], &fen) &&
                 send_command(input_pipe[1], "ucinewgame\n") &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_line(output_pipe[0], "readyok");
        atomic_store(&loglevel, previous);
    }
    if (passed) {
        const struct {
            const char *command;
            const char *error;
        } invalid[] = {
            {"position\n", "info error invalid position command"},
            {"position unknown\n", "info error invalid position command"},
            {"position startpos invalid\n", "info error invalid position command"},
            {"position fen 4k3/8/8/8/8/8/8/4K3 w - - 0 0\n", "info string invalid FEN"},
            {"get\n", "info string usage: get <board|bitmap|bitboard|fen>"},
            {"get missing\n", "info string unknown get target: missing"},
            {"get fen --svg extra\n", "info string invalid get command options"},
            {"get bitmap pawn a b c d e\n", "info string too many arguments to get command"},
            {"get fen > /dev/full\n", "info string failed to write get output"},
        };
        for (size_t i = 0; passed && i < sizeof(invalid) / sizeof(invalid[0]); ++i)
            passed = send_command(input_pipe[1], invalid[i].command) &&
                     expect_line_contains(output_pipe[0], invalid[i].error);
        if (passed)
            passed = send_command(input_pipe[1], "get fen\n") &&
                     expect_line(output_pipe[0],
                         "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        if (passed) {
            char oversized[320];
            memcpy(oversized, "position fen ", sizeof("position fen ") - 1);
            memset(oversized + sizeof("position fen ") - 1, '8', 280);
            strcpy(oversized + sizeof("position fen ") - 1 + 280, " w - - 0 1\n");
            passed = send_command(input_pipe[1], oversized) &&
                     expect_line(output_pipe[0], "info string invalid FEN");
        }
    }
    if (passed) {
        const struct {
            const char *command;
            const char *error;
        } invalid[] = {
            {"set\n", "info string usage: set loglevel <level>"},
            {"set unknown value\n", "info string unknown set option: unknown"},
            {"set loglevel\n", "info string usage: set loglevel <level>"},
            {"set loglevel verbose\n", "info string invalid loglevel: verbose"},
            {"set loglevel NONE extra\n", "info string usage: set loglevel <level>"},
        };
        passed = send_command(input_pipe[1], "set loglevel DeBuG\n");
        for (size_t i = 0; passed && i < sizeof(invalid) / sizeof(invalid[0]); ++i)
            passed = send_command(input_pipe[1], invalid[i].command) &&
                     expect_line(output_pipe[0], invalid[i].error);
        if (passed)
            passed = send_command(input_pipe[1], "perft 1\n") &&
                     expect_line(output_pipe[0], "info pseudo legal moves") &&
                     expect_line(output_pipe[0], "info legal moves") &&
                     expect_line_contains(output_pipe[0], "info perft depth 1 nodes ") &&
                     expect_line_contains(output_pipe[0], "info perft NPS ") &&
                     send_command(input_pipe[1], "set loglevel NONE\n") &&
                     send_command(input_pipe[1], "perft 1\n") &&
                     expect_perft(output_pipe[0], 1);
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get bitmap attacked_by\n") &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_line(output_pipe[0], "attacked_by white") &&
                 expect_line(output_pipe[0], "attacked_by black") &&
                 expect_line(output_pipe[0], "readyok");
    }
    if (passed) {
        const char *rows[] = {
            "8         ", "7         ", "6         ", "5  X      ",
            "4         ", "3         ", "2    XXX  ", "1    X X  "
        };
        char line[512];
        passed = send_command(input_pipe[1],
                              "position fen 4k3/8/8/8/P7/8/8/4K3 w - - 0 1\n") &&
                 send_command(input_pipe[1], "get bitmap attacked_by\n") &&
                 expect_line(output_pipe[0], "attacked_by white");
        for (size_t i = 0; passed && i < sizeof(rows) / sizeof(rows[0]); ++i)
            passed = read_line(output_pipe[0], line, sizeof(line)) &&
                     strcmp(line, rows[i]) == 0;
        if (passed)
            passed = expect_line(output_pipe[0], "attacked_by black");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "position startpos moves e2e4\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get fen pawn\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "perft\n") &&
                 expect_perft(output_pipe[0], 5) &&
                 send_command(input_pipe[1], "perft 2\n") &&
                 expect_perft(output_pipe[0], 2) &&
                 send_command(input_pipe[1], "perft 0\n") &&
                 expect_perft(output_pipe[0], 0);
    }
    if (passed) {
        const char *invalid[] = {
            "perft -1\n", "perft 1x\n",
            "perft 999999999999999999999999999999\n", "perft 1 2\n"
        };
        for (size_t i = 0; passed && i < sizeof(invalid) / sizeof(invalid[0]); ++i)
            passed = send_command(input_pipe[1], invalid[i]) &&
                     expect_line(output_pipe[0], "info string invalid perft depth");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "position fen invalid\n") &&
                 expect_line(output_pipe[0], "info string invalid FEN") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1],
                              "position fen 7k/8/8/4P3/8/8/8/K7 w - d6 0 1\n") &&
                 expect_line(output_pipe[0], "info string invalid FEN") &&
                 send_command(input_pipe[1], "position startpos moves e2e5\n") &&
                 expect_line(output_pipe[0], "info string illegal move") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get bitmap pawn\n") &&
                 expect_line(output_pipe[0], "pawn white") &&
                 expect_line(output_pipe[0], "pawn black") &&
                 expect_line(output_pipe[0], "7 XXXXXXXX");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get bitmap\n") &&
                 expect_line(output_pipe[0], "occupied white") &&
                 expect_line(output_pipe[0], "occupied black");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get bitmap unknown\n") &&
                 expect_line(output_pipe[0], "info string unknown bitmap: unknown");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get bitboard king\n") &&
                 expect_line(output_pipe[0], "king white") &&
                 expect_line(output_pipe[0], "king black");
    }
    if (passed) {
        char command[256];
        int length = snprintf(command, sizeof(command),
                              "get fen > %s/missing/fen.txt\n",
                              temporary_directory);
        passed = length > 0 && (size_t)length < sizeof(command) &&
                 send_command(input_pipe[1], command) &&
                 expect_line_contains(output_pipe[0], "info string cannot open");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "get board\n") &&
                 expect_line(output_pipe[0], "8 r n b q k b n r");
    }
    char default_svg_path[sizeof(temporary_directory) + sizeof("/out.svg")] = {0};
    int default_path_length = snprintf(default_svg_path, sizeof(default_svg_path),
                                       "%s/out.svg", temporary_directory);
    int default_path_valid = default_path_length > 0 &&
                             (size_t)default_path_length < sizeof(default_svg_path);
    if (passed) {
        passed = default_path_valid &&
                 send_command(input_pipe[1], "get fen --svg\n") &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_svg_success(output_pipe[0], "out.svg") &&
                 expect_line(output_pipe[0], "readyok") &&
                 file_contains_strings(default_svg_path, "<svg", "rnbqkbnr") &&
                 file_has_svg_timestamp_footer(default_svg_path);
    }
    char default_text_path[sizeof(temporary_directory) + sizeof("/out.txt")] = {0};
    int default_text_path_length = snprintf(default_text_path,
                                            sizeof(default_text_path),
                                            "%s/out.txt", temporary_directory);
    if (passed) {
        passed = default_text_path_length > 0 &&
                 (size_t)default_text_path_length < sizeof(default_text_path) &&
                 send_command(input_pipe[1], "get fen >\n") &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_line(output_pipe[0], "readyok") &&
                 file_contains_strings(default_text_path, "rnbqkbnr",
                                       "e3 0 1");
    }

    char output_path[] = "/tmp/chessd-get-output-XXXXXX";
    int output_fd = mkstemp(output_path);
    if (output_fd < 0) {
        perror("mkstemp");
        passed = 0;
    } else {
        close(output_fd);
        unlink(output_path);
    }
    if (passed) {
        char command[256];
        int length = snprintf(command, sizeof(command),
                              "get fen --svg > %s\n", output_path);
        passed = length > 0 && (size_t)length < sizeof(command) &&
                 send_command(input_pipe[1], command) &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_svg_success(output_pipe[0], output_path) &&
                 expect_line(output_pipe[0], "readyok") &&
                 file_contains_strings(output_path, "<svg", "rnbqkbnr") &&
                 file_has_svg_timestamp_footer(output_path);
    }
    if (passed) {
        char command[256];
        int length = snprintf(command, sizeof(command),
                              "get bitmap bishop --svg > %s\n", output_path);
        passed = length > 0 && (size_t)length < sizeof(command) &&
                 send_command(input_pipe[1], command) &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_svg_success(output_pipe[0], output_path) &&
                 expect_line(output_pipe[0], "readyok") &&
                 file_contains_strings(output_path, "bishop white", "bishop black") &&
                 file_has_svg_timestamp_footer(output_path);
    }
    if (passed) {
        char command[256];
        int length = snprintf(command, sizeof(command),
                              "get board --svg > %s\n", output_path);
        passed = length > 0 && (size_t)length < sizeof(command) &&
                 send_command(input_pipe[1], command) &&
                 send_command(input_pipe[1], "isready\n") &&
                 expect_svg_success(output_pipe[0], output_path) &&
                 expect_line(output_pipe[0], "readyok") &&
                 file_contains_strings(output_path, "<svg", "Black to move") &&
                 file_has_svg_timestamp_footer(output_path);
    }
    if (passed) {
        passed = send_command(input_pipe[1],
                              "position fen 4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1 moves e5d6\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0], "4k3/8/3P4/8/8/8/8/4K3 b - - 0 1") &&
                 send_command(input_pipe[1],
                              "position fen r3k2r/8/8/8/8/8/8/4K3 b kq - 0 1 moves e8c8\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0], "2kr3r/8/8/8/8/8/8/4K3 w - - 1 2") &&
                 send_command(input_pipe[1],
                              "position fen 1r5k/P7/8/8/8/8/8/4K3 w - - 0 1 moves a7b8n\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0], "1N5k/8/8/8/8/8/8/4K3 b - - 0 1") &&
                 send_command(input_pipe[1], "ucinewgame\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    }
    if (!passed) {
        fprintf(stderr, "UCI protocol test failed: command response was missing or incorrect\n");
        if (kill(child, SIGTERM) != 0 && errno != ESRCH)
            perror("terminate engine");
    } else {
        (void)send_command(input_pipe[1], "quit\n");
    }

    close(input_pipe[1]);
    close(output_pipe[0]);
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) {
            perror("waitpid");
            return 1;
        }
    }
    unlink(output_path);
    if (default_path_valid) unlink(default_svg_path);
    if (default_text_path_length > 0 &&
        (size_t)default_text_path_length < sizeof(default_text_path))
        unlink(default_text_path);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "UCI protocol test failed: engine exited abnormally\n");
        passed = 0;
    }
    char history_path[sizeof(temporary_directory) + sizeof("/.uci_history")];
    int history_path_length = snprintf(history_path, sizeof(history_path),
                                       "%s/.uci_history", temporary_directory);
    if (passed) {
        errno = 0;
        passed = history_path_length > 0 &&
                 (size_t)history_path_length < sizeof(history_path) &&
                 access(history_path, F_OK) != 0 && errno == ENOENT &&
                 test_terminal_history(engine_path, temporary_directory, 0) &&
                 file_contains_strings(history_path, "get fen\n", "quit\n");
    }
    struct stat before, after;
    if (passed) {
        passed = stat(history_path, &before) == 0 &&
                 (before.st_mode & 077) == 0 &&
                 test_terminal_history(engine_path, temporary_directory, 1) &&
                 stat(history_path, &after) == 0 &&
                 after.st_size - before.st_size ==
                     (off_t)strlen("get fen\nisready\nquit\n") &&
                 file_contains_strings(history_path, "uci\n", "isready\nquit\n");
    }
    if (history_path_length > 0 &&
        (size_t)history_path_length < sizeof(history_path)) {
        if (unlink(history_path) != 0 && errno != ENOENT)
            passed = 0;
        if (passed) {
            passed = mkdir(history_path, 0700) == 0 &&
                     test_terminal_history(engine_path, temporary_directory, 2);
            if (rmdir(history_path) != 0)
                passed = 0;
        }
    }
    if (rmdir(temporary_directory) != 0)
        passed = 0;
    return passed ? 0 : 1;
}
