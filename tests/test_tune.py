import contextlib
import importlib.util
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("tune", ROOT / "scripts/tune.py")
tune = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tune)


class TuneTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.cli = Path(self.temporary.name) / "cutechess-cli"
        self.cli.write_text("""#!/usr/bin/env python3
import os
import sys
args = sys.argv[1:]
start = args.index("-sprt")
if args[start + 1:start + 5] != [
    "elo0=0", "elo1=10.0", "alpha=0.05", "beta=0.05"
]:
    print("invalid SPRT arguments", file=sys.stderr)
    sys.exit(2)
first = args.index("-engine")
second = args.index("-engine", first + 1)
if "arg=--p0=15" not in args[first:second] or "arg=--p0=5" not in args[second:]:
    print("incorrect engine parameters", file=sys.stderr)
    sys.exit(2)
print(os.environ["TUNE_TEST_OUTPUT"], flush=True)
sys.exit(int(os.environ.get("TUNE_TEST_EXIT", "0")))
""")
        self.cli.chmod(0o755)

    def run_match(self, output, exit_code="0"):
        captured = io.StringIO()
        with patch.object(tune, "CUT", str(self.cli)), \
             patch.dict(os.environ, TUNE_TEST_OUTPUT=output, TUNE_TEST_EXIT=exit_code), \
             contextlib.redirect_stdout(captured):
            result = tune.run_sprt(15, 5, rounds=1)
        return result, captured.getvalue()

    def test_decisions_match_hypothesis_and_output_is_visible(self):
        for line, expected in (
            ("SPRT: llr 3, lbound -2.94, ubound 2.94 - H1 was accepted", "WIN"),
            ("SPRT: llr -3, lbound -2.94, ubound 2.94 - H0 was accepted", "LOSS"),
            ("SPRT: llr 0.1, lbound -2.94, ubound 2.94", "UNKNOWN"),
        ):
            with self.subTest(line=line):
                result, output = self.run_match(line)
                self.assertEqual(result, expected)
                self.assertIn(line, output)

    def test_failure_is_not_an_unknown_result(self):
        with self.assertRaisesRegex(RuntimeError, "exit.*3"):
            self.run_match("simulated Cute Chess failure", exit_code="3")

    def test_inconclusive_match_does_not_select_a_winner(self):
        output = io.StringIO()
        errors = io.StringIO()
        with patch.object(tune, "run_sprt", return_value="UNKNOWN") as match, \
             contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            result = tune.main()
        self.assertNotEqual(result, 0)
        self.assertEqual(match.call_count, 1)
        self.assertNotIn("Selected p0=", output.getvalue())
        self.assertIn("inconclusive", errors.getvalue())

    def test_only_h1_updates_the_best_parameter(self):
        output = io.StringIO()
        with patch.object(tune, "run_sprt", side_effect=["WIN", "LOSS"] + ["LOSS"] * 7) as match, \
             contextlib.redirect_stdout(output):
            result = tune.main()
        self.assertEqual(result, 0)
        self.assertEqual(match.call_args_list[0].args, (15, 5))
        self.assertEqual(match.call_args_list[1].args, (10, 15))
        self.assertEqual(match.call_args_list[2].args, (7, 15))
        self.assertIn("Selected p0=15", output.getvalue())


if __name__ == "__main__":
    unittest.main()
