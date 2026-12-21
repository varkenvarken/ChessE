# ChessE profile summary

- Git HEAD at recording: `41f0498775f9b6a4c00532122d47d58ec918c2ad` (source/build files modified)
- Profiled executable: `build/chessd_profile` (SHA-256 `a5b0e76488b632203354a3f9098c26386e81da6c9615dcd0e997bed0f6e441a4`)
- Workload: all positions in `scripts/benchmark_positions.fen`, search depth 6
- Position suite SHA-256 at report generation: `ab4b409f7fd157715f1b81113ce646c532b7325871ce2d658d4bc84d0fc41fcb`
- Recording: `build/perf.data`; user-space cycles, 999 Hz, frame-pointer call chains
- 78K of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording, so positions with more sampled cycles contribute more.
Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 35.51% | `chessd_profile` | `[.] quiescence` | [src/engine/search.c:130](../src/engine/search.c#L130) |
| 22.98% | `chessd_profile` | `[.] move_score.isra.0` | [src/engine/search.c:65](../src/engine/search.c#L65) |
| 13.19% | `chessd_profile` | `[.] generate_legal_moves` | [src/engine/search.c:913](../src/engine/search.c#L913) |
| 5.52% | `libc.so.6` | `[.] __memset_avx512_unaligned_erms` | — |
| 4.28% | `chessd_profile` | `[.] bishop_attacks` | [src/engine/bitmap.c:414](../src/engine/bitmap.c#L414) |
| 3.48% | `chessd_profile` | `[.] get_piece` | [src/engine/chess.c:67](../src/engine/chess.c#L67) |
| 2.79% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:254](../src/engine/chess.c#L254) |
| 2.41% | `chessd_profile` | `[.] rook_attacks` | [src/engine/bitmap.c:401](../src/engine/bitmap.c#L401) |
| 1.19% | `chessd_profile` | `[.] negamax` | [src/engine/search.c:233](../src/engine/search.c#L233) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 13.31% | `[.] quiescence` | [src/engine/search.c:130](../src/engine/search.c#L130) |
| 12.37% | `[.] quiescence` | [src/engine/search.c:136](../src/engine/search.c#L136) |
| 9.43% | `[.] move_score.isra.0` | [src/engine/search.c:65](../src/engine/search.c#L65) |
| 7.07% | `[.] move_score.isra.0` | [src/engine/search.c:91](../src/engine/search.c#L91) |
| 6.12% | `[.] quiescence` | [src/engine/search.c:131](../src/engine/search.c#L131) |
| 3.11% | `[.] move_score.isra.0` | [src/engine/search.c:88](../src/engine/search.c#L88) |
| 2.99% | `[.] generate_legal_moves` | [src/engine/search.c:913](../src/engine/search.c#L913) |
| 2.14% | `[.] generate_legal_moves` | [src/engine/search.c:904](../src/engine/search.c#L904) |
| 1.99% | `[.] bishop_attacks` | [src/engine/bitmap.c:414](../src/engine/bitmap.c#L414) |
| 1.89% | `[.] generate_legal_moves` | [src/engine/search.c:936](../src/engine/search.c#L936) |
| 1.80% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.54% | `[.] generate_legal_moves` | [src/engine/search.c:905](../src/engine/search.c#L905) |
| 1.52% | `[.] bishop_attacks` | [src/engine/bitmap.c:413](../src/engine/bitmap.c#L413) |
| 1.49% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.49% | `[.] generate_legal_moves` | [src/engine/search.c:907](../src/engine/search.c#L907) |
| 1.38% | `[.] quiescence` | [src/engine/search.c:137](../src/engine/search.c#L137) |
| 1.32% | `[.] get_piece` | [src/engine/chess.c:67](../src/engine/chess.c#L67) |
| 1.31% | `[.] quiescence` | [src/engine/search.c:129](../src/engine/search.c#L129) |
| 1.25% | `[.] move_score.isra.0` | [src/engine/search.c:86](../src/engine/search.c#L86) |
| 1.24% | `[.] recompute_derived_state` | [src/engine/chess.c:254](../src/engine/chess.c#L254) |
