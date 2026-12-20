# towards a real engine

## intro

We now have pretty fast and well tested move generation that works with our naive, piece count only, evaluation function and plain negamax routine.

I ran a tournament against stockfish set at elo 1350, and the current implementation never wins at all; that is a good point to start making searching more efficient. We will not touch the evaluation function itself but leave that for later, as i like to do that myself, mainly because it sounds like fun and it allows us to cleanly separate the effectiveness of position evaluation versus efficient search.

## implementation plan

I want you to implement the following things:

1. iterative deepening, with the usual principal variation adminstration. preferably i want the uci engine to also reply with information about all the chosen moves in the PV chain (i.e. not just the best move at the first ply), and i also would like to get info back about the deepest ply reached in the search (which is interesting in time control go commands because we expect to get deeper as searching efficiency improves and also to see later how deep quiescence serach goes),
2. simple move ordering, based on the MVV-LVA (Most Valuable Victim – Least Valuable Aggressor) heuristic,
3. transposition tables and zobrist hashing,
4. stale mate detection and 50 moves rule, and finally
5. quiescence search.

Implement these steps one at a time and document your changes in the file `notes/towards-a-real-engine.md`.

It is important to :

- test each step, no step should be considered completed if tests fail, and problems should be fixed and documented before commiting,
- commit after each step (which also causes the chessd executable to be saved in the history/ folder),
- run a `make benchmark` at depth 6, just to keep track of how much these changes affect raw NPS, and
- add the name of this saved executable to a table in `notes/towards-a-real-engine.md` with the step number and the name of the executable.

## Progress

| Step | Executable |
| --- | --- |
| 1 | `history/20261220-12:41:53-d7248a1-chessd` |
| 2 | `history/20261220-12:42:41-c52d03f-chessd` |
| 3 | `history/20261220-12:44:54-39486ea-chessd` |
| 4 | `history/20261220-12:45:33-e3ce8be-chessd` |
| 5 | `history/20261220-12:48:11-8ab21f5-chessd` |

### 1. Iterative deepening and principal variation

- Added depth-by-depth iterative deepening to `search_position`.
- Kept the last fully completed iteration as the reported result and best move.
- Added a principal-variation array to `SearchResult` and printed it with UCI `info ... pv`.
- Preserved node-limit, time-limit, and stop cancellation behavior.
- Added the principal-variation first-move/state-restoration assertion to engine tests.
- Verified with `make test` and ran `make benchmark BENCHMARK_DEPTH=6`.

### 2. MVV-LVA move ordering

- Added capture ordering using victim value minus aggressor value.
- Included en-passant victims and promotion value in the move score.
- Added a focused engine regression test for a rook capture of a queen.

### 3. Zobrist hashing and transposition tables

- Added a deterministic zobrist key to `Board`, recomputed after setup and make/move-unmake.
- Added a 65,536-entry per-search transposition table with exact/lower/upper bounds.
- Reused TT move hints to improve move ordering and PV propagation.

### 4. Stalemate and fifty-move handling

- Preserved stalemate and checkmate terminal-score handling.
- Added a fifty-move draw at 100 halfmoves, with checkmate generated before the draw.
- Included the halfmove count in the zobrist key so TT entries remain draw-state correct.

### 5. Quiescence search

- Added capture-and-promotion-only search at and beyond the leaf horizon.
- Added stand-pat cutoff, check evasions, and MVV-LVA ordering inside quiescence.
- Preserved mate, stalemate, and fifty-move precedence before leaf evaluation.

I myself will then later run a series of tournaments of these executables against stockfish and between themselves to establish their relative strengths.