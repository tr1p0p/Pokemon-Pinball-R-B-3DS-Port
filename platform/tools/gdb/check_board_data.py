#!/usr/bin/env python3
"""check_board_data.py — validateur de la chaîne split BG (couche données).

Compare, cellule par cellule, l'affichage attendu (art du jeu + flips de
l'entry d'origine) avec l'affichage réel (pool[entry] + flips de l'entry
encodée), pour les 4 bandes/régions. Exit 1 si divergence = la couche
données produit du bruit (les deux renderers lisent la même entrée, un
diff PPU-vs-GPU ne peut pas voir ce bug).

Usage : check_board_data.py [dump_dir=/tmp/opencode/dumps]

Invariants vérifiés au passage :
  - sOrig3 = motif de wrap ((d+10)%22)*32+c (rows 0..55), 0 au-delà ;
  - sOrig1 = idx >= 704 partout ;
  - indices encodés < pool count de la bande ;
  - palettes (bits 15..12) identiques entrée d'origine <-> encodée.

Stride sPage[band] = POOL_MAX_TILES * 32 = 1023 * 32 = 0x7FE0.
"""
import struct
import sys
from pathlib import Path

POOL_STRIDE = 1023 * 32
BOARD_ROWS = 56
SPLIT_Y = 232


def tile4(b):
    px = []
    for x in b:
        px.append(x & 15)
        px.append(x >> 4)
    return px


def flip(px, h, v):
    out = px[:]
    if h:
        out = [out[y * 8 + 7 - x] for y in range(8) for x in range(8)]
    if v:
        out = [out[(7 - y) * 8 + x] for y in range(8) for x in range(8)]
    return out


def load(d):
    r = lambda n: (d / n).read_bytes()
    return {
        "vram": r("vram.bin"),
        "orig3": struct.unpack("<2048H", r("orig3.bin")),
        "orig1": struct.unpack("<2048H", r("orig1.bin")),
        "gv3": struct.unpack("<2048H", r("vram.bin")[0x0000:0x1000]),
        "gv1": struct.unpack("<2048H", r("vram.bin")[0x3000:0x4000]),
        "page": r("page.bin"),
        "bbuf": r("bbuf.bin"),
        "balt": r("balt.bin"),
        "bg1src": r("bg1src.bin"),
    }


def expected_art(d, e, row, col):
    """Art du jeu (Buffer/Alt ou sBg1Src) avec les flips de l'entry d'origine."""
    h, v = (e >> 10) & 1, (e >> 11) & 1
    if row < BOARD_ROWS:
        buf = d["bbuf"] if row < 32 else d["balt"]
        base = (row if row < 32 else row - 32) * 1024 + col * 32
        return flip(tile4(buf[base:base + 32]), h, v)
    return None


def actual_art(d, pool, e):
    idx, h, v = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
    base = pool + idx * 32
    t = d["page"][base:base + 32]
    if len(t) < 32:
        return None, idx
    return flip(tile4(t), h, v), idx


def main():
    dump = Path(sys.argv[1] if len(sys.argv) > 1 else "/tmp/opencode/dumps")
    d = load(dump)

    # invariants store
    bad3 = sum(
        1
        for i, e in enumerate(d["orig3"])
        if (e & 0x3FF)
        != (((i // 32 + 10) % 22) * 32 + i % 32 if i // 32 < BOARD_ROWS else 0)
    )
    bad1 = sum(1 for e in d["orig1"] if (e & 0x3FF) < 704)
    print(f"invariants: sOrig3 bad={bad3}  sOrig1 idx<704={bad1}")

    total = bad = pal_bad = oob = 0
    for band, (lo, hi) in enumerate(((0, SPLIT_Y // 8), (SPLIT_Y // 8, BOARD_ROWS))):
        for gv, name in ((d["gv3"], "BG3"), (d["gv1"], "BG1")):
            for row in range(lo, hi):
                for col in range(32):
                    e0 = (d["orig3"] if name == "BG3" else d["orig1"])[row * 32 + col]
                    e1 = gv[row * 32 + col]
                    total += 1
                    if (e0 & 0xF000) != (e1 & 0xF000):
                        pal_bad += 1
                    if name == "BG3":
                        exp = expected_art(d, e0, row, col)
                    else:
                        idx0 = e0 & 0x3FF
                        if idx0 < 704:
                            exp = flip(
                                tile4(bytes(32)),
                                (e1 >> 10) & 1,
                                (e1 >> 11) & 1,
                            )
                        else:
                            base = (idx0 - 704) * 32
                            exp = flip(
                                tile4(d["bg1src"][base:base + 32]),
                                (e0 >> 10) & 1,
                                (e0 >> 11) & 1,
                            )
                    act, idx = actual_art(d, band * POOL_STRIDE, e1)
                    # vérif pool count : idx >= 1023 = hors bornes connues
                    if idx >= 1023:
                        oob += 1
                    if exp != act:
                        bad += 1
    print(
        f"cells: {bad}/{total} divergentes | pal diff={pal_bad} | oob={oob}"
    )
    return 1 if (bad or pal_bad or oob or bad3 or bad1) else 0


if __name__ == "__main__":
    sys.exit(main())
