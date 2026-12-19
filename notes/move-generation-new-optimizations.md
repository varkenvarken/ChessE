# Make-move and derived-state optimization plan

Initial analysis of `476a202870c55eafb1d78873897009ca24956cc9`; steps 1 and
2 have since been implemented and measured as described below. Steps 3-5
remain experiments. The baseline profile was recorded at `fde84ab` with no
subsequent changes to the relevant engine files or build settings.
The older `move-generation.md` describes an earlier implementation: undo
now copies a complete `Board`, and slider attacks already use BMI2 PEXT
tables. Do not repeat its nearest-blocker proposal for the current hot path.

## What the evidence says

The [profile](../benchmarks/fde84ab45b0a71ccc741b46770445d3b57b0c957-chessd-profile-summary.md)
samples a depth-8 start-position search: `make_move` accounts for 51.52% and
`recompute_derived_state` for 33.98% of sampled **self** cycles. These are
not inclusive costs, and neither a speedup estimate nor evidence for other
positions. Almost all `make_move` samples lack source-line attribution.

Inspecting the matching `build/perf.data` with `perf annotate` shows 90.57%
of the *local* `make_move` sample weight at the first 64-byte store of the
inlined `create_undo` board copy. Most samples attributed to recomputation
are at or immediately after the vectorized occupancy loads/reduction. The
recording uses ordinary cycle sampling, so instruction skid, dependencies,
and stalls prevent attributing these percentages precisely to a store, an
occupancy OR, cache misses, or store-to-load forwarding. This is a strong
reason to investigate the board snapshot and data dependencies, not proof
that a particular instruction is slow. Capture new profiles after each
change; don't treat these percentages as additive predicted gains.

Behavior at the analyzed baseline:

- `generate_legal_moves` in `src/engine/search.c:603` calls `make_move`,
  tests `in_check`, and restores the snapshot for **every** pseudo-legal
  candidate. Search and perft then call `make_move` again on each explored
  legal move. Each make copies the full board and rebuilds both occupancy
  maps and both attack maps, even when the candidate is rejected.
- `recompute_derived_state` in `src/engine/chess.c:69` ORs six piece maps
  per side, then enumerates both colors' sliders, knights, and kings and
  calculates both pawn maps. Each slider uses an already-initialized PEXT
  table, not the old ray-walking routine.
- `make_move` in `src/engine/chess.c:166` performs two general `get_piece`
  scans, despite knowing the moving side. It converts the one-bit move masks
  to indices and back through rank/file for those scans. Destination capture
  information is not always encoded as `MOVE_CAPTURE`: capture promotions use
  `MOVE_PROMOTION`, and en passant captures away from the destination.
- The attack maps are observable via UCI `get bitmap attacked_by`, and are
  read by `in_check` and castling generation. Sliders, knights and kings
  exclude friendly occupied destinations; pawn maps do not. They cannot be
  treated as general defended-square maps. `set_piece` and FEN construction
  can leave caches stale until full recomputation.

## Ordered implementation experiments

Each item is an independent, reviewable change. Steps 1 and 2 are complete. For
subsequent changes, add the tests first, measure baseline and variant, and
retain an optimization only if correctness and timing results support it.

### 1. Eliminate make/undo for legality probes (implemented)

In `generate_legal_moves`, leave pseudo-legal generation and its current
castling checks on the fully valid parent board. Replace the per-candidate
`make_move`/`in_check`/`undo_move` sequence with an internal post-move
king-safety predicate that does not mutate the board or copy an `Undo`.

1. Construct hypothetical total occupancy by removing `from` and adding
   `to`; for en passant also remove the pawn behind the target; for castling
   move the rook in the hypothetical occupancy as well. A normal capture
   leaves `to` occupied. The king square is `to` for a king move, otherwise
   the original king square.
2. Derive hypothetical enemy piece sets by excluding the captured square
   from the relevant enemy sets, including the off-target en-passant pawn.
   Promotions do not change the enemy sets, but their occupancy must be right.
3. Test reverse pawn masks, `knight_destination`, `king_destination`, and
   rook/bishop PEXT attacks from the hypothetical king square against the
   corresponding enemy sliders and queens. Existing slider helpers can return
   the first blocker by passing zero friendly occupancy and the hypothetical
   total occupancy as the other occupancy. Do not use the cached attack maps
   as a hypothetical attack query.
4. Preserve candidate ordering, move contents, logging, and public
   `make_move` semantics. Castling's initial and transit-square checks remain
   on the valid parent; the final check must use the post-castle occupancy.
   Verify castling against independent expected cases, not only the old code.

This removes both the snapshot and full derived-state rebuild from legality
probes; it still performs the normal full make for explored children. It
changes the legality implementation, so its chess risk is higher than a
local arithmetic rewrite. If a probe must mutate state instead, make its
temporary state private, restore every changed field on every path, and never
expose stale attack maps to `in_check`, generation, or other consumers.

### 2. Maintain occupancy during public make (implemented)

Split occupancy construction from attack-map construction internally.
Keep `recompute_derived_state` as the full rebuild for FEN, setup, and the
reference oracle. In `make_move`, use the already valid pre-move occupancies
to update both colors as pieces move, then rebuild both attack maps using
those occupancies without re-ORing all piece maps.

- Moving side: clear `from`, set `to`; also relocate the rook for either
  castle. Promotion changes piece identity but not this occupancy formula.
- Opponent: clear a captured destination, or the distinct en-passant pawn
  square. Determine capture from actual occupancy, not just move flags.
- Continue copying the complete original `Board` for undo in this experiment;
  update clocks, `moved`, rights, en passant and side exactly as before.
  Public make still returns a board with both attack maps current.

Compare every post-move occupancy and attack map against a copy passed through
full recomputation, including every special move and both colors. This is
promising because the measured occupancy reduction is hot, but its actual
benefit and potential store-forwarding effects must be measured.

### 3. Reduce piece identification work (low-to-moderate risk)

Use the known `side_to_move` and the existing one-bit `from` to find the
moving type directly within that side's six bitboards; use opponent occupancy
to skip the destination type scan on quiet moves and scan only the opposing
six bitboards for captures. Handle en passant explicitly. Keep assertions
or equivalent internal invariant checks for a missing moving piece and
friendly destination. Avoid `lsb_index`/rank/file conversion where masks
already suffice; reuse the existing computed indices if needed for pawn
double pushes. Compare against current state transitions for capture
promotions, rook captures on home squares, castles, and en passant.

An alternative is carrying the moving/captured piece type in `Move`, but
that touches every generator, parser and move consumer and increases move-list
traffic. Try it separately only if scans remain material after steps 1-2;
do not infer a captured type from the current `MOVE_PROMOTION` flag.

### 4. Investigate snapshot layout or incremental undo (higher risk)

Re-profile after step 1 before changing `Undo`: removing probe copies may
make snapshot work much less important. If it remains significant, measure
a compact snapshot only if it can still restore every `Board` field and both
caches exactly. The seventh piece slot is apparently unused by the engine,
but `Board` is public and the current snapshot preserves it; excluding it
requires proving and enforcing an invariant or changing that representation
separately. Compare generated code, stores, stack footprint and end-to-end
NPS against the current single `memcpy`; a smaller structure is not
automatically faster.

Only if justified, try a separate delta undo: save the captured piece and
square, prior castling rights, `moved`, en-passant square, clocks, side, and
any caches needed; reverse piece and occupancy changes for quiet moves,
captures, promotions, castles and en passant. Restore both attack maps
exactly rather than trying to subtract overlapping attacks. Consider the
public `Undo` API, padding and future state additions; use field-wise tests
rather than comparing struct padding. Do not assume a move contains enough
information to reverse itself. Compare against full-board snapshots at nested
depths and keep this experiment separate from changes to legality.

### 5. Revisit attack-map computation only after re-profiling

If full attack maps remain expensive for searched moves, measure small
changes such as accumulating knight destinations before applying the
friendly-occupancy mask once, while preserving the pawn exception. More
ambitious lazy or incremental maps would require a clear validity protocol
for `in_check`, castling, FEN and UCI display. Overlapping attacks and
blocker changes make simple bit clearing incorrect; use per-piece
contributions/counts or recompute affected rays, with exact map comparisons.
This is a later, higher-complexity experiment, not a prerequisite for the
probe optimization.

## Correctness gates

- Extend `tests/test_engine.c` with a test-only old make/check/undo reference
  and compare **ordered** move lists, including type and promotion, on fixed
  positions and deterministic legal playouts. On failure report seed,
  initial FEN and move sequence. The old implementation is not an
  independent chess oracle; independently assert expected legal/illegal
  moves and published perft counts.
- Include initial position and existing published perft positions, both
  colors, quiet moves, captures, all four quiet and capture promotions,
  double pushes, rook-corner captures, pins, discovered and double checks,
  king captures uncovering a slider, castling from/through/into check, and
  en passant both as check evasion and exposing a rook or bishop line.
- After each make, compare `occupied` and `attacked_by` to a fully recomputed
  copy; after nested make/undo and after generation, compare every board field
  using the existing `assert_board_restored`. Check rights, `moved`, EP,
  clocks and side explicitly, including both colors. Keep public attack maps
  unchanged, including UCI display, and test that contract.
- Run `make test`; for new bit operations or undo/state representations also
  run address- and undefined-behavior sanitizer builds. Preserve fixed-depth
  search score, best move, node counts and board restoration for deterministic
  test positions; investigate any difference before evaluating speed.

## Performance protocol

1. Record revision, dirty status, compiler/version, full flags, CPU/BMI2,
   OS and engine SHA-256. Build baseline and variant with identical optimized
   flags; preserve each executable outside the shared build target so it
   cannot be overwritten. Use a quiet machine and, where possible, the same
   pinned CPU and frequency policy.
2. Run at least five alternating baseline/variant repetitions of the existing
   fixed-depth position suite, using `scripts/run_benchmark.py --engine ...`
   and separate CSV paths. Record depth, per-position nodes and CPU time, and
   overall and opening/middlegame/endgame CPU NPS. Use the same positions and
   depth; the benchmark includes command/thread overhead. Require identical
   node counts and best moves/scores in a separate deterministic comparison:
   the benchmark script itself does not verify best moves or scores.
3. Report median and range of paired NPS ratios, plus per-phase results and
   regressions; choose a depth long enough to make timing noise small. As an
   additional controlled workload, compare perft node counts and elapsed
   time on start position and a castling/en-passant-rich position. Perft NPS
   and search CPU NPS are different metrics and must not be mixed.
4. Re-run `make profile` for the same depth-8 start-position search for each
   retained variant, then inspect self and inclusive call chains and annotate
   the snapshot and occupancy instructions. Profile percentages are relative
   and may rise even when absolute time falls. Preserve the baseline profile
   separately before `make profile` overwrites `build/perf.data`.

FEN parsing currently recomputes derived state multiple times, but it is
outside the profiled search hot path; address it separately only if measured
workload data warrants it.

## Step 1 implementation and measurements

Implemented `king_safe_after_move` in `src/engine/search.c`. It constructs
post-move occupancy locally, adjusts the rook for castling and the off-target
pawn for en passant, and excludes captured enemy pieces from attack tests.
Reverse pawn/knight/king masks and PEXT slider attacks from the moving side's
king test safety without changing the board. Pseudo-legal generation,
castling's parent-position checks, candidate ordering, public `make_move`,
undo snapshots and cached attack-map behavior remain unchanged.

### Fixed-depth search benchmark

Five alternating baseline/variant pairs on 19 December 2026 used all 32
positions in `scripts/benchmark_positions.fen` at depth 6. The baseline was
commit `476a202870c55eafb1d78873897009ca24956cc9`; the variant was the
uncommitted step 1 implementation on that commit. Both binaries were
compiled with GCC 15.2.0 and `-O2 -g -march=native -std=c23 -Wall -Wextra
-Wpedantic`, with the same source list and POSIX/include/link flags as the
Makefile. The baseline SHA-256 was
`8cd722bfed5f59ca3108a0b6c718763b428658f56c9578baf08e2fc734e33c81`;
the variant SHA-256 was
`13f9e5f7c3b430140e5307ba622aeb50d0314c75c1a3a642b2646a973f3d94c0`.

The host was Linux 7.0.0-48-generic x86-64 on an AMD Ryzen 7 7700X with
BMI2. Each benchmark process and its engine were pinned to logical CPU 7;
the governor was `powersave` and frequency was not fixed. The machine was
not exclusively reserved, so scheduling and frequency variation remain
possible. The repository benchmark measures engine process user plus kernel
CPU time between `go` and `bestmove`, including command/thread overhead.
Depth 6 was used instead of the planned depth 7 after the latter proved
too lengthy for repeated full-suite runs.

| Phase | Baseline median NPS | Variant median NPS | Median paired ratio (range) |
| --- | ---: | ---: | ---: |
| Opening | 7,098,402 | 16,861,801 | 2.372x (2.342-2.385x) |
| Middlegame | 6,556,988 | 16,222,197 | 2.475x (2.459-2.503x) |
| Endgame | 11,596,532 | 19,157,478 | 1.658x (1.616-1.666x) |
| Overall | 6,841,157 | 16,545,969 | 2.415x (2.412-2.440x) |

Overall baseline NPS by run: 6,841,157; 6,762,424; 6,859,232; 6,799,497;
6,880,404. Variant NPS: 16,573,982; 16,498,060; 16,545,969; 16,403,034;
16,619,078. The median paired overall increase is about 142%, not a claim
for other CPUs or positions. Overall rates weight positions by CPU time,
not equally by phase.

Every position had the same node count in all ten runs: 256,615,481 total
per suite. A separate depth-6 comparison also matched the reported score,
best move and node count for every position. The per-position median paired
NPS ratios ranged from 1.480x to 2.941x; no position regressed in any pair.
Short endgames have proportionally more timing noise. These checks do not
prove that the search's score or best move is independently correct.

### Perft and correctness

Five alternating pairs using the engine's wall-time perft NPS reporting
gave the following rounded results. Perft sums nodes across all depths
through the requested depth; the printed NPS has only two significant
digits and must not be compared directly to search CPU NPS.

| Position | Depth | Nodes at final depth | Baseline median NPS | Variant median NPS |
| --- | ---: | ---: | ---: | ---: |
| Start | 5 | 4,865,609 | 16 million | 26 million |
| Kiwipete | 4 | 4,085,603 | 16 million | 26 million |
| `4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1` | 5 | 13,207 | 21 million | 32 million |

All per-depth counts matched between versions in every run. The EP workload
is short and particularly sensitive to timing and rounding.

`make test` passed, including published perft and UCI tests. New tests
compare ordered legal moves against the old make/check/undo method over
fixed positions and deterministic playouts (seed `0x619c7a2d`), check board
restoration and freshly recomputed derived maps, and exercise pins, king
captures, castling, and en-passant check evasions and discovered attacks.
The engine tests also passed with AddressSanitizer and UndefinedBehaviorSanitizer.
The comparison implementation shares pseudo-legal generation and is not an
independent oracle; published perft and explicit expected moves supplement it.

### Follow-up profile

An unpinned depth-8 start-position `make profile` run of the variant recorded
2,997 user-space cycle samples (999 Hz, frame-pointer call chains). Sampled
self overhead was 30.73% `make_move`, 28.34% `recompute_derived_state`,
and 14.90% `generate_legal_moves` (including inlined probe work). The
profiled executable SHA-256 was
`deb755ce7f883321afdbe6cacad6852dd8e5e055cd985f33f58f8bb7e76a41e1`.
The earlier baseline profile used the same depth and event, but its relative
percentages and sample count are not absolute-time comparisons. The
remaining make/recompute work merits remeasurement before choosing step 2
or changing undo.

## Step 2 implementation and measurements

`make_move` now updates moving-side occupancy for the piece and, for castling,
the rook. It clears captured pieces from opposing occupancy, including the
separate en-passant pawn square, and rebuilds both attack maps from those
updated occupancies. Full `recompute_derived_state` still rebuilds occupancy
and attacks for FEN, setup, and test comparisons. `Undo` remains a complete
board snapshot. `make_move` now requires occupancy consistent with piece
bitboards on entry: callers that use `set_piece` to construct a board must
first call `recompute_derived_state`. Existing search, FEN and UCI paths
already satisfy that condition.

### Correctness

Focused cases check both colors' normal captures, double pushes, en passant,
all four castling directions, rook-corner captures, and quiet and capture
promotions. For each, the test independently asserts the changed occupancy
squares, compares both occupancy and attack maps against a fully recomputed
copy, and checks complete undo restoration. The existing deterministic
playouts also compare caches after each move; all legal first moves in the
existing perft positions now receive the same full-recomputation check.
Nested undo and published perft counts remain covered. There are currently
no transposition-table or repetition hash fields in the move state.

`make test` and the engine tests compiled with AddressSanitizer and
UndefinedBehaviorSanitizer passed. All search position-suite node counts
matched in every run; a separate depth-6 comparison also matched each
position's reported score and best move. These checks do not establish
independent correctness of the search algorithm.

### Throughput

Ten paired runs on 19 December 2026 used the same 32-position suite and
depth 6 as step 1. The first five ran baseline then variant; the remaining
five reversed that order. Both binaries were compiled from the same
`c071abff3e22721419afd4dbffc6a2b35dc7dc46` baseline, with the variant
including the uncommitted step 2 source change, using GCC 15.2.0 and
`-O2 -g -march=native -std=c23 -Wall -Wextra -Wpedantic` with the
Makefile's POSIX, include, and link options. Baseline SHA-256:
`13f9e5f7c3b430140e5307ba622aeb50d0314c75c1a3a642b2646a973f3d94c0`;
variant SHA-256:
`922f35d65d2f07900385b27e5acc3ff9a4b1273cb2c7ed4f8116c9f7cb093f1d`.

The host was Linux 7.0.0-48-generic x86-64 on an AMD Ryzen 7 7700X with
BMI2; benchmark and engine were pinned to logical CPU 7. The `powersave`
governor was active, frequency was not fixed, and the host was shared.
Search NPS is reported nodes divided by engine process user plus kernel CPU
time from `go` to `bestmove`, including command/thread overhead.

| Phase | Baseline median NPS | Variant median NPS | Median paired ratio (range) |
| --- | ---: | ---: | ---: |
| Opening | 16,102,341 | 17,008,216 | 1.057x (1.048-1.170x) |
| Middlegame | 15,474,828 | 16,329,806 | 1.053x (1.041-1.162x) |
| Endgame | 18,444,783 | 19,093,204 | 1.034x (1.001-1.065x) |
| Overall | 15,796,996 | 16,691,967 | 1.054x (1.046-1.167x) |

Overall baseline NPS: 15,851,560; 15,942,248; 15,742,431; 14,089,036;
15,379,196; 15,650,581; 15,959,025; 16,002,553; 15,737,433; 15,891,038.
Variant NPS: 16,689,387; 16,760,718; 16,557,201; 16,435,343; 16,368,661;
16,521,903; 16,694,546; 16,854,168; 16,885,794; 16,810,560. The median
paired overall increase was 5.4%; the baseline-first and variant-first
halves had median ratios of 1.053x and 1.056x respectively. One notably
slow baseline contributes the high end of the range. Per-position median
ratios ranged from 0.995x to 1.085x, with two short endgame positions
slightly below 1.0x; their low node counts and command overhead make these
particular results noisy. This is not a general speed guarantee.

The 32 positions produced 256,615,481 search nodes per suite in every run.
Five paired perft runs also matched all per-depth counts. With rounded
engine-reported wall-time NPS, start position depth 5 was 24M vs 26M,
Kiwipete depth 4 was 24M vs 26M, and the en-passant position from step 1
at depth 5 was 31M vs 32M (baseline vs variant medians). The en-passant
workload is very short, and perft's two-significant-digit wall-time NPS
is not directly comparable to search CPU NPS.

### Profile

Separate frame-pointer builds recorded depth-8 start-position search with
`cycles:u`, 999 Hz and logical CPU 7: baseline 3,128 samples, variant 2,925.
Both returned 57,677,760 nodes, score -100 and best move `a2a3`. Baseline
self overhead included 47.87% `recompute_derived_state` and 15.53%
`make_move`; variant included 10.55% `recompute_attacks` and 6.29%
`make_move`. Compiler inlining, attribution, sampling skid and the changed
relative distribution make these values unsuitable as an isolated speedup
estimate. The paired CPU-time suite above is the throughput comparison.
