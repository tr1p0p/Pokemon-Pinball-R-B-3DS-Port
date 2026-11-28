#!/usr/bin/env python3
"""A4 — VRAM budget per band (host, no game).

Reproduces the evidence from docs/a4_vram_budget.md and answers with NUMBERS:
does the placement policy «blocks2-3 = BG3(band) dedup + BG1(band) dedup,
block1 = BG2 + HUD + free» hold under 32 KB for each band?

Inputs (real ROM, upstream/pokepinballrs) :
  bg3 map : ruby_board_bg3_tilemap.bin   (slot encoding = (d+10)%22 ignored:
            art of (d,c) = line_ram[d][c] proven, flags = map entry flip)
  bg1 map : ruby_board_bg1_tilemap.bin   (idx 704..1015 = lines 22..31)
  art     : bgtop (lines 0..31) / bgbottom (32..63) / bg1_tiles (idx = number)
  ramps   : bgramp + ruby_board_ramp_tilemap.bin (BG2, constant per band)

Output: table + verdict OK/GAP per band. Exit 1 on gap (test tool).
"""
import struct, sys, os

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
G = os.path.join(ROOT, "upstream", "pokepinballrs", "graphics", "stage", "ruby")

BAND_SPLIT = 232 // 8          # 29 map lines for the top band
BOARD_ROWS = 448 // 8          # 56
CHAR_LINES = 32                # tile lines per charblock (1024 idx)
LINE_BYTES = 32 * 32           # 1024 B

def load(f):
    return open(os.path.join(G, f), "rb").read()

def tiles(data):
    return [data[i:i+32] for i in range(0, len(data), 32)]

def flip_h(t):
    # 4bpp: reversing pixel order = swapping the nibbles of each byte
    return bytes(((b & 0xF) << 4) | (b >> 4) for b in t)

def flip_v(t):
    return b"".join(t[i:i+4][::-1] for i in range(0, 32, 4))

def canon(t):
    """Equivalence group {t, h, v, hv} -> canonical min representative."""
    a = flip_v(t)
    cands = [t, flip_h(t), a, flip_h(a)]
    return min(cands)

def canon_index(t):
    """(representative, flips to apply to the entry to obtain t)."""
    a = flip_v(t)
    variants = ((t, 0, 0), (flip_h(t), 1, 0), (a, 0, 1), (flip_h(a), 1, 1))
    # t == hv(t) so several equivalent entries: deterministic = first
    best = min(variants, key=lambda v: v[0])
    return best

def parse_map(data):
    return [struct.unpack_from("<H", data, i * 2)[0] for i in range(len(data) // 2)]

def band_bg3(art_top, art_bot, map3, row_from, row_to, dedup=True):
    """Unique tiles (flip canon) for map lines [row_from, row_to)."""
    store = {}
    instances = 0
    for d in range(row_from, row_to):
        src = art_top if d < 32 else art_bot
        line = d if d < 32 else d - 32
        row_tiles = tiles(src[line * LINE_BYTES:(line + 1) * LINE_BYTES])
        for c in range(32):
            entry = map3[d * 32 + c]
            h, v = (entry >> 10) & 1, (entry >> 11) & 1
            t = row_tiles[c]
            if h: t = flip_h(t)
            if v: t = flip_v(t)
            instances += 1
            store[canon(t) if dedup else t] = 1
    return len(store) * 32, instances

def band_bg1(bg1_tiles, map1, row_from, row_to):
    store = {}
    for r in range(row_from, row_to):
        for c in range(32):
            entry = map1[r * 32 + c]
            idx = entry & 0x3FF
            h, v = (entry >> 10) & 1, (entry >> 11) & 1
            if idx < 704:            # game "empty" background (704 = tile 22 line 22)
                continue
            t = bg1_tiles[idx * 32:(idx + 1) * 32]
            if h: t = flip_h(t)
            if v: t = flip_v(t)
            store[canon(t)] = 1
    return len(store) * 32

def main():
    art_top, art_bot = load("ruby_board_bgtop_tiles.4bpp"), load("ruby_board_bgbottom_tiles.4bpp")
    bg1 = load("ruby_board_bg1_tiles.4bpp")
    map3, map1 = parse_map(load("ruby_board_bg3_tilemap.bin")), parse_map(load("ruby_board_bg1_tilemap.bin"))
    ramp, map2 = load("ruby_board_bgramp_tiles.4bpp"), parse_map(load("ruby_board_ramp_tilemap.bin"))

    # BG2 (ramps): constant, 215 tiles seen — recompute on the real map
    bg2_idx = set(e & 0x3FF for e in map2)
    bg2_bytes = len(bg2_idx) * 32
    hud_bytes = 1024 + 2 * 1024          # HUD_TILES_A (1 line) + _B (2 lines)
    b1_free = 6 * LINE_BYTES             # lines 7-9 + 13-15 of block1 = 6144 B
                                          # (BG2 lines 0-6, HUD lines 10-12)

    ok = True
    print(f"BG2(ramps)={bg2_bytes} B  HUD={hud_bytes} B  block1 free={b1_free} B")
    for name, lo, hi in (("BAND0 (top 232)", 0, BAND_SPLIT), ("BAND1 (bottom 216)", BAND_SPLIT, BOARD_ROWS)):
        b3, inst = band_bg3(art_top, art_bot, map3, lo, hi, dedup=True)
        b3_nodedup, _ = band_bg3(art_top, art_bot, map3, lo, hi, dedup=False)
        b1 = band_bg1(bg1, map1, lo, hi)
        need = b3 + b1
        have = 32 * LINE_BYTES + b1_free     # blocks2-3 + block1 overflow
        status = "OK " if need <= have else "GAP"
        if need > have:
            ok = False
        print(f"{name}: BG3={b3} B (raw {b3_nodedup}, dedup {b3_nodedup-b3}) "
              f"+ BG1={b1} B = {need} B / avail {have} B  -> {status} (margin {have-need})")

    # margin diagnostics: repetition of the edge columns on the top band
    marg = [canon(tiles(art_top[d*LINE_BYTES:(d+1)*LINE_BYTES])[c]) for d in range(29) for c in (0, 1, 30, 31)]
    print(f"margin columns (0,1,30,31) x29 lines : {len(set(marg))} unique / {len(marg)} instances")
    print("RESULT:", "OK" if ok else "GAP")
    sys.exit(0 if ok else 1)

if __name__ == "__main__":
    main()
