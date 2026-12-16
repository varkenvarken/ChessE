#ifndef BITMAP_H
#define BITMAP_H

#include <stdint.h>
#include <stdbool.h>

static inline int count(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(x);
#else
    return popcount64_swar(x);
#endif
}

static inline int lsb_index(uint64_t x){
    if( x == 0) return -1;
    return __builtin_ctzll(x);
}

/* Clear the least significant set bit in *bits and return its index (0-63).
 * bits must be non-null; an empty bitmap is unchanged and returns -1. */
static inline int pop_lsb(uint64_t *bits){
    int index = lsb_index(*bits);
    /* x & (x - 1) clears the lowest set bit and leaves zero unchanged. */
    *bits &= *bits - 1;
    return index;
}

static inline uint64_t set_bit(int field){
    return 1ULL << field;
}

#define a1 0x0000000000000001ULL
#define b1 0x0000000000000002ULL
#define c1 0x0000000000000004ULL
#define d1 0x0000000000000008ULL
#define e1 0x0000000000000010ULL
#define f1 0x0000000000000020ULL
#define g1 0x0000000000000040ULL
#define h1 0x0000000000000080ULL
#define a2 0x0000000000000100ULL
#define b2 0x0000000000000200ULL
#define c2 0x0000000000000400ULL
#define d2 0x0000000000000800ULL
#define e2 0x0000000000001000ULL
#define f2 0x0000000000002000ULL
#define g2 0x0000000000004000ULL
#define h2 0x0000000000008000ULL
#define a3 0x0000000000010000ULL
#define b3 0x0000000000020000ULL
#define c3 0x0000000000040000ULL
#define d3 0x0000000000080000ULL
#define e3 0x0000000000100000ULL
#define f3 0x0000000000200000ULL
#define g3 0x0000000000400000ULL
#define h3 0x0000000000800000ULL
#define a4 0x0000000001000000ULL
#define b4 0x0000000002000000ULL
#define c4 0x0000000004000000ULL
#define d4 0x0000000008000000ULL
#define e4 0x0000000010000000ULL
#define f4 0x0000000020000000ULL
#define g4 0x0000000040000000ULL
#define h4 0x0000000080000000ULL
#define a5 0x0000000100000000ULL
#define b5 0x0000000200000000ULL
#define c5 0x0000000400000000ULL
#define d5 0x0000000800000000ULL
#define e5 0x0000001000000000ULL
#define f5 0x0000002000000000ULL
#define g5 0x0000004000000000ULL
#define h5 0x0000008000000000ULL
#define a6 0x0000010000000000ULL
#define b6 0x0000020000000000ULL
#define c6 0x0000040000000000ULL
#define d6 0x0000080000000000ULL
#define e6 0x0000100000000000ULL
#define f6 0x0000200000000000ULL
#define g6 0x0000400000000000ULL
#define h6 0x0000800000000000ULL
#define a7 0x0001000000000000ULL
#define b7 0x0002000000000000ULL
#define c7 0x0004000000000000ULL
#define d7 0x0008000000000000ULL
#define e7 0x0010000000000000ULL
#define f7 0x0020000000000000ULL
#define g7 0x0040000000000000ULL
#define h7 0x0080000000000000ULL
#define a8 0x0100000000000000ULL
#define b8 0x0200000000000000ULL
#define c8 0x0400000000000000ULL
#define d8 0x0800000000000000ULL
#define e8 0x1000000000000000ULL
#define f8 0x2000000000000000ULL
#define g8 0x4000000000000000ULL
#define h8 0x8000000000000000ULL

typedef enum {
	DIR_N  = 0,
	DIR_NE  = 1,
	DIR_E  = 2,
	DIR_SE  = 3,
	DIR_S  = 4,
	DIR_SW  = 5,
	DIR_W  = 6,
	DIR_NW  = 7,
} dir_t;

// rays from field, not including self. usage: rays[int][dir_t]
extern const uint64_t rays[64][8];
// rays from field, including self. usage: rays_self[int][dir_t]
extern const uint64_t rays_self[64][8];
// knight moves from field. usage: knight_destinations[int]
extern const uint64_t knight_destination[64];
// king moves from field. usage: king_destinations[int]
extern const uint64_t king_destination[64];

uint64_t sliding_attacks(int square, uint64_t occupancy_us, uint64_t occupancy_them, int direction);

#endif
