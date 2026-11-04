#!/usr/bin/env python3
"""extract_dex_packs.py — extrait les textes dex des 5 langues de la ROM EU.

Doc 07 §1.3/§3 (méthode M3 ancrée) + 06 §5.

Structure EU résolue (mesures 2026-10-30, bloc espèce = 0xAAC = 2732 o) :

    tête            21w   [dexNum 3][heightWeight 18]  (langue-neutre)
    noms             3×10w slots [EN, FR, DE]  (ES/IT réutilisent le slot EN)
    catégories       5×11w alignées à droite, ordre [EN, FR, DE, IT, ES]
    descriptions     5 blocs × 6 lignes × 42w = 5×504 o, même ordre

Sortie : build/lang_packs/<lang>/pokedex_entries.bin, au format US
(struct PokedexEntry, 205 × 0x23C) consommable par nos buffers lang_data.
L'EN est copié bit-exact depuis la ROM US (fallback embarqué, 06 §5.2).
"""

from __future__ import annotations

import hashlib
import re
import struct
import sys
import tomllib
import zlib
from pathlib import Path

from rom_identity import rom_file

# offsets US (pokepinballrs.map, cible USA rev0)
US_DEEX_BASE = 0x5C8B4          # gPokedexEntries
US_ENTRY_SIZE = 0x23C
US_DESC_OFF = 0x42              # struct PokedexEntry

# géométrie EU (mesurée et validée sur espèces 0, 1, 2)
EU_HEAD = 42                    # 21w
EU_NAMES = 60                   # 3 × 10w
EU_CATS = 110                   # 5 × 11w
EU_DESC = 504                   # 6 × 42w par langue
EU_BLOCK = EU_HEAD + EU_NAMES + EU_CATS + 5 * EU_DESC   # 0xAAC

# ordre des langues dans les blocs EU (diffère du profil : EU = EN,FR,DE,IT,ES)
LANGS = ["en", "fr", "de", "it", "es"]
NAME_SLOT = {"en": 0, "fr": 1, "de": 2, "it": 0, "es": 0}


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def sha1_of(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_encoding() -> dict[int, str]:
    """Table dexEncoding de l'upstream (tools/preproc/asm_file.cpp) — source unique."""
    src = (repo_root() / "Refs/pokepinballrs/tools/preproc/asm_file.cpp").read_text()
    block = src.split("dexEncoding =")[1].split("};")[0]
    enc = {}
    for m in re.finditer(r'\{ "(.*?)", 0x([0-9A-Fa-f]+) \}', block):
        enc[int(m.group(2), 16)] = m.group(1)
    return enc


def decode(words, enc: dict[int, str]) -> str:
    return "".join(" " if w == 0 else enc.get(w, f"[{w:04X}]") for w in words)


def masked_find(hay: bytes, words: tuple[int, ...]) -> int:
    """Cherche une séquence u16 en ignorant les nibbles de largeur (0xFFF0)."""
    start = next((i for i, w in enumerate(words) if w), 0)
    needle = [w & 0xFFF0 for w in words[start:]]
    base_word = words[start] & 0xFFF0
    for variant in range(base_word, base_word + 16):
        pat = struct.pack("<H", variant)
        pos = 0
        while True:
            j = hay.find(pat, pos)
            if j < 0:
                break
            pos = j + 1
            base = j - start * 2
            if base < 0 or base % 2:
                continue
            if all((struct.unpack_from("<H", hay, base + (start + k) * 2)[0] & 0xFFF0) == nw
                   for k, nw in enumerate(needle)):
                return base
    return -1


def entry_count(root: Path) -> int:
    """Nombre d'entrées dex = max dexEntryN dans la map upstream."""
    text = (root / "Refs/pokepinballrs/pokepinballrs.map").read_text()
    return max(int(m) for m in re.findall(r"dexEntry(\d+)\s*$", text, re.M))


def main() -> int:
    root = repo_root()
    out_root = root / "build/lang_packs"

    with (root / "platform/common/port/rom_profiles.toml").open("rb") as fh:
        prof = tomllib.load(fh)
    us_path, eu_path = rom_file("USA"), rom_file("EU")
    if sha1_of(us_path) != prof["rom"]["USA"]["sha1"]:
        sys.exit("[x] ROM USA: sha1 != profil")
    if sha1_of(eu_path) != prof["rom"]["EU"]["sha1"]:
        sys.exit("[x] ROM EU: sha1 != profil")
    us, eu = us_path.read_bytes(), eu_path.read_bytes()

    enc = load_encoding()
    with (root / "platform/tools/eu_regions.toml").open("rb") as fh:
        regions = tomllib.load(fh)
    if regions["dex"]["count"] != entry_count(root):
        sys.exit("[x] eu_regions.toml: count != dexEntry de la map")
    sheet_start = regions["glyph_sheet"]["eu_start"]
    sheet_size = regions["glyph_sheet"]["eu_size"]
    us_sheet_start = regions["glyph_sheet"]["us_start"]

    n = regions["dex"]["count"]
    print(f"== {n} entrées dex, encodage {len(enc)} glyphes")

    # ancre : ligne 0 de description de l'espèce 0 (US -> EU, masqué largeurs)
    desc0 = struct.unpack_from(f"<42H", us, US_DEEX_BASE + US_DESC_OFF)
    anchor = masked_find(eu, desc0)
    if anchor < 0:
        sys.exit("[x] ancre EU introuvable (description espèce 0)")
    if anchor != regions["dex"]["anchor_desc_en_sp0"]:
        sys.exit(f"[x] ancre EU 0x{anchor:X} != région figée "
                 f"0x{regions['dex']['anchor_desc_en_sp0']:X}")
    print(f"== ancre EU: desc[0] espèce 0 @0x{anchor:X} (conforme eu_regions.toml)")

    entries = {lang: [] for lang in LANGS}
    width_diffs, unknown_glyphs = 0, {lang: 0 for lang in LANGS}
    ok = True
    for k in range(n):
        us_e = us[US_DEEX_BASE + k * US_ENTRY_SIZE: US_DEEX_BASE + (k + 1) * US_ENTRY_SIZE]
        head_us = us_e[:24]                       # tête US (langue-neutre, 06 §5)
        en0 = anchor + k * EU_BLOCK
        names_at, cats_at = en0 - EU_CATS - EU_NAMES, en0 - EU_CATS
        head_at = names_at - EU_HEAD

        # validation structurelle: tête = nombres; noms/catégories = glyphes (les
        # accents EU ex. Ü=0x4046 sont hors table US: comptés, pas fatals)
        head_w = struct.unpack_from(f"<{EU_HEAD // 2}H", eu, head_at)
        if any(w >= 0x40 for w in head_w):
            sys.exit(f"[x] espèce {k}: tête hors plage @0x{head_at:X}")
        for off, size, slot in ((names_at, EU_NAMES, "noms"), (cats_at, EU_CATS, "cats")):
            block = struct.unpack_from(f"<{size // 2}H", eu, off)
            extra = sum(1 for w in block if w and w not in enc)
            if extra > 4:   # >4 glyphes EU par bloc = décalage probable de structure
                sys.exit(f"[x] espèce {k}: {extra} glyphes inconnus dans {slot} @0x{off:X}")
            unknown_glyphs["eu_extra"] = unknown_glyphs.get("eu_extra", 0) + extra

        eu_en = None
        for lang in LANGS:
            if lang == "en":
                entries[lang].append(us_e)        # fallback EN = US bit-exact
                # variante reconstruite depuis l'EU, pour contrôle croisé
                eu_en = True
            name = struct.pack("<10H", *struct.unpack_from(
                "<10H", eu, names_at + NAME_SLOT[lang] * 20))
            cat = struct.pack("<11H", *struct.unpack_from(
                "<11H", eu, cats_at + LANGS.index(lang) * 22))
            desc = eu[en0 + LANGS.index(lang) * EU_DESC: en0 + (LANGS.index(lang) + 1) * EU_DESC]
            if lang != "en":
                unknown_glyphs[lang] += sum(
                    1 for w in struct.unpack(f"<{len(desc)//2}H", desc) if w and w not in enc)
                entries[lang].append(head_us + name + cat + desc + us_e[570:])
            elif eu_en:
                # contrôle: EN EU vs US, modulo nibbles de largeur (ancre 07 §1.3)
                eu_en_entry = head_us + name + cat + desc + us_e[570:]
                diffs = sum(
                    1 for a, b in zip(
                        struct.unpack(f"<{US_ENTRY_SIZE // 2}H", eu_en_entry),
                        struct.unpack(f"<{US_ENTRY_SIZE // 2}H", us_e))
                    if (a & 0xFFF0) != (b & 0xFFF0))
                masks = sum(
                    1 for a, b in zip(
                        struct.unpack(f"<{US_ENTRY_SIZE // 2}H", eu_en_entry),
                        struct.unpack(f"<{US_ENTRY_SIZE // 2}H", us_e))
                    if a != b)
                if diffs:
                    print(f"  [x] espèce {k}: EN EU ≠ US même masqué ({diffs} mots)")
                    ok = False
                elif masks:
                    width_diffs += 1

    # vérifications
    print("\n== vérifications")
    for lang in LANGS:
        blob = b"".join(entries[lang])
        assert len(blob) == n * US_ENTRY_SIZE, (lang, len(blob))
        out = out_root / lang
        out.mkdir(parents=True, exist_ok=True)
        (out / "pokedex_entries.bin").write_bytes(blob)
        crc = zlib.crc32(blob) & 0xFFFFFFFF
        extra = f", glyphes EU inconnus de la table US: {unknown_glyphs[lang]}" if lang != "en" else ""
        print(f"  {lang}: {len(blob)} o  crc32={crc:08x}{extra}")

    # contrôle croisé : textes EN (issus de l'EU) vs US modulo largeurs
    for k in (0, 1, 100, n - 1):
        eu_en = entries["en"][k]
        us_e = us[US_DEEX_BASE + k * US_ENTRY_SIZE: US_DEEX_BASE + (k + 1) * US_ENTRY_SIZE]
        if eu_en != us_e:
            ok = False
            print(f"  [x] espèce {k}: EN EU != US (ne devrait jamais arriver)")
    print("  EN bit-exact US: OK" if ok else "  EN: ÉCHEC")

    # feuille de glyphes EU étendue (06 §5.1: pack = feuille + textes, atomique)
    # vérification: alignement tuile-à-tile de la feuille US (insertions EU
    # acceptées, contenu modifié limité) — self-check des bornes.
    sheet = eu[sheet_start:sheet_start + sheet_size]
    us_sheet = (root / "Refs/pokepinballrs/graphics/pokedex/text_glyphs.4bpp").read_bytes()
    if us[us_sheet_start:us_sheet_start + len(us_sheet)] != us_sheet:
        sys.exit("[x] feuille US: rom map != fichier décomp")
    i = j = matched = modified = inserted = 0
    while i + 32 <= len(us_sheet):
        if sheet[j:j + 32] == us_sheet[i:i + 32]:
            i += 32; j += 32; matched += 32
            continue
        skip = next((d for d in range(32, 8192, 32)
                     if sheet[j + d:j + d + 32] == us_sheet[i:i + 32]), None)
        if skip:
            inserted += skip; j += skip
        else:
            modified += 1; i += 32; j += 32
    if j != sheet_size or matched < 0.9 * len(us_sheet):
        print(f"  [x] feuille glyphes: alignement {matched}/{len(us_sheet)} o, "
              f"j={j} != {sheet_size}")
        ok = False
    else:
        common = out_root / "common"
        common.mkdir(parents=True, exist_ok=True)
        (common / "text_glyphs.4bpp").write_bytes(sheet)
        print(f"  feuille glyphes EU: 0x{sheet_start:X}+{sheet_size} "
              f"crc32={zlib.crc32(sheet) & 0xFFFFFFFF:08x} "
              f"apparié {matched} o, +{inserted} insérés, {modified} tuiles modifiées")

# échantillon décodé pour contrôle humain
    print("\n== échantillon (espèce 0)")
    for lang in LANGS:
        e = entries[lang][0]
        name = struct.unpack_from("<10H", e, 0x18)
        cat = struct.unpack_from("<11H", e, 0x2C)
        line0 = struct.unpack_from("<42H", e, US_DESC_OFF)
        print(f"  {lang}: {decode(name, enc):<10} | {decode(cat, enc):<12} | {decode(line0, enc)}")

    print(f"\n== écrits: {out_root}/<lang>/pokedex_entries.bin")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())