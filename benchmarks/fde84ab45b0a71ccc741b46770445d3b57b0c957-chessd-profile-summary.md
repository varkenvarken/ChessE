# ChessE profile summary

- Git HEAD at recording: `fde84ab45b0a71ccc741b46770445d3b57b0c957`
- Profiled executable: `build/chessd_profile` (SHA-256 `020825ad234e7c9ced63a17ed4a88537adc7da4ea61070c8eb90d0cabbccb557`)
- Workload: start position, search depth 8
- Recording: `build/perf.data`; user-space cycles, 999 Hz, frame-pointer call chains
- 5K of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording. Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 51.52% | `chessd_profile` | `[.] make_move` | [src/engine/chess.c:167](../src/engine/chess.c#L167) |
| 33.98% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 3.71% | `libc.so.6` | `[.] __memset_avx512_unaligned_erms` | — |
| 2.09% | `chessd_profile` | `[.] bishop_attacks` | [src/engine/bitmap.c:379](../src/engine/bitmap.c#L379) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 49.27% | `[.] make_move` | — |
| 14.41% | `[.] recompute_derived_state` | [src/engine/chess.c:77](../src/engine/chess.c#L77) |
| 14.03% | `[.] recompute_derived_state` | [src/engine/chess.c:76](../src/engine/chess.c#L76) |
| 4.20% | `[.] recompute_derived_state` | [src/engine/chess.c:74](../src/engine/chess.c#L74) |
| 1.16% | `[.] bishop_attacks` | [src/engine/bitmap.c:379](../src/engine/bitmap.c#L379) |
| 1.11% | `[.] __memset_avx512_unaligned_erms` | — |
