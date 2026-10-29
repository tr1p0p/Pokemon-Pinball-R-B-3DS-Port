#!/usr/bin/env python3
"""parks_audit.py — audit de l'état OBJ monde (Axe S) hors-ligne.

Entrées (obj_state.gdb) : groups.bin (gMain.spriteGroups, 100×0xB8),
oam.bin (gOamBuffer, 512×8).

Pour chaque groupe ACTIF : oy monde = (attr0.y) + (baseY & ~0xFF)
(recette renderer Axe S), ox = attr1 & 511 (wrap ±256), puis flags :
  PARKED_X   : ox >= 256 (convention « garé » GBA → -x côté renderer)
  LIT_Y200   : y octet ∈ {200, 244} — littéraux de park GBA visibles
               en monde 0..447 (restes de parks non patchés)
  OUT_WORLD  : oy hors [0,448) (invisible — normal si le jeu gare en 600)
  OAM_ALIAS  : id déjà référencé par un autre groupe (collision d'id)

Usage : parks_audit.py [dump_dir=/tmp/opencode/dumps]
"""
import struct
import sys
from pathlib import Path

NUM_GROUPS = 100
GRP_SIZE = 0xB8
OAM_COUNT = 512

# indices utiles (constants/sprite_groups.h) pour le décodage rapide
NAMES = {56: "RUBY_SPOINK_LAUNCHER", 57: "SAPPHIRE_SPOINK_LAUNCHER"}


def main():
    d = Path(sys.argv[1] if len(sys.argv) > 1 else "/tmp/opencode/dumps")
    groups = (d / "groups.bin").read_bytes()
    oam = (d / "oam.bin").read_bytes()

    id_owners = {}
    rows = []
    for gi in range(NUM_GROUPS):
        base = gi * GRP_SIZE
        active, bx, by = struct.unpack_from("<Hhh", groups, base)
        if not active:
            continue
        name = NAMES.get(gi, "")
        for j in range(22):
            oid, xoff, yoff = struct.unpack_from("<Hhh", groups, base + 8 + j * 8)
            if oid >= OAM_COUNT:
                continue
            a0, a1, a2 = struct.unpack_from("<HHH", oam, oid * 8)
            yb = a0 & 0xFF
            ox = a1 & 0x1FF
            if ox >= 256:
                ox -= 512
            oy = yb + (by & ~0xFF)
            flags = []
            if a1 & 0x1FF >= 256:
                flags.append("PARKED_X")
            # littéraux de park GBA visibles en monde : 200/244 (sweep A4)
            # + famille 180->OAM 164/168 et 160 (parks non convertis, ex :
            # jauge charge = baseY 180 -> y 164, detruit 2026-10-30)
            if yb in (200, 244, 160, 164, 168, 180, 184):
                flags.append("LIT_Y200")
            if not (0 <= oy < 448):
                flags.append("OUT_WORLD")
            id_owners.setdefault(oid, []).append(gi)
            rows.append([
                gi, name, j, oid, bx, by, ox, oy, yb,
                a2 & 0x3FF, (a2 >> 10) & 3, " ".join(flags)
            ])

    for oid, owners in id_owners.items():
        if len(set(owners)) > 1:
            for r in rows:
                if r[3] == oid:
                    r[-1] = (r[-1] + " OAM_ALIAS(" +
                             ",".join(str(o) for o in sorted(set(owners))) + ")")

    print(f"groupes actifs référencés: {len(set(r[0] for r in rows))}")
    flagged = [r for r in rows if r[-1]]
    print(f"sprites flaggés: {len(flagged)}/{len(rows)}")
    print("gi  nom  j  oid  baseX baseY  ox   oy   y  tile prio  flags")
    for r in sorted(flagged, key=lambda r: (r[0], r[2])):
        print(
            f"{r[0]:3d} {r[1]:22s} {r[2]:2d} {r[3]:4d} {r[4]:5d} {r[5]:5d} "
            f"{r[6]:4d} {r[7]:4d} {r[8]:3d} {r[9]:4d} {r[10]:2d}  {r[11]}"
        )
    # résumé par groupe flaggé
    print("\n-- résumé (gid: nb sprites + flags) --")
    per = {}
    for r in flagged:
        per.setdefault(r[0], {}).setdefault(r[11], 0)
        per[r[0]][r[11]] += 1
    for gid in sorted(per):
        nm = NAMES.get(gid, "")
        print(f"  {gid:3d} {nm:22s} {per[gid]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
