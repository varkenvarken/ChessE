# ChessE profile summary

- Git HEAD at recording: `b11b31e08104ea9c12ea42e9d331b285c13174e0` (source/build files modified)
- Profiled executable: `build/chessd_profile` (SHA-256 `0ad12f44bba8077e8087d158592026fba4c76eb968e284a216f22b9edb4d94e1`)
- Workload: start position, search depth 7
- Recording: `build/perf.data`; user-space cycles, 999 Hz, frame-pointer call chains
- 5K of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording. Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 46.36% | `chessd_profile` | `[.] sliding_attacks` | [src/engine/bitmap.c:287](../src/engine/bitmap.c#L287) |
| 35.94% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 4.02% | `chessd_profile` | `[.] negamax` | [src/engine/search.c:37](../src/engine/search.c#L37) |
| 3.87% | `chessd_profile` | `[.] get_piece` | [src/engine/chess.c:54](../src/engine/chess.c#L54) |
| 3.87% | `chessd_profile` | `[.] make_move` | [src/engine/chess.c:236](../src/engine/chess.c#L236) |
| 2.42% | `chessd_profile` | `[.] generate_legal_moves` | [src/engine/search.c:621](../src/engine/search.c#L621) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 13.22% | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 12.07% | `[.] sliding_attacks` | [src/engine/bitmap.c:287](../src/engine/bitmap.c#L287) |
| 10.94% | `[.] sliding_attacks` | [src/engine/bitmap.c:283](../src/engine/bitmap.c#L283) |
| 8.05% | `[.] sliding_attacks` | [src/engine/bitmap.c:278](../src/engine/bitmap.c#L278) |
| 3.68% | `[.] sliding_attacks` | [src/engine/bitmap.c:275](../src/engine/bitmap.c#L275) |
| 3.07% | `[.] sliding_attacks` | [src/engine/bitmap.c:292](../src/engine/bitmap.c#L292) |
| 3.07% | `[.] negamax` | [src/engine/search.c:37](../src/engine/search.c#L37) |
| 2.88% | `[.] sliding_attacks` | [src/engine/bitmap.c:286](../src/engine/bitmap.c#L286) |
| 2.10% | `[.] sliding_attacks` | [include/bitmap.h:17](../include/bitmap.h#L17) |
| 1.56% | `[.] get_piece` | [src/engine/chess.c:54](../src/engine/chess.c#L54) |
| 1.53% | `[.] recompute_derived_state` | [src/engine/chess.c:84](../src/engine/chess.c#L84) |
| 1.51% | `[.] sliding_attacks` | [include/bitmap.h:25](../include/bitmap.h#L25) |
| 1.48% | `[.] sliding_attacks` | [src/engine/bitmap.c:300](../src/engine/bitmap.c#L300) |
| 1.42% | `[.] generate_legal_moves` | [src/engine/search.c:621](../src/engine/search.c#L621) |
| 1.32% | `[.] recompute_derived_state` | [include/bitmap.h:17](../include/bitmap.h#L17) |
| 1.23% | `[.] get_piece` | [src/engine/chess.c:47](../src/engine/chess.c#L47) |
| 1.21% | `[.] recompute_derived_state` | [include/bitmap.h:25](../include/bitmap.h#L25) |
| 1.05% | `[.] recompute_derived_state` | [src/engine/chess.c:94](../src/engine/chess.c#L94) |
| 1.02% | `[.] recompute_derived_state` | [src/engine/chess.c:155](../src/engine/chess.c#L155) |
