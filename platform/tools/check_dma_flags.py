#!/usr/bin/env python3
"""
Vérifie que les drapeaux DMA de la couche port correspondent exactement à
ceux du décomp de référence.

Les deux fichiers définissent les mêmes constantes :
  - Refs/pokepinballrs/include/gba/io_reg.h   (référence, lisible par le décomp)
  - platform/common/port/gba_dma_flags.h        (copie contrôlée pour la couche port)

La duplication est nécessaire pour que la couche port n'inclue pas
l'en-tête io_reg.h complet (qui dépend du décomp). Ce script garantit
qu'elles ne divergent pas.

Sortie : code 0 si tout correspond, 1 sinon.
"""

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DECOMP = REPO / "Refs/pokepinballrs/include/gba/io_reg.h"
PORT = REPO / "platform/common/port/gba_dma_flags.h"

DEF_RE = re.compile(r"^#define\s+(DMA_[A-Z0-9_]+)\s+(0x[0-9a-fA-F]+|\d+)\s*$")


def collect(path: Path) -> dict[str, int]:
    flags: dict[str, int] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        m = DEF_RE.match(line.strip())
        if m:
            flags[m.group(1)] = int(m.group(2), 0)
    return flags


def main() -> int:
    for path in (DECOMP, PORT):
        if not path.exists():
            print(f"ERREUR: fichier introuvable: {path}", file=sys.stderr)
            return 1

    decomp_flags = collect(DECOMP)
    port_flags = collect(PORT)

    errors: list[str] = []

    missing = sorted(set(decomp_flags) - set(port_flags))
    extra = sorted(set(port_flags) - set(decomp_flags))
    differing = sorted(
        name
        for name in set(decomp_flags) & set(port_flags)
        if decomp_flags[name] != port_flags[name]
    )

    for name in missing:
        errors.append(f"absent de la couche port : {name} = 0x{decomp_flags[name]:X}")
    for name in extra:
        errors.append(f"présent uniquement dans la couche port : {name} = 0x{port_flags[name]:X}")
    for name in differing:
        errors.append(
            f"valeur divergente : {name} "
            f"decomp=0x{decomp_flags[name]:X} port=0x{port_flags[name]:X}"
        )

    if errors:
        print("Drapeaux DMA divergents :")
        for e in errors:
            print(f"  - {e}")
        return 1

    print(
        f"OK: {len(port_flags)} drapeaux DMA identiques entre le décomp et la couche port."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
