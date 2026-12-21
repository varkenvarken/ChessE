import csv
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "scripts/analyze.py"


class AnalyzeTests(unittest.TestCase):
    def run_analysis(self, pgn):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "games.pgn"
            path.write_text(pgn, encoding="utf-8")
            return subprocess.run(
                [sys.executable, str(SCRIPT), str(path)],
                text=True,
                capture_output=True,
                check=False,
            )

    def test_summary_classifies_endings_and_escapes_names(self):
        result = self.run_analysis("""[White "Engine, A"]
[Black "Engine B"]
[Result "0-1"]
[GameDuration "00:01:02"]
[PlyCount "100"]

1. f3 e5 2. g4 Qh4# 0-1

[White "Engine B"]
[Black "Engine, A"]
[Result "1/2-1/2"]
[SetUp "1"]
[FEN "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"]
[GameDuration "00:00:10"]

1/2-1/2

[White "Engine, A"]
[Black "Engine B"]
[Result "1-0"]
[Termination "adjudication"]

1. e4 1-0

[White "Engine B"]
[Black "Engine, A"]
[Result "0-1"]
[Termination "time forfeit"]
[GameDuration "01:00:00.5"]

0-1

[White "Engine, A"]
[Black "Engine B"]
[Result "1/2-1/2"]

1. d4 {Draw by 3-fold repetition} 1/2-1/2

[White "Engine, A"]
[Black "Engine B"]
[Result "*"]

1. e4 *
""")
        self.assertEqual(result.returncode, 0, result.stderr)
        rows = {row["name"]: row for row in csv.DictReader(io.StringIO(result.stdout))}
        self.assertEqual(set(rows), {"Engine, A", "Engine B"})
        first = rows["Engine, A"]
        second = rows["Engine B"]
        self.assertEqual(
            [first[key] for key in ("games", "wins", "losses", "draws", "unfinished")],
            ["6", "2", "1", "2", "1"],
        )
        self.assertEqual(
            [second[key] for key in ("wins", "losses", "draws", "unfinished")],
            ["1", "2", "2", "1"],
        )
        self.assertEqual(
            [first[key] for key in ("adjudication", "mate", "pat", "time", "other")],
            ["1", "1", "1", "1", "2"],
        )
        self.assertEqual(
            [first[key] for key in ("ply min", "ply max", "ply mean")],
            ["0", "4", "1.17"],
        )
        self.assertEqual(
            [
                first[key]
                for key in (
                    "duration count",
                    "duration min seconds",
                    "duration max seconds",
                    "duration mean seconds",
                )
            ],
            ["3", "10.00", "3600.50", "1224.17"],
        )

    def test_same_engine_on_both_sides_is_counted_twice(self):
        result = self.run_analysis("""[White "Same"]
[Black "Same"]
[Result "1-0"]

1. e4 1-0
""")
        self.assertEqual(result.returncode, 0, result.stderr)
        row = next(csv.DictReader(io.StringIO(result.stdout)))
        self.assertEqual((row["games"], row["wins"], row["losses"]), ("2", "1", "1"))
        self.assertEqual(row["duration count"], "0")
        self.assertEqual(row["duration mean seconds"], "")

    def test_invalid_duration_is_reported_without_csv(self):
        result = self.run_analysis("""[White "A"]
[Black "B"]
[Result "1-0"]
[GameDuration "00:70:10"]

1. e4 1-0
""")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("GameDuration", result.stderr)
        self.assertEqual(result.stdout, "")

    def test_invalid_moves_are_reported_without_csv(self):
        result = self.run_analysis("""[White "A"]
[Black "B"]
[Result "1-0"]

1. e4 e5 2. Ke2 Ke7 3. Ke8 1-0
""")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("game 1", result.stderr)
        self.assertEqual(result.stdout, "")


if __name__ == "__main__":
    unittest.main()
