from enum import Enum

MASK_64 = 0xFFFFFFFFFFFFFFFF

FILE_A = 0x0101010101010101
FILE_H = 0x8080808080808080
RANK_1 = 0x00000000000000FF
RANK_8 = 0xFF00000000000000


class Direction(Enum):
    # (dx, dy, bit_shift, disallowed_source_mask)
    N = (0, 1, 8, RANK_8)
    NE = (1, 1, 9, RANK_8 | FILE_H)
    E = (1, 0, 1, FILE_H)
    SE = (1, -1, -7, RANK_1 | FILE_H)
    S = (0, -1, -8, RANK_1)
    SW = (-1, -1, -9, RANK_1 | FILE_A)
    W = (-1, 0, -1, FILE_A)
    NW = (-1, 1, 7, RANK_8 | FILE_A)

    def __init__(self, dx: int, dy: int, shift: int, disallowed_mask: int) -> None:
        self.dx = dx
        self.dy = dy
        self.shift = shift
        self.disallowed_mask = disallowed_mask
        self.safe_mask = (~disallowed_mask) & MASK_64

    @property
    def opposite(self) -> "Direction":
        return Direction((-self.dx, -self.dy))

    @classmethod
    def _missing_(cls, value: object) -> "Direction | None":
        if isinstance(value, tuple) and len(value) == 2:
            for member in cls:
                if (member.dx, member.dy) == value:
                    return member
        return None

    def mask_for_shift(self, bitboard: int) -> int:
        return (bitboard & MASK_64) & self.safe_mask

    def step(self, bitboard: int) -> int:
        masked = self.mask_for_shift(bitboard)
        if self.shift > 0:
            return (masked << self.shift) & MASK_64
        return (masked >> (-self.shift)) & MASK_64


# Precomputed ray masks: RAYS[direction][square] -> 64-bit integer
RAYS: dict[Direction, list[int]] = {}


def _build_rays() -> dict[Direction, list[int]]:
    tables: dict[Direction, list[int]] = {}
    for direction in Direction:
        sq_rays: list[int] = []
        for sq in range(64):
            ray = 0
            curr = direction.step(1 << sq)
            while curr:
                ray |= curr
                curr = direction.step(curr)
            sq_rays.append(ray)
        tables[direction] = sq_rays
    return tables


RAYS = _build_rays()

ORTHOGONAL_DIRS: tuple[Direction, ...] = (
    Direction.N,
    Direction.E,
    Direction.S,
    Direction.W,
)
DIAGONAL_DIRS: tuple[Direction, ...] = (
    Direction.NE,
    Direction.SE,
    Direction.SW,
    Direction.NW,
)
ALL_DIRS: tuple[Direction, ...] = tuple(Direction)


def _lsb_index(bb: int) -> int:
    """Return index (0-63) of the least significant set bit in a non-zero bitboard."""
    return (bb & -bb).bit_length() - 1


def _msb_index(bb: int) -> int:
    """Return index (0-63) of the most significant set bit in a non-zero bitboard."""
    return bb.bit_length() - 1


def ray_attacks(sq: int, direction: Direction, occupancy: int) -> int:
    """
    Compute sliding attacks along `direction` from square `sq` (0..63) using
    precomputed `RAYS[direction][sq]` and `occupancy`.
    Includes the first occupied square (capture or blocker), and stops beyond it.
    """
    ray = RAYS[direction][sq]
    blockers = ray & (occupancy & MASK_64)
    if not blockers:
        return ray

    # For positive shifts (N, NE, E, NW), the first blocker along the ray is the LSB.
    # For negative shifts (S, SE, SW, W), the first blocker along the ray is the MSB.
    first_blocker_sq = (
        _lsb_index(blockers) if direction.shift > 0 else _msb_index(blockers)
    )
    behind_blocker = RAYS[direction][first_blocker_sq]
    return ray ^ behind_blocker


def sliding_attacks(sq: int, occupancy: int, directions: tuple[Direction, ...]) -> int:
    attacks = 0
    for direction in directions:
        attacks |= ray_attacks(sq, direction, occupancy)
    return attacks


def rook_attacks(sq: int, occupancy: int) -> int:
    return sliding_attacks(sq, occupancy, ORTHOGONAL_DIRS)


def bishop_attacks(sq: int, occupancy: int) -> int:
    return sliding_attacks(sq, occupancy, DIAGONAL_DIRS)


def queen_attacks(sq: int, occupancy: int) -> int:
    return sliding_attacks(sq, occupancy, ALL_DIRS)


def square_to_index(square: str) -> int:
    """Convert a chess square string like 'a1' or 'H8' to LERF index 0..63."""
    s = square.strip().lower()
    if len(s) != 2 or s[0] not in "abcdefgh" or s[1] not in "12345678":
        raise ValueError(f"Invalid chess square: {square!r}")
    file_idx = ord(s[0]) - ord("a")
    rank_idx = int(s[1]) - 1
    return rank_idx * 8 + file_idx


def index_to_bit(idx: int) -> int:
    return 1 << idx


def bitboard_to_svg(
    bitboard: int, square_size: int = 60, filename: str | None = None
) -> str:
    """
    Generates an SVG representation of a 64-bit chess bitboard.

    Args:
        bitboard: 64-bit integer where bit 0 (LSB) = A1, bit 7 = H1, bit 63 (MSB) = H8.
        square_size: Pixel width/height of each board square.
        filename: Optional file path to save the resulting SVG.

    Returns:
        The SVG markup as a string.
    """
    margin = int(square_size * 0.45)
    board_size = square_size * 8
    total_width = board_size + margin
    total_height = board_size + margin

    # Classic high-contrast monochrome palette
    light_sq = "#F0F0F0"
    dark_sq = "#525252"
    border_color = "#262626"
    dot_color = "#E63946"
    label_color = "#333333"

    files = "ABCDEFGH"
    ranks = "87654321"

    svg_elements = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {total_width} {total_height}" '
        f'width="{total_width}" height="{total_height}">',
        # Crisp font styling for labels
        "<style>"
        f'text {{ font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif; '
        f"font-size: {int(square_size * 0.28)}px; font-weight: 600; fill: {label_color}; "
        f"dominant-baseline: central; text-anchor: middle; }}"
        "</style>",
        # Outer border around the 8x8 grid
        f'<rect x="0" y="0" width="{board_size}" height="{board_size}" '
        f'fill="none" stroke="{border_color}" stroke-width="2"/>',
    ]

    # Draw squares and bit markers
    for row in range(8):  # row 0 is top (Rank 8), row 7 is bottom (Rank 1)
        rank_idx = 7 - row
        for col in range(8):  # col 0 is left (File A), col 7 is right (File H)
            file_idx = col

            # LERF mapping: A1 = 0, H1 = 7, A8 = 56, H8 = 63
            bit_index = rank_idx * 8 + file_idx
            is_light = (row + col) % 2 == 0

            x = col * square_size
            y = row * square_size
            fill = light_sq if is_light else dark_sq

            svg_elements.append(
                f'<rect x="{x}" y="{y}" width="{square_size}" height="{square_size}" fill="{fill}"/>'
            )

            # Check if bit is set
            if (bitboard >> bit_index) & 1:
                cx = x + square_size / 2
                cy = y + square_size / 2
                radius = square_size * 0.26
                svg_elements.append(
                    f'<circle cx="{cx}" cy="{cy}" r="{radius}" fill="{dot_color}" '
                    f'stroke="#FFFFFF" stroke-width="{max(1, square_size * 0.03)}"/>'
                )

    # Add Rank labels (1-8) on the right
    label_x = board_size + (margin / 2)
    for row, rank_char in enumerate(ranks):
        label_y = (row * square_size) + (square_size / 2)
        svg_elements.append(f'<text x="{label_x}" y="{label_y}">{rank_char}</text>')

    # Add File labels (A-H) at the bottom
    label_y = board_size + (margin / 2)
    for col, file_char in enumerate(files):
        label_x = (col * square_size) + (square_size / 2)
        svg_elements.append(f'<text x="{label_x}" y="{label_y}">{file_char}</text>')

    svg_elements.append("</svg>")
    svg_content = "\n".join(svg_elements)

    if filename:
        with open(filename, "w", encoding="utf-8") as f:
            f.write(svg_content)

    return svg_content


def print_bitboards():

    print("""// rays from field, not including self. usage: rays[int][dir_t]
const uint64_t rays[64][8] = {""")
    for idx in range(64):
        bitmap = index_to_bit(idx)
        rays = [RAYS[direction][idx] for direction in ALL_DIRS]
        numbers = [f"0x{ray:016x}ULL" for ray in rays]
        print("\t{", ", ".join(numbers), "},")
    print("};")

    print("""// rays from field, including self. usage: rays_self[int][dir_t]
const uint64_t rays_self[64][8] = {""")
    for idx in range(64):
        bitmap = index_to_bit(idx)
        rays = [RAYS[direction][idx] | bitmap for direction in ALL_DIRS]
        numbers = [f"0x{ray:016x}ULL" for ray in rays]
        print("\t{", ", ".join(numbers), "},")
    print("};")

    print("""// knight moves from field. usage: knight_destinations[int]
const uint64_t knight_destination[64] = {""")
    numbers = []
    for idx in range(64):
        bitmap = 0
        rank, file = idx // 8, idx % 8
        for dr, df in (
            (-2, -1),
            (-2, 1),
            (-1, -2),
            (-1, 2),
            (1, -2),
            (1, 2),
            (2, -1),
            (2, 1),
        ):
            r, f = rank + dr, file + df
            if 0 <= r < 8 and 0 <= f < 8:
                bitmap |= index_to_bit(r * 8 + f)

        numbers.append(f"0x{bitmap:016x}ULL")
    print("\t", ", ".join(numbers), ",")
    print("};")

    print("""// king moves from field. usage: king_destinations[int]
const uint64_t king_destination[64] = {""")
    numbers = []
    for idx in range(64):
        bitmap = 0
        rank, file = idx // 8, idx % 8
        for dr, df in ((-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)):
            r, f = rank + dr, file + df
            if 0 <= r < 8 and 0 <= f < 8:
                bitmap |= index_to_bit(r * 8 + f)

        numbers.append(f"0x{bitmap:016x}ULL")
    print("\t", ", ".join(numbers), ",")
    print("};")


if __name__ == "__main__":
    # idx = square_to_index("c1")
    # print(bitboard_to_svg(RAYS[Direction.NE][idx]|index_to_bit(idx)))
    print_bitboards()
