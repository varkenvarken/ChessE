# piece square values from https://chessprogramming.org/Simplified_Evaluation_Function#piece-square-tables

import argparse

# note that these tables are from White's perspective; for Black, the rows are mirrored vertically, 
# so in the tables below the first row corresponds to White's rank 8 and the last row corresponds to White's rank 1.
pawn = [
    [0, 0, 0, 0, 0, 0, 0, 0],
    [50, 50, 50, 50, 50, 50, 50, 50],
    [10, 10, 20, 30, 30, 20, 10, 10],
    [5, 5, 10, 25, 25, 10, 5, 5],
    [0, 0, 0, 20, 20, 0, 0, 0],
    [5, -5, -10, 0, 0, -10, -5, 5],
    [5, 10, 10, -20, -20, 10, 10, 5],
    [0, 0, 0, 0, 0, 0, 0, 0],
]

knight = [
    [-50, -40, -30, -30, -30, -30, -40, -50],
    [-40, -20, 0, 0, 0, 0, -20, -40],
    [-30, 0, 10, 15, 15, 10, 0, -30],
    [-30, 5, 15, 20, 20, 15, 5, -30],
    [-30, 0, 15, 20, 20, 15, 0, -30],
    [-30, 5, 10, 15, 15, 10, 5, -30],
    [-40, -20, 0, 5, 5, 0, -20, -40],
    [-50, -40, -30, -30, -30, -30, -40, -50],
]

bishop = [
    [-20, -10, -10, -10, -10, -10, -10, -20],
    [-10, 0, 0, 0, 0, 0, 0, -10],
    [-10, 0, 5, 10, 10, 5, 0, -10],
    [-10, 5, 5, 10, 10, 5, 5, -10],
    [-10, 0, 10, 10, 10, 10, 0, -10],
    [-10, 10, 10, 10, 10, 10, 10, -10],
    [-10, 5, 0, 0, 0, 0, 5, -10],
    [-20, -10, -10, -10, -10, -10, -10, -20],
]

rooks = [
    [0, 0, 0, 0, 0, 0, 0, 0],
    [5, 10, 10, 10, 10, 10, 10, 5],
    [-5, 0, 0, 0, 0, 0, 0, -5],
    [-5, 0, 0, 0, 0, 0, 0, -5],
    [-5, 0, 0, 0, 0, 0, 0, -5],
    [-5, 0, 0, 0, 0, 0, 0, -5],
    [-5, 0, 0, 0, 0, 0, 0, -5],
    [0, 0, 0, 5, 5, 0, 0, 0],
]

queen = [
    [-20, -10, -10, -5, -5, -10, -10, -20],
    [-10, 0, 0, 0, 0, 0, 0, -10],
    [-10, 0, 5, 5, 5, 5, 0, -10],
    [-5, 0, 5, 5, 5, 5, 0, -5],
    [0, 0, 5, 5, 5, 5, 0, -5],
    [-10, 5, 5, 5, 5, 5, 0, -10],
    [-10, 0, 5, 0, 0, 0, 0, -10],
    [-20, -10, -10, -5, -5, -10, -10, -20],
]

king_middlegame = [
    [-30, -40, -40, -50, -50, -40, -40, -30],
    [-30, -40, -40, -50, -50, -40, -40, -30],
    [-30, -40, -40, -50, -50, -40, -40, -30],
    [-30, -40, -40, -50, -50, -40, -40, -30],
    [-20, -30, -30, -40, -40, -30, -30, -20],
    [-10, -20, -20, -20, -20, -20, -20, -10],
    [20, 20, 0, 0, 0, 0, 20, 20],
    [20, 30, 10, 0, 0, 10, 30, 20],
]

king_endgame = [
    [-50, -40, -30, -20, -20, -30, -40, -50],
    [-30, -20, -10, 0, 0, -10, -20, -30],
    [-30, -10, 20, 30, 30, 20, -10, -30],
    [-30, -10, 30, 40, 40, 30, -10, -30],
    [-30, -10, 30, 40, 40, 30, -10, -30],
    [-30, -10, 20, 30, 30, 20, -10, -30],
    [-30, -30, 0, 0, 0, 0, -30, -30],
    [-50, -30, -30, -30, -30, -30, -30, -50],
]


TABLES = (
    ("pawn", pawn),
    ("knight", knight),
    ("bishop", bishop),
    ("rook", rooks),
    ("queen", queen),
    ("king_middlegame", king_middlegame),
    ("king_endgame", king_endgame),
)


def masks_for(table: list[list[int]], value: int, side: int) -> int:
    return sum(
        1 << (rank * 8 + file)
        for rank in range(8)
        for file in range(8)
        if table[7 - rank if side == 0 else rank][file] == value
    )


def generate(header: bool) -> None:
    for name, table in TABLES:
        if len(table) != 8 or any(len(row) != 8 for row in table):
            raise ValueError(f"{name}: expected an 8 by 8 table")
        values = sorted({value for row in table for value in row if value != 0})
        if not values:
            raise ValueError(f"{name}: table must contain a nonzero value")
        size = f"{name.upper()}_UNIQUE_PS_VALUES"
        if header:
            print(f"#define {size} {len(values)}")
            print(f"extern const int {name}_ps_values[{size}];")
            print(f"extern const uint64_t {name}_piece_square_tables[2][{size}];")
        else:
            print(f"const int {name}_ps_values[{size}] = "
                  f"{{{', '.join(map(str, values))}}};")
            print(f"const uint64_t {name}_piece_square_tables[2][{size}] = {{")
            for side in range(2):
                print("    {")
                for value in values:
                    print(f"        UINT64_C(0x{masks_for(table, value, side):016x}),")
                print("    },")
            print("};")
        print()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Generate piece-square masks and values for eval.c or eval.h."
    )
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--header", action="store_true", help="emit declarations for eval.h")
    output.add_argument("--source", action="store_true", help="emit definitions for eval.c (default)")
    args = parser.parse_args()
    generate(header=args.header)

