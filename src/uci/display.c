/** @file
 * @brief Text and SVG rendering for bitboards, boards, and diagnostic text.
 */
#include "display.h"

#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BOARD_DIMENSION 8 /**< Squares per rank and file. */
#define COLOR_COUNT 2     /**< Number of chess sides. */
#define PERCENT_SCALE 100 /**< Divisor for percentage-based dimensions. */

#define BITMAP_SVG_SQUARE_SIZE 30         /**< Bitmap square size in pixels. */
#define BITMAP_SVG_MARGIN_PERCENT 45      /**< Coordinate margin as a percentage of square size. */
#define BITMAP_SVG_HEADER_PERCENT 60      /**< Title height as a percentage of square size. */
#define BITMAP_SVG_GAP_PERCENT 40         /**< Gap between bitmaps as a percentage of square size. */
#define BITMAP_SVG_COORD_FONT_PERCENT 28  /**< Coordinate font size as a percentage of square size. */
#define BITMAP_SVG_TITLE_FONT_PERCENT 32  /**< Title font size as a percentage of square size. */
#define BITMAP_SVG_STROKE_PERCENT 3       /**< Outline width as a percentage of square size. */
#define BITMAP_SVG_MIN_STROKE_WIDTH 1     /**< Minimum bitmap outline width in pixels. */
#define BITMAP_SVG_DOT_RADIUS_FACTOR 0.26 /**< Mark radius as a fraction of square size. */
#define BITMAP_SVG_COORD_FONT_WEIGHT 600  /**< Coordinate font weight. */
#define BITMAP_SVG_TITLE_FONT_WEIGHT 700  /**< Bitmap title font weight. */

#define BOARD_SVG_SQUARE_SIZE 64                    /**< Board square size in pixels. */
#define BOARD_SVG_MARGIN 28                         /**< Board coordinate margin in pixels. */
#define BOARD_SVG_STATUS_HEIGHT 36                  /**< Board status row height in pixels. */
#define BOARD_SVG_COORD_FONT_SIZE 16                /**< Coordinate font size in pixels. */
#define BOARD_SVG_PIECE_FONT_SIZE 46                /**< Piece glyph font size in pixels. */
#define BOARD_SVG_STATUS_FONT_SIZE 15               /**< Status text font size in pixels. */
#define BOARD_SVG_FONT_WEIGHT 600                   /**< Board label font weight. */
#define BOARD_SVG_WHITE_PIECE_STROKE_WIDTH 2.2      /**< White glyph outline width. */
#define BOARD_SVG_BLACK_PIECE_STROKE_WIDTH 1.4      /**< Black glyph outline width. */
#define BOARD_SVG_PIECE_BASELINE_OFFSET 2.0         /**< Piece glyph vertical offset in pixels. */
#define BOARD_SVG_STATUS_LINE_WIDTH 1               /**< Status separator width in pixels. */
#define BOARD_SVG_STATUS_INDICATOR_X 16             /**< Turn indicator horizontal position. */
#define BOARD_SVG_STATUS_INDICATOR_RADIUS 7         /**< Turn indicator radius in pixels. */
#define BOARD_SVG_STATUS_INDICATOR_STROKE_WIDTH 1.8 /**< Turn indicator outline width. */
#define BOARD_SVG_STATUS_TEXT_X 32                  /**< Status text horizontal position. */
#define SVG_BORDER_STROKE_WIDTH 2                   /**< SVG chessboard border width in pixels. */

#define TEXT_SVG_MARGIN 16      /**< Text SVG margin in pixels. */
#define TEXT_SVG_LINE_HEIGHT 24 /**< Text SVG line height in pixels. */
#define TEXT_SVG_CHAR_WIDTH 10  /**< Estimated character width in pixels. */
#define TEXT_SVG_FONT_SIZE 16   /**< Text SVG font size in pixels. */
#define TEXT_SVG_MIN_WIDTH 640  /**< Minimum text SVG width in pixels. */

#define SVG_TIMESTAMP_FORMAT "generated %Y/%m/%d %H:%M:%S %Z" /**< Local timestamp format. */
#define SVG_TIMESTAMP_BUFFER_SIZE 128                         /**< Timestamp buffer capacity in bytes. */
#define SVG_TIMESTAMP_FONT_SIZE 11                            /**< Timestamp font size in pixels. */
#define SVG_TIMESTAMP_FOOTER_HEIGHT 22                        /**< Timestamp footer height in pixels. */
#define SVG_TIMESTAMP_X 12                                    /**< Timestamp horizontal position. */
#define SVG_TIMESTAMP_BOTTOM_PADDING 4                        /**< Padding below the timestamp baseline. */
#define SVG_TIMESTAMP_COLOR "#555555"                         /**< Timestamp text color. */

#define EMPTY_SQUARE_CHAR '.' /**< Text representation of an empty square. */

/** @brief Write formatted text to a caller-owned stream. */
static bool output_printf(FILE *output, const char *format, ...)
{
    if (output == NULL)
        return false;

    va_list args;
    va_start(args, format);
    int result = vfprintf(output, format, args);
    va_end(args);
    return result >= 0;
}

/** @brief Write XML-escaped text to a caller-owned stream. */
static bool write_xml_escaped(FILE *output, const char *text)
{
    if (output == NULL || text == NULL)
        return false;

    for (const char *cursor = text; *cursor != '\0'; ++cursor)
    {
        const char *escaped = NULL;
        switch (*cursor)
        {
        case '&':
            escaped = "&amp;";
            break;
        case '<':
            escaped = "&lt;";
            break;
        case '>':
            escaped = "&gt;";
            break;
        case '"':
            escaped = "&quot;";
            break;
        case '\'':
            escaped = "&apos;";
            break;
        default:
            if (fputc((unsigned char)*cursor, output) == EOF)
                return false;
            continue;
        }
        if (fputs(escaped, output) == EOF)
            return false;
    }
    return true;
}

/** @brief Write a local-time SVG footer at the given vertical baseline. */
static bool write_svg_timestamp(FILE *output, int baseline)
{
    time_t now = time(NULL);
    struct tm local_time;
    if (now == (time_t)-1 || localtime_r(&now, &local_time) == NULL)
        return false;

    char timestamp[SVG_TIMESTAMP_BUFFER_SIZE];
    if (strftime(timestamp, sizeof(timestamp), SVG_TIMESTAMP_FORMAT,
                 &local_time) == 0)
        return false;

    return output_printf(output,
                         "<text x=\"%d\" y=\"%d\" font-family=\"monospace\" "
                         "font-size=\"%dpx\" fill=\"%s\">",
                         SVG_TIMESTAMP_X, baseline, SVG_TIMESTAMP_FONT_SIZE,
                         SVG_TIMESTAMP_COLOR) &&
           write_xml_escaped(output, timestamp) &&
           fputs("</text>\n", output) != EOF;
}

/** @brief Render a bitboard as an eight-rank text grid.
 * @param output Caller-owned stream; not closed.
 * @param bitmap Squares to mark.
 * @return True on success, false for a null stream or write failure.
 */
bool bitmap2text(FILE *output, uint64_t bitmap)
{
    if (output == NULL)
        return false;

    for (int rank = BOARD_DIMENSION - 1; rank >= 0; --rank)
    {
        if (fputc('1' + rank, output) == EOF || fputc(' ', output) == EOF)
            return false;
        for (int file = 0; file < BOARD_DIMENSION; ++file)
        {
            int square = rank * BOARD_DIMENSION + file;
            char cell = ((bitmap >> square) & UINT64_C(1)) ? 'X' : ' ';
            if (fputc(cell, output) == EOF)
                return false;
        }
        if (fputc('\n', output) == EOF)
            return false;
    }

    if (fputs("  ", output) == EOF)
        return false;
    for (int file = 0; file < BOARD_DIMENSION; ++file)
        if (fputc('A' + file, output) == EOF)
            return false;
    return fputc('\n', output) != EOF;
}

/** @brief Render one or more bitboards side by side as SVG.
 * @param output Caller-owned stream; not closed.
 * @param bitmaps Array of bitboards to render.
 * @param nbitmaps Positive number of entries in bitmaps and, if supplied, labels.
 * @param labels Optional array of optional null-terminated titles.
 * @return True on success, false for invalid input, dimension overflow, clock,
 * or write errors.
 */
bool bitmap2svg(FILE *output, const uint64_t *bitmaps, int nbitmaps,
                const char *const *labels)
{
    if (output == NULL || bitmaps == NULL || nbitmaps <= 0)
        return false;

    const int square_size = BITMAP_SVG_SQUARE_SIZE;
    int64_t board_size_wide = (int64_t)square_size * BOARD_DIMENSION;
    if (board_size_wide > INT_MAX)
        return false;
    int board_size = (int)board_size_wide;

    int margin = (int)((int64_t)square_size * BITMAP_SVG_MARGIN_PERCENT /
                       PERCENT_SCALE);
    int header = (int)((int64_t)square_size * BITMAP_SVG_HEADER_PERCENT /
                       PERCENT_SCALE);
    int gap = (int)((int64_t)square_size * BITMAP_SVG_GAP_PERCENT /
                    PERCENT_SCALE);
    int64_t cell_width_wide = (int64_t)board_size + margin;
    if (cell_width_wide > INT_MAX)
        return false;
    int cell_width = (int)cell_width_wide;

    int64_t base_width = (int64_t)nbitmaps * cell_width;
    if (base_width > INT_MAX)
        return false;
    int available_width = INT_MAX - (int)base_width;
    if (gap != 0 && (int64_t)(nbitmaps - 1) > available_width / gap)
        return false;
    int total_width = (int)(base_width + (int64_t)(nbitmaps - 1) * gap);
    int64_t content_height = (int64_t)header + board_size + margin;
    int64_t total_height_wide = content_height + SVG_TIMESTAMP_FOOTER_HEIGHT;
    if (total_height_wide > INT_MAX)
        return false;
    int total_height = (int)total_height_wide;

    int coord_font_size = (int)((int64_t)square_size *
                                BITMAP_SVG_COORD_FONT_PERCENT / PERCENT_SCALE);
    int title_font_size = (int)((int64_t)square_size *
                                BITMAP_SVG_TITLE_FONT_PERCENT / PERCENT_SCALE);
    int stroke_width = (int)((int64_t)square_size *
                             BITMAP_SVG_STROKE_PERCENT / PERCENT_SCALE);
    if (stroke_width < BITMAP_SVG_MIN_STROKE_WIDTH)
        stroke_width = BITMAP_SVG_MIN_STROKE_WIDTH;

    if (!output_printf(
            output,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" "
            "width=\"%d\" height=\"%d\">\n"
            "<style>\n"
            "  .coord { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
            "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: %d; "
            "fill: #333333; dominant-baseline: central; text-anchor: middle; }\n"
            "  .title { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
            "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: %d; "
            "fill: #1A1A1A; dominant-baseline: central; text-anchor: middle; }\n"
            "</style>\n",
            total_width, total_height, total_width, total_height,
            coord_font_size, BITMAP_SVG_COORD_FONT_WEIGHT,
            title_font_size, BITMAP_SVG_TITLE_FONT_WEIGHT))
        return false;

    for (int idx = 0; idx < nbitmaps; ++idx)
    {
        int origin_x = (int)((int64_t)idx * ((int64_t)cell_width + gap));
        int origin_y = header;

        if (labels != NULL && labels[idx] != NULL)
        {
            double title_x = origin_x + (board_size / 2.0);
            double title_y = header / 2.0;
            if (!output_printf(output,
                               "<text x=\"%.1f\" y=\"%.1f\" class=\"title\">",
                               title_x, title_y) ||
                !write_xml_escaped(output, labels[idx]) ||
                fputs("</text>\n", output) == EOF)
                return false;
        }

        for (int row = 0; row < BOARD_DIMENSION; ++row)
        {
            int rank = BOARD_DIMENSION - 1 - row;
            int y = origin_y + row * square_size;
            for (int col = 0; col < BOARD_DIMENSION; ++col)
            {
                int square = rank * BOARD_DIMENSION + col;
                int x = origin_x + col * square_size;
                const char *fill = ((row + col) % 2 == 0) ? "#F0F0F0" : "#525252";

                if (!output_printf(
                        output,
                        "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
                        "fill=\"%s\"/>\n",
                        x, y, square_size, square_size, fill))
                    return false;

                if ((bitmaps[idx] >> square) & UINT64_C(1))
                {
                    double center_x = x + (square_size / 2.0);
                    double center_y = y + (square_size / 2.0);
                    double radius = square_size * BITMAP_SVG_DOT_RADIUS_FACTOR;
                    if (!output_printf(
                            output,
                            "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\" "
                            "fill=\"#E63946\" stroke=\"#FFFFFF\" stroke-width=\"%d\"/>\n",
                            center_x, center_y, radius, stroke_width))
                        return false;
                }
            }
        }

        if (!output_printf(
                output,
                "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
                "fill=\"none\" stroke=\"#262626\" stroke-width=\"%d\"/>\n",
                origin_x, origin_y, board_size, board_size, SVG_BORDER_STROKE_WIDTH))
            return false;

        double rank_label_x = origin_x + board_size + (margin / 2.0);
        for (int row = 0; row < BOARD_DIMENSION; ++row)
        {
            char rank = (char)('8' - row);
            double label_y = origin_y + row * square_size + square_size / 2.0;
            if (!output_printf(output,
                               "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                               rank_label_x, label_y, rank))
                return false;
        }

        double file_label_y = origin_y + board_size + (margin / 2.0);
        for (int col = 0; col < BOARD_DIMENSION; ++col)
        {
            char file = (char)('A' + col);
            double label_x = origin_x + col * square_size + square_size / 2.0;
            if (!output_printf(output,
                               "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                               label_x, file_label_y, file))
                return false;
        }
    }

    return write_svg_timestamp(output,
                               total_height - SVG_TIMESTAMP_BOTTOM_PADDING) &&
           fputs("</svg>\n", output) != EOF;
}

/** @brief Render XML-escaped text and a timestamp in an SVG document.
 * @param output Caller-owned stream; not closed.
 * @param text Null-terminated text to display.
 * @return True on success, false for invalid input, dimension overflow, clock,
 * or write errors.
 */
bool text2svg(FILE *output, const char *text)
{
    if (output == NULL || text == NULL)
        return false;

    size_t length = strlen(text);
    if (length > (size_t)(INT_MAX - TEXT_SVG_MARGIN * 2) / TEXT_SVG_CHAR_WIDTH)
        return false;
    int content_width = (int)length * TEXT_SVG_CHAR_WIDTH;
    int width = content_width + TEXT_SVG_MARGIN * 2;
    if (width < TEXT_SVG_MIN_WIDTH)
        width = TEXT_SVG_MIN_WIDTH;
    int height = TEXT_SVG_MARGIN * 2 + TEXT_SVG_LINE_HEIGHT +
                 SVG_TIMESTAMP_FOOTER_HEIGHT;
    int baseline = TEXT_SVG_MARGIN + TEXT_SVG_FONT_SIZE;

    return output_printf(
               output,
               "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" "
               "width=\"%d\" height=\"%d\">\n"
               "<text x=\"%d\" y=\"%d\" font-family=\"monospace\" "
               "font-size=\"%dpx\">",
               width, height, width, height,
               TEXT_SVG_MARGIN, baseline, TEXT_SVG_FONT_SIZE) &&
           write_xml_escaped(output, text) &&
           fputs("</text>\n", output) != EOF &&
           write_svg_timestamp(output, height - SVG_TIMESTAMP_BOTTOM_PADDING) &&
           fputs("</svg>\n", output) != EOF;
}

/** @brief Render a position as a text chessboard.
 * @param output Caller-owned stream; not closed.
 * @param board Position to display; not modified.
 * @return True on success, false for invalid input or write errors.
 */
bool chessboard2text(FILE *output, const Board *board)
{
    if (output == NULL || board == NULL)
        return false;

    static const char piece_chars[] = "pnbrqk";
    for (int rank = BOARD_DIMENSION - 1; rank >= 0; --rank)
    {
        if (fputc('1' + rank, output) == EOF)
            return false;
        for (int file = 0; file < BOARD_DIMENSION; ++file)
        {
            side_t side;
            piece_t piece = get_piece(board, rank, file, &side);
            char cell = EMPTY_SQUARE_CHAR;
            if (piece != PIECE_NONE)
            {
                cell = piece_chars[piece];
                if (side == WHITE)
                    cell = (char)(cell - 'a' + 'A');
            }
            if (fputc(' ', output) == EOF || fputc(cell, output) == EOF)
                return false;
        }
        if (fputc('\n', output) == EOF)
            return false;
    }

    if (fputs("  ", output) == EOF)
        return false;
    for (int file = 0; file < BOARD_DIMENSION; ++file)
        if (!output_printf(output, " %c", 'a' + file))
            return false;
    return fputc('\n', output) != EOF;
}

/** @brief Render a position and side to move as an SVG chessboard.
 * @param output Caller-owned stream; not closed.
 * @param board Position to display; not modified.
 * @return True on success, false for invalid input, clock, or write errors.
 */
bool chessboard2svg(FILE *output, const Board *board)
{
    if (output == NULL || board == NULL)
        return false;

    const int square_size = BOARD_SVG_SQUARE_SIZE;
    const int margin = BOARD_SVG_MARGIN;
    const int status_height = BOARD_SVG_STATUS_HEIGHT;
    const int board_size = square_size * BOARD_DIMENSION;
    const int total_width = board_size + margin;
    const int content_height = board_size + margin + status_height;
    const int total_height = content_height + SVG_TIMESTAMP_FOOTER_HEIGHT;
    static const char *const piece_glyphs[PIECE_KING + 1] = {
        "&#9823;", "&#9822;", "&#9821;", "&#9820;", "&#9819;", "&#9818;"};

    if (!output_printf(
            output,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" "
            "width=\"%d\" height=\"%d\">\n"
            "<style>\n"
            "  .coord { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
            "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: %d; "
            "fill: #333333; dominant-baseline: central; text-anchor: middle; }\n"
            "  .piece { font-family: \"Segoe UI Symbol\", \"DejaVu Sans\", "
            "\"Noto Sans Symbols2\", \"Apple Symbols\", serif; font-size: %dpx; "
            "dominant-baseline: central; text-anchor: middle; paint-order: stroke fill; }\n"
            "  .white-piece { fill: #FFFFFF; stroke: #1A1A1A; stroke-width: %.1fpx; }\n"
            "  .black-piece { fill: #1A1A1A; stroke: #F5F5F5; stroke-width: %.1fpx; }\n"
            "  .status { font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", "
            "Roboto, Helvetica, Arial, sans-serif; font-size: %dpx; font-weight: %d; "
            "fill: #222222; dominant-baseline: central; }\n"
            "</style>\n",
            total_width, total_height, total_width, total_height,
            BOARD_SVG_COORD_FONT_SIZE, BOARD_SVG_FONT_WEIGHT,
            BOARD_SVG_PIECE_FONT_SIZE,
            BOARD_SVG_WHITE_PIECE_STROKE_WIDTH,
            BOARD_SVG_BLACK_PIECE_STROKE_WIDTH,
            BOARD_SVG_STATUS_FONT_SIZE, BOARD_SVG_FONT_WEIGHT))
        return false;

    for (int row = 0; row < BOARD_DIMENSION; ++row)
    {
        int rank = BOARD_DIMENSION - 1 - row;
        int y = row * square_size;
        for (int file = 0; file < BOARD_DIMENSION; ++file)
        {
            int square = rank * BOARD_DIMENSION + file;
            uint64_t square_mask = UINT64_C(1) << square;
            int x = file * square_size;
            const char *fill = ((row + file) % 2 == 0) ? "#F0F0F0" : "#525252";
            if (!output_printf(output,
                               "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
                               "fill=\"%s\"/>\n",
                               x, y, square_size, square_size, fill))
                return false;

            for (int color = 0; color < COLOR_COUNT; ++color)
            {
                for (piece_t piece = PIECE_PAWN; piece <= PIECE_KING; ++piece)
                {
                    if (board->pieces[color][piece] & square_mask)
                    {
                        double center_x = x + square_size / 2.0;
                        double center_y = y + square_size / 2.0 +
                                          BOARD_SVG_PIECE_BASELINE_OFFSET;
                        const char *class_name = color == WHITE ? "white-piece" : "black-piece";
                        if (!output_printf(
                                output,
                                "<text x=\"%.1f\" y=\"%.1f\" class=\"piece %s\">%s</text>\n",
                                center_x, center_y, class_name, piece_glyphs[piece]))
                            return false;
                    }
                }
            }
        }
    }

    if (!output_printf(output,
                       "<rect x=\"0\" y=\"0\" width=\"%d\" height=\"%d\" "
                       "fill=\"none\" stroke=\"#262626\" stroke-width=\"%d\"/>\n",
                       board_size, board_size, SVG_BORDER_STROKE_WIDTH))
        return false;

    double rank_label_x = board_size + margin / 2.0;
    for (int row = 0; row < BOARD_DIMENSION; ++row)
    {
        char rank = (char)('8' - row);
        double label_y = row * square_size + square_size / 2.0;
        if (!output_printf(output,
                           "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                           rank_label_x, label_y, rank))
            return false;
    }

    double file_label_y = board_size + margin / 2.0;
    for (int file = 0; file < BOARD_DIMENSION; ++file)
    {
        char file_label = (char)('A' + file);
        double label_x = file * square_size + square_size / 2.0;
        if (!output_printf(output,
                           "<text x=\"%.1f\" y=\"%.1f\" class=\"coord\">%c</text>\n",
                           label_x, file_label_y, file_label))
            return false;
    }

    int status_top = board_size + margin;
    double status_mid_y = status_top + status_height / 2.0;
    bool white_to_move = board->side_to_move == WHITE;
    const char *turn_label = white_to_move ? "White to move" : "Black to move";
    const char *indicator_fill = white_to_move ? "#FFFFFF" : "#1A1A1A";
    return output_printf(
               output,
               "<line x1=\"0\" y1=\"%d\" x2=\"%d\" y2=\"%d\" "
               "stroke=\"#D4D4D4\" stroke-width=\"%d\"/>\n"
               "<circle cx=\"%d\" cy=\"%.1f\" r=\"%d\" fill=\"%s\" "
               "stroke=\"#1A1A1A\" stroke-width=\"%.1f\"/>\n"
               "<text x=\"%d\" y=\"%.1f\" class=\"status\">Move %u &#8212; %s</text>\n",
               status_top, board_size, status_top, BOARD_SVG_STATUS_LINE_WIDTH,
               BOARD_SVG_STATUS_INDICATOR_X, status_mid_y,
               BOARD_SVG_STATUS_INDICATOR_RADIUS, indicator_fill,
               BOARD_SVG_STATUS_INDICATOR_STROKE_WIDTH,
               BOARD_SVG_STATUS_TEXT_X, status_mid_y,
               (unsigned)board->fullmove_number, turn_label) &&
           write_svg_timestamp(output,
                               total_height - SVG_TIMESTAMP_BOTTOM_PADDING) &&
           fputs("</svg>\n", output) != EOF;
}
