#!/usr/bin/env python3
"""Génère platform/tools/spritegroup_aliases.ld à partir de la table
d'offsets du décompilation.

Le décompilation place 62 symboles `gMain_spriteGroups*` en EWRAM via son
script de liaison. Or `gMain` est un membre de `struct Main` : son
adresse n'est connue qu'à l'édition de liens. On ne peut donc pas les
définir en C ; on les définit dans un fragment de linker script, comme
expression sur le symbole C `gMain`.

La source de vérité est la table d'offsets en commentaire dans
`Refs/pokepinballrs/include/main.h` :

    /*0x2F8*/ struct SpriteGroup spriteGroups[NUM_SPRITE_GROUPS];
    /*Note: spriteGroups is 100 groups of size B8. Extends to 4AD7.
       00   2F8,  3B0,  468,  520,  5D8,  690,  748,  800,  8B8,  970,
       10   A28,  AE0,  B98,  C50,  D08,  DC0,  E78,  F30,  FE8, 10A0,
       ...
    */

On la relit, on la compare à `sym_ewram.txt` (qui contient les adresses
GBA réelles), et on produit le fragment.

Les deux alias `_oam` (groupes 52 et 65) pointent sur le tableau `oam`
du groupe, donc à +0x8, et non sur le début du groupe. Ils sont traités
à part et vérifiés.

Utilisation :
    python3 platform/tools/gen_spritegroup_aliases.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DECOMP = REPO / "Refs" / "pokepinballrs"
OUT = REPO / "platform" / "tools" / "spritegroup_aliases.ld"

# Offset du tableau spriteGroups dans struct Main.
SPRITEGROUPS_OFFSET = 0x2F8

# --base eu (S3, 2026-11-09) : arbre EU + offset EU. La table commentée de
# l'EU main.h est PÉRIMÉE (valeurs US non renumérotées) : le contrôle de
# table est sauté, la vérité vient de sym_ewram.txt EU (gMain_spriteGroups
# - gMain = 0x2FC, mesuré avec le probe offsetof — SaveData EU +4 = u8
# language dans struct SaveData).
BASE = "us"
if "--base" in sys.argv:
    _b = sys.argv[sys.argv.index("--base") + 1]
    if _b == "eu":
        DECOMP = REPO / "Refs" / "pokepinballrsEU"
        OUT = REPO / "platform" / "tools" / "spritegroup_aliases_eu.ld"
        SPRITEGROUPS_OFFSET = 0x2FC
        BASE = "eu"
    elif _b == "us":
        pass
    else:
        raise SystemExit(f"--base attendu us|eu, reçu {_b!r}")
# Taille d'un struct SpriteGroup (22 * 8 + en-tete 8).
SPRITEGROUP_SIZE = 0xB8

# Offset du tableau `oam` dans un struct SpriteGroup.
OAM_OFFSET = 0x8

# Alias dont la cible est le tableau `oam` du groupe, pas le groupe.
OAM_ALIASES = {52: 0x31B8 - 0x31B0, 65: 0x31B8 - 0x31B0}


def read_offsets_from_decomp() -> dict[str, int]:
    """Lit la table d'offsets en commentaire dans include/main.h."""
    header = (DECOMP / "include" / "main.h").read_text(encoding="utf-8")
    # On cherche la table hexadécimale qui suit le commentaire
    # "spriteGroups is 100 groups of size B8".
    marker = "spriteGroups is 100 groups of size B8"
    idx = header.find(marker)
    if idx < 0:
        raise SystemExit("table des offsets introuvable dans include/main.h")
    tail = header[idx:idx + 2000]

    offsets: dict[str, int] = {}
    # Chaque ligne est "   XX   2F8,  3B0,  468, ..." : le nombre de
    # gauche est l'index de la premiere ligne de la table, en DECIMAL
    # (00 = groupes 0..9, 10 = groupes 10..19, ... 80 = groupes 80..89).
    row_re = re.compile(r"^\s*([0-9]{2})\s+((?:[0-9A-F]{3,4},\s*)+[0-9A-F]{3,4})")
    for line in tail.splitlines():
        m = row_re.match(line)
        if not m:
            continue
        base = int(m.group(1), 10)
        values = [int(v.strip(), 16) for v in m.group(2).split(",") if v.strip()]
        for i, off in enumerate(values):
            group = base + i
            offsets[str(group)] = off
    return offsets


def read_sym_ewram() -> dict[str, tuple[int, int]]:
    """Lit sym_ewram.txt : nom -> (adresse GBA, taille)."""
    result: dict[str, tuple[int, int]] = {}
    cur: str | None = None
    for line in (DECOMP / "sym_ewram.txt").read_text(encoding="utf-8").splitlines():
        m = re.match(r"^(\w+):\s*@\s*(0x[0-9A-Fa-f]+|\d+)", line)
        if m:
            cur = m.group(1)
            addr = int(m.group(2), 0)
            result[cur] = (addr, 0)
            continue
        m2 = re.match(r"^\s*\.space\s+(0x[0-9A-Fa-f]+|\d+)", line)
        if m2 and cur is not None:
            result[cur] = (result[cur][0], int(m2.group(1), 0))
            cur = None
    return result


def main() -> int:
    offsets = read_offsets_from_decomp()
    syms = read_sym_ewram()

    # gMain sert de reference pour verifier les adresses GBA.
    gmain_addr = syms["gMain"][0]
    sg_base_addr = syms["gMain_spriteGroups"][0]
    if sg_base_addr - gmain_addr != SPRITEGROUPS_OFFSET:
        print(
            f"ERREUR: gMain_spriteGroups - gMain = 0x{sg_base_addr - gmain_addr:X}, "
            f"attendu 0x{SPRITEGROUPS_OFFSET:X}",
            file=sys.stderr,
        )
        return 1

    # Verification : la table en commentaire doit correspondre a la
    # formule 0x2F8 + N * 0xB8. (Saute en base EU : la table de l'EU
    # main.h est restée aux valeurs US — annotations non renumérotées.)
    if BASE != "eu":
        bad = [
            (g, off)
            for g, off in offsets.items()
            if off != SPRITEGROUPS_OFFSET + int(g) * SPRITEGROUP_SIZE
        ]
        if bad:
            print(
                "ERREUR: la table d'offsets du décompilation n'est pas regularly "
                f"espacsee : {bad[:5]}",
                file=sys.stderr,
            )
            return 1

    # Verification croisee avec sym_ewram.txt pour les alias reellement
    # definis par le script de liaison du decompilation.
    errors = 0
    for name, (addr, size) in syms.items():
        m = re.match(r"^gMain_spriteGroups(?:_(\d+))?(_oam)?$", name)
        if not m:
            continue
        group = int(m.group(1)) if m.group(1) else 0
        expected = SPRITEGROUPS_OFFSET + group * SPRITEGROUP_SIZE
        if m.group(2):  # alias _oam
            expected += OAM_OFFSET
        actual = addr - gmain_addr
        if actual != expected:
            print(
                f"ERREUR: {name} est a l'offset 0x{actual:X} de gMain, "
                f"attendu 0x{expected:X}",
                file=sys.stderr,
            )
            errors += 1

    if errors:
        return 1

    # Generation du fragment. L'en-tete du fichier existant (qui explique
    # pourquoi ces alias existent) est preserve : on ne regenere que la
    # liste des affectations. Fichier EU inexistant → on reprend l'en-tete
    # du fragment US (même explication) + une note de base.
    header = ""
    template = OUT if OUT.exists() else (
        REPO / "platform" / "tools" / "spritegroup_aliases.ld")
    if template.exists():
        existing = template.read_text(encoding="utf-8")
        marker = "gMain_spriteGroups       = gMain +"
        idx = existing.find(marker)
        if idx > 0:
            header = existing[:idx].rstrip() + "\n\n"
            if BASE == "eu" and not OUT.exists():
                header += (
                    "/* Variante BASE EU (S3, 2026-11-09) : struct SaveData EU\n"
                    " * ajoute `u8 language` (+4 octets) → spriteGroups à 0x2FC.\n"
                    " * MÊME principe, offset EU — généré par --base eu. */\n\n"
                )

    lines: list[str] = []
    lines.append("gMain_spriteGroups       = gMain + 0x%X;" % SPRITEGROUPS_OFFSET)
    for name in sorted(
        (n for n in syms if re.match(r"^gMain_spriteGroups_\d+$", n)),
        key=lambda s: int(s.rsplit("_", 1)[1]),
    ):
        group = int(name.rsplit("_", 1)[1])
        off = SPRITEGROUPS_OFFSET + group * SPRITEGROUP_SIZE
        lines.append("%-25s = gMain + 0x%X;" % (name, off))
    for name in sorted(n for n in syms if n.endswith("_oam")):
        group = int(name.rsplit("_", 2)[1])
        off = SPRITEGROUPS_OFFSET + group * SPRITEGROUP_SIZE + OAM_OFFSET
        lines.append("%-25s = gMain + 0x%X;" % (name, off))

    OUT.write_text(header + "\n".join(lines) + "\n", encoding="utf-8")
    print(
        f"OK: {len(lines)} alias gMain_spriteGroups* -> {OUT} "
        f"(table du décompilation vérifiée sur {len(offsets)} groupes)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
