#!/usr/bin/env python3
"""Generate a Markdown summary from a perf recording made by make profile."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import quote


ROOT = Path(__file__).resolve().parent.parent


def run(command):
    env = dict(os.environ, LC_ALL="C")
    return subprocess.run(
        command, cwd=ROOT, env=env, text=True, check=True, stdout=subprocess.PIPE
    ).stdout


def parse_report(output, columns):
    rows = []
    for line in output.splitlines():
        fields = [field.strip() for field in line.split("|")]
        if len(fields) < columns or not re.fullmatch(r"\d+(?:\.\d+)?%", fields[0]):
            continue
        rows.append((float(fields[0][:-1]), *fields[1:columns]))
    return sorted(rows, key=lambda row: row[0], reverse=True)


def source_link(location, tracked, output_dir):
    match = re.fullmatch(r"(.+):([1-9]\d*)", location)
    if not match:
        return "—"
    filename, line = match.groups()
    candidates = [
        path for path in tracked if path == filename or Path(path).name == filename
    ]
    if len(candidates) != 1:
        return "—"
    path = candidates[0]
    link = quote(os.path.relpath(ROOT / path, output_dir), safe="/")
    return f"[{path}:{line}]({link}#L{line})"


def clean(value):
    return value.replace("|", r"\|").replace("`", r"\`")


def main():
    if len(sys.argv) != 6:
        raise ValueError(
            "usage: profile_summary.py PERF PERF_DATA ENGINE DEPTH POSITIONS"
        )
    perf, data, engine, depth, positions = sys.argv[1:]
    if not re.fullmatch(r"[1-9]\d*", depth):
        raise ValueError("depth must be a positive integer")
    revision = run(["git", "rev-parse", "HEAD"]).strip()
    dirty = bool(
        run(
            [
                "git",
                "status",
                "--porcelain",
                "--",
                "src",
                "include",
                "Makefile",
                "scripts/record_profile.sh",
                "scripts/record_profile.py",
                "scripts/profile_summary.py",
                "scripts/run_benchmark.py",
                positions,
            ]
        )
    )
    output_dir = ROOT / "benchmarks"
    suffix = "-dirty" if dirty else ""
    output_path = output_dir / f"{revision}{suffix}-chessd-profile-summary.md"
    tracked = run(["git", "ls-files", "--", "src", "include"]).splitlines()
    common = [
        perf,
        "report",
        "--stdio",
        "--no-children",
        "--no-call-graph",
        "-i",
        data,
        "-t",
        "|",
    ]
    function_report = run(common + ["--percent-limit", "1", "--sort", "dso,symbol"])
    functions = parse_report(function_report, 3)
    lines = parse_report(
        run(common + ["--percent-limit", "0", "--sort", "dso,symbol,srcline"]), 4
    )
    if not functions:
        raise ValueError("perf report contains no hotspot entries at or above 1%")
    samples = re.search(r"^# Samples:\s*(.+)$", function_report, re.MULTILINE)
    binary_hash = hashlib.sha256(Path(engine).read_bytes()).hexdigest()
    positions_hash = hashlib.sha256(Path(positions).read_bytes()).hexdigest()

    text = [
        "# ChessE profile summary",
        "",
        f"- Git HEAD at recording: `{revision}`{' (source/build files modified)' if dirty else ''}",
        f"- Profiled executable: `{engine}` (SHA-256 `{binary_hash}`)",
        f"- Workload: all positions in `{positions}`, search depth {depth}",
        f"- Position suite SHA-256 at report generation: `{positions_hash}`",
        f"- Recording: `{data}`; user-space cycles, 999 Hz, frame-pointer call chains",
        f"- {samples.group(1).strip() if samples else 'Sample count not reported by perf'}",
        "",
        "Percentages are perf's self overhead, weighted by sampled cycles, across",
        "the full recording, so positions with more sampled cycles contribute more.",
        "Only entries of at least 1% are shown; startup,",
        "libraries, and unresolved symbols may be included. Source links refer",
        "to the working tree at report generation, not an immutable revision.",
        "",
        "## Functions",
        "",
        "| Self | Object | Function | Sampled source line |",
        "| ---: | --- | --- | --- |",
    ]
    for percent, obj, symbol in functions:
        source = next(
            (
                location
                for _, line_obj, line_symbol, location in lines
                if line_obj == obj
                and line_symbol == symbol
                and source_link(location, tracked, output_dir) != "—"
            ),
            None,
        )
        link = source_link(source, tracked, output_dir) if source else "—"
        text.append(f"| {percent:.2f}% | `{clean(obj)}` | `{clean(symbol)}` | {link} |")
    text.extend(
        [
            "",
            "## Sampled source lines",
            "",
            "| Self | Function | Source |",
            "| ---: | --- | --- |",
        ]
    )
    for percent, _, symbol, location in lines:
        if percent >= 1:
            text.append(
                f"| {percent:.2f}% | `{clean(symbol)}` | "
                f"{source_link(location, tracked, output_dir)} |"
            )
    if not lines or lines[0][0] < 1:
        text.append("| — | No source-line entries at or above 1% | — |")
    output_dir.mkdir(parents=True, exist_ok=True)
    output_path.write_text("\n".join(text) + "\n", encoding="utf-8")
    print(f"Wrote profile summary to {output_path}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"profile summary: {error}", file=sys.stderr)
        sys.exit(1)
