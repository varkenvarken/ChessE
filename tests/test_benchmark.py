import importlib.util
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location(
    "run_benchmark", ROOT / "scripts/run_benchmark.py")
benchmark = importlib.util.module_from_spec(spec)
spec.loader.exec_module(benchmark)


class BenchmarkTimingTests(unittest.TestCase):
    def test_search_measures_engine_cpu_clock(self):
        engine = subprocess.Popen(
            [sys.executable, "-u", "-c", """
import sys
import time
for line in sys.stdin:
    if line.startswith("go "):
        time.sleep(0.3)
        end = time.process_time() + 0.02
        while time.process_time() < end:
            pass
        print("info depth 1 nodes 123")
        print("bestmove e2e4")
    elif line.strip() == "quit":
        break
"""],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
        )
        try:
            start = time.monotonic_ns()
            nodes, cpu_ns = benchmark.search_position(engine, "test fen", 1)
            wall_ns = time.monotonic_ns() - start
            self.assertEqual(nodes, 123)
            self.assertGreaterEqual(cpu_ns, 15_000_000)
            self.assertGreater(wall_ns - cpu_ns, 200_000_000)
        finally:
            engine.communicate("quit\n", timeout=5)

    def test_zero_cpu_interval_is_reported(self):
        class Engine:
            pid = 123
            stdin = io.StringIO()
            stdout = io.StringIO("info nodes 1\nbestmove e2e4\n")

        with patch.object(benchmark, "process_cpu_clock_id", return_value=7), \
             patch.object(benchmark.time, "clock_gettime_ns", return_value=100):
            with self.assertRaisesRegex(RuntimeError, "CPU time"):
                benchmark.search_position(Engine(), "test fen", 1)

    def test_existing_wall_clock_csv_is_not_mixed_with_cpu_results(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "old.csv"
            original = ("timestamp,commit hash,depth,nps opening,nps middlegame,"
                        "nps endgame,nps average\n")
            path.write_text(original)
            with self.assertRaisesRegex(ValueError, "header"):
                benchmark.append_csv(path, ["new"])
            self.assertEqual(path.read_text(), original)


if __name__ == "__main__":
    unittest.main()
