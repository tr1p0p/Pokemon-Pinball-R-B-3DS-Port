#!/usr/bin/env python3
"""gen_mod_assets.py — MOD build: PLUS asset overrides + .incbin repoints (R5).

For every [[assets]] entry of platform/tools/plus_assets.toml, materialize
the override file from the pack extract_mod_assets.py already wrote:

    build/mod_packs/<mod>/assets/<name>.bin -> build/mod/overrides/<decomp_path>

hatch_group5_pal is size_mismatch: PLUS truncated the file 416 -> 224 B
(plus_size vs expected_size), so its override = mod head (224 B) + the
vanilla tail upstream file [224:416] = 416 B: layout-neutral, zero address
shift in the decomp's gMonHatchSpriteGroup5_Pals block.

Then repoint the .incbin lines that pull the vanilla files, operating on the
ALREADY GENERATED build/mod/data/rom_1.s (build.sh calls gen_mod_rom1.py
first — the dex/portrait transforms are not re-derived here):

  * inline line (pokedex sprites pal + gfx): .incbin "<abs override>";
  * line living in an .inc (titlescreen.inc, mon_hatch_sprites_pals.inc):
    copy that .inc ONCE to build/mod/data/<same relative path>, repoint
    its toml-owned .incbin lines at the overrides, then repoint rom_1.s's
    .include line at the copy (absolute path). .incbin lines of assets NOT
    in the toml stay untouched.

Every expected line must be found exactly once, else [x] naming the file
(gen_mod_rom1 anchor style). Idempotent: re-running writes identical bytes
and accepts an already-repointed rom_1.s. Vanilla builds never call this
script (build.sh MOD branch).

BASE (optional 2nd argument, default us, like gen_mod_rom1.py): on the EU
base the titlescreen assets exist once per language, so each toml asset
expands to its EU target list (EU_TARGETS) and every target gets its own
override + .incbin repoint.

Usage: gen_mod_assets.py <mod> (e.g. plus_v1_1_6) [us|eu]
"""

from __future__ import annotations

import sys
import tomllib
from pathlib import Path

from rom_identity import ROOT, fail, load_profiles

ASSETS_TOML = ROOT / "platform/tools/plus_assets.toml"
GEN = ROOT / "build/mod"                      # generated MOD tree (rom_1.s)
ROM1 = GEN / "data/rom_1.s"

# BASE (us|eu) -> pinned decomp tree (vanilla tail + .inc carrier lookup).
DECOMP = {
    "us": ROOT / "upstream/pokepinballrs",
    "eu": ROOT / "upstream/pokepinballrsEU",
}

# EU: each toml asset (keyed by name) expands to the EU file(s) it replaces.
# shortcut: per-language title art not preserved under MOD — all languages get
# the PLUS/EN art; revisit with a mod text pack
LANGS = ("en", "fr", "de", "it", "es")
EU_TARGETS: dict[str, list[str]] = {
    "titlescreen_bg_tilemap":
        [f"graphics/titlescreen/titlescreen_bg_tilemap_{l}.bin" for l in LANGS],
    "titlescreen_bg_pal": ["graphics/titlescreen/titlescreen_bg_eu.gbapal"],
    "titlescreen_bg_gfx": ["graphics/titlescreen/titlescreen_bg_eu.8bpp"],
    "titlescreen_sprites_no_saved_game":
        [f"graphics/titlescreen/sprites_no_saved_game_{l}.4bpp" for l in LANGS],
    "titlescreen_sprites_saved_game":
        [f"graphics/titlescreen/sprites_saved_game_{l}.4bpp" for l in LANGS],
    "pokedex_sprites_pal": ["graphics/pokedex/sprites.gbapal"],
    "pokedex_sprites_gfx": ["graphics/pokedex/sprites.4bpp"],
    "hatch_group5_pal":
        ["graphics/mon_hatch_sprites/mon_hatch_group5_unused.gbapal.bin"],
}


def expand(assets: list[dict], base: str):
    """(asset, decomp_path) pairs — EU expands each asset to its target list."""
    for a in assets:
        if base == "eu":
            if a["name"] not in EU_TARGETS:
                fail(f'{a["name"]}: no EU target mapping in EU_TARGETS')
            paths = EU_TARGETS[a["name"]]
        else:
            paths = [a["decomp_path"]]
        for dpath in paths:
            yield a, dpath


def materialize(mod: str, pairs: list[tuple[dict, str]],
                decomp: Path) -> dict[str, Path]:
    """Pack bytes -> build/mod/overrides/<decomp_path>, {decomp_path: override}."""
    out: dict[str, Path] = {}
    for a, dpath in pairs:
        name = a["name"]
        pack = ROOT / "build/mod_packs" / mod / "assets" / f"{name}.bin"
        if not pack.exists():
            fail(f"pack absent: {pack.relative_to(ROOT)} (run extract_mod_assets.py {mod})")
        data = pack.read_bytes()
        if a.get("size_mismatch"):
            # PLUS 416 -> 224 B (plus_size vs expected_size): mod head +
            # vanilla tail = the decomp file's own size -> no address shift.
            vanilla = decomp / dpath
            if not vanilla.exists():
                fail(f"vanilla file absent: {vanilla.relative_to(ROOT)}")
            data += vanilla.read_bytes()[a["plus_size"]:a["expected_size"]]
        if len(data) != a["expected_size"]:
            fail(f"{name}: override {len(data)} B != expected_size {a['expected_size']} B")
        dst = GEN / "overrides" / dpath
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        out[dpath] = dst
    return out


def replace_one(text: str, old: str, new: str, path: Path, what: str) -> tuple[str, bool]:
    """Replace `old` once (True); already repointed = new only, once (False)."""
    n = text.count(old)
    if n == 1:
        return text.replace(old, new, 1), True
    if n == 0 and text.count(new) == 1:
        return text, False
    fail(f"{what}: {n} occurrences in {path.relative_to(ROOT)} (expected 1)")
    return text, False


def find_inc(dpath: str, decomp: Path) -> Path:
    """The single .inc under the decomp data/ that .incbin's this asset."""
    needle = f'.incbin "{dpath}"'
    hits = [p for p in (decomp / "data").rglob("*.inc")
            if needle in p.read_text(encoding="utf-8")]
    if len(hits) != 1:
        fail(f"{dpath}: .incbin in {len(hits)} .inc files under "
             f"{(decomp / 'data').relative_to(ROOT)} (expected 1, not inline "
             "in rom_1.s): " + (", ".join(str(p.relative_to(ROOT)) for p in hits) or "-"))
    return hits[0]


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    mod = sys.argv[1]
    base = sys.argv[2] if len(sys.argv) == 3 else "us"
    if base not in DECOMP:
        fail(f"base expected us|eu, got {base!r}")
    decomp = DECOMP[base]

    prof = load_profiles()
    if mod not in prof.get("mod", {}):
        fail(f"unknown mod: {mod}")

    with ASSETS_TOML.open("rb") as fh:
        assets = tomllib.load(fh).get("assets", [])
    if not assets:
        fail(f"{ASSETS_TOML.relative_to(ROOT)}: no [[assets]] entries")

    pairs = list(expand(assets, base))
    overrides = materialize(mod, pairs, decomp)

    if not ROM1.exists():
        fail(f"{ROM1.relative_to(ROOT)} absent (run gen_mod_rom1.py {mod} first)")
    text = ROM1.read_text(encoding="utf-8")

    n_rw = n_inc = n_rep = 0
    incs: dict[Path, list[str]] = {}
    for _, dpath in pairs:
        old = f'.incbin "{dpath}"'
        new = f'.incbin "{overrides[dpath]}"'
        if text.count(old) or text.count(new):
            text, did = replace_one(text, old, new, ROM1, f"{dpath} .incbin")
            n_rw += int(did)
        else:
            incs.setdefault(find_inc(dpath, decomp), []).append(dpath)

    # .inc carriers: copy once, repoint their toml-owned lines, repoint rom_1.s.
    for inc, dpaths in incs.items():
        src = inc.read_text(encoding="utf-8")
        out = GEN / "data" / inc.relative_to(decomp / "data")
        for dpath in dpaths:
            old = f'.incbin "{dpath}"'
            if src.count(old) != 1:
                fail(f"{dpath}: {src.count(old)} occurrences in "
                     f"{inc.relative_to(ROOT)} (expected 1)")
            src = src.replace(old, f'.incbin "{overrides[dpath]}"', 1)
            n_rw += 1
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(src, encoding="utf-8")
        n_inc += 1
        rel = inc.relative_to(decomp)
        text, did = replace_one(text, f'.include "{rel}"', f'.include "{out}"',
                                ROM1, f"{rel} .include")
        n_rep += int(did)

    ROM1.write_text(text, encoding="utf-8")
    print(f"== mod overrides : {len(overrides)} files -> build/mod/overrides/")
    print(f"== mod intercept : {n_rw} .incbin rewrites, {n_inc} .inc copies, "
          f"{n_rep} .include repoints")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
