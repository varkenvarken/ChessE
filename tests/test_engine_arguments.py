import re
import subprocess
import unittest
from pathlib import Path


ENGINE = Path(__file__).resolve().parent.parent / "build/chessd"


class EngineArgumentTests(unittest.TestCase):
    def run_engine(self, *args, input="uci\nisready\nquit\n"):
        return subprocess.run([str(ENGINE), *args], input=input, text=True,
                              capture_output=True, timeout=10)

    def test_valid_parameters_preserve_uci(self):
        result = self.run_engine("--p0=20", "--p1=10", "--p2=-5",
                                 "--p9=2147483647")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("uciok\n", result.stdout)
        self.assertIn("readyok\n", result.stdout)

    def test_invalid_parameters_are_rejected(self):
        for arg in ("--p10=1", "--p01=1", "--p0=", "--p0=1x",
                    "--p0=2147483648", "--p0=-2147483649", "--other"):
            with self.subTest(arg=arg):
                result = self.run_engine(arg)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(arg, result.stderr)

    def test_parameter_changes_search_score(self):
        def score(*parameters):
            process = subprocess.Popen(
                [str(ENGINE), *(f"--p0={parameter}" for parameter in parameters)],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            )
            try:
                process.stdin.write("position startpos moves e2e4\ngo depth 1\n")
                process.stdin.flush()
                info = ""
                while True:
                    line = process.stdout.readline()
                    if not line:
                        self.fail("engine exited before bestmove")
                    if line.startswith("info depth 1 "):
                        info = line
                    if line.startswith("bestmove "):
                        break
                process.stdin.write("quit\n")
                process.stdin.flush()
                self.assertEqual(process.wait(timeout=10), 0)
                match = re.search(r"\bscore cp (-?\d+)\b", info)
                self.assertIsNotNone(match, info)
                return int(match.group(1))
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()
                process.stdin.close()
                process.stdout.close()
                process.stderr.close()

        self.assertNotEqual(score(0), score(20))
        self.assertEqual(score(0, 20), score(20))


if __name__ == "__main__":
    unittest.main()
