# ChessE profile summary

- Git HEAD at recording: `41f0498775f9b6a4c00532122d47d58ec918c2ad`
- Profiled executable: `build/chessd_profile` (SHA-256 `a5b0e76488b632203354a3f9098c26386e81da6c9615dcd0e997bed0f6e441a4`)
- Workload: start position, search depth 8
- Recording: `build/perf.data`; user-space cycles, 999 Hz, frame-pointer call chains
- 26K of event 'cycles:u'

Percentages are perf's self overhead, weighted by sampled cycles, across
the full recording. Only entries of at least 1% are shown; startup,
libraries, and unresolved symbols may be included. Source links refer
to the working tree at report generation, not an immutable revision.

## Functions

| Self | Object | Function | Sampled source line |
| ---: | --- | --- | --- |
| 31.15% | `chessd_profile` | `[.] quiescence` | [src/engine/search.c:136](../src/engine/search.c#L136) |
| 17.50% | `chessd_profile` | `[.] move_score.isra.0` | [src/engine/search.c:65](../src/engine/search.c#L65) |
| 14.34% | `chessd_profile` | `[.] generate_legal_moves` | [src/engine/search.c:913](../src/engine/search.c#L913) |
| 7.47% | `libc.so.6` | `[.] __memset_avx512_unaligned_erms` | — |
| 5.06% | `chessd_profile` | `[.] negamax` | [src/engine/search.c:233](../src/engine/search.c#L233) |
| 4.63% | `chessd_profile` | `[.] bishop_attacks` | [src/engine/bitmap.c:414](../src/engine/bitmap.c#L414) |
| 3.84% | `chessd_profile` | `[.] recompute_derived_state` | [src/engine/chess.c:254](../src/engine/chess.c#L254) |
| 2.64% | `chessd_profile` | `[.] rook_attacks` | [src/engine/bitmap.c:401](../src/engine/bitmap.c#L401) |
| 2.40% | `chessd_profile` | `[.] get_piece` | [src/engine/chess.c:67](../src/engine/chess.c#L67) |
| 1.20% | `chessd_profile` | `[.] generate_pawn_moves` | [src/engine/search.c:426](../src/engine/search.c#L426) |
| 1.17% | `chessd_profile` | `[.] generate_bishop_moves` | [src/engine/search.c:656](../src/engine/search.c#L656) |
| 1.09% | `chessd_profile` | `[.] add_pawn_move` | [src/engine/search.c:417](../src/engine/search.c#L417) |
| 1.01% | `chessd_profile` | `[.] make_move` | [src/engine/chess.c:304](../src/engine/chess.c#L304) |

## Sampled source lines

| Self | Function | Source |
| ---: | --- | --- |
| 12.25% | `[.] quiescence` | [src/engine/search.c:136](../src/engine/search.c#L136) |
| 11.21% | `[.] quiescence` | [src/engine/search.c:130](../src/engine/search.c#L130) |
| 7.28% | `[.] move_score.isra.0` | [src/engine/search.c:65](../src/engine/search.c#L65) |
| 5.23% | `[.] move_score.isra.0` | [src/engine/search.c:91](../src/engine/search.c#L91) |
| 4.23% | `[.] quiescence` | [src/engine/search.c:131](../src/engine/search.c#L131) |
| 3.50% | `[.] generate_legal_moves` | [src/engine/search.c:913](../src/engine/search.c#L913) |
| 3.13% | `[.] move_score.isra.0` | [src/engine/search.c:88](../src/engine/search.c#L88) |
| 2.30% | `[.] generate_legal_moves` | [src/engine/search.c:936](../src/engine/search.c#L936) |
| 2.16% | `[.] __memset_avx512_unaligned_erms` | — |
| 2.13% | `[.] generate_legal_moves` | [src/engine/search.c:904](../src/engine/search.c#L904) |
| 2.12% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.95% | `[.] bishop_attacks` | [src/engine/bitmap.c:414](../src/engine/bitmap.c#L414) |
| 1.93% | `[.] recompute_derived_state` | [src/engine/chess.c:254](../src/engine/chess.c#L254) |
| 1.81% | `[.] bishop_attacks` | [src/engine/bitmap.c:413](../src/engine/bitmap.c#L413) |
| 1.75% | `[.] generate_legal_moves` | [src/engine/search.c:907](../src/engine/search.c#L907) |
| 1.49% | `[.] generate_legal_moves` | [src/engine/search.c:905](../src/engine/search.c#L905) |
| 1.38% | `[.] quiescence` | [src/engine/search.c:137](../src/engine/search.c#L137) |
| 1.37% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.08% | `[.] __memset_avx512_unaligned_erms` | — |
| 1.07% | `[.] negamax` | [src/engine/search.c:233](../src/engine/search.c#L233) |
| 1.07% | `[.] quiescence` | [src/engine/search.c:129](../src/engine/search.c#L129) |
| 1.07% | `[.] negamax` | [src/engine/search.c:166](../src/engine/search.c#L166) |
