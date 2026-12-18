# Move generation: source-based improvement options

Reviewed against commit `4def480a6e73d2f823753da0bcc4a69d8acff0d6`.
This is a static analysis, not a profile or a speed ranking: actual gains depend
on the position, compiler and hardware. No performance measurements were made.

## Current work

`generate_legal_moves` in `src/engine/search.c` first builds a complete
pseudo-legal list, then makes and undoes **every** candidate to test whether
its king is in check. Both `make_move` and `undo_move` call
`recompute_derived_state` (`src/engine/chess.c:187-325`), which rebuilds both
occupancy maps and both attack maps, including attacks for every slider. The
search and perft then make and undo the surviving moves again. Consequently,
one node can perform two full derived-state rebuilds per candidate before
searching any of its children. This is a structural cost, not a measured
bottleneck.

`sliding_attacks` (`src/engine/bitmap.c:274`) walks all friendly blockers on a
ray and then opposing blockers remaining on that ray. `make_move` also calls
`get_piece` twice, scanning the piece bitboards of both colors. Pawns are
already generated in parallel with bitboard shifts, and knight/king
destinations and sliding rays are already precomputed; replacing those with
tables is not the first opportunity.

## Recommended sequence

1. **Restore cached derived state on undo.** Extend `Undo` to save
   `occupied[2]` and `attacked_by[2]` before a move and restore them directly
   on undo. This removes one complete rebuild per candidate and per searched
   move without changing attack-map semantics; the tradeoff is four additional
   64-bit values copied per undo. Keep recomputation after make initially, so
   there is only one state-management change to validate.

2. **Use the nearest blocker for each sliding ray.** Intersect the ray with
   total occupancy and, if nonempty, use the least-significant blocker for
   N/NE/E/NW and most-significant for S/SE/SW/W. Remove the ray *beyond* that
   blocker and also remove the blocker itself if friendly; retain an enemy
   blocker as a capture. This replaces loops over blockers with one bit scan
   and a mask per direction. Guard zero before calling bit-scan builtins.
   The existing `rays`/`rays_self` tables support this, so large magic/PEXT
   tables are not required. Those tables are an alternative to consider later:
   they trade memory and initialization/portability complexity for fewer
   calculations, and PEXT availability and speed are CPU-dependent.

3. **Avoid whole-board work for legality.** Introduce a targeted
   `is_square_attacked` query using reverse pawn/knight/king masks and
   slider attacks from the king square with post-move occupancy. An
   internal legality-probe make/unmake can update core state and occupancy
   without eagerly rebuilding both full attack maps, and query only the
   moving king. Keep public `make_move`/`undo_move` and their fully valid
   derived-state contract for search, UCI display and other callers until
   their consumers are deliberately migrated. In particular, do not call
   `in_check` or castling code that assumes a current `attacked_by` map
   while using stale maps. The probe must model a captured piece, promotion,
   both rook and king for castling, and the *removed pawn square* for en
   passant; a king capture needs the captured piece removed from attacker
   bitboards as well as occupancy.

4. **Consider direct legal generation as a larger follow-up.** Once per node,
   compute checkers, pinned pieces and pin rays from the moving king. In
   single check, non-king moves must capture the checker or block its ray; in
   double check only king moves are possible. Limit pinned pieces to their pin
   ray; test king destinations using occupancy after the king leaves its
   origin and after any capture. Retain a specialized post-move check for en
   passant, which can expose a rank or diagonal, and check castling's origin,
   transit and destination under appropriate occupancy. This avoids
   make/undo legality probes for most moves but has substantially higher
   correctness risk. Make it a separate change from the earlier options.

5. **Only then consider further state work.** Incrementally maintain
   `occupied` and optionally piece identity by square to reduce the two
   `get_piece` scans. Fully incremental attack maps are more difficult:
   moving or capturing a blocker changes other pieces' rays, and overlapping
   attacks cannot be removed by simply clearing bits. An on-demand attack
   query or selective recomputation is simpler. Maintain all core fields,
   including castling rights, `moved`, en-passant square, clocks and side to
   move, exactly across make/undo.

Board indices run from a1 = 0 to h8 = 63.

## Correctness plan for each change

- Keep the current generator and full recomputation as test-only references
  during migration. Compare normalized move sets (including promotion and
  move type) on a deterministic, fixed-seed corpus of legal positions reached
  through legal play; report the starting FEN and move sequence on failure.
  The old generator is not an independent chess oracle, so also compare
  against published perft counts and targeted expected move sets.
- Extend `tests/test_engine.c`'s existing perft cases, special-move cases and
  `assert_board_restored`. Check both colors, all four promotions including
  capture promotions, double pushes and blockers, pins, single/double check,
  discovered attacks, king captures revealing a slider, castling from or
  through check, and en passant both as check evasion and exposing a rook or
  bishop line. Compare full board state before/after generation and nested
  make/undo; compare maintained caches against a freshly recomputed copy.
- For the nearest-blocker primitive, compare against a simple independent
  square-by-square ray walker for every square and direction, all blocker
  subsets on that ray and both colors of the nearest blocker. Verify empty
  rays and board edges as well.
- Run the existing `make test` and, for state/bit manipulation changes,
  address- and undefined-behavior sanitizer builds. Tests establish behavior,
  not speed; any later profiling or benchmarking requires a separate decision.

**Attack-map caution:** `recompute_derived_state` excludes friendly occupied
squares from slider, knight and king maps, while pawn attacks include them.
These are not uniformly “all defended squares.” Do not silently substitute
these maps for a general hypothetical-square attack predicate, and preserve
the observable `get bitmap attacked_by` behavior unless deliberately changed.

## Step 1 implementation notes

Implemented the cached derived-state restoration described in item 1:

- `Undo` now stores `occupied[2]` and `attacked_by[2]` in addition to the
  existing core board state.
- `make_move` still recomputes all derived state after applying the move.
- `undo_move` restores the four saved bitboards directly with `memcpy` instead
  of calling `recompute_derived_state`.
- This removes one full occupancy and attack-map rebuild on every undo while
  retaining the existing recomputation contract after every make.

The undo test coverage now verifies that each `Undo` contains the original
derived caches and that nested make/undo restores both core state and caches
exactly. It also keeps the published perft counts as the node-count oracle.

### Perft NPS comparison

Both measurements use the start position, `perft 5`, the optimized
`build/chessd` executable, and the NPS line reported directly by the engine.
`perft 5` summed depth 1 through 5, totaling 5,072,212 nodes for this run.

| State | NPS |
| --- | ---: |
| Before step 1 | 2.9e+06 |
| After step 1, run 1 | 4.8e+06 |
| After step 1, run 2 | 5.0e+06 |
| After step 1, run 3 | 5.1e+06 |

The three post-change runs measured 4.8e+06 to 5.1e+06 NPS, versus the
2.9e+06 NPS baseline: approximately 1.7x to 1.8x faster in this single
machine/process comparison. NPS timing is sensitive to load and run variation;
the node counts remained unchanged and `make test` passed.

## Undo/Board alias experiment

`Undo` is now a typedef alias for `Board`. The snapshot no longer stores the
unused `Move`; `create_undo` copies the complete board into the snapshot, and
`undo_move` restores it with one `memcpy`. This keeps all core and derived
state in lockstep by construction.

For a direct comparison, three start-position `perft 5` runs using the
step-1 implementation before the alias change reported `5.0e+06` NPS each.
Three runs after the alias change reported `4.8e+06`, `5.2e+06`, and
`5.2e+06` NPS. The post-change median is about 4% higher, but its range
overlaps the baseline and the displayed precision is coarse; this does not
show a dependable NPS change. This is a microbenchmark result from one
environment, not evidence of a general speedup or slowdown.
