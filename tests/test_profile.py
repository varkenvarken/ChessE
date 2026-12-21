import contextlib
import hashlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location(
    "profile_summary", ROOT / "scripts/profile_summary.py"
)
summary = importlib.util.module_from_spec(spec)
spec.loader.exec_module(summary)


class ProfileTests(unittest.TestCase):
    def test_record_uses_user_only_samples_and_callchains(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            perf = path / "perf"
            perf.write_text("""#!/bin/bash
set -eu
[[ "$1" == record && "$2" == -e && "$3" == cycles:u &&
   "$4" == --all-user && "$5" == --user-callchains ]]
while [[ "$1" != -- ]]; do shift; done
shift
exec "$@"
""")
            engine = path / "engine"
            engine.write_text("""#!/bin/bash
while IFS= read -r line; do
    printf '%s\\n' "$line" >> "$PROFILE_COMMAND_LOG"
    case "$line" in
        uci) echo 'uciok' ;;
        isready) echo 'readyok' ;;
        'go depth '*) echo 'bestmove e2e4' ;;
        quit) exit ;;
    esac
done
""")
            positions = path / "positions.fen"
            positions.write_text("# suite\nopening|first fen\n\nendgame|second fen\n")
            log = path / "commands"
            perf.chmod(0o755)
            engine.chmod(0o755)
            subprocess.run(
                [
                    "bash",
                    str(ROOT / "scripts/record_profile.sh"),
                    str(perf),
                    str(engine),
                    str(path / "perf.data"),
                    "4",
                    str(positions),
                ],
                check=True,
                capture_output=True,
                text=True,
                env={**os.environ, "PROFILE_COMMAND_LOG": str(log)},
                timeout=10,
            )
            self.assertEqual(
                log.read_text().splitlines(),
                [
                    "uci",
                    "isready",
                    "position fen first fen",
                    "go depth 4",
                    "position fen second fen",
                    "go depth 4",
                    "quit",
                ],
            )

    def test_record_rejects_malformed_suite_before_launch(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            positions = path / "positions.fen"
            positions.write_text("not-a-phase|fen\n")
            result = subprocess.run(
                [
                    "bash",
                    str(ROOT / "scripts/record_profile.sh"),
                    str(path / "missing-perf"),
                    "engine",
                    str(path / "perf.data"),
                    "4",
                    str(positions),
                ],
                capture_output=True,
                text=True,
                timeout=10,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("expected phase|FEN", result.stderr)

    def test_record_fails_on_invalid_fen_and_incomplete_search(self):
        for output, expected in (
            ("info string invalid FEN", "FEN"),
            ("info string unable to start search thread", "start search"),
            ("", "bestmove"),
        ):
            with (
                self.subTest(output=output),
                tempfile.TemporaryDirectory() as directory,
            ):
                path = Path(directory)
                perf = path / "perf"
                perf.write_text(
                    '#!/bin/bash\nwhile [[ "$1" != -- ]]; do shift; done\nshift\nexec "$@"\n'
                )
                engine = path / "engine"
                engine.write_text("""#!/bin/bash
while IFS= read -r line; do
    case "$line" in
        uci) echo uciok ;;
        isready) echo readyok ;;
        'go depth '*) printf '%s\\n' "$PROFILE_ENGINE_OUTPUT"; exit ;;
    esac
done
""")
                positions = path / "positions.fen"
                positions.write_text("opening|bad fen\n")
                perf.chmod(0o755)
                engine.chmod(0o755)
                result = subprocess.run(
                    [
                        "bash",
                        str(ROOT / "scripts/record_profile.sh"),
                        str(perf),
                        str(engine),
                        str(path / "perf.data"),
                        "4",
                        str(positions),
                    ],
                    capture_output=True,
                    text=True,
                    timeout=10,
                    env={**os.environ, "PROFILE_ENGINE_OUTPUT": output},
                )
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(expected, result.stderr)

    def test_record_reports_perf_failure_after_search(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            perf = path / "perf"
            perf.write_text(
                '#!/bin/bash\nwhile [[ "$1" != -- ]]; do shift; done\nshift\n"$@"\nexit 42\n'
            )
            engine = path / "engine"
            engine.write_text("""#!/bin/bash
while IFS= read -r line; do
    case "$line" in
        uci) echo uciok ;;
        isready) echo readyok ;;
        'go depth '*) echo 'bestmove e2e4' ;;
        quit) exit ;;
    esac
done
""")
            positions = path / "positions.fen"
            positions.write_text("opening|fen\n")
            perf.chmod(0o755)
            engine.chmod(0o755)
            result = subprocess.run(
                [
                    "bash",
                    str(ROOT / "scripts/record_profile.sh"),
                    str(perf),
                    str(engine),
                    str(path / "perf.data"),
                    "4",
                    str(positions),
                ],
                capture_output=True,
                text=True,
                timeout=10,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("perf exited with status 42", result.stderr)

    def test_report_sorts_percentages_and_links_resolved_lines(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            engine = root / "engine"
            engine.write_bytes(b"engine")
            positions = root / "positions.fen"
            positions.write_text("opening|fen\n")
            revision = "a" * 40
            functions = (
                "# Samples: 100 of event 'cycles:u'\n"
                " 2.00% |engine|[.] other\n"
                " 60.00% |engine|[.] sliding_attacks\n"
            )
            lines = (
                " 20.00% |engine|[.] sliding_attacks|bitmap.c:278\n"
                " 0.50% |engine|[.] other|bitmap.c:300\n"
            )

            def fake_run(command):
                if command[:3] == ["git", "rev-parse", "HEAD"]:
                    return revision
                if command[:2] == ["git", "status"]:
                    return ""
                if command[:2] == ["git", "ls-files"]:
                    return "src/engine/bitmap.c\n"
                if command[-1] == "dso,symbol":
                    return functions
                if command[-1] == "dso,symbol,srcline":
                    return lines
                self.fail(f"unexpected command: {command}")

            with (
                patch.object(summary, "ROOT", root),
                patch.object(summary, "run", side_effect=fake_run),
                patch.object(
                    sys,
                    "argv",
                    [
                        "profile_summary.py",
                        "perf",
                        "build/perf.data",
                        str(engine),
                        "4",
                        str(positions),
                    ],
                ),
                contextlib.redirect_stdout(io.StringIO()),
            ):
                summary.main()
            report = (
                root / "benchmarks" / f"{revision}-chessd-profile-summary.md"
            ).read_text()
            self.assertIn(
                "[src/engine/bitmap.c:278](../src/engine/bitmap.c#L278)", report
            )
            self.assertIn(
                "[src/engine/bitmap.c:300](../src/engine/bitmap.c#L300)", report
            )
            self.assertNotIn("| 0.50%", report)
            self.assertLess(report.index("60.00%"), report.index("2.00%"))
            self.assertIn("100 of event 'cycles:u'", report)
            self.assertIn("user-space cycles", report)
            self.assertIn(f"all positions in `{positions}`, search depth 4", report)
            self.assertIn(hashlib.sha256(positions.read_bytes()).hexdigest(), report)
            self.assertIn("positions with more sampled cycles contribute more", report)

    def test_unresolved_and_ambiguous_source_lines_are_not_linked(self):
        tracked = ["src/engine/foo.c", "src/uci/foo.c"]
        self.assertEqual(summary.source_link("foo.c:3", tracked, ROOT), "—")
        self.assertEqual(summary.source_link(":0", tracked, ROOT), "—")

    def test_empty_profile_fails_instead_of_writing_an_empty_report(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)

            def fake_run(command):
                if command[:3] == ["git", "rev-parse", "HEAD"]:
                    return "a" * 40
                return ""

            with (
                patch.object(summary, "ROOT", root),
                patch.object(summary, "run", side_effect=fake_run),
                patch.object(
                    sys,
                    "argv",
                    [
                        "profile_summary.py",
                        "perf",
                        "build/perf.data",
                        "engine",
                        "4",
                        "positions.fen",
                    ],
                ),
            ):
                with self.assertRaisesRegex(ValueError, "no hotspot entries"):
                    summary.main()
            self.assertFalse((root / "benchmarks").exists())


if __name__ == "__main__":
    unittest.main()
