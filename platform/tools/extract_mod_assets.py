#!/usr/bin/env python3
"""extract_mod_assets.py — F2.3: extract the mod-MODIFIED assets of a mod
into overridable pack files (anchored B/C gap method, doc 05 §5 layer D).

For every [[assets]] entry of plus_assets.toml, re-verify BEFORE writing:

  1. the mod's SHA-1 output gate (rom_profiles.toml [mod.<mod>] via
     apply_rom_patch, plus the copy frozen in plus_assets.toml [mod]),
  2. both anchors are still bit-identical in the mod ROM (find_all), and the
     unique (B, C) pair brackets the declared window
     [plus_offset, plus_offset + plus_size),
  3. the decomp file still exists with the declared expected_size,
  4. slice sanity: non-zero; palettes every u16 <= 0x7FFF; gfx never all-FF.

Writes (idempotent — deterministic content, rewritten every run):
  build/mod_packs/<mod>/assets/<name>.bin        overridable pack
  build/mod_packs/<mod>/assets_manifest.json     asset manifest
  mods/<mod>/recipes/asset_<name>.json           replayable recipe

Usage : extract_mod_assets.py <mod>     (default: plus_v1_1_6)
"""

from __future__ import annotations

import json
import struct
import sys
import tomllib
import zlib

from rom_identity import ROOT, fail, load_profiles
import apply_rom_patch
from build_asset_index import find_all, index_assets

ASSETS_TOML = ROOT / "platform/tools/plus_assets.toml"
DECOMP = ROOT / "upstream/pokepinballrs"


def load_plus_assets() -> dict:
    with ASSETS_TOML.open("rb") as fh:
        return tomllib.load(fh)


def check_decomp(entry: dict, indexed: set) -> bytes:
    """The declared decomp file must exist and match its declared size."""
    rel = entry["decomp_path"]
    path = DECOMP / rel
    if not path.is_file():
        fail(f"{entry['name']}: decomp file missing ({rel})")
    blob = path.read_bytes()
    if len(blob) != entry["expected_size"]:
        fail(f"{entry['name']}: decomp size {len(blob)} != expected_size "
             f"{entry['expected_size']} (decomp drifted -> re-anchor the toml)")
    # assets >= 256 B must be known to the decomp asset index (M1 pipeline)
    if path.stat().st_size >= 256 and rel not in indexed:
        fail(f"{entry['name']}: {rel} not in the decomp asset index")
    return blob


def anchor_pair(rom: bytes, entry: dict) -> tuple[int, int]:
    """Locate the unique (B, C) anchor pair bracketing the declared window."""
    b = (DECOMP / entry["b_anchor"]).read_bytes()
    c = (DECOMP / entry["c_anchor"]).read_bytes()
    b_hits = find_all(rom, b)
    if not b_hits:
        fail(f"{entry['name']}: B anchor not bit-identical in mod ROM "
             f"({entry['b_anchor']})")
    c_hits = find_all(rom, c)
    if not c_hits:
        fail(f"{entry['name']}: C anchor not bit-identical in mod ROM "
             f"({entry['c_anchor']})")
    start = entry["plus_offset"]
    end = start + entry["plus_size"]
    valid = [(b_pos + len(b), c_pos) for b_pos in b_hits for c_pos in c_hits
             if b_pos + len(b) <= start and end <= c_pos]
    if len(valid) != 1:
        fail(f"{entry['name']}: {len(valid)} anchor pairs bracket the window "
             f"0x{start:X}+0x{entry['plus_size']:X} (B hits {len(b_hits)}, "
             f"C hits {len(c_hits)}) -> anchors must resolve to one pair")
    return valid[0]


def sanity(entry: dict, blob: bytes) -> None:
    """Hard-fails with a human-readable reason when the slice is not storable."""
    if not blob:
        fail(f"{entry['name']}: empty slice")
    if blob == b"\x00" * len(blob):
        fail(f"{entry['name']}: slice is all zero")
    if entry["kind"] == "pal":
        words = struct.unpack("<%dH" % (len(blob) // 2), blob[: len(blob) // 2 * 2])
        bad = [hex(w) for w in words if w > 0x7FFF]
        if bad:
            fail(f"{entry['name']}: palette words > 0x7FFF ({bad[:4]})")
    elif entry["kind"] == "gfx":
        if blob == b"\xff" * len(blob):
            fail(f"{entry['name']}: slice is all 0xFF")
    else:
        fail(f"{entry['name']}: unknown kind {entry['kind']!r} (pal|gfx)")


def extract_one(rom: bytes, entry: dict, indexed: set) -> dict:
    """Validates gate/anchors/size/sanity, then returns the manifest entry."""
    decomp = check_decomp(entry, indexed)
    b_end, c_start = anchor_pair(rom, entry)
    start, size = entry["plus_offset"], entry["plus_size"]

    if size != entry["expected_size"] and not entry.get("size_mismatch"):
        fail(f"{entry['name']}: plus_size {size} != decomp size "
             f"{entry['expected_size']} and size_mismatch is not declared")
    if size > entry["expected_size"] and not entry.get("size_mismatch"):
        fail(f"{entry['name']}: plus_size {size} > decomp size "
             f"{entry['expected_size']}")

    blob = rom[start:start + size]
    if len(blob) != size:
        fail(f"{entry['name']}: slice runs past the mod ROM end")
    sanity(entry, blob)
    if blob == decomp:
        print(f"[!] {entry['name']}: slice is bit-identical to the decomp file "
              f"(not modified? -> re-check anchors)")

    gap = rom[b_end:c_start]
    recipe = {
        "path": f"{entry['name']}.bin",
        "region": entry["name"],
        "decomp": entry["decomp_path"],
        "offset": start,
        "size": size,
        "crc32": f"{zlib.crc32(blob):08x}",
        "kind": entry["kind"],
        "anchors": {"b": entry["b_anchor"], "c": entry["c_anchor"]},
        "expected_size": entry["expected_size"],
        "block_gap": len(gap),
        "mod_output_sha1": entry["_sha1"],
    }
    return {"entry": entry, "blob": blob, "recipe": recipe,
            "gap": len(gap), "b_end": b_end, "c_start": c_start}


def main() -> int:
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    name = args[0] if args else "plus_v1_1_6"

    prof = load_profiles()
    if name not in prof.get("mod", {}):
        fail(f"unknown mod: {name}")
    p = prof["mod"][name]

    rom_path = apply_rom_patch.apply(name)      # base/patch/output sha1 gates
    rom = rom_path.read_bytes()

    cfg = load_plus_assets()
    if cfg.get("mod", {}).get("sha1") != p["output_sha1"]:
        fail(f"plus_assets.toml: sha1 {cfg.get('mod', {}).get('sha1')} != mod "
             f"{name} output {p['output_sha1']} (mod changed -> re-anchor)")
    print(f"== {name} : {p['label']} ({len(rom)} B, sha1 {p['output_sha1'][:12]})")

    indexed = {q.relative_to(DECOMP).as_posix()
               for q in index_assets(DECOMP)}

    out_dir = ROOT / "build/mod_packs" / name / "assets"
    out_dir.mkdir(parents=True, exist_ok=True)
    recipes_dir = ROOT / "mods" / name / "recipes"
    recipes_dir.mkdir(parents=True, exist_ok=True)

    entries = cfg.get("assets", [])
    if not entries:
        fail("plus_assets.toml: no [[assets]] entries")
    entries = [dict(e, _sha1=p["output_sha1"]) for e in entries]

    manifest_entries = []
    for entry in entries:
        res = extract_one(rom, entry, indexed)
        pack = out_dir / f"{entry['name']}.bin"
        pack.write_bytes(res["blob"])
        (recipes_dir / f"asset_{entry['name']}.json").write_text(
            json.dumps(res["recipe"], indent=1) + "\n")
        manifest_entries.append({k: v for k, v in res["recipe"].items()
                                 if k != "mod_output_sha1"})
        mismatch = ("" if entry["plus_size"] == entry["expected_size"]
                    else f" [size mismatch: decomp {entry['expected_size']} B]")
        print(f"[ok] {entry['name']}: {entry['decomp_path']}"
              f"\n     pack build/mod_packs/{name}/assets/{entry['name']}.bin"
              f" ({entry['plus_size']} B, crc32 {res['recipe']['crc32']}){mismatch}"
              f"\n     offset 0x{entry['plus_offset']:08X}, anchors "
              f"{entry['b_anchor']} (end 0x{res['b_end']:X}) -> "
              f"{entry['c_anchor']} (0x{res['c_start']:X}), block gap {res['gap']} B")

    manifest = {"mod": name, "label": p["label"],
                "mod_output_sha1": p["output_sha1"], "assets": manifest_entries}
    mpath = ROOT / "build/mod_packs" / name / "assets_manifest.json"
    mpath.write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"== manifest : {mpath.relative_to(ROOT)} ({len(manifest_entries)} assets)")
    print(f"== recipes  : mods/{name}/recipes/asset_*.json ({len(manifest_entries)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
