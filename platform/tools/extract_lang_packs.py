#!/usr/bin/env python3
"""extract_lang_packs.py — generates the 5 complete EU language packs.

Doc 06 §4-5 + 07 §4.1. Consumes eu_regions.toml (confirmed regions) and
rom_profiles.toml (strict sha1). Calls extract_dex_packs.py for the
dex + glyph sheet part, then assembles per language:

  build/lang_packs/<lang>/            (one self-contained directory per language)
    data/pokedex_entries/gPokedexEntries.bin     205 × 0x23C (US format)
    data/ereader/ereader_text_glyph_table.bin    15p × 3 × 25 u16
    <decomp paths>                               EU assets (common + per language)
    manifest.json                               {path, size, crc32, eu}

Integration contract (B2b): each file = the exact bytes to inject into the
corresponding lang_data buffer; manifest.json = table {path -> size, crc32}
in the order of the pack's files.
"""

from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import tomllib
import zlib
from pathlib import Path

from rom_identity import rom_file

LANGS = ["en", "fr", "de", "it", "es"]


def realign_menu_words(data: bytes) -> bytes:
    """Realigns the titlescreen menu word blocks onto the US grid.

    The EU sheets re-layout the words (column 13, 5 entries) whereas the
    US OAM sprite sets (rom_2.s, fixed tileNums) expect the US grid
    (column 15, 4 entries): without the fix, the words are clipped 2
    tiles to the left under the window frame (first integrated render 2026-11-01).
    We shift the center column of rows 0..9 by +2 tiles.
    shortcut: 2nd block (rows 13-22) and right column (deletion window)
    not reframed, saved variants not verified on screen — to revisit with the
    EU sprite set port if they are displayed.
    """
    b = bytearray(data)
    for r in range(10):
        base = r * 32
        for c in range(23, 12, -1):
            i = (base + c) * 0x20
            b[i + 0x40:i + 0x60] = b[i:i + 0x20]
        b[(base + 13) * 0x20:(base + 15) * 0x20] = b"\0" * 0x40
    # 5th entry of the blocks (LANGUAGE item, absent from the 4-entry US menu): the
    # US OAM slots overlap it on the 4th — we blank it (rows 8-9).
    for r in (8, 9):
        base = r * 32
        b[(base + 12) * 0x20:(base + 26) * 0x20] = b"\0" * (14 * 0x20)
    return bytes(b)


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def sha1_of(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def verify(root: Path) -> int:
    """--verify: re-checks build/lang_packs/* against their manifests
    (size + crc32, no ROM access). Called by build.sh when the packs are
    embedded in romfs: explicit failure on any drift."""
    out_root = root / "build/lang_packs"
    for lang in LANGS:
        mf = out_root / lang / "manifest.json"
        if not mf.is_file():
            sys.exit(f"[x] verify: {mf} absent")
        manifest = json.loads(mf.read_text())
        if manifest.get("lang") != lang:
            sys.exit(f"[x] verify: {mf}: lang != {lang}")
        for e in manifest["files"]:
            p = out_root / lang / e["path"]
            if not p.is_file():
                sys.exit(f"[x] verify: {p} absent")
            data = p.read_bytes()
            if len(data) != e["size"] or f"{zlib.crc32(data) & 0xFFFFFFFF:08x}" != e["crc32"]:
                sys.exit(f"[x] verify: {p}: size/crc32 != manifest")
    print(f"== verify: {len(LANGS)} packs match their manifests")
    return 0


def main() -> int:
    root = repo_root()
    if "--verify" in sys.argv:
        return verify(root)
    out_root = root / "build/lang_packs"

    with (root / "platform/common/port/rom_profiles.toml").open("rb") as fh:
        prof = tomllib.load(fh)
    with (root / "platform/tools/eu_regions.toml").open("rb") as fh:
        regions = tomllib.load(fh)
    if regions["eu"]["sha1"] != prof["rom"]["EU"]["sha1"]:
        sys.exit("[x] eu_regions.toml: sha1 != rom_profiles.toml")

    eu_path = rom_file("EU")
    if sha1_of(eu_path) != prof["rom"]["EU"]["sha1"]:
        sys.exit("[x] ROM EU: sha1 != profile (clean dump required)")
    eu = eu_path.read_bytes()

    # USA ROM: base records of the US-format tables (US struct + EU name).
    # sha1 same as the EU (extract() reads the EU — reading the US offsets in it =
    # non-matching bytes, species-name bug 2026-11-02).
    us_path = rom_file("USA")
    if sha1_of(us_path) != prof["rom"]["USA"]["sha1"]:
        sys.exit("[x] ROM USA: sha1 != profile (clean dump required)")
    us = us_path.read_bytes()

    # 1. dex + glyph sheet via the dedicated extractor (self-validated)
    dex_tool = root / "platform/tools/extract_dex_packs.py"
    r = subprocess.run([sys.executable, str(dex_tool)], capture_output=True, text=True)
    if r.returncode:
        sys.stdout.write(r.stdout)
        sys.exit("[x] extract_dex_packs failed")
    print("== dex + glyph sheet: OK (extract_dex_packs)")

    # 2. size guardrails (the file = the content the build consumes)
    common = regions["common"]["assets"]
    for a in common:
        if a["size"] <= 0:
            sys.exit(f"[x] {a['path']}: invalid size in eu_regions.toml")
    ereader_font = next(a for a in common if a["path"].endswith("ereader/text.4bpp"))
    if ereader_font["size"] < 27648:
        sys.exit("[x] EU e-reader font: size < US (truncated end?)")
    print(f"== EU e-reader font: 0x{ereader_font['eu']:X}+{ereader_font['size']} "
          f"(next to intro_pals EU - pad 0x240)")

    def extract(eu_off: int, size: int) -> bytes:
        blob = eu[eu_off:eu_off + size]
        if len(blob) != size:
            sys.exit(f"[x] EU read 0x{eu_off:X}+{size}: truncated ROM")
        return blob

    # 2b. Glyph sheet guardrail (B2b): the US text offsets must stay
    # valid on the EU sheet. Measured: the 4032 accent bytes are APPENDED
    # at the end (0x4020..), the ENGLISH_GLYPHS_START 0x2820 filler area
    # is identical, and the 201 glyph bytes redrawn at 0x3910..0x401C change
    # no offset.
    gs = regions["glyph_sheet"]
    us_sheet_size = 16416  # graphics/pokedex/text_glyphs.4bpp (US)
    sheet = extract(gs["eu_start"], gs["eu_size"])
    us_sheet = rom_file("USA").read_bytes()[gs["us_start"]:gs["us_start"] + us_sheet_size]
    if len(us_sheet) != us_sheet_size:
        sys.exit("[x] glyph_sheet: truncated USA ROM read")
    if gs["eu_size"] != us_sheet_size + 4032:
        sys.exit("[x] glyph_sheet: EU size != US + 4032")
    if sheet[0x2820:0x2860] != us_sheet[0x2820:0x2860]:
        sys.exit("[x] glyph_sheet: filler 0x2820 (ENGLISH_GLYPHS_START) diverges")
    if not any(sheet[us_sheet_size:]):
        sys.exit("[x] glyph_sheet: empty accent block")
    print("== glyph sheet: US offsets valid (filler 0x2820 OK, accents appended)")

    # 3. assembly per language
    sprites = regions["titlescreen_sprites"]
    e_reader = regions["ereader_text"]
    ts_tlm = regions["titlescreen_tilemap"]
    hs_tlm = regions["high_score_tilemap"]
    bm = regions["catch_mode_banner"]
    if len(bm["offsets"]) != len(LANGS):
        sys.exit(f"[x] catch_mode_banner: {len(bm['offsets'])} offsets != {len(LANGS)} languages")
    # order guardrail: bank 0 = EN = bit-exact US Gfx (bank order decoded
    # from the tile render, eu_regions.toml) — otherwise delta/shift.
    if extract(bm["offsets"][0], bm["size"]) != us[bm["us_gfx"]:bm["us_gfx"] + bm["size"]]:
        sys.exit("[x] catch_mode_banner: bank 0 != US Gfx (order or delta?)")
    for name, tbl in (("titlescreen_tilemap", ts_tlm), ("high_score_tilemap", hs_tlm)):
        if len(tbl["offsets"]) != len(LANGS):
            sys.exit(f"[x] {name}: {len(tbl['offsets'])} offsets != {len(LANGS)} languages")

    summary = {}
    for i, lang in enumerate(LANGS):
        pack = out_root / lang
        pack.mkdir(parents=True, exist_ok=True)
        entries = []

        def add(rel: str, data: bytes, eu_off: int | None = None):
            p = pack / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(data)
            entries.append({"path": rel, "size": len(data),
                            "crc32": f"{zlib.crc32(data) & 0xFFFFFFFF:08x}",
                            "eu": eu_off})

        # dex (produced by extract_dex_packs, presence/crc check)
        dex = out_root / lang / "pokedex_entries.bin"
        if not dex.is_file():
            sys.exit(f"[x] {dex} absent")
        dex_bytes = dex.read_bytes()
        if len(dex_bytes) != 205 * 0x23C:
            sys.exit(f"[x] {lang}: pokedex_entries.bin invalid size")
        add("data/pokedex_entries/gPokedexEntries.bin", dex_bytes)
        dex.unlink()

        # e-reader per language
        add("data/ereader/ereader_text_glyph_table.bin",
            extract(e_reader["base"] + i * e_reader["stride"], e_reader["size"]),
            e_reader["base"] + i * e_reader["stride"])

        # titlescreen sprites (2 variants × language); actual bank order
        # = [de,en,fr,it,es] -> lang_order (measured at first render)
        b = sprites["lang_order"][i]
        add("graphics/titlescreen/sprites_no_saved_game.4bpp",
            realign_menu_words(extract(sprites["no_saved_base"] + b * sprites["stride"], sprites["size"])),
            sprites["no_saved_base"] + b * sprites["stride"])
        add("graphics/titlescreen/sprites_saved_game.4bpp",
            realign_menu_words(extract(sprites["saved_base"] + b * sprites["stride"], sprites["size"])),
            sprites["saved_base"] + b * sprites["stride"])

        # tilemaps per language
        add("graphics/titlescreen/titlescreen_bg_tilemap.bin",
            extract(ts_tlm["offsets"][i], ts_tlm["size"]), ts_tlm["offsets"][i])
        add("graphics/high_score/high_score_table_text_tilemap.bin",
            extract(hs_tlm["offsets"][i], hs_tlm["size"]), hs_tlm["offsets"][i])

        # end-of-ball summary (gBonusSummaryTextTemplates): 5 sections 0x1A4,
        # decoded order [en,fr,it,de,es] (M4 audit 2026-11-02)
        eob = regions["eob_summary_text"]
        add("data/board_data/gBonusSummaryTextTemplates.bin",
            extract(eob["offsets"][i], eob["size"]), eob["offsets"][i])

        # CATCH MODE banner (2 frames × 0x21C0); decoded order [en,fr,de,it,es]
        add("graphics/stage/main/catch_mode_banner.4bpp",
            extract(bm["offsets"][i], bm["size"]), bm["offsets"][i])

        # was-caught phrase (gCaughtTextChars): variable-length sections —
        # offsets/sizes PER language (M4 audit 2026-11-02)
        ct = regions["caught_text"]
        add("data/board_data/gCaughtTextChars.bin",
            extract(ct["offsets"][i], ct["sizes"][i]), ct["offsets"][i])

        # species names (gSpeciesInfo.name): US record (24 o/entry) with the
        # name field replaced by the language's EU slot (IT/ES = EN).
        # EXPENSIVE BUG (2026-11-02): the record came from extract() = EU ROM at
        # the US offset (non-matching bytes) → catchIndex/eggIndex/
        # speciesIdRS garbage = species mix (sprite/name/portrait) in
        # hatch/catch. Only the name comes from the EU; the rest = USA ROM.
        sp = regions["species_names"]
        slot = sp["slots"][i]
        table = bytearray()
        for e in range(sp["count"]):
            off = sp["us_table"] + e * sp["us_stride"]
            rec = bytearray(us[off:off + sp["us_stride"]])
            if len(rec) != sp["us_stride"]:
                sys.exit(f"[x] US table 0x{off:X}: truncated USA ROM")
            rec[sp["name_off"]:sp["name_off"] + 10] = extract(
                sp["eu_table"] + e * sp["eu_stride"] + sp["name_off"] + 10 * slot, 10)
            table += rec
        add("data/species/gSpeciesInfo.bin", bytes(table), sp["eu_table"] + slot * 10)

        # common (identical in the 5 packs, the pack stays self-contained;
        # includes text_glyphs.4bpp — same bytes as the common/ output)
        for a in common:
            add(a["path"], extract(a["eu"], a["size"]), a["eu"])

        # EU board font (gAlphabetTilesGfx): US 0xD00 + 32 appended
        # accent entries (special category FR/ES/DE/IT) — shared
        ab = regions["alphabet_board"]
        add("data/board_data/gAlphabetTilesGfx.bin",
            extract(ab["eu"], ab["size"]), ab["eu"])

        manifest = {
            "lang": lang,
            "eu_sha1": prof["rom"]["EU"]["sha1"],
            "dex_count": 205,
            "ereader_table_stride": e_reader["stride"],
            "files": entries,
        }
        (pack / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
        summary[lang] = {"files": len(entries),
                         "bytes": sum(e["size"] for e in entries)}

    # 4. cleanup: the common directory is only an intermediate
    common_dir = out_root / "common"
    if common_dir.is_dir():
        for f in common_dir.iterdir():
            f.unlink()
        common_dir.rmdir()

    print("\n== generated packs:")
    for lang, s in summary.items():
        print(f"  {lang}: {s['files']} files, {s['bytes']} o  -> build/lang_packs/{lang}/")
    print("== integration contract: build/lang_packs/<lang>/manifest.json "
          "(path, size, crc32) for the lang_data buffers (06 §5.2)")
    return 0


if __name__ == "__main__":
    sys.exit(main())