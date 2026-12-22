import re
import subprocess
import sys

CUT = "/cutechess/build/cutechess-cli"
OPENINGS = "./tournaments/UHO_4060_v4.epd"

def run_sprt(cand: int, base: int, rounds: int = 5000, elo1: float = 10.0) -> str:
    pgn = f"sprt_p0_{cand}_vs_{base}.pgn"
    cmd = [
        CUT,
        "-concurrency", "12",
        "-ratinginterval", "10",
        "-sprt", "elo0=0", f"elo1={elo1}", "alpha=0.05", "beta=0.05",
        "-engine", f"name=cand_{cand}", "cmd=./build/chessd", "proto=uci", f"arg=--p0={cand}",
        "-engine", f"name=base_{base}", "cmd=./build/chessd", "proto=uci", f"arg=--p0={base}",
        "-each", "proto=uci", "tc=0/30",
        "-srand", "2",
        "-openings", f"file={OPENINGS}", "format=epd", "order=random", "plies=20",
        "-games", "2", "-repeat",
        "-rounds", str(rounds),
        "-draw", "movenumber=40", "movecount=8", "score=10",
        "-resign", "movecount=3", "score=600", "twosided=true",
        "-pgnout", pgn, "min",
    ]
    result = "UNKNOWN"
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, bufsize=1) as proc:
        assert proc.stdout is not None
        for line in proc.stdout:
            print(line, end="", flush=True)
            if "SPRT:" in line:
                decision = re.search(r"\bH([01]) was accepted\b", line, re.IGNORECASE)
                if decision:
                    result = "WIN" if decision.group(1) == "1" else "LOSS"
        returncode = proc.wait()
    if returncode != 0:
        raise RuntimeError(f"Cute Chess exited with code {returncode}")
    return result

def main() -> int:
    best = 5
    candidates = [15, 10, 7, 4, 12, 6, 8, 9, 11, 13, 3]
    for p0 in candidates:
        print(f"Starting p0={p0} vs best={best}", flush=True)
        try:
            res = run_sprt(p0, best)
        except (OSError, RuntimeError) as error:
            print(f"Tuning failed: {error}", file=sys.stderr)
            return 1
        print(f"p0={p0} vs best={best} -> {res}", flush=True)
        if res == "UNKNOWN":
            print("SPRT was inconclusive; no parameter selected.", file=sys.stderr)
            return 1
        if res == "WIN":
            best = p0
    print(f"Selected p0={best}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
