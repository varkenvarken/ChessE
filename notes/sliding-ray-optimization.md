# Sliding-ray optimization: recommendation

The initial recommendation below was written at `f3a231c`, before measuring
either candidate. The later implementation and measurements are recorded in
[Implementation notes](#implementation-notes).

## Decision

1. **Implement and measure the nearest-blocker algorithm first.** It is the
   best next change for the current engine: it keeps the directional API and
   small existing tables, eliminates the blocker loops, and is straightforward
   to verify exhaustively. This is item 2 in
   [move-generation.md](move-generation.md).
2. **Then benchmark a whole-piece PEXT lookup against that improved baseline.**
   On the machine inspected here, this is a credible candidate for the
   fastest solution, not merely a distant theoretical alternative. It
   replaces four directional calculations with one bishop or rook lookup,
   but has a much larger table and changes the integration points. Keep it
   only if whole-engine measurements justify its complexity and footprint.
3. If portability or older AMD CPUs matter, compare a multiplication-based
   magic lookup or retain the nearest-blocker implementation as the portable
   path. Do not select a winner from instruction counts alone.

This sequence is a recommendation, not proof that nearest-blocker or PEXT is
the fastest on the actual search workload.

## Evidence and scope

The latest checked-in
[profile](../benchmarks/b11b31e08104ea9c12ea42e9d331b285c13174e0-dirty-chessd-profile-summary.md)
records a start-position depth-7 search, about 5,000 user-cycle samples.
`sliding_attacks` accounts for **46.36% self** and
`recompute_derived_state` for **35.94% self**. These are separate self
percentages, not inclusive costs or the cost of move generation in general.
Call overhead, inlining, attribution, and the workload affect them; a new
build can move samples between functions. They do not prove which replacement
is fastest. The profile was recorded at `b11b31e` with a dirty tree, so the
exact source state cannot be reconstructed from its commit ID alone. The
recorded executable hash still matches `build/chessd_profile`; the current
slider-related source has no committed differences from `b11b31e`.

The machine visible during this analysis reports an AMD Ryzen 7 7700X,
`bmi2`, 1 MiB L2 per core and 32 MiB shared L3. This identifies the
*current environment*, not necessarily the machine on which every future
profile or deployment runs. GCC 15.2 and the current Makefile's `-O2 -g
-march=native` were inspected. Native targeting enables instructions for the
build machine; it does not make the resulting binary portable to older CPUs.

In [bitmap.c](../src/engine/bitmap.c), `sliding_attacks` starts with
`rays[square][direction]`, walks all friendly blockers, clearing each
blocker's square and shadow, then walks opposing blockers that remain and
clears their shadows. The public result **excludes a friendly first blocker
but includes an enemy first blocker**. There are four directional calls per
bishop or rook and eight per queen in
[search.c](../src/engine/search.c). The same calls are repeated while
[chess.c](../src/engine/chess.c) rebuilds both sides' attack maps after
`make_move`, including during candidate legality checks. Undo already
restores a full board snapshot; do not redo item 1 of the older note.

The current attack maps are not uniformly defended-square maps: sliders,
knights and kings exclude friendly-occupied destinations, whereas pawns
include their diagonal attack squares. Preserve those existing semantics,
including the `get bitmap attacked_by` output. This project also has
separate structural opportunities to avoid full attack-map recomputation;
those are out of scope for an isolated ray comparison and may change which
primitive wins later.

## Candidate A: nearest blocker, one direction at a time

The board uses `a1 = 0`, `h8 = 63`; directions in
[bitmap.h](../include/bitmap.h) have these signed square increments:

| Nearest blocker | Directions |
| --- | --- |
| least significant set bit | N (+8), NE (+9), E (+1), NW (+7) |
| most significant set bit | S (-8), SE (-7), SW (-9), W (-1) |

For square `s`, direction `d`, and disjoint friendly/enemy occupancy:

```text
ray      = rays[s][d]                       // excludes s
blockers = ray & (occupancy_us | occupancy_them)
if blockers != 0:
    b = index of nearest blocker in d
    ray &= ~rays[b][d]                      // remove beyond b, retain b
return ray & ~occupancy_us                  // exclude a friendly b
```

For example, from d4 north, if d6 is friendly and d7 is enemy, the result
is d5; with their colors reversed, it is d5 and d6. With no blocker, the
whole ray remains; an empty board-edge ray returns zero. Everything beyond
the first blocker is irrelevant, including its color.

Use the existing guarded `lsb_index` for positive rays and a correctly
guarded 64-bit leading-zero scan for negative rays, such as
`63 - __builtin_clzll(blockers)` after the nonzero check. Never invoke
`__builtin_clzll(0)` or `__builtin_ctzll(0)`, or index a table with a
sentinel such as -1 or 64. Use unsigned 64-bit masks and valid square and
direction indices. The `direction` enum is compass-ordered, not divided into
positive and negative halves: in particular NW is positive and SE negative.
`rays_self` is unnecessary for this formulation, but removing the existing
public table is a separate API decision.

Keep the current signature and call sites for the first experiment. Whether
inlining, specializing directions, testing a branchless variant, or combining
four directions helps depends on generated code and the real blocker
distribution. Inspect optimized assembly and measure those separately rather
than assuming branchless or inline is faster. Inlining across translation
units may require a deliberate interface/build change; do not quietly change
the normal build just to make a microbenchmark look favorable.

The Python [bitmap generator](../scripts/bitmap_generator.py) already has a
similar nearest-blocker calculation that includes the first blocker
regardless of color. It is useful prior art, but the C API additionally
filters friendly squares and the generator should not be the only test oracle.

## Candidate B: whole-piece PEXT tables

PEXT extracts selected occupancy bits into a dense index. For each square
and slider class, build a relevant-occupancy mask from the four rays, omitting
the *last square of each nonempty ray*: whether that end square is occupied
cannot change the color-independent attack set. Do not remove every board
edge square blindly; e.g. a rook on a1 still needs a2 through a7 and b1
through g1 as relevant blockers.

For each subset of that mask, store the rook or bishop attacks **through the
first blocker, inclusive**, using an independent square walker to initialize
or generate the table. At runtime the conceptual operation is:

```text
index   = pext(occupancy_us | occupancy_them, relevant_mask[square])
attacks = table[base[square] + index]
result  = attacks & ~occupancy_us
```

Use one rook lookup or one bishop lookup, or their union for a queen. Apply
the friendly filter both to generated moves and to the attack maps. The
existing directional API cannot obtain the benefit of one lookup for all
four rays without changing its callers: migrate the bishop/rook/queen
generation in `search.c` **and** both colors' corresponding attack-map
rebuilds in `chess.c`. Preserve move emission order: captures and then
quiet moves, with the existing bit-scan order. Preserve the existing
directional API if it remains public or has other consumers.

The conventional packed full-bitboard PEXT layout is about **841 KiB** for
rook and bishop attack entries combined, plus masks and offsets, versus
4 KiB for `rays` (and another 4 KiB currently for `rays_self`).
The table exceeds L1 and competes with the rest of the engine for cache,
even if much of it fits in this machine's L2. Lookup also has a dependent
load after extraction. PEXT/PDEP compressed tables can reduce footprint at
the cost of an extra deposit instruction; do not add them before measuring
the simpler full-bitboard version. See [BMI2/PEXT bitboards](https://www.chessprogramming.org/BMI2).

On Zen 4, [uops.info](https://uops.info/html-instr/PEXT_R64_R64_R64.html)
reports measured 64-bit PEXT latency of 3 cycles and reciprocal throughput
of 1 cycle; Zen 2 reports approximately 19 cycles throughput. These are
instruction microbenchmarks, not ChessE throughput. BMI2 support alone
therefore does not establish that PEXT is a good choice, and this result
does not quantify cache or caller costs.

For a PEXT experiment:

- Prefer generated immutable tables or one-time initialization completed
  before any UCI/search worker can use them; never allocate, initialize or
  lock per attack. If generating tables at startup, ensure every executable
  and test initializes them, including direct engine API users, and avoid
  partially initialized data or races.
- Gate the intrinsic at compile time for a BMI2-targeted build and provide a
  real non-BMI2 implementation. A generic-distribution build must compile
  all code for its baseline architecture, or isolate BMI2 code in an
  appropriately targeted function/translation unit and dispatch safely
  before execution. A check around PEXT does **not** make a binary built
  globally with `-march=native` safe for other machines.
- For the first comparison, separate native and portable builds rather than
  introducing per-attack runtime dispatch. If a single portable binary is
  later required, measure dispatch overhead and choose once at an appropriate
  outer boundary. Avoid silently falling back to software-emulated PEXT in
  the hot path.

## Other approaches

| Approach | Assessment |
| --- | --- |
| [Magic bitboards](https://www.chessprogramming.org/Magic_Bitboards) | Four-ray lookup using masked occupancy, unsigned multiplication and shift; portable to 64-bit targets and a plausible competitor on older AMD. Requires validated constants, collision handling and tables; do not assume faster than PEXT or scans. |
| [Hyperbola and other arithmetic methods](https://www.chessprogramming.org/Sliding_Piece_Attacks) | Smaller tables, but more arithmetic/bit reversal and target-dependent code generation. Consider if cache pressure makes lookup unattractive. |
| Setwise fills | Potentially relevant for the union attack maps in `recompute_derived_state`, but per-piece move generation also needs the source square. Different integration and correctness work; measure separately, not as a drop-in ray replacement. |
| Rotated occupancy | Additional board state to update and restore on every move; avoid this complexity for the first experiment. |

## Correctness gate for a future implementation

Add focused tests to [test_engine.c](../tests/test_engine.c) *before*
replacing the implementation:

1. Write a simple test-only square-by-square walker using rank/file deltas,
   not the existing ray tables, PEXT, or the new scan. For every square and
   all eight directions, enumerate every occupancy subset of that full ray;
   check the empty case, friendly and enemy first blockers, same-color and
   mixed-color further blockers, and off-ray noise. Explicitly exercise
   a1/h8, zero-length rays, and all direction signs. For disjoint occupancies,
   compare the exact result, including/excluding the first blocker as above.
2. For a whole-piece backend, enumerate all subsets of the **full** rook and
   bishop rays for each square, including edge squares; compare the union to
   the walker. Exercise relevant-mask indexing and table bounds, first
   blockers of both colors, color filtering, and queen union. Test both the
   native and non-BMI2 builds. If magic indices are used, reject any collision
   that maps to a different attack set.
3. Compare complete move sets and `attacked_by` for both colors with the
   pre-change implementation over deterministic legal positions, while also
   checking the independent oracle. Include captures, pins, discovered
   attacks, en passant, promotions, and castling from/through check. Verify
   normalized move identity and, for the search performance comparison,
   the existing move order.
4. Run `make test`, including its published initial-position and Kiwipete
   perft cases; extend as needed and verify full board state, occupancy and
   attack caches across generation and nested make/undo. Compare maintained
   caches with fresh recomputation. Run ASan and UBSan builds for indexing,
   shifts, zero scans and table construction. Do not treat agreement with
   the old implementation alone as an independent chess oracle; consult
   [published perft results](https://www.chessprogramming.org/Perft_Results).

## Measurement and acceptance plan

Use three implementations with identical observable behavior: A = current
loops, B = nearest blocker, C = whole-piece PEXT. Build each from a recorded
revision/source snapshot with the same compiler, optimization flags and
machine target; save the binary hash, CPU model, compiler version, flags,
workload, and build variant. Do not compare a native binary against a generic
one as though the only difference were the ray algorithm. Run correctness
gates first; reject any mismatch rather than timing it.

1. **Primitive diagnostic:** precompute a deterministic corpus of square,
   occupancy and side combinations from opening, middlegame and slider-rich
   endgame positions, with both blocked and open rays. Time batches of B and A
   on identical inputs; compare C to the *sum of four* directional calls,
   not to one direction. Consume a checksum outside the timed loop so the
   compiler cannot eliminate work. Include representative call overhead and
   inspect assembly; synthetic results alone do not decide.
2. **End-to-end search:** use the same fixed-depth
   [benchmark suite](../scripts/benchmark_positions.fen) and
   `make benchmark`, with separate `BENCHMARK_CSV` output files and
   `BENCHMARK_DEPTH` fixed explicitly. Capture the per-position console
   output as well as the CSV: the script reports phase/overall aggregate CPU
   NPS and nodes, not per-position rows in the CSV. Preserve and compare
   nodes, best move and score using an additional deterministic UCI run or
   harness, since the benchmark CSV does not record all of them. Investigate
   any changed node count/order before interpreting NPS.
3. **Repeat and compare:** warm up, run at least five paired A/B and B/C
   trials in alternating order under similar load and CPU affinity where
   available; record per-run and per-position numbers, medians and spread.
   The standard suite's endgame positions have no sliders, so add a separate,
   fixed slider-rich endgame corpus; do not silently change the standard
   baseline. Report phases and the extra corpus separately.
4. **Confirm cause:** profile the same start-position depth and perf event
   for each variant, retaining executable hashes and build flags. Compare
   absolute elapsed/CPU time and NPS as well as self percentages: a smaller
   percentage alone may simply mean a different function became dominant.
   `perft` and a slider microbenchmark are diagnostics, not substitutes for
   search measurements.

Accept B only if correctness passes and whole-engine results show a
repeatable improvement beyond observed run-to-run noise without a material
position-class regression. Accept C over B only if its additional speed is
similarly repeatable and worth the table, build and portability costs; if
results overlap, keep the simpler B. Re-profile after selection before
undertaking the separate legality/derived-state changes, and repeat the
comparison after those changes because the hot-path mix may shift.

## Implementation notes

### Decision and implementation

The user confirmed that portability to other CPUs is not required. The
nearest-blocker and PEXT candidates were developed separately from the common
test baseline `455b54a`, on `sliding-nearest` (`60c34a0`) and `sliding-pext`
(`0155139`; `c517052` adds off-ray test coverage). **PEXT was selected and
merged into `main`**: its search throughput was consistently much higher
than nearest-blocker in the measured opening and middlegame positions, and
also higher in a separate slider-rich endgame suite.

The winning implementation uses one full-bitboard lookup for a bishop or
rook and their union for a queen, in both move generation and attack-map
recomputation. It keeps the old public directional function. It builds
107,648 entries (841 KiB) and per-square masks/offsets before `main` using a
GCC/Clang constructor; thereafter lookups only read the tables. This is a
deliberate compiler extension to avoid lazy initialization or locks in the
hot path and to make tables available to direct engine API users. The build
and target CPU require x86-64 BMI2; there is no non-BMI2 fallback. The
earlier portability/fallback recommendation is superseded by the user's
constraint. Table construction includes the first blocker, and callers'
friendly occupancy is filtered to retain existing move and attack-map
semantics.

### Correctness

- Both candidate branches passed `make test`, including the existing
  published perft counts and board-restoration tests. The shared directional
  test independently walks ranks and files and exhaustively checks all
  empty/friendly/enemy assignments on each square's eight rays, including
  zero-length rays and both blocker colors.
- The PEXT branch additionally enumerates every full rook and bishop ray
  occupancy for all 64 origins, including outer squares, with two opposing
  color patterns and off-ray friendly noise. It compares with the independently
  checked directional implementation. Queens use the union of the two.
- Both candidates passed the engine test executable built with GCC
  `-fsanitize=address,undefined -O1 -g -march=native
  -fno-omit-frame-pointer`. No sanitizer failures were observed.
- A separate comparison traversed the standard benchmark positions and eight
  special positions through two legal plies. For every visited position it
  checked derived maps against fresh recomputation, checked restoration
  after generation and nested make/undo, and hashed the ordered moves and
  occupancy/attack maps. The hashes matched across all three engines. A
  depth-4 search of each position also produced matching nodes, scores and
  best moves. Hash equality is evidence, not a proof of equality.
- All 30 timed suite runs had identical per-position depth-6 node counts.
  The three depth-7 profile runs each reported 14,347,650 nodes, score 100
  centipawns and best move `a2a3`.

These checks do not resolve the pre-existing search limitations described in
[negamax-search.md](negamax-search.md), and do not establish playing strength.

### Search measurements

On 18 December 2026, the machine was an AMD Ryzen 7 7700X with BMI2, GCC
15.2, and `-O2 -g -march=native -std=c23`. Each executable was built from its
respective revision with the same flags:

| Variant | Commit | `build/chessd` SHA-256 |
| --- | --- | --- |
| Original loops | `455b54a` | `f705441f41e411006dee025f6583329a7359f4ff62297535e31951c39c09632d` |
| Nearest blocker | `60c34a0` | `f0668b9540eccde85af361a4df0c78f2557f2bb89b076d6dc629c6628e0fd79d` |
| PEXT | `0155139` | `8520e164ee85252ba22f2f36b72f813e6e44cff74b0baf08628acc315f0f7b0c` |

Five depth-6 runs per variant used `make benchmark`, pinned to logical CPU 2
with `taskset`. Variant order alternated between rounds: original/nearest/
PEXT, PEXT/nearest/original, nearest/original/PEXT, original/nearest/PEXT,
PEXT/nearest/original. The standard 32-position suite and the six-position
slider endgame suite were timed separately. The benchmark reports total nodes
divided by engine-process user plus kernel CPU time; it does not measure
table initialization before the UCI search. No dedicated warm-up run or
controlled frequency/load isolation was performed.

Median NPS, with the five-run range in parentheses:

| Variant | Opening | Middlegame | Standard endgames | Standard overall | Slider endgames |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original loops | 2,217,226 (2,162,117–2,240,795) | 2,057,688 (2,037,767–2,085,222) | 11,885,883 (11,160,678–12,009,831) | 2,147,476 (2,103,983–2,155,421) | 4,741,548 (4,683,786–4,784,136) |
| Nearest blocker | 2,620,847 (2,596,099–2,648,913) | 2,440,694 (2,420,646–2,460,211) | 11,898,853 (11,232,741–11,925,755) | 2,535,932 (2,518,183–2,559,817) | 4,834,487 (4,610,362–4,869,143) |
| PEXT | 6,895,256 (6,880,157–6,958,768) | 6,376,763 (6,356,631–6,448,040) | 11,641,948 (11,322,851–11,790,405) | 6,662,765 (6,631,437–6,716,548) | 7,209,126 (7,088,043–7,267,812) |

The ratio of median standard overall NPS is **2.63x** PEXT versus nearest
and **3.10x** PEXT versus original; nearest is **1.18x** original. Overall
is total nodes divided by total CPU time, not the mean of phase rates. The
slider endgame ratio is **1.49x** PEXT versus nearest. On the 21 opening and
middlegame positions, PEXT's ratio of median per-position CPU times ranged
from approximately 2.03x to 2.70x; on the six slider endgames it ranged
from approximately 1.09x to 1.85x. Per-position CPU milliseconds are
reported to only one decimal place, so especially short endgame timings are
coarse. The standard endgames contain no sliders and run in fractions of a
millisecond; their overlapping ranges do not establish a regression.

The separate endgame positions, in `phase|FEN` format, were:

```text
endgame|8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1
endgame|r3k3/8/8/8/8/8/8/R3K3 w Qq - 0 1
endgame|4k3/8/3b4/2p5/3P4/4B3/8/4K3 w - - 0 1
endgame|4k3/8/2q5/3p4/3P4/2Q5/8/4K3 w - - 0 1
endgame|4k3/1r6/4p3/8/8/4P3/1R6/4K3 b - - 0 1
endgame|4k3/8/5b2/8/2B5/8/8/4K3 b - - 0 1
```

### Profile and limitations

Separate start-position depth-7 recordings used `perf record`'s user-space
cycles at 999 Hz, frame pointers, and the same CPU affinity. The instrumented
profile builds have different flags and hashes from the NPS binaries. Sampled
self overhead was 49.82% `sliding_attacks` and 33.07%
`recompute_derived_state` for original loops (5,234 samples); 37.11% and
31.91% respectively for nearest (3,947 samples); and 50.50% `make_move`
and 32.27% `recompute_derived_state` for PEXT (1,559 samples). Inlining and
source attribution affect these percentages; they are not direct timings of
the functions. The PEXT profile executable SHA-256 was
`d631ff7e7d65e0b17d1307aa9e42b5b3021122fbc6aa46111c2dbddcbfcc76b2`.

There was no separate primitive microbenchmark. The decision rests on
whole-search results, not the profile percentages. This is one CPU,
compiler, search version and depth; future legality or attack-map changes
could change the ranking, and the 841 KiB table can compete for cache.
Re-run the same comparison on the intended deployment hardware and after
major search or state-management changes.
