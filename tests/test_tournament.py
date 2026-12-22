import csv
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
with open(os.environ["ARGS_LOG"], "a") as output:
    output.write("--invocation--\\n" + "\\n".join(args) + "\\n")
if "st=invalid" in args:
    print("Invalid search time: invalid", file=sys.stderr)
    sys.exit(1)
names = [a[5:] for a in args if a.startswith("name=")]
print(f"Score of {names[0]} vs {names[1]}: {os.environ['SCORE']}")
print("Elo difference: 0.0 +/- 10.0, LOS: 50 %")
print("Finished match")
""")
        self.env = os.environ.copy()
        self.env.pop("SECONDS_PER_MOVE", None)
        self.env.pop("REFERENCE_ENGINE", None)
        for key in list(self.env):
            if key == "TUNING_PARAMETER" or key.startswith("TUNING_PARAMETER_"):
                del self.env[key]
        self.env.update(
            PATH=f"{self.repo}:{self.env['PATH']}",
            ROUNDS="2",
            TIMECONTROL="40/10",
            NODES="1500000",
            DEPTH="6",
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
        with (self.repo / "tournaments/results.csv").open(newline="") as output:
            row = next(csv.DictReader(output))
        self.assertEqual(row["time_control"], "40/10")
        self.assertEqual(row["engine_a_options"], "")
        self.assertEqual(row["engine_b_options"],
                         "option.UCI_LimitStrength=true option.UCI_Elo=1550")

    def test_tuning_arguments_and_legacy_results(self):
        csv_path = self.repo / "tournaments/results.csv"
        csv_path.write_text(
            "timestamp,tournament_type,engine_a,engine_b,relative_elo,elo_error,"
            "nodes,depth,time_control,wins,losses,draws\n"
            '"old","reference","a","b",0,1,,,"40/10",1,1,2\n'
        )
        self.env.update(TUNING_PARAMETER_0="20", TUNING_PARAMETER_2="-5")
        result = self.run_reference()
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text().splitlines()
        self.assertIn("arg=--p0=20", args)
        self.assertIn("arg=--p2=-5", args)
        self.assertLess(args.index("arg=--p2=-5"), args.index("name=stockfish-elo-1550"))
        with csv_path.open(newline="") as output:
            rows = list(csv.DictReader(output))
        self.assertEqual(len(rows), 2)
        self.assertEqual((rows[0]["timestamp"], rows[0]["engine_a_options"],
                          rows[0]["engine_b_options"]), ("old", "", ""))
        self.assertEqual(rows[1]["engine_a_options"], "arg=--p0=20 arg=--p2=-5")

    def test_invalid_tuning_environment_is_rejected(self):
        for name, value in (("TUNING_PARAMETER_10", "1"),
                            ("TUNING_PARAMETER_1", "1 2")):
            with self.subTest(name=name):
                self.env[name] = value
                result = self.run_reference()
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(name, result.stderr)
                self.env.pop(name)

    def test_bad_legacy_csv_is_not_rewritten(self):
        csv_path = self.repo / "tournaments/results.csv"
        original = (
            "timestamp,tournament_type,engine_a,engine_b,relative_elo,elo_error,"
            "nodes,depth,time_control,wins,losses,draws\n"
            "incomplete,row\n"
        )
        csv_path.write_text(original)
        result = self.run_reference()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot migrate", result.stderr)
        self.assertEqual(csv_path.read_text(), original)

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

    def test_reference_uses_fixed_time_when_set(self):
        self.env.update(SECONDS_PER_MOVE="2.5", TIMECONTROL="40/10")
        result = self.run_reference()
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text().splitlines()
        self.assertIn("st=2.5", args)
        self.assertNotIn("tc=40/10", args)
        with (self.repo / "tournaments/results.csv").open(newline="") as output:
            row = next(csv.DictReader(output))
        self.assertEqual(row["time_control"], "st=2.5")

    def test_empty_or_none_keeps_regular_time_control(self):
        for value in (None, "", "None"):
            with self.subTest(value=value):
                if value is None:
                    self.env.pop("SECONDS_PER_MOVE", None)
                else:
                    self.env["SECONDS_PER_MOVE"] = value
                result = self.run_reference()
                self.assertEqual(result.returncode, 0, result.stderr)
        invocations = (self.repo / "arguments").read_text().split("--invocation--\n")[1:]
        self.assertEqual(len(invocations), 3)
        for invocation in invocations:
            self.assertIn("tc=40/10", invocation.splitlines())
            self.assertFalse(any(arg.startswith("st=") for arg in invocation.splitlines()))

    def test_all_mode_keeps_node_and_depth_limits(self):
        (self.repo / "history").mkdir()
        self.executable("history/1-chessd", "#!/bin/sh\nexit 0\n")
        self.executable("history/2-chessd", "#!/bin/sh\nexit 0\n")
        self.env["SECONDS_PER_MOVE"] = "2"
        result = subprocess.run(
            ["bash", "scripts/run_tournament.sh", "all"], cwd=self.repo,
            env=self.env, text=True, capture_output=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        invocations = [
            item.splitlines()
            for item in (self.repo / "arguments").read_text().split("--invocation--\n")[1:]
        ]
        self.assertEqual(len(invocations), 3)
        self.assertIn("tc=inf", invocations[0])
        self.assertIn("nodes=1500000", invocations[0])
        self.assertIn("tc=inf", invocations[1])
        self.assertIn("depth=6", invocations[1])
        self.assertIn("st=2", invocations[2])
        self.assertFalse(any(arg.startswith("tc=") for arg in invocations[2]))
        with (self.repo / "tournaments/results.csv").open(newline="") as output:
            rows = list(csv.DictReader(output))
        self.assertEqual([row["time_control"] for row in rows], ["", "", "st=2"])
        self.assertTrue(all(row["engine_a_options"] == "option.OwnBook=false"
                            and row["engine_b_options"] == "option.OwnBook=false"
                            for row in rows))

    def test_make_reference_passes_fixed_time(self):
        result = subprocess.run(
            [shutil.which("make"), "-f", str(ROOT / "Makefile"),
             "reference", "SECONDS_PER_MOVE=2"],
            cwd=self.repo, env=self.env, text=True, capture_output=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text().splitlines()
        self.assertIn("st=2", args)
        self.assertNotIn("tc=40/10", args)

    def test_make_reference_passes_tuning_variables(self):
        result = subprocess.run(
            [shutil.which("make"), "-f", str(ROOT / "Makefile"),
             "reference", "TUNING_PARAMETER=20", "TUNING_PARAMETER_2=-5"],
            cwd=self.repo, env=self.env, text=True, capture_output=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text().splitlines()
        self.assertIn("arg=--p0=20", args)
        self.assertIn("arg=--p2=-5", args)

    def test_explicit_parameter_zero_overrides_shorthand(self):
        self.env.update(TUNING_PARAMETER="20", TUNING_PARAMETER_0="-5")
        result = self.run_reference()
        self.assertEqual(result.returncode, 0, result.stderr)
        args = (self.repo / "arguments").read_text().splitlines()
        self.assertIn("arg=--p0=-5", args)
        self.assertNotIn("arg=--p0=20", args)

    def test_invalid_fixed_time_failure_is_reported(self):
        self.env["SECONDS_PER_MOVE"] = "invalid"
        result = self.run_reference()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Invalid search time", result.stdout)
        self.assertIn("Cutechess failed", result.stderr)
        self.assertEqual(len((self.repo / "tournaments/results.csv").read_text().splitlines()), 1)


if __name__ == "__main__":
    unittest.main()
