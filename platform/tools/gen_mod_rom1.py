#!/usr/bin/env python3
"""gen_mod_rom1.py — mod variant of data/rom_1.s (F3, docs arch/05 §5).

Inserts an .incbin of the added species block (pack validated by sha1 +
boundary via extract_mod_packs.py) right after the dex.inc include:
gPokedexEntries becomes contiguous over NUM_SPECIES entries (205 + 44)
without touching the decomp. Called by build.sh when MOD is set —
vanilla: this script is not called.

Also replaces the two portrait includes (pals + gfx) with generated
17-group blocks sliced from the mod packs (F3b) — the mod variant uses
the PLUS portrait graphics + palettes (17 groups) instead of the vanilla
14-group layout, fixing the OOB read on species >= 210.

BASE (optional 2nd argument, default us): on the EU base the dex anchor
differs (data/src/pokedex_entries.inc) and the pack is US-format — the
44 entries are converted to EU source directives by gen_mod_dex_eu.py and
spliced inline (preproc encodes them per language). The portrait anchors
are verbatim identical on both bases; only the comment addresses differ.

Usage: gen_mod_rom1.py <mod> (e.g. plus_v1_1_6) [us|eu]
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ANCHOR = '\t.include "data/pokedex_entries/dex.inc"\n'
ANCHOR_EU = '\t.include "data/src/pokedex_entries.inc"\n'
PALS_ANCHOR = '.include "data/graphics/mon_portraits_pals.inc"\n'
GFX_ANCHOR = '.include "data/graphics/mon_portraits.inc"\n'
N_GROUPS = 17
GFX_PER_GROUP = 15                      # portraits per gfx group
GFX_STRIDE = 768                        # bytes per portrait (4bpp)
PALS_PER_GROUP = 16                     # pal slots per group (15 + shadow)
PALS_STRIDE = 32
# vanilla group 0 addresses (label comments only), per base
BASES = {
    "us": dict(src="upstream/pokepinballrs/data/rom_1.s",
               gfx=0x084C596C, pals=0x39AB8C),
    "eu": dict(src="upstream/pokepinballrsEU/data/rom_1.s",
               gfx=0x086FADCC, pals=0x0857172C),
}


def gen_group_block(label: str, pack: Path, base: int, per: int, stride: int) -> str:
    """17 labels gMonPortraitsGroup{g}_{label} with an .incbin slice of pack:
    group g = byte range [g*group_size, (g+1)*group_size), group_size = per*stride."""
    group_size = per * stride
    width = len(f"{base:X}")
    lines = []
    for g in range(N_GROUPS):
        addr = base + g * group_size
        lines.append(f"gMonPortraitsGroup{g}_{label}:: @ 0x{addr:0{width}X}")
        lines.append(f'\t.incbin "{pack}", {g * group_size}, {group_size}')
    return "\n".join(lines) + "\n"


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    mod = sys.argv[1]
    base = sys.argv[2] if len(sys.argv) == 3 else "us"
    if base not in BASES:
        print(f"ERROR: base expected us|eu, got {base!r}", file=sys.stderr)
        return 2
    cfg = BASES[base]
    dex_anchor = ANCHOR if base == "us" else ANCHOR_EU
    pack = ROOT / "build/mod_packs" / mod / "pokedex_entries_extra.bin"
    gfx_pack = ROOT / "build/mod_packs" / mod / "mon_portraits.bin"
    pals_pack = ROOT / "build/mod_packs" / mod / "mon_portraits_pals.bin"
    for p in (pack, gfx_pack, pals_pack):
        if not p.exists():
            sys.exit(f"[x] pack absent: {p} (run extract_mod_packs.py {mod})")

    src = (ROOT / cfg["src"]).read_text(encoding="utf-8")
    if src.count(dex_anchor) != 1:
        sys.exit(f"[x] dex anchor: {src.count(dex_anchor)} occurrences (expected 1)")
    if src.count(PALS_ANCHOR) != 1:
        sys.exit(f"[x] mon_portraits_pals.inc anchor: {src.count(PALS_ANCHOR)} occurrences (expected 1)")
    if src.count(GFX_ANCHOR) != 1:
        sys.exit(f"[x] mon_portraits.inc anchor: {src.count(GFX_ANCHOR)} occurrences (expected 1)")

    if base == "us":
        insert = (dex_anchor + "\n\t.align 2, 0\n"
                  f'\t.incbin "{pack}"\n')
        detail = f"+ {pack.relative_to(ROOT)} ({pack.stat().st_size} o)"
    else:
        # EU: the pack is US-format (0x23C) — convert to EU source entries
        # (0xAAC, per-language directives) and splice them inline; the EU
        # preproc does the glyph encoding exactly as for the vanilla data.
        from gen_mod_dex_eu import render_entries
        eu_block = render_entries(mod)
        insert = dex_anchor + "\n" + eu_block
        detail = f"+ {eu_block.count('::')} EU entries synthesized"
    src = src.replace(dex_anchor, insert, 1)
    src = src.replace(PALS_ANCHOR,
                      gen_group_block("Pals", pals_pack, cfg["pals"], PALS_PER_GROUP, PALS_STRIDE), 1)
    src = src.replace(GFX_ANCHOR,
                      gen_group_block("Gfx", gfx_pack, cfg["gfx"], GFX_PER_GROUP, GFX_STRIDE), 1)

    out = ROOT / "build/mod/data/rom_1.s"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(src, encoding="utf-8")
    print(f"== mod rom_1.s ({base}) : {detail} -> {out.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
