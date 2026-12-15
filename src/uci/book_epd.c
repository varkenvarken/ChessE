#include "book_epd.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static void position_key(Board *board, char key[96]) {
    char fen[128];
    chess_write_fen(board, fen, sizeof(fen));
    char *save = NULL;
    char *token = strtok_r(fen, " ", &save);
    key[0] = '\0';
    for (int i = 0; i < 4 && token; ++i) {
        if (i) (void)strcat(key, " ");
        (void)strcat(key, token);
        token = strtok_r(NULL, " ", &save);
    }
}

static bool same_position(char *record, const char *key) {
    char record_key[128] = {0};
    char *save = NULL;
    char *token = strtok_r(record, " \t\r\n", &save);
    for (int i = 0; i < 4 && token; ++i) {
        if (i) (void)strcat(record_key, " ");
        (void)strcat(record_key, token);
        token = strtok_r(NULL, " \t\r\n", &save);
    }
    return strcmp(record_key, key) == 0;
}

static void normalize_san(char *text) {
    size_t out = 0;
    for (size_t i = 0; text[i]; ++i) {
        if (text[i] == '+' || text[i] == '#' || text[i] == '!' || text[i] == '?' || text[i] == '=') continue;
        text[out++] = text[i];
    }
    text[out] = '\0';
}

static void move_san(Board *board, Move move, const MoveList *legal, char out[24]) {
    int8_t piece = board->squares[move.from];
    int type = piece < 0 ? -piece : piece;
    size_t used = 0;
    if (move.flags & MOVE_CASTLE) {
        (void)strcpy(out, move.to > move.from ? "O-O" : "O-O-O");
        return;
    }
    if (type != PIECE_PAWN) {
        static const char letter[] = " PNBRQK";
        out[used++] = letter[type];
        bool same_file = false, same_rank = false, ambiguous = false;
        for (size_t i = 0; i < legal->count; ++i) {
            Move other = legal->moves[i];
            if (other.from == move.from || other.to != move.to || board->squares[other.from] != piece) continue;
            ambiguous = true;
            if ((other.from & 7) == (move.from & 7)) same_file = true;
            if ((other.from >> 3) == (move.from >> 3)) same_rank = true;
        }
        if (ambiguous) {
            if (!same_file) out[used++] = (char)('a' + (move.from & 7));
            else if (!same_rank) out[used++] = (char)('1' + (move.from >> 3));
            else { out[used++] = (char)('a' + (move.from & 7)); out[used++] = (char)('1' + (move.from >> 3)); }
        }
    } else if (move.flags & MOVE_CAPTURE) out[used++] = (char)('a' + (move.from & 7));
    if (move.flags & MOVE_CAPTURE) out[used++] = 'x';
    out[used++] = (char)('a' + (move.to & 7));
    out[used++] = (char)('1' + (move.to >> 3));
    if (move.promotion) {
        static const char letter[] = " PNBRQK";
        out[used++] = '=';
        out[used++] = letter[move.promotion];
    }
    out[used] = '\0';
}

static bool parse_book_move(Board *board, const char *token, Move *move) {
    if (chess_parse_uci_move(board, token, move)) return true;
    MoveList legal;
    chess_generate_legal(board, &legal);
    char wanted[32];
    (void)snprintf(wanted, sizeof(wanted), "%s", token);
    normalize_san(wanted);
    for (size_t i = 0; i < legal.count; ++i) {
        char san[24];
        move_san(board, legal.moves[i], &legal, san);
        normalize_san(san);
        if (strcmp(san, wanted) == 0) { *move = legal.moves[i]; return true; }
    }
    return false;
}

bool book_epd_lookup(const char *path, Board *board, Move *move) {
    if (!path || !*path) return false;
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char target[96], line[4096];
    position_key(board, target);
    bool found = false;
    while (fgets(line, sizeof(line), file)) {
        char copy[4096];
        (void)snprintf(copy, sizeof(copy), "%s", line);
        if (!same_position(copy, target)) continue;
        char *bm = strstr(line, "bm");
        if (!bm || (bm != line && !isspace((unsigned char)bm[-1])) || !isspace((unsigned char)bm[2])) continue;
        bm += 2;
        char *end = strchr(bm, ';');
        if (!end) continue;
        *end = '\0';
        char *save = NULL;
        for (char *candidate = strtok_r(bm, " \t\r\n", &save); candidate;
             candidate = strtok_r(NULL, " \t\r\n", &save)) {
            if (parse_book_move(board, candidate, move)) { found = true; break; }
        }
        if (found) break;
    }
    (void)fclose(file);
    return found;
}
