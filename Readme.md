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

## UCI commands

Run `./chessd` and send commands on standard input. The engine implements the
following UCI commands:

```text
uci
isready
position startpos moves e2e4 e7e5
go depth 8
stop
ucinewgame
quit
```

| Command | Behavior |
| --- | --- |
| `uci` | Reports the engine name and author, then responds with `uciok`. |
| `isready` | Responds with `readyok`. |
| `position startpos [moves <move> ...]` | Sets the standard starting position and optionally applies UCI moves. |
| `position fen <FEN> [moves <move> ...]` | Sets a position from all six FEN fields and optionally applies UCI moves. Move legality is not checked. Invalid positions leave the current board unchanged. |
| `go [depth N] [nodes N] [movetime MS] [wtime MS] [btime MS] [winc MS] [binc MS]` | Starts a search in a worker thread. Side-to-move clock and increment values determine an approximate time budget when `movetime` is absent. |
| `stop` | Requests the active search to stop and waits for its worker. |
| `ucinewgame` | Stops any active search and resets the board to the starting position. |
| `setoption ...` | Accepted but currently ignored; no options are implemented. |
| `quit` | Stops any active search and exits. |

`go` numeric limits must be non-negative integers; `depth` must be positive.
Search-limit behavior is still under development.

ChessE also provides a non-standard `get` command for inspecting internal
board state:

| Command | Behavior |
| --- | --- |
| `get fen` | Prints the current position as FEN. |
| `get board` | Writes an SVG rendering of the board to `out.svg`. |
| `get bitmap [occupied]` or `get bitboard [occupied]` | Prints the white and black occupied bitboards in text form. `bitboard` is an alias for `bitmap`. |
| `get bitmap [occupied] --svg` or `get bitboard [occupied] --svg` | Writes an SVG visualization of the occupied bitboards to `out.svg`. Add `> <filename>` to choose another output file. |
| `get bitmap [occupied] > <filename>` or `get bitboard [occupied] > <filename>` | Writes the text bitboards to the named file instead of standard output. |

The bitmap name defaults to `occupied`; it is the only bitmap currently
available. These commands are intended for debugging and are not part of the
UCI protocol.

## Layout

```text
include/                 public board, evaluation, and search interfaces
src/engine/              board, legal move generation, evaluation, search
src/uci/                 UCI command handling, FEN/display conversions, and EPD book reader
tests/                   deterministic engine regression tests
```
