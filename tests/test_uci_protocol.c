#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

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

static int expect_line(int fd, const char *expected) {
    char line[512];
    size_t length = 0;
    for (;;) {
        struct pollfd descriptor = { .fd = fd, .events = POLLIN };
        int ready;
        do {
            ready = poll(&descriptor, 1, 1000);
        } while (ready < 0 && errno == EINTR);
        if (ready <= 0) return 0;

        char character;
        ssize_t count = read(fd, &character, 1);
        if (count <= 0) return 0;
        if (character == '\n') {
            line[length] = '\0';
            if (strcmp(line, expected) == 0) return 1;
            length = 0;
        } else if (length + 1 < sizeof(line)) {
            line[length++] = character;
        } else {
            return 0;
        }
    }
}

int main(void) {
    int input_pipe[2];
    int output_pipe[2];
    if (pipe(input_pipe) != 0 || pipe(output_pipe) != 0) {
        perror("pipe");
        return 1;
    }

    pid_t child = fork();
    if (child < 0) {
        perror("fork");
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
        execl("./build/chessd", "./build/chessd", (char *)NULL);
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
        passed = send_command(input_pipe[1], "position startpos moves e2e4\n") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 1 1");
    }
    if (passed) {
        passed = send_command(input_pipe[1], "position fen invalid\n") &&
                 expect_line(output_pipe[0], "info string invalid FEN") &&
                 send_command(input_pipe[1], "get fen\n") &&
                 expect_line(output_pipe[0],
                             "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 1 1");
    }
    if (!passed) {
        fprintf(stderr, "UCI protocol test failed: command response was missing or incorrect\n");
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
    if (!passed) return 1;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "UCI protocol test failed: engine exited abnormally\n");
        return 1;
    }
    return 0;
}
