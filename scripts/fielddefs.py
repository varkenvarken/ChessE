for rank in range(8):
    for file in range(8):
        idx = rank * 8 + file
        field = chr(ord("a") + file) + chr(ord("1") + rank)
        bitmap = 1 << idx
        print(f"#define {field} 0x{bitmap:016x}ULL")