# ChessE profile summary

- Git HEAD at recording: `476a202870c55eafb1d78873897009ca24956cc9` (source/build files modified)
- Profiled executable: `build/chessd_profile` (SHA-256 `deb755ce7f883321afdbe6cacad6852dd8e5e055cd985f33f58f8bb7e76a41e1`)
- Workload: start position, search depth 8
- Recording: `build/perf.data`; user-space cycles, 999 Hz, frame-pointer call chains
- 3K of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording. Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 28.28% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:76](../src/engine/chess.c#L76) |
| 17.40% | `chessd_profile` | `[.] negamax` | [src/engine/search.c:37](../src/engine/search.c#L37) |
| 16.87% | `chessd_profile` | `[.] make_move` | [src/engine/chess.c:167](../src/engine/chess.c#L167) |
| 12.58% | `chessd_profile` | `[.] generate_legal_moves` | [src/engine/search.c:650](../src/engine/search.c#L650) |
| 6.54% | `libc.so.6` | `[.] __memset_avx512_unaligned_erms` | — |
| 3.96% | `chessd_profile` | `[.] bishop_attacks` | [src/engine/bitmap.c:379](../src/engine/bitmap.c#L379) |
| 2.55% | `chessd_profile` | `[.] rook_attacks` | [src/engine/bitmap.c:373](../src/engine/bitmap.c#L373) |
| 1.96% | `chessd_profile` | `[.] search_stopped` | [src/engine/search.c:20](../src/engine/search.c#L20) |
| 1.36% | `chessd_profile` | `[.] generate_pawn_moves` | [src/engine/search.c:333](../src/engine/search.c#L333) |
| 1.34% | `chessd_profile` | `[.] add_pawn_move` | [src/engine/search.c:184](../src/engine/search.c#L184) |
| 1.10% | `chessd_profile` | `[.] eval_position` | [src/engine/eval.c:18](../src/engine/eval.c#L18) |
| 1.01% | `chessd_profile` | `[.] get_piece` | [src/engine/chess.c:47](../src/engine/chess.c#L47) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 15.43% | `[.] recompute_derived_state` | [src/engine/chess.c:76](../src/engine/chess.c#L76) |
| 15.15% | `[.] negamax` | [src/engine/search.c:37](../src/engine/search.c#L37) |
| 14.92% | `[.] make_move` | — |
| 9.53% | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 3.28% | `[.] generate_legal_moves` | [src/engine/search.c:650](../src/engine/search.c#L650) |
| 2.49% | `[.] recompute_derived_state` | [src/engine/chess.c:74](../src/engine/chess.c#L74) |
| 2.03% | `[.] generate_legal_moves` | [src/engine/search.c:667](../src/engine/search.c#L667) |
| 1.79% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.73% | `[.] generate_legal_moves` | [src/engine/search.c:644](../src/engine/search.c#L644) |
| 1.62% | `[.] generate_legal_moves` | [src/engine/search.c:640](../src/engine/search.c#L640) |
| 1.56% | `[.] bishop_attacks` | [src/engine/bitmap.c:379](../src/engine/bitmap.c#L379) |
| 1.43% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.33% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.33% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.29% | `[.] generate_legal_moves` | [src/engine/search.c:642](../src/engine/search.c#L642) |
| 1.17% | `[.] bishop_attacks` | [src/engine/bitmap.c:378](../src/engine/bitmap.c#L378) |
| 1.00% | `[.] bishop_attacks` | [src/engine/bitmap.c:380](../src/engine/bitmap.c#L380) |
