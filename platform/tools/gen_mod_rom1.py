#!/usr/bin/env python3
"""gen_mod_rom1.py — mod variant of data/rom_1.s (F3, docs arch/05 §5).

Inserts an .incbin of the added species block (pack validated by sha1 +
boundary via extract_mod_packs.py) right after the dex.inc include:
gPokedexEntries becomes contiguous over NUM_SPECIES entries (205 + 44)
without touching the decomp. Called by build.sh when MOD is set —
vanilla: this script is not called.

Usage: gen_mod_rom1.py <mod>   (e.g. plus_v1_1_6)
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ANCHOR = '\t.include "data/pokedex_entries/dex.inc"\n'


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    mod = sys.argv[1]
    pack = ROOT / "build/mod_packs" / mod / "pokedex_entries_extra.bin"
    if not pack.exists():
        sys.exit(f"[x] pack absent : {pack} (lancer extract_mod_packs.py {mod})")

    src = (ROOT / "Refs/pokepinballrs/data/rom_1.s").read_text(encoding="utf-8")
    if src.count(ANCHOR) != 1:
        sys.exit(f"[x] ancre dex.inc : {src.count(ANCHOR)} occurrences (attendu 1)")

    insert = (ANCHOR + "\n\t.align 2, 0\n"
              f'\t.incbin "{pack}"\n')
    out = ROOT / "build/mod/data/rom_1.s"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(src.replace(ANCHOR, insert, 1), encoding="utf-8")
    print(f"== mod rom_1.s : + {pack.relative_to(ROOT)} ({pack.stat().st_size} o)"
          f" -> {out.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
