# ChessE profile summary

- Git HEAD at recording: `0ba8d5659a5f9b4b8602ea280d2e5d36fe4088f3` (source/build files modified)
- Profiled executable: `build/chessd_profile` (SHA-256 `0ad12f44bba8077e8087d158592026fba4c76eb968e284a216f22b9edb4d94e1`)
- Workload: start position, search depth 7
- Recording: `build/perf-user.data`; user-space cycles, 99 Hz, frame-pointer call chains
- 528  of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording. Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 47.62% | `chessd_profile` | `[.] sliding_attacks` | [src/engine/bitmap.c:287](../src/engine/bitmap.c#L287) |
| 34.89% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 5.59% | `chessd_profile` | `[.] make_move` | [src/engine/chess.c:236](../src/engine/chess.c#L236) |
| 3.99% | `chessd_profile` | `[.] get_piece` | [src/engine/chess.c:47](../src/engine/chess.c#L47) |
| 2.69% | `chessd_profile` | `[.] __popcountdi2` | — |
| 1.60% | `chessd_profile` | `[.] generate_legal_moves` | [src/engine/search.c:621](../src/engine/search.c#L621) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 15.94% | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 13.20% | `[.] sliding_attacks` | [src/engine/bitmap.c:287](../src/engine/bitmap.c#L287) |
| 12.23% | `[.] sliding_attacks` | [src/engine/bitmap.c:283](../src/engine/bitmap.c#L283) |
| 7.37% | `[.] sliding_attacks` | [src/engine/bitmap.c:278](../src/engine/bitmap.c#L278) |
| 3.02% | `[.] sliding_attacks` | [include/bitmap.h:17](../include/bitmap.h#L17) |
| 2.74% | `[.] sliding_attacks` | [src/engine/bitmap.c:286](../src/engine/bitmap.c#L286) |
| 2.69% | `[.] __popcountdi2` | — |
| 2.64% | `[.] sliding_attacks` | [src/engine/bitmap.c:275](../src/engine/bitmap.c#L275) |
| 2.41% | `[.] sliding_attacks` | [src/engine/bitmap.c:292](../src/engine/bitmap.c#L292) |
| 1.62% | `[.] recompute_derived_state` | [src/engine/chess.c:84](../src/engine/chess.c#L84) |
| 1.58% | `[.] sliding_attacks` | [src/engine/bitmap.c:300](../src/engine/bitmap.c#L300) |
| 1.42% | `[.] sliding_attacks` | [include/bitmap.h:25](../include/bitmap.h#L25) |
| 1.39% | `[.] get_piece` | [src/engine/chess.c:47](../src/engine/chess.c#L47) |
| 1.21% | `[.] get_piece` | [src/engine/chess.c:54](../src/engine/chess.c#L54) |
| 1.19% | `[.] recompute_derived_state` | [include/bitmap.h:17](../include/bitmap.h#L17) |
| 1.01% | `[.] recompute_derived_state` | [src/engine/chess.c:85](../src/engine/chess.c#L85) |
| 1.01% | `[.] make_move` | [src/engine/chess.c:236](../src/engine/chess.c#L236) |
| 1.01% | `[.] recompute_derived_state` | [include/bitmap.h:25](../include/bitmap.h#L25) |
