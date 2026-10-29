#!/usr/bin/env python3
"""
Génère la surcouche d'en-têtes GBA pour le port natif 3DS/DS.

Entrée : Refs/pokepinballrs/include/gba/io_reg.h
Sortie : platform/common/port/include/gba/io_reg.h

Principe :
  - On conserve intégralement les #define REG_OFFSET_*, REG_ADDR_* et les
    constantes de bit (DISPCNT_*, BGCNT_*, etc.).
  - On substitue les accesseurs `REG_X` (qui pointaient vers
    `(*(vu16 *)REG_ADDR_X)`) par des accès à la mémoire I/O logicielle
    `gIoMem`, via les helpers port_ReadReg16/port_WriteReg16.

  On ne peut pas simplement changer REG_BASE, car REG_ADDR_* est utilisé
  en pointeur brut dans src/m4a.c, src/link.c et src/gbplayer.c : ces
  pointeurs doivent rester des adresses GBA « virtuelles » valides, alors
  que les accesseurs REG_* doivent écrire dans gIoMem.

  On remplace donc chaque accesseur par une macro qui lit/écrit au
  bon offset dans gIoMem.
"""

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC_IO_REG = REPO / "Refs/pokepinballrs/include/gba/io_reg.h"
OUT_IO_REG = REPO / "platform/common/port/include/gba/io_reg.h"

# Les registres de 32 bits (accès 32 bits) et de 8 bits.
ACC_RE = re.compile(
    r"^#define\s+(REG_[A-Z0-9_]+)\s+\(\*\((vu|u)(8|16|32|64)\s*\*\)\s*REG_ADDR_([A-Z0-9_]+)\)\s*$"
)

HEADER = """/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SURCOUCHE GÉNÉRÉE — ne pas modifier à la main.
 * Source : Refs/pokepinballrs/include/gba/io_reg.h
 * Régénérer : python3 platform/tools/gen_port_io_reg.py
 *
 * Les accesseurs REG_* sont redirigés vers la mémoire I/O logicielle
 * gIoMem (voir platform/common/port/gba_mem.c).
 *
 * Les adresses REG_ADDR_* sont AUSSI redirigées vers gIoMem, et non
 * laissées à 0x04000000. En effet, le décompilation utilise REG_ADDR_*
 * comme pointeur brut dans trois fichiers :
 *
 *   - src/m4a.c     : `*(vu8 *)REG_ADDR_VCOUNT`, `(vu8 *)REG_ADDR_NR10`...
 *   - src/link.c   : `*(vu32 *)REG_ADDR_SIOCNT`, `*((u64 *)REG_ADDR_SIOMULTI0)`
 *   - src/gbplayer.c : `(vu32 *)REG_ADDR_DMA3`
 *
 * Sur 3DS, 0x04000000 n'est pas mappable par l'application (c'est la
 * plage des registres du systeme). Il faut donc que ces pointeurs
 * bruts pointent dans gIoMem, qui est la memoire I/O simulee.
 *
 * Consequence : REG_ADDR_X et REG_X designent le meme octet. C'est
 * coherent, et c'est exactement le comportement de la GBA ou tous les
 * registres sont dans une fenetre contigue.
 */

#ifndef GUARD_GBA_IO_REG_H
#define GUARD_GBA_IO_REG_H

#ifndef __ASSEMBLER__ /* data .s : pas de C inline (2026-10-30) */
#include "port/gba_mem.h"
#endif
"""


def main() -> int:
    if not SRC_IO_REG.exists():
        print(f"ERREUR: source introuvable: {SRC_IO_REG}", file=sys.stderr)
        return 1

    lines = SRC_IO_REG.read_text(encoding="utf-8").splitlines()
    out: list[str] = []
    replaced = 0
    kept_addr_only: list[str] = []

    for line in lines:
        m = ACC_RE.match(line)
        if m:
            reg, qual, width, addr_name = m.groups()
            offset = None
            # On retrouve l'offset correspondant à l'adresse.
            for prev in reversed(out):
                pm = re.match(
                    r"^#define\s+REG_OFFSET_" + re.escape(addr_name) + r"\s+(0x[0-9a-fA-F]+)",
                    prev,
                )
                if pm:
                    offset = pm.group(1)
                    break
                # REG_ADDR_ peut être défini sur une ligne précédente
                am = re.match(
                    r"^#define\s+REG_ADDR_" + re.escape(addr_name)
                    + r"\s+\(REG_BASE\s*\+\s*(REG_OFFSET_[A-Z0-9_]+)\)",
                    prev,
                )
                if am:
                    for prev2 in reversed(out):
                        om = re.match(
                            r"^#define\s+" + am.group(1) + r"\s+(0x[0-9a-fA-F]+)", prev2
                        )
                        if om:
                            offset = om.group(1)
                            break
                    break

            if offset is None:
                kept_addr_only.append(f"{reg} (offset introuvable)")
                out.append(line)
                continue

            # REG_ADDR_X doit pointer dans gIoMem : le decompilation
            # l'utilise comme pointeur brut (m4a.c, link.c, gbplayer.c).
            # On redefinit donc REG_ADDR_X apres chaque accesseur.
            if width == "16":
                out.append(
                    f"#define {reg} (*port_Reg16({offset}))"
                )
            elif width == "32":
                out.append(
                    f"#define {reg} (*port_Reg32({offset}))"
                )
            elif width == "8":
                out.append(
                    f"#define {reg} (*port_Reg8({offset}))"
                )
            elif width == "64":
                out.append(
                    f"#define {reg} (*port_Reg64({offset}))"
                )
            else:
                out.append(line)
            replaced += 1
        else:
            out.append(line)

    body = "\n".join(out)

    # Passe 2 : redéfinir REG_ADDR_X pour qu'il pointe dans gIoMem.
    #
    # Le décompilation utilise REG_ADDR_* comme pointeur brut :
    #   m4a.c      : `*(vu8 *)REG_ADDR_VCOUNT`, `(vu8 *)REG_ADDR_NR10`
    #   link.c     : `*(vu32 *)REG_ADDR_SIOCNT`, `*((u64 *)REG_ADDR_SIOMULTI0)`
    #   gbplayer.c : `(vu32 *)REG_ADDR_DMA3`
    #
    # Sur 3DS, 0x04000000 n'est pas mappable par l'application. Il faut
    # donc que ces pointeurs bruts visent gIoMem.
    #
    # On produit donc :
    #   #define REG_ADDR_X ((u8 *)gIoMem + 0xNN)
    # ce qui préserve l'alignement de gIoMem (uint32_t[0x100]).
    addr_re = re.compile(
        r"^#define\s+(REG_ADDR_[A-Z0-9_]+)\s+\(REG_BASE\s*\+\s*(REG_OFFSET_[A-Z0-9_]+)\)\s*$"
    )

    def _addr_sub(m: re.Match) -> str:
        name, off_name = m.group(1), m.group(2)
        for prev in reversed(out):
            om = re.match(
                r"^#define\s+" + re.escape(off_name) + r"\s+(0x[0-9a-fA-F]+)", prev
            )
            if om:
                return f"#define {name} ((u8 *)gIoMem + {om.group(1)})"
        # offset introuvable : on laisse tel quel (rare)
        return m.group(0)

    body = "\n".join(addr_re.sub(_addr_sub, ln) for ln in body.splitlines())
    out = body.splitlines()

    # La source commence par son propre include guard, que le HEADER
    # redéfinit déjà : on le retire du corps pour éviter un #ifndef
    # imbriqué sans #endif correspondant.
    body = re.sub(
        r"^#ifndef\s+GUARD_GBA_IO_REG_H\s*\n#define\s+GUARD_GBA_IO_REG_H\s*\n",
        "",
        body,
        count=1,
    )
    # On retire l'ancien include guard final et on le remplace.
    body = re.sub(
        r"\n#endif\s*//\s*GUARD_GBA_IO_REG_H\s*$",
        "\n#endif /* GUARD_GBA_IO_REG_H */",
        body,
    )

    OUT_IO_REG.parent.mkdir(parents=True, exist_ok=True)
    OUT_IO_REG.write_text(HEADER + body + "\n", encoding="utf-8")

    print(f"OK: {replaced} accesseurs redirigés vers gIoMem -> {OUT_IO_REG}")
    if kept_addr_only:
        print("Non substitués (offset introuvable):")
        for k in kept_addr_only:
            print(f"  - {k}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
