import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent


class TournamentTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.repo = Path(self.temporary.name)
        subprocess.run(["git", "init", "-q", str(self.repo)], check=True)
        (self.repo / "scripts").mkdir()
        (self.repo / "tournaments").mkdir()
        (self.repo / "build").mkdir()
        shutil.copy(ROOT / "scripts/run_tournament.sh", self.repo / "scripts")
        (self.repo / "tournaments/UHO_4060_v4.epd").write_text("test\n")
        self.engine = self.executable("build/chessd", "#!/bin/sh\nexit 0\n")
        self.stockfish = self.executable("stockfish", "#!/bin/sh\nexit 0\n")
        self.make = self.executable("make", "#!/bin/sh\nexit 0\n")
        self.cutechess = self.executable("cutechess", """#!/usr/bin/env python3
import os
import sys
args = sys.argv[1:]
open(os.environ["ARGS_LOG"], "w").write("\\n".join(args))
names = [a[5:] for a in args if a.startswith("name=")]
print(f"Score of {names[0]} vs {names[1]}: {os.environ['SCORE']}")
print("Elo difference: 0.0 +/- 10.0, LOS: 50 %")
print("Finished match")
""")
        self.env = os.environ.copy()
        self.env.update(
            PATH=f"{self.repo}:{self.env['PATH']}",
            ROUNDS="2",
            STOCKFISH=str(self.stockfish),
            CUTECHESS_CLI=str(self.cutechess),
            ARGS_LOG=str(self.repo / "arguments"),
            SCORE="2 - 1 - 1  [0.625] 4",
        )

    def executable(self, path, text):
        executable = self.repo / path
        executable.write_text(text)
        executable.chmod(0o755)
        return executable

    def run_reference(self):
        return subprocess.run(
            ["bash", "scripts/run_tournament.sh", "reference"], cwd=self.repo,
            env=self.env, text=True, capture_output=True,
        )

    def test_reference_defaults_to_current_engine_and_records_complete_match(self):
        result = self.run_reference()
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text()
        self.assertIn(f"cmd={self.engine}", args)
        self.assertNotIn("option.OwnBook", args)
        self.assertEqual(len((self.repo / "tournaments/results.csv").read_text().splitlines()), 2)

    def test_reference_can_select_an_archive(self):
        self.env["REFERENCE_ENGINE"] = str(self.stockfish)
        result = self.run_reference()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"cmd={self.stockfish}", (self.repo / "arguments").read_text())

    def test_incomplete_match_is_not_recorded(self):
        self.env["SCORE"] = "1 - 0 - 0  [1.000] 1"
        result = self.run_reference()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("incomplete match", result.stderr)
        self.assertEqual(len((self.repo / "tournaments/results.csv").read_text().splitlines()), 1)


if __name__ == "__main__":
    unittest.main()
