#!/usr/bin/env python3
import argparse
import csv
import ctypes
import os
import subprocess
import time
from datetime import datetime, timezone
from pathlib import Path


CSV_HEADER = [
    "timestamp",
    "commit hash",
    "depth",
    "cpu nps opening",
    "cpu nps middlegame",
    "cpu nps endgame",
    "cpu nps average",
]
PHASES = ("opening", "middlegame", "endgame")


def positive_int(value):
    try:
        number = int(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError("must be a positive integer") from exc
    if number < 1:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return number


def read_positions(path):
    positions = []
    with path.open(encoding="utf-8") as file:
        for line_number, line in enumerate(file, start=1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            phase, separator, fen = line.partition("|")
            phase = phase.strip()
            fen = fen.strip()
            if not separator or phase not in PHASES or not fen:
                raise ValueError(
                    f"{path}:{line_number}: expected phase|FEN for "
                    f"{', '.join(PHASES)}"
                )
            positions.append((phase, fen))
    if not positions:
        raise ValueError(f"{path}: no benchmark positions found")
    return positions


def send_command(engine, command):
    if engine.stdin is None:
        raise RuntimeError("engine stdin is unavailable")
    engine.stdin.write(command + "\n")
    engine.stdin.flush()


def read_line(engine):
    if engine.stdout is None:
        raise RuntimeError("engine stdout is unavailable")
    line = engine.stdout.readline()
    if not line:
        raise RuntimeError(f"engine exited unexpectedly (status {engine.poll()})")
    return line.strip()


def wait_for_response(engine, expected):
    while True:
        line = read_line(engine)
        if line == expected:
            return


def info_value(tokens, field):
    try:
        index = tokens.index(field)
        return int(tokens[index + 1])
    except (ValueError, IndexError):
        return None


def process_cpu_clock_id(pid):
    clock_id = ctypes.c_int()
    clock_getcpuclockid = ctypes.CDLL(None).clock_getcpuclockid
    clock_getcpuclockid.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
    clock_getcpuclockid.restype = ctypes.c_int
    error = clock_getcpuclockid(pid, ctypes.byref(clock_id))
    if error:
        raise OSError(error, f"cannot read engine CPU clock: {os.strerror(error)}")
    return clock_id.value


def search_position(engine, fen, depth):
    send_command(engine, f"position fen {fen}")
    clock_id = process_cpu_clock_id(engine.pid)
    started_ns = time.clock_gettime_ns(clock_id)
    send_command(engine, f"go depth {depth}")
    nodes = None
    while True:
        line = read_line(engine)
        if line.startswith("info string invalid fen"):
            raise RuntimeError(f"engine rejected FEN: {fen}")
        if line.startswith("info "):
            tokens = line.split()
            reported_nodes = info_value(tokens, "nodes")
            if reported_nodes is not None:
                nodes = reported_nodes
        elif line.startswith("bestmove "):
            elapsed_ns = time.clock_gettime_ns(clock_id) - started_ns
            if nodes is None:
                raise RuntimeError(f"engine returned no node count for FEN: {fen}")
            if elapsed_ns <= 0:
                raise RuntimeError(f"engine CPU time did not advance for FEN: {fen}")
            return nodes, elapsed_ns


def append_csv(path, row):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a+", newline="", encoding="utf-8") as file:
        file.seek(0)
        first_row = next(csv.reader(file), None)
        if first_row is not None and first_row != CSV_HEADER:
            raise ValueError(f"{path}: CSV header does not match expected columns")
        file.seek(0, 2)
        writer = csv.writer(file)
        if first_row is None:
            writer.writerow(CSV_HEADER)
        writer.writerow(row)


def run(args):
    positions = read_positions(args.positions)
    totals = {phase: [0, 0] for phase in PHASES}
    engine = subprocess.Popen(
        [str(args.engine)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        bufsize=1,
    )
    try:
        send_command(engine, "uci")
        wait_for_response(engine, "uciok")
        send_command(engine, "isready")
        wait_for_response(engine, "readyok")

        for index, (phase, fen) in enumerate(positions, start=1):
            nodes, elapsed_ns = search_position(engine, fen, args.depth)
            totals[phase][0] += nodes
            totals[phase][1] += elapsed_ns
            nps = nodes * 1_000_000_000 // elapsed_ns
            print(
                f"{index}/{len(positions)} {phase}: "
                f"nodes={nodes} cpu_ms={elapsed_ns / 1_000_000:.1f} cpu_nps={nps}"
            )
        send_command(engine, "quit")
        engine.stdin.close()
        status = engine.wait(timeout=10)
        if status != 0:
            raise RuntimeError(f"engine exited with status {status}")
    finally:
        if engine.poll() is None:
            engine.terminate()
            try:
                engine.wait(timeout=5)
            except subprocess.TimeoutExpired:
                engine.kill()
                engine.wait()
        if engine.stdin is not None and not engine.stdin.closed:
            engine.stdin.close()
        if engine.stdout is not None:
            engine.stdout.close()

    all_nodes = sum(values[0] for values in totals.values())
    all_elapsed_ns = sum(values[1] for values in totals.values())
    nps_by_phase = [
        totals[phase][0] * 1_000_000_000 // max(totals[phase][1], 1)
        for phase in PHASES
    ]
    nps_average = all_nodes * 1_000_000_000 // max(all_elapsed_ns, 1)
    commit_hash = subprocess.run(
        ["git", "rev-parse", "--short", "HEAD"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    timestamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    append_csv(
        args.csv,
        [timestamp, commit_hash, args.depth, *nps_by_phase, nps_average],
    )
    print(f"Appended depth-{args.depth} results to {args.csv}")


def main():
    parser = argparse.ArgumentParser(description="Benchmark ChessD over a FEN suite")
    parser.add_argument("--engine", type=Path, required=True)
    parser.add_argument("--positions", type=Path, required=True)
    parser.add_argument("--csv", type=Path, required=True)
    parser.add_argument("--depth", type=positive_int, default=7)
    args = parser.parse_args()
    try:
        run(args)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        parser.exit(1, f"benchmark: {exc}\n")


if __name__ == "__main__":
    main()
