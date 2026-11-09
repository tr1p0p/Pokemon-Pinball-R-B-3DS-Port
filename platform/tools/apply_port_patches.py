#!/usr/bin/env python3
"""
Fusionne le décomp de référence avec les correctifs du port.

Le décomp (Refs/pokepinballrs/ US ou Refs/pokepinballrsEU/ EU) est la
référence bit-exacte : il ne doit JAMAIS être modifié. Le port 3DS/DS
compile en revanche avec un compilateur moderne (arm-none-eabi-gcc), plus
strict qu'agbcc sur plusieurs points :

  1. hi_scores.c   : GetNewHighScoreIndex déclaré `s32` dans functions.h
                     mais défini `int` dans le .c.
  2. pokedex.c     : BlitGlyphToTileBuffer déclaré `int` puis défini `s32`.
  3. main_board_to_be_split.c :
                     gHatchedWalkerAnimTileBuffer est `const` ici mais
                     non-const dans main_board_catch_normal_and_jirachi_modes.c.
                     GCC refuse alors de fusionner les déclarations dans une
                     même section.

Ce script produit un arbre de sources « corrigé » dans build/port/src, à
partir du décomp + des correctifs décrits dans port/overlay/patches.json.
Les correctifs sont des substitutions de texte exactes, vérifiées : si le
texte d'origine ne correspond plus, le script échoue (pas de patch
silencieux).

Usage : python3 platform/tools/apply_port_patches.py <decomp_dir> <out_dir>
            [--base us|eu] [patches_variante.json]
        (la pile variante — ex. patches_mod_plus.json — est appliquée APRÈS
        la pile de base, motifs visant le texte déjà patché ; --base choisit
        la variante "eu" / les sauts "eu" décrits dans patches.json)
"""

import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
PATCHES = REPO / "platform/common/port/patches.json"


def main() -> int:
    argv = sys.argv[1:]
    # --base us|eu : choix de la base de décompilation. En mode eu, chaque
    # édition peut porter un champ "eu" : {"old","new"} = variante EU
    # (motifs adaptés à l'arbre EU) ou "skip" = édition purement US
    # (redirections langue : l'EU gère le multilingue nativement —
    # docs arch/07 §0, arch/05 §5).
    base = "us"
    if "--base" in argv:
        k = argv.index("--base")
        if k + 1 >= len(argv):
            print("ERREUR: --base attendu us|eu", file=sys.stderr)
            return 2
        base = argv[k + 1]
        del argv[k:k + 2]
        if base not in ("us", "eu"):
            print(f"ERREUR: --base attendu us|eu, reçu {base!r}", file=sys.stderr)
            return 2

    if len(argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2

    decomp = Path(argv[0]).resolve()
    out = Path(argv[1]).resolve()

    if not PATCHES.exists():
        print(f"ERREUR: fichier de correctifs introuvable: {PATCHES}", file=sys.stderr)
        return 1

    patches = json.loads(PATCHES.read_text(encoding="utf-8"))
    # 3e argument = pile de correctifs VARIANTE (ex. patches_mod_plus.json),
    # appliquée APRÈS la pile de base : les motifs « mod » visent le texte
    # déjà patché par la base. Même schéma, même comptage count==1.
    if len(argv) == 3:
        extra = Path(argv[2]).resolve()
        if not extra.exists():
            print(f"ERREUR: correctifs variante introuvables: {extra}", file=sys.stderr)
            return 1
        for rel_path, edits in json.loads(extra.read_text(encoding="utf-8")).items():
            patches.setdefault(rel_path, []).extend(edits)
    applied = 0
    skipped = 0
    failed = 0

    # On recopie d'abord l'intégralité des sources et en-têtes du décomp,
    # afin que le port compile un arbre autonome et ne dépende pas du
    # répertoire de référence à l'exécution.
    for sub in ("src", "include"):
        src_dir = decomp / sub
        for path in src_dir.rglob("*"):
            if not path.is_file():
                continue
            rel = path.relative_to(decomp)
            dest = out / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(path.read_bytes())

    # SURCOUCHE D'EN-TÊTES
    # -------------------
    # Certains en-têtes du décomp doivent être REMPLACÉS par leur version
    # port (platform/common/port/include/gba/*.h) : c'est là que sont
    # redirigés les registres REG_* vers la mémoire I/O logicielle, les
    # macros DMA vers l'adaptateur logiciel, et les sections
    # EWRAM_DATA / IWRAM_DATA vers le .bss classique.
    #
    # Pourquoi une COPIE et pas un simple -I ?
    #   Le décomp utilise des includes entre guillemets ("global.h",
    #   "gba/gba.h"). Or GCC cherche un include entre guillemets
    #   D'ABORD relativement au dossier du fichier includeur : global.h
    #   (dans include/) includant "gba/gba.h", c'est
    #   include/gba/gba.h du décomp qui est trouvé — AVANT toute
    #   recherche dans les -I. Aucun ordre de -I ne peut donc faire
    #   gagner la surcouche.
    #   -> il faut remplacer les fichiers SUR PLACE.
    overlay_inc = REPO / "platform/common/port/include"
    overlay_count = 0
    if overlay_inc.is_dir():
        for path in overlay_inc.rglob("*"):
            if not path.is_file():
                continue
            rel = path.relative_to(overlay_inc)
            dest = out / "include" / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(path.read_bytes())
            overlay_count += 1

    for rel_path, edits in patches.items():
        src = decomp / rel_path
        if not src.exists():
            print(f"ERREUR: source introuvable: {src}", file=sys.stderr)
            return 1

        text = src.read_text(encoding="utf-8")
        for edit in edits:
            e = edit
            if base == "eu":
                tag = edit.get("eu")
                if tag == "skip":
                    skipped += 1
                    continue
                if isinstance(tag, dict):
                    e = tag
            old = e["old"]
            new = e["new"]
            count = text.count(old)
            if count == 0 or (count != 1 and not e.get("all")):
                print(
                    f"ERREUR: {rel_path} (base {base}): motif attendu 1 fois, trouvé {count} fois :\n"
                    f"  {old[:120]!r}",
                    file=sys.stderr,
                )
                failed += 1
                continue
            # "all": remplacement de toutes les occurrences (parks générés
            # par gen_parks.py : les mêmes motifs littéraux reviennent par
            # fichier — convertir TOUS les sites est le but).
            text = text.replace(old, new)
            applied += 1

        dest = out / rel_path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text, encoding="utf-8")

    print(f"Correctifs appliqués : {applied}  sautés (base {base}) : {skipped}  échecs : {failed}")
    print(f"Sur-couche d'en-têtes installée : {overlay_count} fichiers")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
