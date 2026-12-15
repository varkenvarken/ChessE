#include "display.h"
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

static int append_char(char *str, int capacity, int *pos, char ch) {
    if (*pos + 1 >= capacity) {
        str[capacity - 1] = '\0';
        return 0;
    }
    str[(*pos)++] = ch;
    return 1;
}

int bitmap2str(uint64_t bitmap, char *str, int capacity) {
    if (str == NULL || capacity <= 0) {
        return 0;
    }

    int pos = 0;

    /* 8 ranks: "<rank> <8 squares>\n" -> 10 bytes * 8 = 80 bytes */
    for (int rank = 7; rank >= 0; --rank) {
        char rank_ch = (char)('1' + rank);
        if (!append_char(str, capacity, &pos, rank_ch)) {
            return 0;
        }
        if (!append_char(str, capacity, &pos, ' ')) {
            return 0;
        }

        for (int file = 0; file < 8; ++file) {
            int bit_idx = rank * 8 + file;
            int is_set = (int)((bitmap >> bit_idx) & 1ULL);
            if (!append_char(str, capacity, &pos, is_set ? 'X' : ' ')) {
                return 0;
            }
        }

        if (!append_char(str, capacity, &pos, '\n')) {
            return 0;
        }
    }

    /* Footer: "  ABCDEFGH\n" -> 11 bytes */
    if (!append_char(str, capacity, &pos, ' ')) {
        return 0;
    }
    if (!append_char(str, capacity, &pos, ' ')) {
        return 0;
    }
    for (int file = 0; file < 8; ++file) {
        char file_ch = (char)('A' + file);
        if (!append_char(str, capacity, &pos, file_ch)) {
            return 0;
        }
    }
    if (!append_char(str, capacity, &pos, '\n')) {
        return 0;
    }

    str[pos++] = '\0';

    return pos;
}


static void append_fmt(char *str, int capacity, int *pos, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);

    int remaining = (str != NULL && *pos < capacity) ? (capacity - *pos) : 0;
    char *dst = (remaining > 0) ? (str + *pos) : NULL;

    int written = vsnprintf(dst, (size_t)remaining, fmt, args);
    va_end(args);

    if (written > 0) {
        *pos += written;
    }
}

/* Safely appends XML-escaped text so arbitrary label strings never break SVG markup. */
static void append_xml_escaped(char *str, int capacity, int *pos, const char *text) {
    if (text == NULL) {
        return;
    }
    for (const char *p = text; *p != '\0'; ++p) {
        switch (*p) {
            case '&':  append_fmt(str, capacity, pos, "&amp;");  break;
            case '<':  append_fmt(str, capacity, pos, "&lt;");   break;
            case '>':  append_fmt(str, capacity, pos, "&gt;");   break;
            case '"':  append_fmt(str, capacity, pos, "&quot;"); break;
            case '\'': append_fmt(str, capacity, pos, "&apos;"); break;
            default:   append_fmt(str, capacity, pos, "%c", *p); break;
        }
    }
}

/*
 * Writes an SVG containing `nbitmaps` chess bitboards arranged horizontally into `str`
 * (up to `capacity` bytes, always null-terminated when `str != NULL && capacity > 0`).
 *
 * Each board gets an optional title from `labels[i]` above it (pass NULL for `labels`
 * or individual entries to omit).
 *
 * Returns the number of characters that would have been written if `capacity`
 * were sufficiently large (excluding the trailing '\0'), matching `snprintf`.
 */
int bitmap2svg(const uint64_t *bitmaps, int nbitmaps, const char *const *labels,
               int square_size, char *str, int capacity) {
    if (bitmaps == NULL || nbitmaps <= 0) {
        if (str != NULL && capacity > 0) {
            str[0] = '\0';
        }
        return 0;
    }
    if (square_size <= 0) {
        square_size = 60;
    }
    if (str == NULL || capacity < 0) {
        capacity = 0;
    }

    int margin = (square_size * 45) / 100;
    int top_header = (square_size * 60) / 100;
    int board_gap = (square_size * 40) / 100;
    int board_size = square_size * 8;
    int cell_width = board_size + margin;

    int total_width = (nbitmaps * cell_width) + ((nbitmaps - 1) * board_gap);
    int total_height = top_header + board_size + margin;

    int coord_font_size = (square_size * 28) / 100;
    int title_font_size = (square_size * 32) / 100;
    int stroke_w = (square_size * 3) / 100;
    if (stroke_w < 1) {
        stroke_w = 1;
    }

    int pos = 0;

    append_fmt(
        str, capacity, &pos,
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" "
        "width=\"%d\" height=\"%d\">\n"
        "<style>\n"
        "  .coord { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
        "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: 600; "
        "fill: #333333; dominant-baseline: central; text-anchor: middle; }\n"
        "  .title { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
        "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: 700; "
        "fill: #1A1A1A; dominant-baseline: central; text-anchor: middle; }\n"
        "</style>\n",
        total_width, total_height, total_width, total_height,
        coord_font_size, title_font_size
    );

    for (int idx = 0; idx < nbitmaps; ++idx) {
        uint64_t bitmap = bitmaps[idx];
        int origin_x = idx * (cell_width + board_gap);
        int origin_y = top_header;

        /* Top label centered over the 8x8 board */
        if (labels != NULL && labels[idx] != NULL) {
            double title_x = origin_x + (board_size / 2.0);
            double title_y = top_header / 2.0;
            append_fmt(
                str, capacity, &pos,
                "<text x=\"%.1f\" y=\"%.1f\" class=\"title\">",
                title_x, title_y
            );
            append_xml_escaped(str, capacity, &pos, labels[idx]);
            append_fmt(str, capacity, &pos, "</text>\n");
        }

        /* 8x8 squares and red dots (LERF: bit 0 = A1, bit 63 = H8) */
        for (int row = 0; row < 8; ++row) {
            int rank_idx = 7 - row;
            int y = origin_y + (row * square_size);

            for (int col = 0; col < 8; ++col) {
                int bit_idx = rank_idx * 8 + col;
                int x = origin_x + (col * square_size);
                const char *fill = ((row + col) % 2 == 0) ? "#F0F0F0" : "#525252";

                append_fmt(
                    str, capacity, &pos,
                    "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"%s\"/>\n",
                    x, y, square_size, square_size, fill
                );

                if ((bitmap >> bit_idx) & 1ULL) {
                    double cx = x + (square_size / 2.0);
                    double cy = y + (square_size / 2.0);
                    double radius = square_size * 0.26;

                    append_fmt(
                        str, capacity, &pos,
                        "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\" fill=\"#E63946\" "
                        "stroke=\"#FFFFFF\" stroke-width=\"%d\"/>\n",
                        cx, cy, radius, stroke_w
                    );
                }
            }
        }

        /* Outer border around the 8x8 grid */
        append_fmt(
            str, capacity, &pos,
            "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
            "fill=\"none\" stroke=\"#262626\" stroke-width=\"2\"/>\n",
            origin_x, origin_y, board_size, board_size
        );

        /* Rank labels (8 down to 1) on the right */
        double rank_label_x = origin_x + board_size + (margin / 2.0);
        for (int row = 0; row < 8; ++row) {
            char rank_ch = (char)('8' - row);
            double label_y = origin_y + (row * square_size) + (square_size / 2.0);

            append_fmt(
                str, capacity, &pos,
                "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                rank_label_x, label_y, rank_ch
            );
        }

        /* File labels (A through H) along the bottom */
        double file_label_y = origin_y + board_size + (margin / 2.0);
        for (int col = 0; col < 8; ++col) {
            char file_ch = (char)('A' + col);
            double label_x = origin_x + (col * square_size) + (square_size / 2.0);

            append_fmt(
                str, capacity, &pos,
                "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                label_x, file_label_y, file_ch
            );
        }
    }

    append_fmt(str, capacity, &pos, "</svg>\n");

    return pos;
}

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum {
    PAWN   = 0,
    KNIGHT = 1,
    BISHOP = 2,
    ROOK   = 3,
    QUEEN  = 4,
    KING   = 5
};


/*
 * Writes an SVG representation of `board` into `str` (up to `capacity` bytes,
 * always null-terminated when `str != NULL && capacity > 0`).
 *
 * Returns the number of characters that would have been written if `capacity`
 * were sufficiently large (excluding the trailing '\0'), matching `snprintf`.
 */
int chessboard2svg(const Board *board, char *str, int capacity) {
    if (board == NULL) {
        if (str != NULL && capacity > 0) {
            str[0] = '\0';
        }
        return 0;
    }
    if (str == NULL || capacity < 0) {
        capacity = 0;
    }

    const int square_size = 64;
    const int margin = 28;
    const int status_height = 36;
    const int board_size = square_size * 8;
    const int total_width = board_size + margin;
    const int total_height = board_size + margin + status_height;

    /* Solid glyphs (U+265A..U+265F) styled with distinct fill and stroke
     * so white and black pieces remain crisp on both square shades. */
    static const char *const PIECE_GLYPHS[6] = {
        "&#9823;", /* Pawn   */
        "&#9822;", /* Knight */
        "&#9821;", /* Bishop */
        "&#9820;", /* Rook   */
        "&#9819;", /* Queen  */
        "&#9818;"  /* King   */
    };

    int pos = 0;

    append_fmt(
        str, capacity, &pos,
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" "
        "width=\"%d\" height=\"%d\">\n"
        "<style>\n"
        "  .coord { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
        "Roboto, Helvetica, Arial, sans-serif; font-size: 16px; font-weight: 600; "
        "fill: #333333; dominant-baseline: central; text-anchor: middle; }\n"
        "  .piece { font-family: \"Segoe UI Symbol\", \"DejaVu Sans\", "
        "\"Noto Sans Symbols2\", \"Apple Symbols\", serif; font-size: 46px; "
        "dominant-baseline: central; text-anchor: middle; paint-order: stroke fill; }\n"
        "  .white-piece { fill: #FFFFFF; stroke: #1A1A1A; stroke-width: 2.2px; }\n"
        "  .black-piece { fill: #1A1A1A; stroke: #F5F5F5; stroke-width: 1.4px; }\n"
        "  .status { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
        "Roboto, Helvetica, Arial, sans-serif; font-size: 15px; font-weight: 600; "
        "fill: #222222; dominant-baseline: central; }\n"
        "</style>\n",
        total_width, total_height, total_width, total_height
    );

    /* Draw 8x8 board squares and pieces (LERF: bit 0 = A1, bit 63 = H8) */
    for (int row = 0; row < 8; ++row) {
        int rank_idx = 7 - row;
        int y = row * square_size;

        for (int col = 0; col < 8; ++col) {
            int bit_idx = rank_idx * 8 + col;
            uint64_t sq_mask = 1ULL << bit_idx;
            int x = col * square_size;
            const char *fill = ((row + col) % 2 == 0) ? "#F0F0F0" : "#525252";

            append_fmt(
                str, capacity, &pos,
                "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"%s\"/>\n",
                x, y, square_size, square_size, fill
            );

            /* Check if any piece occupies this square */
            for (int color = WHITE; color <= BLACK; ++color) {
                for (int piece = PAWN; piece <= KING; ++piece) {
                    if (board->pieces[color][piece] & sq_mask) {
                        double cx = x + (square_size / 2.0);
                        double cy = y + (square_size / 2.0) + 2.0;
                        const char *cls = (color == WHITE) ? "white-piece" : "black-piece";

                        append_fmt(
                            str, capacity, &pos,
                            "<text x=\"%.1f\" y=\"%.1f\" class=\"piece %s\">%s</text>\n",
                            cx, cy, cls, PIECE_GLYPHS[piece]
                        );
                    }
                }
            }
        }
    }

    /* Outer border around the 8x8 grid */
    append_fmt(
        str, capacity, &pos,
        "<rect x=\"0\" y=\"0\" width=\"%d\" height=\"%d\" "
        "fill=\"none\" stroke=\"#262626\" stroke-width=\"2\"/>\n",
        board_size, board_size
    );

    /* Rank labels (8 down to 1) on the right */
    double rank_label_x = board_size + (margin / 2.0);
    for (int row = 0; row < 8; ++row) {
        char rank_ch = (char)('8' - row);
        double label_y = (row * square_size) + (square_size / 2.0);
        append_fmt(
            str, capacity, &pos,
            "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
            rank_label_x, label_y, rank_ch
        );
    }

    /* File labels (A through H) below the board */
    double file_label_y = board_size + (margin / 2.0);
    for (int col = 0; col < 8; ++col) {
        char file_ch = (char)('A' + col);
        double label_x = (col * square_size) + (square_size / 2.0);
        append_fmt(
            str, capacity, &pos,
            "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
            label_x, file_label_y, file_ch
        );
    }

    /* Status bar at bottom showing move number and side to move */
    int status_top = board_size + margin;
    double status_mid_y = status_top + (status_height / 2.0);
    int is_white_turn = (board->side_to_move == WHITE);
    const char *turn_label = is_white_turn ? "White to move" : "Black to move";
    const char *indicator_fill = is_white_turn ? "#FFFFFF" : "#1A1A1A";

    append_fmt(
        str, capacity, &pos,
        "<line x1=\"0\" y1=\"%d\" x2=\"%d\" y2=\"%d\" "
        "stroke=\"#D4D4D4\" stroke-width=\"1\"/>\n"
        "<circle cx=\"16\" cy=\"%.1f\" r=\"7\" fill=\"%s\" "
        "stroke=\"#1A1A1A\" stroke-width=\"1.8\"/>\n"
        "<text x=\"32\" y=\"%.1f\" class=\"status\">Move %d &#8212; %s</text>\n"
        "</svg>\n",
        status_top, board_size, status_top,
        status_mid_y, indicator_fill,
        status_mid_y, board->fullmove_number, turn_label
    );

    return pos;
}