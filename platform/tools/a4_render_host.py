#!/usr/bin/env python3
"""A4 — rendu hôte des 2 bandes avec la MÊME logique que BuildBand
(board_split.c) : prouve si la construction pool/maps est juste, isolée
de l'intégration (snapshots gVram, ordre de chargement, VOFS).

Entrées = ROM réelle (mêmes fichiers que a4_budget_vram.py) :
  - maps ROM (originals)  - art bgtop/bgbottom/bg1
Sortie  : /tmp/opencode/b3/band0.png, band1.png (240x232 / 240x216).

Si ces images sont nettes → bug d'intégration (snapshots/ordre/registres).
Si elles sont bruitées → bug dans la logique de ré-encodage elle-même.
"""
import os
import struct
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GFX = os.path.join(ROOT, "Refs", "pokepinballrs", "graphics", "stage", "ruby")
BAND_SPLIT = 232 // 8
BOARD_ROWS = 56
LINE_BYTES = 1024


def load(path):
    with open(path, "rb") as f:
        return f.read()


def to_rgba(art, pal):
    """4bpp little-endny nibbles -> (w, h) RGBA."""
    w = h = 8
    px = [[(0, 0, 0, 0)] * w for _ in range(h)]
    for y in range(h):
        b = art[y * 4]
        for x in range(0, 8, 2):
            idx = (b >> (x)) & 0xF
            if x & 2:
                pass
            px[y][x] = pal[idx]
    return px


def tile_pixels(art, pal):
    out = [[0] * 8 for _ in range(8)]
    for y in range(8):
        b = art[y * 4 : y * 4 + 4]
        for x in range(8):
            byte = b[x // 2]
            idx = (byte >> (4 * (x % 2))) & 0xF
            out[y][x] = 0 if idx == 0 else pal[idx]
    return out


def main():
    art_top = load(os.path.join(GFX, "ruby_board_bgtop_tiles.4bpp"))
    art_bot = load(os.path.join(GFX, "ruby_board_bgbottom_tiles.4bpp"))
    art_bg1 = load(os.path.join(GFX, "ruby_board_bg1_tiles.4bpp"))
    map3 = load(os.path.join(GFX, "ruby_board_bg3_tilemap.bin"))
    map1 = load(os.path.join(GFX, "ruby_board_bg1_tilemap.bin"))
    pal = load(os.path.join(GFX, "ruby_board.gbapal"))

    def pal_of(i):
        # gbapal : palette de fond GBA (16 palettes x 16 couleurs), BGR555.
        out = [(0, 0, 0, 0)]
        for c in range(1, 16):
            v = struct.unpack_from("<H", pal, i * 32 + c * 2)[0]
            r = (v & 31) * 255 // 31
            g = ((v >> 5) & 31) * 255 // 31
            b = ((v >> 10) & 31) * 255 // 31
            out.append((r, g, b, 255))
        return out

    pals = [pal_of(i) for i in range(16)]

    def art_line(d):
        if d < 32:
            return art_top[d * LINE_BYTES : (d + 1) * LINE_BYTES]
        return art_bot[(d - 32) * LINE_BYTES : (d - 31) * LINE_BYTES]

    def render(band, height):
        lo = 0 if band == 0 else BAND_SPLIT
        hi = BAND_SPLIT if band == 0 else BOARD_ROWS
        img = Image.new("RGBA", (240, height), (0, 0, 0, 255))
        px = img.load()
        for d in range(lo, hi):
            for c in range(32):
                e3 = struct.unpack_from("<H", map3, (d * 32 + c) * 2)[0]
                art = art_line(d)[c * 32 : (c + 1) * 32]
                # même chose que Reencode : flips d'entrée sur l'art source
                a = bytearray(art)
                if e3 & (1 << 10):
                    for i in range(32):
                        a[i] = ((a[i] & 0x0F) << 4) | (a[i] >> 4)
                if e3 & (1 << 11):
                    for i in range(0, 32, 4):
                        a[i], a[i + 3] = a[i + 3], a[i]
                        a[i + 1], a[i + 2] = a[i + 2], a[i + 1]
                paln = pals[(e3 >> 12) & 0xF]
                t = tile_pixels(bytes(a), paln)
                for y in range(8):
                    wy = d * 8 + y - lo * 8
                    if not (0 <= wy < height):
                        continue
                    for x in range(8):
                        col = t[y][x]
                        if col:
                            px[c * 8 + x, wy] = col
                # BG1 par-dessus (prio 1) : idx >= 704
                e1 = struct.unpack_from("<H", map1, (d * 32 + c) * 2)[0]
                idx = e1 & 0x3FF
                if idx >= 704:
                    a = bytearray(art_bg1[(idx - 704) * 32 : (idx - 703) * 32])
                    if e1 & (1 << 10):
                        for i in range(32):
                            a[i] = ((a[i] & 0x0F) << 4) | (a[i] >> 4)
                    if e1 & (1 << 11):
                        for i in range(0, 32, 4):
                            a[i], a[i + 3] = a[i + 3], a[i]
                            a[i + 1], a[i + 2] = a[i + 2], a[i + 1]
                    paln = pals[(e1 >> 12) & 0xF]
                    t = tile_pixels(bytes(a), paln)
                    for y in range(8):
                        wy = d * 8 + y - lo * 8
                        if not (0 <= wy < height):
                            continue
                        for x in range(8):
                            col = t[y][x]
                            if col:
                                px[c * 8 + x, wy] = col
        return img

    out = "/tmp/opencode/b3"
    os.makedirs(out, exist_ok=True)
    b0 = render(0, 232)
    b1 = render(1, 216)
    b0.save(os.path.join(out, "band0.png"))
    b1.save(os.path.join(out, "band1.png"))
    # assemblage des deux = board complet attendu
    full = Image.new("RGBA", (240, 448), (0, 0, 0, 255))
    full.paste(b0, (0, 0))
    full.paste(b1, (0, 232))
    full.save(os.path.join(out, "band_full.png"))
    print("ok ->", out)


if __name__ == "__main__":
    sys.exit(main())
