#!/usr/bin/env python3
"""extract_mod_packs.py — layer D: data extraction from a mod (doc 05 §5 F2).

First campaign deliverable (target plus_v1_1_6): from the mod's patched ROM
(SHA-1-gated cache via rom_profiles + apply_rom_patch), extract with the
anchored method (M3):

  pokedex_entries_extra.bin   added-species table (US format 0x23C)
  mon_portraits.bin           full portrait block (vanilla moved +
                              modified + new), delimited by anchors

Regions = frozen gates (regions_<mod>.toml, sha1 = mod output) REVALIDATED by
content on every run: name decoding into glyphs, block boundaries via
bit-exact anchoring — a shift of the mod's ROM = explicit error.

Output: build/mod_packs/<mod>/ + manifest.json {path, size, crc32} (contract
06 §6, same shape as the lang packs) + recipes emitted in
mods/<mod>/recipes/ (B4 skeleton).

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

# Convention (README_mod.md): regions file = platform/tools/regions_<mod>.toml.
def regions_path(mod: str) -> Path:
    return ROOT / f"platform/tools/regions_{mod}.toml"


def name_glyphs_ok(entry: bytes, enc: dict[int, str], max_unknown: int = 2) -> bool:
    name = struct.unpack_from("<10H", entry, 0x18)
    if name[0] == 0:
        return False
    return sum(1 for w in name if w and w not in enc) <= max_unknown


def decode(words, enc: dict[int, str]) -> str:
    return "".join(" " if w == 0 else enc.get(w, f"[{w:04X}]") for w in words)


def load_regions(mod: str, output_sha1: str) -> dict:
    regions = regions_path(mod)
    if not regions.is_file():
        fail(f"{regions.name} missing — regions convention: "
             f"platform/tools/regions_<mod>.toml")
    with regions.open("rb") as fh:
        reg = tomllib.load(fh)
    if reg["mod"]["sha1"] != output_sha1:
        fail(f"{regions.name}: sha1 {reg['mod']['sha1']} != mod output "
             f"{output_sha1}\n    (mod ROM changed → re-anchor the regions)")
    return reg


def extract(rom: bytes, reg: dict, out_dir: Path) -> list[dict]:
    """Validates then extracts each region — returns the manifest entries."""
    us = rom_file("USA").read_bytes()
    enc = load_encoding()
    files = []

    # ---- dex_extra: US format, boundary = the 45th "entry" must fail --------
    d = reg["dex_extra"]
    base, stride, n = d["start"], d["stride"], d["count"]
    for k in range(n):
        e = rom[base + k * stride: base + (k + 1) * stride]
        if len(e) < stride or not name_glyphs_ok(e, enc):
            fail(f"dex_extra: entry {k} invalid (offset {base + k * stride:#x})")
    if name_glyphs_ok(rom[base + n * stride: base + (n + 1) * stride], enc):
        fail(f"dex_extra: entry {n} still exists → count {n} underestimated")
    if decode(struct.unpack_from("<10H", rom, base + 0x18), enc).strip() != "DEOXYS":
        fail("dex_extra: species 0 != DEOXYS (bad anchor)")
    blob = rom[base: base + n * stride]
    (out_dir / "pokedex_entries_extra.bin").write_bytes(blob)
    files.append({"path": "pokedex_entries_extra.bin", "region": "dex_extra",
                  "offset": base, "size": len(blob), "stride": stride, "count": n})
    print(f"  dex_extra   : {n} entries @0x{base:X} ({len(blob)} B), "
          f"0 = {decode(struct.unpack_from('<10H', blob, 0x18), enc).strip()!r}")

    # ---- mon_portraits: head = vanilla portrait, tail = US post-block anchor
    m = reg["mon_portraits"]
    pb, mstride, mn = m["start"], m["stride"], m["count"]
    inc = (ROOT / "upstream/pokepinballrs/data/graphics/mon_portraits.inc").read_text()
    order = re.findall(r'\.incbin "graphics/mon_portraits/(.+?)_portrait\.4bpp"', inc)
    decomp = ROOT / "upstream/pokepinballrs"
    vanilla = [(i, (decomp / f"graphics/mon_portraits/{name}_portrait.4bpp").read_bytes())
               for i, name in enumerate(order)]
    if rom[pb:pb + mstride] != vanilla[0][1]:
        fail("mon_portraits: head != vanilla portrait 0 (bad anchor)")
    us_after = us[m["vanilla_start"] + m["vanilla_count"] * mstride:
                  m["vanilla_start"] + m["vanilla_count"] * mstride + 256]
    if rom[pb + mn * mstride: pb + mn * mstride + 256] != us_after:
        fail(f"mon_portraits: boundary {mn} != US post-block anchor")
    modified = [i for i, b in vanilla
                if rom[pb + i * mstride: pb + (i + 1) * mstride] != b]
    if max(modified, default=-1) >= m["vanilla_count"]:
        fail("mon_portraits: vanilla portrait modified outside expected range")
    blob = rom[pb: pb + mn * mstride]
    (out_dir / "mon_portraits.bin").write_bytes(blob)
    files.append({"path": "mon_portraits.bin", "region": "mon_portraits",
                  "offset": pb, "size": len(blob), "stride": mstride, "count": mn})
    print(f"  portraits   : {mn} × {mstride} B @0x{pb:X} ({len(blob)} B) — "
          f"{len(modified)} modified (idx {modified}), "
          f"{mn - m['vanilla_count']} new")

    # ---- mon_portraits_pals: head = vanilla pal slot 0, tail = US post-block anchor
    p = reg["mon_portraits_pals"]
    pb, pstride, pcount = p["start"], p["stride"], p["count"]
    if rom[pb:pb + pstride] != us[p["vanilla_start"]: p["vanilla_start"] + pstride]:
        fail("mon_portraits_pals: head != vanilla pal slot 0 (bad anchor)")
    us_after = us[p["vanilla_start"] + p["vanilla_count"] * p["stride"]:
                  p["vanilla_start"] + p["vanilla_count"] * p["stride"] + 256]
    if rom[pb + pcount * p["stride"]: pb + pcount * p["stride"] + 256] != us_after:
        fail(f"mon_portraits_pals: boundary {pcount} != US post-block anchor")
    modified_pals = [i for i in range(p["vanilla_count"])
                     if rom[pb + i * p["stride"]: pb + (i + 1) * p["stride"]]
                 != us[p["vanilla_start"] + i * p["stride"]: p["vanilla_start"] + (i + 1) * p["stride"]]]
    if max(modified_pals, default=-1) >= p["vanilla_count"]:
        fail("mon_portraits_pals: vanilla pal modified outside expected range")
    pals_blob = rom[pb: pb + pcount * p["stride"]]
    (out_dir / "mon_portraits_pals.bin").write_bytes(pals_blob)
    files.append({"path": "mon_portraits_pals.bin", "region": "mon_portraits_pals",
                  "offset": pb, "size": len(pals_blob), "stride": p["stride"],
                  "count": pcount})
    print(f"  portraits_pals: {pcount} × {p['stride']} B @0x{pb:X} ({len(pals_blob)} B) — "
          f"{len(modified_pals)} modified (idx {modified_pals}), "
          f"{pcount - p['vanilla_count']} new")


    for f in files:
        data = (out_dir / f["path"]).read_bytes()
        f["crc32"] = f"{zlib.crc32(data):08x}"
    return files


def coverage(rom: bytes) -> None:
    """Decomp asset coverage → mod (method M1): proof that content-based
    extraction is feasible there; the residue = content to extract in D."""
    decomp = ROOT / "upstream/pokepinballrs"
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
    print(f"  coverage    : {both}/{len(files)} bit-identical assets "
          f"({both * 100 / len(files):.1f} %) + {lz} LZ-stored, "
          f"{other} modified/not found")


def main() -> int:
    mods_arg = [a for a in sys.argv[1:] if not a.startswith("--")]
    name = mods_arg[0] if mods_arg else "plus_v1_1_6"
    do_coverage = "--coverage" in sys.argv[1:]

    prof = load_profiles()
    if name not in prof.get("mod", {}):
        fail(f"unknown mod: {name}")
    p = prof["mod"][name]
    rom_path = apply_rom_patch.apply(name)          # base/patch/output gates
    rom = rom_path.read_bytes()
    reg = load_regions(name, p["output_sha1"])
    print(f"== {name} : {p['label']} ({len(rom)} B, sha1 {p['output_sha1'][:12]})")

    out_dir = ROOT / "build/mod_packs" / name
    out_dir.mkdir(parents=True, exist_ok=True)
    files = extract(rom, reg, out_dir)

    manifest = {"mod": name, "label": p["label"],
                "mod_output_sha1": p["output_sha1"], "files": files}
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"== manifest : {out_dir.relative_to(ROOT)}/manifest.json "
          f"({len(files)} files)")

    # recipes (B4 skeleton): frozen offset, re-verifiable on every rebuild
    rec_dir = ROOT / "mods" / name / "recipes"
    rec_dir.mkdir(parents=True, exist_ok=True)
    for f in files:
        f["mod_output_sha1"] = p["output_sha1"]
        (rec_dir / f"{f['region']}.json").write_text(json.dumps(f, indent=1) + "\n")
    print(f"== recipes : mods/{name}/recipes/ ({len(files)})")

    if do_coverage:
        coverage(rom)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
