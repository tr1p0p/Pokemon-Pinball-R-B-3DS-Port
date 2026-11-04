#!/usr/bin/env python3
"""preview_tiles.py — décode une zone ROM 4bpp/8bpp en PNG (contrôle visuel).

Usage: preview_tiles.py <rom> <offset> <size> <bpp:4|8> <width_px> <out.png>
Sans palette: niveaux de gris (suffit pour lire du texte / vérifier un art).
"""

import struct
import sys
import zlib


def png(path, w, h, pixels):  # pixels = rows of RGBA bytes
    raw = b"".join(b"\x00" + row for row in pixels)
    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data
                + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as fh:
        fh.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
                 + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def decode(data, bpp, width, scale=1):
    """Tiles 8x8 dans l'ordre des tuiles GBA -> pixels (rows d'octets RGBA)."""
    ts = 8 * 8 * bpp // 8
    tiles_x = max(1, width // 8)
    ntiles = len(data) // ts
    rows_nb = (ntiles // tiles_x) * 8
    if ntiles % tiles_x:
        rows_nb += 8
    W = width * scale
    grid = bytearray(W * rows_nb * scale * 4)
    for t in range(ntiles):
        tx, ty = t % tiles_x, t // tiles_x
        base = t * ts
        for py in range(8):
            for px in range(8):
                if bpp == 4:
                    b = data[base + py * 4 + px // 2]
                    v = (b >> (4 if px % 2 == 0 else 0)) & 0xF
                    g = v * 17
                else:
                    g = data[base + py * 8 + px]
                x, y = (tx * 8 + px) * scale, (ty * 8 + py) * scale
                for sy in range(scale):
                    for sx in range(scale):
                        o = ((y + sy) * W + x + sx) * 4
                        grid[o:o + 4] = bytes((g, g, g, 255))
    return [bytes(grid[y * W * 4:(y + 1) * W * 4]) for y in range(rows_nb * scale)]


def main():
    rom_path, off, size, bpp, width, out = (sys.argv[1], int(sys.argv[2], 0),
                                             int(sys.argv[3], 0), int(sys.argv[4]),
                                             int(sys.argv[5]), sys.argv[6])
    scale = int(sys.argv[7]) if len(sys.argv) > 7 else 1
    with open(rom_path, "rb") as fh:
        fh.seek(off)
        blob = fh.read(size)
    rows = decode(blob, bpp, width, scale)
    png(out, width * scale, len(rows), rows)
    print(f"{out}: {width * scale}x{len(rows)}")


if __name__ == "__main__":
    main()