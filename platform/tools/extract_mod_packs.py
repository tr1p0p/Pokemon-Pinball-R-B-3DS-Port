#!/usr/bin/env python3
"""extract_mod_packs.py — couche D : extraction data d'un mod (doc 05 §5 F2).

Premier livrable de campagne (cible plus_v1_1_6) : depuis la ROM patchée du
mod (cache SHA-1-gated via rom_profiles + apply_rom_patch), extrait en
méthode ancrée (M3) :

  pokedex_entries_extra.bin   table des espèces ajoutées (format US 0x23C)
  mon_portraits.bin           bloc portraits complet (vanilla déplacé +
                              modifié + neuf), délimité par ancres

Régions = gates figés (plus_regions.toml, sha1 = sortie du mod) REVALIDÉS par
contenu à chaque run : décodage des noms en glyphes, frontières de blocs par
ancrage bit-exact — un décalage de ROM du mod = erreur explicite.

Sortie : build/mod_packs/<mod>/ + manifest.json {path, size, crc32} (contrat
06 §6, même forme que les lang packs) + recettes émises dans
mods/<mod>/recipes/ (squelette B4).

Usage : extract_mod_packs.py [mod] [--coverage]
"""

from __future__ import annotations

import json
import re
import struct
import sys
import tomllib
import zlib
from pathlib import Path

from rom_identity import ROOT, fail, load_profiles, rom_file
import apply_rom_patch
from build_asset_index import find_all, index_assets
from extract_dex_packs import load_encoding

REGIONS = ROOT / "platform/tools/plus_regions.toml"


def name_glyphs_ok(entry: bytes, enc: dict[int, str], max_unknown: int = 2) -> bool:
    name = struct.unpack_from("<10H", entry, 0x18)
    if name[0] == 0:
        return False
    return sum(1 for w in name if w and w not in enc) <= max_unknown


def decode(words, enc: dict[int, str]) -> str:
    return "".join(" " if w == 0 else enc.get(w, f"[{w:04X}]") for w in words)


def load_regions(mod: str, output_sha1: str) -> dict:
    with REGIONS.open("rb") as fh:
        reg = tomllib.load(fh)
    if reg["mod"]["sha1"] != output_sha1:
        fail(f"{REGIONS.name}: sha1 {reg['mod']['sha1']} != sortie du mod "
             f"{output_sha1}\n    (ROM du mod changée → ré-ancrer les régions)")
    return reg


def extract(rom: bytes, reg: dict, out_dir: Path) -> list[dict]:
    """Valide puis extrait chaque région — renvoie les entrées manifest."""
    us = rom_file("USA").read_bytes()
    enc = load_encoding()
    files = []

    # ---- dex_extra : format US, frontière = la 45e « entrée » doit échouer --
    d = reg["dex_extra"]
    base, stride, n = d["start"], d["stride"], d["count"]
    for k in range(n):
        e = rom[base + k * stride: base + (k + 1) * stride]
        if len(e) < stride or not name_glyphs_ok(e, enc):
            fail(f"dex_extra: entrée {k} invalide (offset {base + k * stride:#x})")
    if name_glyphs_ok(rom[base + n * stride: base + (n + 1) * stride], enc):
        fail(f"dex_extra: entrée {n} existe encore → count {n} sous-estimé")
    if decode(struct.unpack_from("<10H", rom, base + 0x18), enc).strip() != "DEOXYS":
        fail("dex_extra: espèce 0 != DEOXYS (ancrage faussé)")
    blob = rom[base: base + n * stride]
    (out_dir / "pokedex_entries_extra.bin").write_bytes(blob)
    files.append({"path": "pokedex_entries_extra.bin", "region": "dex_extra",
                  "offset": base, "size": len(blob), "stride": stride, "count": n})
    print(f"  dex_extra   : {n} entrées @0x{base:X} ({len(blob)} o), "
          f"0 = {decode(struct.unpack_from('<10H', blob, 0x18), enc).strip()!r}")

    # ---- mon_portraits : tête = portrait vanilla, queue = ancre US post-bloc
    m = reg["mon_portraits"]
    pb, mstride, mn = m["start"], m["stride"], m["count"]
    inc = (ROOT / "Refs/pokepinballrs/data/graphics/mon_portraits.inc").read_text()
    order = re.findall(r'\.incbin "graphics/mon_portraits/(.+?)_portrait\.4bpp"', inc)
    decomp = ROOT / "Refs/pokepinballrs"
    vanilla = [(i, (decomp / f"graphics/mon_portraits/{name}_portrait.4bpp").read_bytes())
               for i, name in enumerate(order)]
    if rom[pb:pb + mstride] != vanilla[0][1]:
        fail("mon_portraits: tête != portrait vanilla 0 (ancrage faussé)")
    us_after = us[m["vanilla_start"] + m["vanilla_count"] * mstride:
                  m["vanilla_start"] + m["vanilla_count"] * mstride + 256]
    if rom[pb + mn * mstride: pb + mn * mstride + 256] != us_after:
        fail(f"mon_portraits: frontière {mn} != ancre post-bloc US")
    modified = [i for i, b in vanilla
                if rom[pb + i * mstride: pb + (i + 1) * mstride] != b]
    if max(modified, default=-1) >= m["vanilla_count"]:
        fail("mon_portraits: portrait vanilla modifié hors plage attendue")
    blob = rom[pb: pb + mn * mstride]
    (out_dir / "mon_portraits.bin").write_bytes(blob)
    files.append({"path": "mon_portraits.bin", "region": "mon_portraits",
                  "offset": pb, "size": len(blob), "stride": mstride, "count": mn})
    print(f"  portraits   : {mn} × {mstride} o @0x{pb:X} ({len(blob)} o) — "
          f"{len(modified)} modifiés (idx {modified}), "
          f"{mn - m['vanilla_count']} neufs")

    for f in files:
        data = (out_dir / f["path"]).read_bytes()
        f["crc32"] = f"{zlib.crc32(data):08x}"
    return files


def coverage(rom: bytes) -> None:
    """Couverture assets décomp → mod (méthode M1) : la preuve que l'extraction
    par contenu y est faisable ; le résidu = contenu à extraire en D."""
    decomp = ROOT / "Refs/pokepinballrs"
    files = index_assets(decomp)
    both = lz = other = 0
    for p in files:
        blob = p.read_bytes()
        if find_all(rom, blob, cap=1):
            both += 1
            continue
        lzp = p.with_suffix(p.suffix + ".lz")
        if p.suffix != ".lz" and lzp.is_file() and find_all(rom, lzp.read_bytes(), cap=1):
            lz += 1
        else:
            other += 1
    print(f"  couverture  : {both}/{len(files)} assets bit-identiques "
          f"({both * 100 / len(files):.1f} %) + {lz} stockés LZ, "
          f"{other} modifiés/introuvables")


def main() -> int:
    mods_arg = [a for a in sys.argv[1:] if not a.startswith("--")]
    name = mods_arg[0] if mods_arg else "plus_v1_1_6"
    do_coverage = "--coverage" in sys.argv[1:]

    prof = load_profiles()
    if name not in prof.get("mod", {}):
        fail(f"mod inconnu : {name}")
    p = prof["mod"][name]
    rom_path = apply_rom_patch.apply(name)          # portes base/patch/sortie
    rom = rom_path.read_bytes()
    reg = load_regions(name, p["output_sha1"])
    print(f"== {name} : {p['label']} ({len(rom)} o, sha1 {p['output_sha1'][:12]})")

    out_dir = ROOT / "build/mod_packs" / name
    out_dir.mkdir(parents=True, exist_ok=True)
    files = extract(rom, reg, out_dir)

    manifest = {"mod": name, "label": p["label"],
                "mod_output_sha1": p["output_sha1"], "files": files}
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"== manifest : {out_dir.relative_to(ROOT)}/manifest.json "
          f"({len(files)} fichiers)")

    # recettes (squelette B4) : offset figé, revérifiable à chaque rebuild
    rec_dir = ROOT / "mods" / name / "recipes"
    rec_dir.mkdir(parents=True, exist_ok=True)
    for f in files:
        f["mod_output_sha1"] = p["output_sha1"]
        (rec_dir / f"{f['region']}.json").write_text(json.dumps(f, indent=1) + "\n")
    print(f"== recettes : mods/{name}/recipes/ ({len(files)})")

    if do_coverage:
        coverage(rom)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
