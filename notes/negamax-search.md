# Negamax: iterative deepening, principal variation and move ordering

Reviewed against commit `4def480a6e73d2f823753da0bcc4a69d8acff0d6`.
This is based on source inspection only. No timing, node-count comparison or
other performance measurement was performed; ordering benefits are hypotheses
until evaluated separately.

## First fix the root search

`src/engine/search.c:36-87` implements fail-hard alpha-beta negamax, but
`search_position` first searches the entire root to obtain a score, discards
the internal best move, then searches every root move again with full windows
(`search.c:89-142`). Since a child's score normally cannot be *greater* than
the already computed root optimum, the strict `score > result.score` test can
leave `legal.moves[0]` as the reported move even when it is not optimal.
The second pass also starts child `ply` at 0 rather than 1, skewing mate
distance. It does not consistently stop its loop on cancellation. Root score,
move and reported depth can therefore disagree.

Replace both passes with a **single root move loop** that records the best
move and score from the same completed search. Start the root at ply 0 and
children at ply 1, propagate `-beta, -alpha`, update root alpha across moves
and always undo before propagating a stop. Use an initial window wider than
all valid scores, with a defined maximum ply and no integer-negation overflow;
reserve the mate-score range so material evaluations cannot collide with it.
Establish deterministic tie behavior (for example first in ordered list).
This fix is a prerequisite for meaningful PV and iterative-deepening tests.

There are additional limits to a correctness claim: at depth zero a
non-checked stalemate is evaluated as material rather than draw, and a checked
position with legal evasions is statically evaluated without searching them.
Repetition and move-count draws are not handled by this search. Decide and
test terminal/horizon semantics separately; do not mistake equality with
today's search for complete chess correctness.

## Iterative deepening and cancellation

Yes: `SearchLimits` already carries depth, nodes, time and a stop flag, and
`SearchResult.depth` is described as completed depth in `include/search.h`.
Run complete root searches at depths 1 through the requested maximum, using
one `SearchContext` and one absolute deadline for the whole call. Publish
`best_move`, score, depth and PV **together only after** an iteration completes;
count nodes cumulatively across iterations, including aborted work. Retain
the previous completed result if a later iteration stops. This repeats shallow
work, but provides a usable anytime result and gives the next iteration a
good candidate to search first, potentially saving deeper alpha-beta work.

Make interruption explicit, not the current ambiguous `return 0`: return a
completion flag alongside the score, or propagate a context abort flag checked
after every child has been undone. Define a consistent node-budget convention
(check before entering a node so no more than the budget is visited, count
the root once per iteration, and do not treat completing exactly at the limit
as an aborted iteration). Check stop and deadline at entry and between root
children; initialization/legal generation may still delay responsiveness.
If stopped before depth 1 completes, return a documented depth-0 fallback:
the first legal move, with no claimed searched score or PV. If there are no
legal root moves, retain null move and the appropriate terminal score.

Bound depth and ply consistently: `handle_go` currently accepts depths up to
`UINT_MAX` (`src/uci/main.c:101-115`), but recursion takes `int` and future PV
arrays need fixed bounds. Validate the public API and UCI limit against an
explicit supported maximum; guard the loop from unsigned wraparound. Define
whether depth 0 still selects the current default 64. No allocation or
locking is needed inside the recursive hot path.

## Recording and reporting the PV

Use bounded per-ply PV rows and lengths in search-owned storage, plus a
completed-iteration copy in `SearchResult` or an equivalent owned result.
Clear a node's row when it is entered. When a child returns successfully
and improves alpha at a node where an exact line is being retained, prepend
the current move to that child's row. A beta cutoff is a bound, not an exact
score: do not present its local line as an independently exact PV. Full-window
completed root results can use the best child's line; document that the line
can terminate early at a leaf or terminal position. Do not copy stale child
rows from a prior sibling or an interrupted search, and bound every copy.

For next-iteration ordering, keep the previous **completed** PV separately.
Try its move first only while the current path matches the previous PV prefix;
match it against the generated legal moves using `MovesAreEqual` (from, to,
promotion), and use the generated move's actual type. Never apply a stale PV
move directly to a different position. This needs no transposition table.

`src/uci/main.c:33-53` currently prints one final `info depth ...` line and
`bestmove`, with no PV. A minimal change can append `pv` and serialize the
completed line by replaying it on a copy of the root board, using existing
move-to-text conversion and restoring/retaining the worker board. If live
per-iteration updates are desired, add a worker-owned callback called only
after a completed iteration, flush output, and keep `bestmove` emitted exactly
once on completion/stop. Avoid claiming a completed score or PV for the
depth-0 fallback. Terminal roots must still emit `bestmove 0000`.

## Move ordering options

`move_score` currently always returns zero (`search.c:28-34`), yet the
selection loop rescans the remainder at every move. It therefore changes no
ordering while doing quadratic comparisons. With a nonconstant score,
calculate each move's score once into a parallel array; incremental
best-selection can avoid sorting the rest after a cutoff, while a stable
insertion sort is a simple alternative. Compare their maintenance costs
before choosing; neither guarantees a speedup.

Suggested staged ordering, always preserving the complete legal move set:

1. Previous completed PV move first when its prefix matches.
2. Captures and promotions next, with a simple MVV-LVA-style score
   (victim value first, lower attacker value as a tie-breaker), and promotion
   gain using `piece_values` from `src/engine/eval.c`. `MOVE_EN_PASSANT`
   captures a pawn off the destination; capture promotions are currently
   tagged `MOVE_PROMOTION`, not `MOVE_CAPTURE`, so inspect destination
   occupancy and promotion as well as type. Never index `PIECE_NONE` (255)
   into `piece_values`. MVV-LVA is only a heuristic: a valuable-looking
   capture may lose material.
3. If justified later, keep one or two quiet **killer moves** per ply that
   previously caused a beta cutoff, and a bounded/decaying history score for
   other quiet moves keyed by side/from/to. Update only on completed cutoffs;
   verify a stored move is in the current legal list. Use deterministic ties.
4. A transposition table and its stored best move can further improve ordering,
   but is a larger independent feature: keys must cover all position state
   relevant to legal moves, entries need key/depth/bound verification and mate
   distance normalization, and repetition/history-dependent draws need
   separate treatment. A hash move must be validated against legal moves.
   Static exchange evaluation or check-first ordering are also possible later,
   but their extra cost and tactical assumptions make them poor first steps.

Searching plausible best moves first can raise alpha earlier and trigger
`alpha >= beta` cutoffs, avoiding sibling subtrees. None of these heuristics
should prune a move themselves or change the full-width minimax score.

## Testable implementation sequence

- Add a small, independent, deterministic full-width reference negamax in
  `tests/test_engine.c` with explicitly matching leaf/terminal and mate-ply
  semantics. On shallow positions compare root score and verify that the
  reported move has that score; include a position whose optimal move is not
  first in generated order, mate-in-one and forced loss, root checkmate and
  stalemate, and ties. Check the board is restored on all exits.
- Add iterative deepening only after the root fix. Compare a completed depth
  N iteration to the reference depth N result, not to the existing broken
  root pass. With deterministic node limits and a pre-set stop flag, test
  interruption before depth 1, during a later iteration, and exactly at a
  completed-node boundary; assert last completed depth/move/score/PV remain
  coherent and cumulative nodes respect the chosen convention. Use an
  injectable monotonic clock or equivalent deterministic seam for deadline
  tests rather than relying on sleeps.
- Replay every reported PV from a root copy: each move must appear in that
  position's legal list, PV[0] must equal best move, its length must fit the
  completed depth and it must stop at a terminal position or horizon.
  Exercise promotion, castling and en passant in PV serialization, a
  one-move line, terminal root and interrupted deeper search.
- Test ordering on/off against the same shallow reference score, allowing
  different equally optimal moves; assert no moves are lost or duplicated and
  explicitly cover en passant and capture promotion scoring. Verify mate
  distance and bound handling, including cutoff and no-cutoff paths.
- Add UCI tests for `go depth`, `go nodes`, and stop: exactly one legal
  `bestmove`, completed-depth info/PV only when available, legal replayable
  PV, and `0000` for terminal positions. Run `make test`; these are behavioral
  tests, not evidence that the ordering is faster.
