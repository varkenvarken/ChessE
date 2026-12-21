#!/usr/bin/env python3
"""Record one perf session across a suite of fixed-depth UCI searches."""

import argparse
from pathlib import Path
import subprocess

from run_benchmark import positive_int, read_positions


def send(engine, command):
    engine.stdin.write(command + "\n")
    engine.stdin.flush()


def wait_for(engine, expected):
    for line in engine.stdout:
        line = line.rstrip("\r\n")
        print(line, flush=True)
        if line.startswith("info string invalid FEN") or line.startswith(
            "info error invalid position"
        ):
            raise RuntimeError(f"engine rejected FEN: {line}")
        if line in (
            "info string invalid go limit",
            "info string unable to start search thread",
        ):
            raise RuntimeError(f"engine could not start search: {line}")
        if line == expected or (
            expected == "bestmove" and line.startswith("bestmove ")
        ):
            return
    raise RuntimeError(f"engine exited without reporting {expected}")


def record(perf, engine_path, data, depth, positions_path):
    positions = read_positions(positions_path)
    engine = subprocess.Popen(
        [
            perf,
            "record",
            "-e",
            "cycles:u",
            "--all-user",
            "--user-callchains",
            "-F",
            "999",
            "--call-graph",
            "fp",
            "-o",
            data,
            "--",
            engine_path,
        ],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        bufsize=1,
    )
    try:
        send(engine, "uci")
        wait_for(engine, "uciok")
        send(engine, "isready")
        wait_for(engine, "readyok")
        for index, (phase, fen) in enumerate(positions, start=1):
            print(f"Profiling {index}/{len(positions)} {phase}", flush=True)
            send(engine, f"position fen {fen}")
            send(engine, f"go depth {depth}")
            wait_for(engine, "bestmove")
        send(engine, "quit")
        engine.stdin.close()
        status = engine.wait(timeout=10)
        if status:
            raise RuntimeError(f"perf exited with status {status}")
    finally:
        if engine.poll() is None:
            if not engine.stdin.closed:
                try:
                    send(engine, "quit")
                except (BrokenPipeError, OSError):
                    pass
            try:
                engine.wait(timeout=5)
            except subprocess.TimeoutExpired:
                engine.terminate()
                try:
                    engine.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    engine.kill()
                    engine.wait()
        if not engine.stdin.closed:
            try:
                engine.stdin.close()
            except BrokenPipeError:
                pass
        engine.stdout.close()
    print(f"Recorded perf data to {data}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("perf")
    parser.add_argument("engine")
    parser.add_argument("perf_data")
    parser.add_argument("depth", type=positive_int)
    parser.add_argument("positions", type=Path)
    args = parser.parse_args()
    try:
        record(args.perf, args.engine, args.perf_data, args.depth, args.positions)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"profile: {error}\n")


if __name__ == "__main__":
    main()
