#!/usr/bin/env python3
"""A4 — budget VRAM par bande (host, sans jeu).

Reprend les preuves de docs/a4_vram_budget.md et répond par les NOMBRES :
la politique de placement « blocs2-3 = BG3(bande) dédup + BG1(bande) dédup,
bloc1 = BG2 + HUD + free » tient-elle sous 32 Ko pour chaque bande ?

Entrées (ROM réelle, Refs/pokepinballrs) :
  bg3 map : ruby_board_bg3_tilemap.bin   (encodage slot = (d+10)%22 ignoré :
            l'art de (d,c) = ligne_ram[d][c] prouvé, flags = flip du map entry)
  bg1 map : ruby_board_bg1_tilemap.bin   (idx 704..1015 = lignes 22..31)
  art     : bgtop (lignes 0..31) / bgbottom (32..63) / bg1_tiles (idx = n°)
  rampes  : bgramp + ruby_board_ramp_tilemap.bin (BG2, constant par bande)

Sortie : table + verdict OK/ECART par bande. Exit 1 si écart (outil de test).
"""
import struct, sys, os

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
G = os.path.join(ROOT, "Refs", "pokepinballrs", "graphics", "stage", "ruby")

BAND_SPLIT = 232 // 8          # 29 lignes de map pour la bande haute
BOARD_ROWS = 448 // 8          # 56
CHAR_LINES = 32                # lignes de tuiles par charblock (1024 idx)
LINE_BYTES = 32 * 32           # 1024 o

def load(f):
    return open(os.path.join(G, f), "rb").read()

def tiles(data):
    return [data[i:i+32] for i in range(0, len(data), 32)]

def flip_h(t):
    # 4bpp : inverser l'ordre des pixels = echanger les nibbles de chaque octet
    return bytes(((b & 0xF) << 4) | (b >> 4) for b in t)

def flip_v(t):
    return b"".join(t[i:i+4][::-1] for i in range(0, 32, 4))

def canon(t):
    """Groupe d'equivalence {t, h, v, hv} -> representant canonique min."""
    a = flip_v(t)
    cands = [t, flip_h(t), a, flip_h(a)]
    return min(cands)

def canon_index(t):
    """(representant, flips a appliquer a l'entree pour obtenir t)."""
    a = flip_v(t)
    variants = ((t, 0, 0), (flip_h(t), 1, 0), (a, 0, 1), (flip_h(a), 1, 1))
    # t == hv(t) alors plusieurs entrees equivalentes : deterministe = premier
    best = min(variants, key=lambda v: v[0])
    return best

def parse_map(data):
    return [struct.unpack_from("<H", data, i * 2)[0] for i in range(len(data) // 2)]

def band_bg3(art_top, art_bot, map3, row_from, row_to, dedup=True):
    """Tuiles uniques (canon flip) pour lignes map [row_from, row_to)."""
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
            if idx < 704:            # fond "vide" du jeu (704 = tile 22 ligne 22)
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

    # BG2 (rampes) : constant, 215 tuiles vues — recompute sur map reel
    bg2_idx = set(e & 0x3FF for e in map2)
    bg2_bytes = len(bg2_idx) * 32
    hud_bytes = 1024 + 2 * 1024          # HUD_TILES_A (1 ligne) + _B (2 lignes)
    b1_free = 6 * LINE_BYTES             # lignes 7-9 + 13-15 du bloc1 = 6144 o
                                          # (BG2 lignes 0-6, HUD lignes 10-12)

    ok = True
    print(f"BG2(rampes)={bg2_bytes} o  HUD={hud_bytes} o  bloc1 libre={b1_free} o")
    for name, lo, hi in (("BANDE0 (haut 232)", 0, BAND_SPLIT), ("BANDE1 (bas 216)", BAND_SPLIT, BOARD_ROWS)):
        b3, inst = band_bg3(art_top, art_bot, map3, lo, hi, dedup=True)
        b3_nodedup, _ = band_bg3(art_top, art_bot, map3, lo, hi, dedup=False)
        b1 = band_bg1(bg1, map1, lo, hi)
        need = b3 + b1
        have = 32 * LINE_BYTES + b1_free     # blocs2-3 + débordement bloc1
        status = "OK " if need <= have else "ECART"
        if need > have:
            ok = False
        print(f"{name}: BG3={b3} o (brut {b3_nodedup}, dedup {b3_nodedup-b3}) "
              f"+ BG1={b1} o = {need} o / dispo {have} o  -> {status} (marge {have-need})")

    # diagnostic marges : repetition des colonnes de bord sur la bande haute
    marg = [canon(tiles(art_top[d*LINE_BYTES:(d+1)*LINE_BYTES])[c]) for d in range(29) for c in (0, 1, 30, 31)]
    print(f"colonnes de marge (0,1,30,31) x29 lignes : {len(set(marg))} uniques / {len(marg)} instances")
    print("RESULTAT:", "OK" if ok else "ECART")
    sys.exit(0 if ok else 1)

if __name__ == "__main__":
    main()
