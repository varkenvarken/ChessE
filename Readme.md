<img src="ChessE-logo.svg">

# ChessE

[![Tests](https://github.com/varkenvarken/ChessE/actions/workflows/coverage.yml/badge.svg)](https://github.com/varkenvarken/ChessD/actions/workflows/coverage.yml)
![Coverage](https://img.shields.io/badge/coverage-92%25-brightgreen)

ChessE is a C23 UCI chess engine for 64-bit Linux heavily focused on bitmap manipulation. 

The source separates the board/search core (`src/engine/`) from the protocol and opening-book I/O
(`src/uci/`). Squares use rank-major indexing: `a1` is bit/square 0 and `h8` is 63.

## Project

the project is different than my previous projects because I do a lot of the work myself. I do use an AI to analyze problems and to help me with fixing bugs but the idea is to develop the core functionality myself. 

The core mechanics of the engine are copied from my previous project [ChessD](https://github.com/varkenvarken/ChessD) and includes things like the negamax algorithm and the uci protocol, but my focus is on the following:

- [x] (legal) move generation
      done. mostly my own work but used an LLM to review and text. I also used an LLM to generate the 'magic' sliding attacks tables because that is a lot of work and laborious to test.
- [x] make/undo move
      done. All my own work but an LLM is being used to analyze performance (or rather, I used it to create a script that creates a summary of performance data in one to: `make profile` is now a one step option to identify hotspots. further analysis with the help of an LLM suggested a lot of possible speed improvements, which were implemented step by step, resulting in an order of magnitude nodes per second visited.
- [ ] evaluate (both board analysis and move ordering)
      that's where my actual interest lies, so I'll probably will use an LLM to implement iterative deepening, but initially based on very naive move ordering. I might ask it to assist with hashing and transposition tables too, so I can focus on mover order and position analysis.

Because everything is bitboard based, compiling for/on a modern architecture (explicit, or with -march=native) should turn c23 bit manipulation intrinsics into efficient native 64 bit oriented operations.

Slider attack lookups require x86-64 BMI2. The default `-march=native` enables
BMI2 when the build CPU supports it; if overriding `CFLAGS`, select a BMI2
target (for example `-mbmi2`). The executable must run on a BMI2-capable CPU.
GCC or Clang initializes the lookup tables before `main` and search threads
start; there is no per-lookup initialization or locking.

Legal-move filtering tests king safety using hypothetical post-move occupancy
without making and undoing each candidate. Explored moves still use the normal
board snapshot; their occupancy maps are updated incrementally and their
attack maps are rebuilt. Board setup through `set_piece` must be followed by
`recompute_derived_state` before `make_move`.

The [project website](docs/index.html) introduces the architecture, search
algorithm, and recorded benchmark results. Its copy of the logo is kept in
`docs/` so the site can be hosted independently; update it if the root logo
changes.

## Build and tests

```sh
make
make test
make coverage
make docs
```

`make docs` uses Doxygen to generate the engine and UCI source reference in
`docs/code/index.html`. Doxygen is installed in the dev container; install it
separately when building documentation outside the container. Generated HTML
uses the site theme and footer defined in `docs/chesse-doxygen.css` and
`docs/doxygen-footer.html`.

The dev container includes Python Playwright and Chromium for browser-based
documentation checks. After changing the container configuration, rebuild the
container to install them. To check the installation from the repository root:

```sh
python3 - <<'PY'
from pathlib import Path
from playwright.sync_api import sync_playwright

with sync_playwright() as playwright:
    browser = playwright.chromium.launch()
    page = browser.new_page()
    page.goto(Path("docs/index.html").resolve().as_uri())
    print(page.title())
    browser.close()
PY
```

To enable the repository's Git hooks in a clone, run
`git config core.hooksPath .githooks`. The post-commit hook archives
`build/chessd` under `history/` only when the commit modifies it and its
modification time is newer than the latest archived engine.

The executable is `./chessd`. Build with GCC or Clang using the repository's
C11 warning flags and the GNU Readline development library (`libreadline-dev`
on Ubuntu). `make coverage` records line coverage from the engine, UCI
protocol and perft command tests, and a UCI smoke test. Coverage counts
are reset before each run to avoid mixing stale or incompatible data.
`make clean` removes generated binaries and coverage artifacts.
Normal engine and engine-test builds track header dependencies for incremental
rebuilds. Targets that use search also link the shared UCI options definition.

Evaluation weights can be supplied at startup as `--p0=20 --p1=-5`, with
zero-based indices `0` through `9` and signed integer values. Unspecified
weights retain their defaults, and repeated indices use the last value.
Invalid arguments cause an error and a nonzero exit. Parameter 0 weights
mobility (default 10); parameters 1 through 9 are currently unused. To keep
tuned evaluations separate from mate scores, evaluation is limited to
-29900 through 29900 centipawns.

To profile fixed-depth searches across every position in
`scripts/benchmark_positions.fen` with Linux `perf`, run `make profile`.
It searches the positions sequentially in one recording and reports progress.
This builds an optimized, symbolized executable with frame pointers and records
**user-space cycles and user call chains only** in
`build/perf.data`; it does not collect kernel-call samples or kernel call
chains. A summary of function and source-line self overhead is written to
`benchmarks/<commit-hash>[-dirty]-chessd-profile-summary.md`. The report
includes the executable and position-suite SHA-256 hashes and links to the
current source tree. Percentages describe the combined sampled searches, not
perft or a speed benchmark; positions consuming more sampled cycles contribute
more to the aggregate. The suite hash is taken when generating the report.
Inspect the recording with `perf report -i build/perf.data`. Set
`PROFILE_DEPTH`, `PERF_DATA`, or `BENCHMARK_POSITIONS` to override the defaults.
Recording requires
permission to use perf's user-space hardware cycle event; permission failures
are reported rather than silently switching events.

Run the position-suite throughput benchmark with `make benchmark`. It searches
each position in `scripts/benchmark_positions.fen` to depth 7 by default.
Per-phase and overall nodes per second use the engine process's user plus
kernel CPU time, measured from just before `go` until `bestmove`; this can
include engine command-handling overhead and CPU time from all engine threads.
Results are appended to `benchmarks/benchmarks-cpu.csv`, separate from older
wall-clock results; an existing CSV with the old header is rejected rather than
mixing metrics. Override the depth with `BENCHMARK_DEPTH` and the output path
with `BENCHMARK_CSV`. UCI search time limits still use wall-clock time.

## UCI commands

Run `./chessd` and send commands on standard input. In an interactive terminal,
use the up and down arrow keys to navigate command history. History is loaded
from `./.uci_history` in the working directory and new commands are appended
on normal exit. File errors are reported as `info string` messages. Piped UCI
input neither reads nor writes history.

The engine implements the following UCI commands:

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
| `uci` | Reports the engine name, author, and options, then responds with `uciok`. |
| `isready` | Responds with `readyok`. |
| `position startpos [moves <move> ...]` | Sets the standard starting position and optionally applies legal UCI moves. Invalid moves leave the current board unchanged. |
| `position fen <FEN> [moves <move> ...]` | Sets a position from all six FEN fields and optionally applies legal UCI moves. Invalid positions or moves leave the current board unchanged. |
| `go [depth N] [nodes N] [movetime MS] [wtime MS] [btime MS] [winc MS] [binc MS]` | Starts a search in a worker thread. Side-to-move clock and increment values determine an approximate time budget when `movetime` is absent. |
| `stop` | Requests the active search to stop and waits for its worker. |
| `ucinewgame` | Stops any active search and resets the board to the starting position. |
| `setoption name OwnBook value true\|false` | Enables or disables the opening book; disabled by default. |
| `setoption name BookFile value <path>` | Loads a ZIP containing a Polyglot book into memory. Use `<empty>` to unload it. |
| `quit` | Stops any active search and exits. |

`go` numeric limits must be non-negative integers; `depth` must be positive.
Search-limit behavior is still under development.

For example, select the supplied book with:

```text
setoption name BookFile value src/uci/opening-books/gm2600.zip
setoption name OwnBook value true
position startpos
go depth 8
```

`unzip` must be available on `PATH`; the dev container installs it. The ZIP
should contain a single Polyglot binary book, with sorted keys and an
uncompressed size of at most 64 MiB. Book paths may contain spaces. A failed
load reports an `info string` and leaves the previously loaded book intact.
Book moves are selected randomly according to positive Polyglot weights, after
checking legality. The engine considers them through ply six, using the FEN
fullmove number and side to move to determine the ply. It reports a selected
move as `info string book move <move>` followed by `bestmove <move>`; on a
miss, when disabled, or after ply six, it searches normally.

### Reference tournaments

`./scripts/run_tournament.sh reference` builds the current `build/chessd`
and plays it against Stockfish. Set `ROUNDS`, `TIMECONTROL`, `REFERENCE_ELO`,
`STOCKFISH`, and `CUTECHESS_CLI` to configure the match. Each round plays
two games. Set `SECONDS_PER_MOVE` to a positive number (including fractional
seconds) to use Cute Chess's fixed `st` limit instead of `TIMECONTROL`, for
example `make reference SECONDS_PER_MOVE=2`. An unset, empty, or `None` value
uses `TIMECONTROL`. Fixed-time runs record `st=<seconds>` in the results CSV;
node- and depth-limited tournaments are unaffected. To test a particular
historical executable instead, set
`REFERENCE_ENGINE` to its path. Archived executables are not updated by a
source fix.

Pass evaluation weights to engine A with environment variables such as
`TUNING_PARAMETER_0=20 TUNING_PARAMETER_2=-5`; `make reference
TUNING_PARAMETER=20` is shorthand for parameter 0. `TUNING_PARAMETER_0`
takes precedence over the shorthand, and defaults to 10 for `make reference`.
The engine must support the corresponding `--pN=VALUE` arguments, including
when selecting an archive. Results in `tournaments/results.csv` include the
exact Cute Chess engine-specific options and arguments in `engine_a_options`
and `engine_b_options`. Older CSV rows are migrated with empty option fields
because their options are unknown.

Cutechess stops a match by default if an engine disconnects. The script retains
the PGN but returns an error and does not append a result row when fewer than
the requested games finish.

Run `python3 scripts/tune.py` from the repository root to compare `p0` values
using Cute Chess SPRT self-play. Build `build/chessd` first with `make`; the
script uses the same opening suite and writes a PGN for each comparison in the
working directory. It streams Cute Chess output and stops without selecting a
parameter if a match fails or reaches its game limit without an SPRT decision.

Analyze a tournament PGN with `python3 scripts/analyze.py tournament.pgn`.
Install the PyPI dependency with `python3 -m pip install 'chess>=2.0.0'`;
it is also needed by `make test`. The output is CSV, with one row per engine.
Games and termination counts are counted for each participant, and unfinished
games are included separately from wins, losses, and draws. Self-play counts
both participants. Terminations use the PGN termination tag or final comment,
then the final board for checkmate and stalemate (`pat`); all other endings,
including repetitions and unfinished games, are counted as `other`.
Ply statistics count moves actually recorded in the PGN, independent of the
starting FEN or `PlyCount` tag. Duration statistics use `GameDuration` in
seconds; games without it are excluded, `duration_count` reports the number
included, and duration statistics are empty when none are available. Malformed
games and invalid durations produce an error instead of partial CSV output.

ChessE also provides a non-standard `get` command for inspecting internal
board state. Its syntax is:

```text
get <board|bitmap|bitboard|fen> [<bitmap>] [--svg] [>] [<file>]
```

`bitmap` defaults to `occupied`; supported maps are `occupied`, `pawn`,
`knight`, `bishop`, `rook`, `queen`, `king`, and `attacked_by`. `bitboard` is
an alias for `bitmap`. The map argument is ignored by `board` and `fen`.
`attacked_by` shows the current attack maps, which are still under development.

Without `--svg`, output is text: `board` prints an ASCII board, `bitmap` and
`bitboard` print the selected white and black maps, and `fen` prints the
position. Text goes to standard output unless `>` is supplied. With `--svg`,
an SVG is always written to a file; `get fen --svg` wraps the FEN text in SVG.
The default filenames are `out.txt` for redirected text and `out.svg` for SVG.
After `>`, a filename is optional; when supplied it overrides the default.
Every SVG includes a footer timestamp in the machine's local timezone.
Successful SVG file writes report `info wrote <filename> ok` on the UCI stream.
Invalid targets, map names, options, or file/output errors are reported as
`info string` messages.

The non-standard `set loglevel <level>` command changes the logging level.
Levels are `NONE`, `CRITICAL`, `ERROR` (the default), `WARNING`, `INFO`,
`DEBUG`, and `TRACE`, matched case-insensitively. It can be used during a
search without stopping it. Invalid commands report an `info string` error
and leave the level unchanged.

These commands are intended for debugging and are not part of the UCI protocol.

### Perft

The non-standard `perft [depth]` command counts nodes for the current position
at each depth from 1 through `depth` (default 5), followed by an `info perft NPS`
line. NPS is the sum of those node counts divided by the time spent in the
`chess_perft` calls, in seconds. Depth 0 reports the root as one node. The
command stops any search and runs synchronously; it does not change the current
position. Counts are verified against standard perft positions in the engine tests.

## Layout

```text
include/                 board, evaluation, search, and UCI interfaces
src/engine/              board, legal move generation, evaluation, search
src/uci/                 UCI command handling, FEN/display conversions, and EPD book reader
tests/                   deterministic engine regression tests
```

`src/engine/bitmap.c` defines the immutable ray tables declared in
`include/bitmap.h`. `scripts/bitmap_generator.py` generates their C definitions.

`python3 scripts/piece_square_values.py --header` generates declarations for
`include/eval.h`; `--source` generates the definitions for `src/engine/eval.c`.
The generated masks group squares with the same nonzero value for each side.
The source tables run from White's rank 8 to rank 1, files a to h; Black's
values are mirrored by rank. `piece_square_values(board)` returns the
side-to-move positional advantage in centipawns, using the middlegame king
table. An endgame king table is generated but not selected automatically.
`eval_position` adds this positional score to the material score used by search.
