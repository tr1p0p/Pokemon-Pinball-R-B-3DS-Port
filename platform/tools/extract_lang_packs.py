#!/usr/bin/env python3
"""extract_lang_packs.py — génère les 5 packs langues EU complets.

Doc 06 §4-5 + 07 §4.1. Consomme eu_regions.toml (régions confirmées) et
rom_profiles.toml (sha1 stricts). Appelle extract_dex_packs.py pour la partie
dex + feuille de glyphes, puis assemble par langue :

  build/lang_packs/<lang>/            (un répertoire autonome par langue)
    data/pokedex_entries/gPokedexEntries.bin     205 × 0x23C (format US)
    data/ereader/ereader_text_glyph_table.bin    15p × 3 × 25 u16
    <chemins décomp>                            assets EU (communs + par langue)
    manifest.json                               {path, size, crc32, eu}

Contrat d'intégration (B2b): chaque fichier = octets exacts à injecter dans le
buffer lang_data correspondant; manifest.json = table {path -> size, crc32}
dans l'ordre des fichiers du pack.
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
    """Recale les blocs de mots du menu titlescreen sur la grille US.

    Les feuilles EU re-layoutent les mots (colonne 13, 5 entrées) alors que
    les sprite sets OAM US (rom_2.s, tileNums figés) attendent la grille US
    (colonne 15, 4 entrées) : sans correction, les mots sont rognés de 2
    tuiles à gauche sous le cadre de fenêtre (1er rendu intégré 2026-11-01).
    On décale la colonne centrale des lignes 0..9 de +2 tuiles.
    shortcut: 2e bloc (lignes 13-22) et colonne droite (fenêtre de suppression)
    non recadrés, variantes saved non vérifiées écran — à reprendre avec le
    portage des sprite sets EU si affichées.
    """
    b = bytearray(data)
    for r in range(10):
        base = r * 32
        for c in range(23, 12, -1):
            i = (base + c) * 0x20
            b[i + 0x40:i + 0x60] = b[i:i + 0x20]
        b[(base + 13) * 0x20:(base + 15) * 0x20] = b"\0" * 0x40
    # 5e entrée des blocs (item LANGUAGE, absent du menu US 4 entrées) : les
    # emplacements OAM US la chevauchent sur la 4e — on la vide (lignes 8-9).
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
    """--verify : revérifie build/lang_packs/* contre leurs manifests
    (taille + crc32, aucun accès ROM). Appelé par build.sh quand les packs
    sont embarqués en romfs : échec explicite en cas de dérive."""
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
                sys.exit(f"[x] verify: {p}: taille/crc32 != manifest")
    print(f"== verify: {len(LANGS)} packs conformes aux manifests")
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
        sys.exit("[x] ROM EU: sha1 != profil (dump propre exigé)")
    eu = eu_path.read_bytes()

    # ROM USA : records de base des tables format US (struct US + nom EU).
    # sha1 comme l'EU (extract() lit l'EU — lire les offsets US dedans =
    # octets non-coïncidents, bug des noms d'espèces 2026-11-02).
    us_path = rom_file("USA")
    if sha1_of(us_path) != prof["rom"]["USA"]["sha1"]:
        sys.exit("[x] ROM USA: sha1 != profil (dump propre exigé)")
    us = us_path.read_bytes()

    # 1. dex + glyph sheet via l'extracteur dédié (auto-validé)
    dex_tool = root / "platform/tools/extract_dex_packs.py"
    r = subprocess.run([sys.executable, str(dex_tool)], capture_output=True, text=True)
    if r.returncode:
        sys.stdout.write(r.stdout)
        sys.exit("[x] extract_dex_packs a échoué")
    print("== dex + glyph sheet: OK (extract_dex_packs)")

    # 2. garde-fous de tailles (le fichier = contenu que le build consomme)
    common = regions["common"]["assets"]
    for a in common:
        if a["size"] <= 0:
            sys.exit(f"[x] {a['path']}: size invalide dans eu_regions.toml")
    ereader_font = next(a for a in common if a["path"].endswith("ereader/text.4bpp"))
    if ereader_font["size"] < 27648:
        sys.exit("[x] fonte e-reader EU: taille < US (fin tronquée?)")
    print(f"== fonte e-reader EU: 0x{ereader_font['eu']:X}+{ereader_font['size']} "
          f"(voisin intro_pals EU - pad 0x240)")

    def extract(eu_off: int, size: int) -> bytes:
        blob = eu[eu_off:eu_off + size]
        if len(blob) != size:
            sys.exit(f"[x] lecture EU 0x{eu_off:X}+{size}: ROM tronquée")
        return blob

    # 2b. Garde-fou feuille de glyphes (B2b) : les offsets des textes US
    # doivent rester valides sur la feuille EU. Mesuré : les 4032 octets
    # d'accents sont APPENDUS en fin (0x4020..), la zone de remplissage
    # ENGLISH_GLYPHS_START 0x2820 est identique, et 201 octets de glyphes
    # redessinés à 0x3910..0x401C ne changent aucun offset.
    gs = regions["glyph_sheet"]
    us_sheet_size = 16416  # graphics/pokedex/text_glyphs.4bpp (US)
    sheet = extract(gs["eu_start"], gs["eu_size"])
    us_sheet = rom_file("USA").read_bytes()[gs["us_start"]:gs["us_start"] + us_sheet_size]
    if len(us_sheet) != us_sheet_size:
        sys.exit("[x] glyph_sheet: lecture ROM USA tronquée")
    if gs["eu_size"] != us_sheet_size + 4032:
        sys.exit("[x] glyph_sheet: taille EU != US + 4032")
    if sheet[0x2820:0x2860] != us_sheet[0x2820:0x2860]:
        sys.exit("[x] glyph_sheet: remplissage 0x2820 (ENGLISH_GLYPHS_START) divergent")
    if not any(sheet[us_sheet_size:]):
        sys.exit("[x] glyph_sheet: bloc d'accents vide")
    print("== feuille de glyphes: offsets US valides (filler 0x2820 OK, accents appendus)")

    # 3. assemblage par langue
    sprites = regions["titlescreen_sprites"]
    e_reader = regions["ereader_text"]
    ts_tlm = regions["titlescreen_tilemap"]
    hs_tlm = regions["high_score_tilemap"]
    bm = regions["catch_mode_banner"]
    if len(bm["offsets"]) != len(LANGS):
        sys.exit(f"[x] catch_mode_banner: {len(bm['offsets'])} offsets != {len(LANGS)} langues")
    # garde-fou d'ordre : banque 0 = EN = Gfx US bit-exact (ordre des banques
    # décodé par rendu des tiles, eu_regions.toml) — sinon delta/décalage.
    if extract(bm["offsets"][0], bm["size"]) != us[bm["us_gfx"]:bm["us_gfx"] + bm["size"]]:
        sys.exit("[x] catch_mode_banner: banque 0 != Gfx US (ordre ou delta?)")
    for name, tbl in (("titlescreen_tilemap", ts_tlm), ("high_score_tilemap", hs_tlm)):
        if len(tbl["offsets"]) != len(LANGS):
            sys.exit(f"[x] {name}: {len(tbl['offsets'])} offsets != {len(LANGS)} langues")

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

        # dex (produit par extract_dex_packs, contrôle de présence/crc)
        dex = out_root / lang / "pokedex_entries.bin"
        if not dex.is_file():
            sys.exit(f"[x] {dex} absent")
        dex_bytes = dex.read_bytes()
        if len(dex_bytes) != 205 * 0x23C:
            sys.exit(f"[x] {lang}: pokedex_entries.bin taille invalide")
        add("data/pokedex_entries/gPokedexEntries.bin", dex_bytes)
        dex.unlink()

        # e-reader par langue
        add("data/ereader/ereader_text_glyph_table.bin",
            extract(e_reader["base"] + i * e_reader["stride"], e_reader["size"]),
            e_reader["base"] + i * e_reader["stride"])

        # sprites titlescreen (2 variantes × langue) ; ordre des banques
        # réel = [de,en,fr,it,es] -> lang_order (mesuré au 1er rendu)
        b = sprites["lang_order"][i]
        add("graphics/titlescreen/sprites_no_saved_game.4bpp",
            realign_menu_words(extract(sprites["no_saved_base"] + b * sprites["stride"], sprites["size"])),
            sprites["no_saved_base"] + b * sprites["stride"])
        add("graphics/titlescreen/sprites_saved_game.4bpp",
            realign_menu_words(extract(sprites["saved_base"] + b * sprites["stride"], sprites["size"])),
            sprites["saved_base"] + b * sprites["stride"])

        # tilemaps par langue
        add("graphics/titlescreen/titlescreen_bg_tilemap.bin",
            extract(ts_tlm["offsets"][i], ts_tlm["size"]), ts_tlm["offsets"][i])
        add("graphics/high_score/high_score_table_text_tilemap.bin",
            extract(hs_tlm["offsets"][i], hs_tlm["size"]), hs_tlm["offsets"][i])

        # récap fin de ball (gBonusSummaryTextTemplates) : 5 sections 0x1A4,
        # ordre décodé [en,fr,it,de,es] (audit M4 2026-11-02)
        eob = regions["eob_summary_text"]
        add("data/board_data/gBonusSummaryTextTemplates.bin",
            extract(eob["offsets"][i], eob["size"]), eob["offsets"][i])

        # bandeau MODE CAPTURE (2 frames × 0x21C0) ; ordre décodé [en,fr,de,it,es]
        add("graphics/stage/main/catch_mode_banner.4bpp",
            extract(bm["offsets"][i], bm["size"]), bm["offsets"][i])

        # phrase was-caught (gCaughtTextChars) : sections de longueurs
        # variables — offsets/sizes PAR langue (audit M4 2026-11-02)
        ct = regions["caught_text"]
        add("data/board_data/gCaughtTextChars.bin",
            extract(ct["offsets"][i], ct["sizes"][i]), ct["offsets"][i])

        # noms d'espèces (gSpeciesInfo.name) : record US (24 o/entrée) avec le
        # champ name remplacé par le slot EU de la langue (IT/ES = EN).
        # BUG PAYÉ (2026-11-02) : le record partait de extract() = ROM EU à
        # l'offset US (octets non-coïncidents) → catchIndex/eggIndex/
        # speciesIdRS garbage = mélange d'espèces (sprite/nom/portrait) en
        # hatch/catch. Seul le nom vient de l'EU ; le reste = ROM USA.
        sp = regions["species_names"]
        slot = sp["slots"][i]
        table = bytearray()
        for e in range(sp["count"]):
            off = sp["us_table"] + e * sp["us_stride"]
            rec = bytearray(us[off:off + sp["us_stride"]])
            if len(rec) != sp["us_stride"]:
                sys.exit(f"[x] table US 0x{off:X}: ROM USA tronquée")
            rec[sp["name_off"]:sp["name_off"] + 10] = extract(
                sp["eu_table"] + e * sp["eu_stride"] + sp["name_off"] + 10 * slot, 10)
            table += rec
        add("data/species/gSpeciesInfo.bin", bytes(table), sp["eu_table"] + slot * 10)

        # communs (identiques dans les 5 packs, le pack reste autonome;
        # inclut text_glyphs.4bpp — même octets que la sortie common/)
        for a in common:
            add(a["path"], extract(a["eu"], a["size"]), a["eu"])

        # fonte board EU (gAlphabetTilesGfx) : US 0xD00 + 32 entrées
        # accents appendus (catégorie spéciale FR/ES/DE/IT) — commune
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

    # 4. nettoyage: le répertoire common n'est qu'un intermédiaire
    common_dir = out_root / "common"
    if common_dir.is_dir():
        for f in common_dir.iterdir():
            f.unlink()
        common_dir.rmdir()

    print("\n== packs générés:")
    for lang, s in summary.items():
        print(f"  {lang}: {s['files']} fichiers, {s['bytes']} o  -> build/lang_packs/{lang}/")
    print("== contrat d'intégration: build/lang_packs/<lang>/manifest.json "
          "(path, size, crc32) pour les buffers lang_data (06 §5.2)")
    return 0


if __name__ == "__main__":
    sys.exit(main())