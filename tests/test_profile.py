import contextlib
import importlib.util
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location(
    "profile_summary", ROOT / "scripts/profile_summary.py")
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
    case "$line" in
        'go depth '*) echo 'bestmove e2e4' ;;
        quit) exit ;;
    esac
done
""")
            perf.chmod(0o755)
            engine.chmod(0o755)
            subprocess.run(["bash", str(ROOT / "scripts/record_profile.sh"),
                            str(perf), str(engine), str(path / "perf.data"), "1"],
                           check=True, capture_output=True, text=True)

    def test_report_sorts_percentages_and_links_resolved_lines(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            engine = root / "engine"
            engine.write_bytes(b"engine")
            revision = "a" * 40
            functions = ("# Samples: 100 of event 'cycles:u'\n"
                         " 2.00% |engine|[.] other\n"
                         " 60.00% |engine|[.] sliding_attacks\n")
            lines = (" 20.00% |engine|[.] sliding_attacks|bitmap.c:278\n"
                     " 0.50% |engine|[.] other|bitmap.c:300\n")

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

            with patch.object(summary, "ROOT", root), \
                 patch.object(summary, "run", side_effect=fake_run), \
                 patch.object(sys, "argv", ["profile_summary.py", "perf",
                                            "build/perf.data", str(engine), "7"]), \
                 contextlib.redirect_stdout(io.StringIO()):
                summary.main()
            report = (root / "benchmarks" /
                      f"{revision}-chessd-profile-summary.md").read_text()
            self.assertIn("[src/engine/bitmap.c:278](../src/engine/bitmap.c#L278)", report)
            self.assertIn("[src/engine/bitmap.c:300](../src/engine/bitmap.c#L300)", report)
            self.assertNotIn("| 0.50%", report)
            self.assertLess(report.index("60.00%"), report.index("2.00%"))
            self.assertIn("100 of event 'cycles:u'", report)
            self.assertIn("user-space cycles", report)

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

            with patch.object(summary, "ROOT", root), \
                 patch.object(summary, "run", side_effect=fake_run), \
                 patch.object(sys, "argv", ["profile_summary.py", "perf",
                                            "build/perf.data", "engine", "7"]):
                with self.assertRaisesRegex(ValueError, "no hotspot entries"):
                    summary.main()
            self.assertFalse((root / "benchmarks").exists())


if __name__ == "__main__":
    unittest.main()
