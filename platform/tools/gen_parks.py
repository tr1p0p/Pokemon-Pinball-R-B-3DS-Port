#!/usr/bin/env python3
"""gen_parks.py — génère les patchs de conversion des parks écran (GBA 160px)
en parks monde (600) pour le port split 2 bandes.

Règle (modèle jvppbport portrewrite règle 3, appliquée à l'overlay) :
  - toute assignation LITTÉRALE baseY = 160..255 = caché-sur-GBA (écran =
    160 lignes) → en coords monde = sprite visible à 180/200/… = GHOST sur
    la bande 0. Conversion : = 600 (hors bandes 0..447 = caché partout,
    scènes non-split inclus : hors fenêtre 160 aussi, effet identique).
  - tout clamp `if (baseY >/>= T) baseY = T;` (T = 160..255) → seuil 448
    (monde) + corps 600 — même famille que les 55 patchs 200 déjà en place.
  - positions visibles GBA (≤159, ex pressStart=150) : intouchées.
  - skip si le motif existe déjà dans patches.json (ancien old) ou si un
    vieux old est substring de mon old (le vieux patch le transforme déjà).

Usage : gen_parks.py DECOMP_DIR patches.json [--emit f.json]
"""
import json
import re
import sys
from pathlib import Path

LIT = r"(1[6-9][0-9]|2[0-4][0-9]|25[0-5])"          # 160..255
CLAMP = re.compile(
    r"if\s*\(\s*([\w>.\-]+baseY)\s*([<>]=?)\s*" + LIT + r"\s*\)\s*\n"
    r"(\s*)([\w>.\-]+baseY\s*=\s*)\w+;")
ASSIGN = re.compile(r"([\w>.\-]+baseY\s*=\s*)" + LIT + r"(\s*;)")

SKIP_FILES = {
    "high_scores.c", "field_select.c", "titlescreen.c", "intro.c",
    "options.c", "pokedex.c", "link.c", "ereader.c", "save.c", "agb_sram.c",
}


def overlaps(clamps, s, e):
    return any(s < ce and cs < e for cs, ce in clamps)


def main():
    decomp = Path(sys.argv[1])
    patches = json.load(open(sys.argv[2]))
    emit = sys.argv[sys.argv.index("--emit") + 1] if "--emit" in sys.argv else None
    existing = [p["old"] for ps in patches.values() for p in ps]

    def already(old):
        return any(old in eo or eo in old for eo in existing)

    new_entries = {}
    st = {"assign": 0, "clamp": 0, "exist": 0, "file": 0}
    for f in sorted((decomp / "src").glob("*.c")):
        if f.name in SKIP_FILES:
            st["file"] += 1
            continue
        text = f.read_text()
        out = []

        clamps = []
        for m in CLAMP.finditer(text):
            old = m.group(0)
            clamps.append((m.start(), m.end()))
            if already(old):
                st["exist"] += 1
                continue
            field, op, ind, lhs = m.group(1), m.group(2), m.group(4), m.group(5)
            new = f"if ({field} {op} 448)\n{ind}{lhs}600;"
            out.append((old, new))
            st["clamp"] += 1

        for m in ASSIGN.finditer(text):
            if overlaps(clamps, m.start(), m.end()):
                st["exist"] += 1          # corps de clamp déjà géré
                continue
            old = m.group(0)
            if already(old):
                st["exist"] += 1
                continue
            out.append((old, f"{m.group(1)}600{m.group(3)}"))
            st["assign"] += 1

        if out:
            new_entries[f"src/{f.name}"] = [{
                "note": ("PORT parks-monde : park écran GBA (160 px) converti "
                         "hors bandes 0..447 — en coords monde le littéral "
                         "180/200/… devenait visible = ghost (modèle "
                         "jvppbport portrewrite r.3)."),
                "old": old, "new": new} for old, new in out]

    print(st, "| fichiers:", len(new_entries),
          "| patchs:", sum(len(v) for v in new_entries.values()))
    for k, v in sorted(new_entries.items()):
        print(f"  {k}: {len(v)}")
    if emit:
        Path(emit).write_text(json.dumps(new_entries, ensure_ascii=False, indent=1))
        print("émis:", emit)


if __name__ == "__main__":
    main()
