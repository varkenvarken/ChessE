# ChessE

[![Tests](https://github.com/varkenvarken/ChessE/actions/workflows/coverage.yml/badge.svg)](https://github.com/varkenvarken/ChessD/actions/workflows/coverage.yml)
![Coverage](https://img.shields.io/badge/coverage-86%25-brightgreen)

ChessE is a C11 UCI chess engine for 64-bit Linux heavily focused on bitmap manipulation. 

The source separates the board/search core (`src/engine/`) from the protocol and opening-book I/O
(`src/uci/`). Squares use rank-major indexing: `a1` is bit/square 0 and `h8` is 63.

## Build and tests

```sh
make
make test
make coverage
```

The executable is `./chessd`. Build with GCC or Clang using the repository's
C11 warning flags. `make coverage` records line coverage for the engine and
runs the same engine and UCI smoke tests. `make clean` removes generated
binaries and coverage artifacts.

To profile a fixed-depth start-position search with Linux `perf`, run
`make profile`. This builds an optimized, symbolized executable with frame
pointers and records samples in `build/perf.data`; inspect them with
`perf report -i build/perf.data`. Set `PROFILE_DEPTH` or `PERF_DATA` to
override the defaults.

Run the position-suite throughput benchmark with `make benchmark`. It searches
each position in `scripts/benchmark_postions.fen` to depth 7 by default and
appends the per-phase and overall nodes-per-second results to
`benchmarks/benchmarks.csv`. Override the depth with `BENCHMARK_DEPTH`.

## UCI

Run `./chessd` and send standard UCI commands, for example:

```text
uci
isready
position startpos moves e2e4 e7e5
go depth 8
stop
quit
```

Supported search limits include `depth`, `nodes`, `movetime`, and side-to-move
clock/increment fields. Search executes in a worker thread so `stop` is handled
while a search is running.

## Layout

```text
include/                 public board, evaluation, and search interfaces
src/engine/              board, legal move generation, evaluation, search
src/uci/                 UCI server and EPD book reader
tests/                   deterministic engine regression tests
```
