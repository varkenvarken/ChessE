import ctypes
import importlib.util
import os
from pathlib import Path
import random
import shlex
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "scripts" / "piece_square_values.py"
spec = importlib.util.spec_from_file_location("piece_square_values", SCRIPT)
piece_square_values = importlib.util.module_from_spec(spec)
spec.loader.exec_module(piece_square_values)
TABLES = (
    piece_square_values.pawn,
    piece_square_values.knight,
    piece_square_values.bishop,
    piece_square_values.rooks,
    piece_square_values.queen,
    piece_square_values.king_middlegame,
)


class PieceSquareValuesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temporary.cleanup)
        directory = Path(cls.temporary.name)
        harness = directory / "harness.c"
        harness.write_text(
            """#include "eval.h"
#include "bitmap.h"

int evaluate(int side, const uint64_t *white, const uint64_t *black)
{
    Board board = {0};
    board.side_to_move = (side_t)side;
    for (int piece = PIECE_PAWN; piece <= PIECE_KING; ++piece) {
        board.pieces[WHITE][piece] = white[piece];
        board.pieces[BLACK][piece] = black[piece];
    }
    return piece_square_values(&board);
}

int evaluate_endgame_king(int side, uint64_t occupied)
{
    int total = 0;
    for (int i = 0; i < KING_ENDGAME_UNIQUE_PS_VALUES; ++i)
        total += king_endgame_ps_values[i] *
                 count(king_endgame_piece_square_tables[side][i] & occupied);
    return total;
}
""",
            encoding="utf-8",
        )
        library = directory / "harness.so"
        compiler = shlex.split(os.environ.get("CC", "cc"))
        subprocess.run(
            compiler + [
                "-std=c23", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
                "-O2", "-fPIC", "-shared", "-I", str(ROOT / "include"),
                str(ROOT / "src" / "engine" / "eval.c"), str(harness),
                "-o", str(library),
            ],
            check=True,
        )
        cls.library = ctypes.CDLL(str(library))
        bits = ctypes.POINTER(ctypes.c_uint64)
        cls.library.evaluate.argtypes = [ctypes.c_int, bits, bits]
        cls.library.evaluate.restype = ctypes.c_int
        cls.library.evaluate_endgame_king.argtypes = [ctypes.c_int, ctypes.c_uint64]
        cls.library.evaluate_endgame_king.restype = ctypes.c_int

    @staticmethod
    def expected(table, side, occupied):
        return sum(
            table[7 - square // 8 if side == 0 else square // 8][square % 8]
            for square in range(64)
            if occupied & (1 << square)
        )

    def test_each_square_and_side_to_move(self):
        array = ctypes.c_uint64 * 6
        for piece, table in enumerate(TABLES):
            for color in (0, 1):
                for square in range(64):
                    boards = [array(), array()]
                    boards[color][piece] = 1 << square
                    expected = self.expected(table, color, 1 << square)
                    for side in (0, 1):
                        with self.subTest(piece=piece, color=color, square=square, side=side):
                            self.assertEqual(
                                self.library.evaluate(side, *boards),
                                expected if side == color else -expected,
                            )

    def test_mixed_positions_and_both_sides(self):
        rng = random.Random(0xC0FFEE)
        array = ctypes.c_uint64 * 6
        for _ in range(100):
            boards = [array(*(rng.getrandbits(64) for _ in TABLES)) for _ in range(2)]
            expected = sum(
                self.expected(table, 0, boards[0][piece])
                - self.expected(table, 1, boards[1][piece])
                for piece, table in enumerate(TABLES)
            )
            self.assertEqual(self.library.evaluate(0, *boards), expected)
            self.assertEqual(self.library.evaluate(1, *boards), -expected)

    def test_endgame_king_table(self):
        for side in (0, 1):
            for square in range(64):
                occupied = 1 << square
                self.assertEqual(
                    self.library.evaluate_endgame_king(side, occupied),
                    self.expected(piece_square_values.king_endgame, side, occupied),
                )

    def test_generated_sections_match_checked_in_code(self):
        for option, path in (("--header", ROOT / "include" / "eval.h"),
                             ("--source", ROOT / "src" / "engine" / "eval.c")):
            generated = subprocess.check_output(
                [sys.executable, str(SCRIPT), option], text=True
            )
            self.assertIn(generated.strip(), path.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
