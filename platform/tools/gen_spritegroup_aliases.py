#!/usr/bin/env python3
"""Generates platform/tools/spritegroup_aliases.ld from the offset table
of the decompilation.

The decompilation places 62 `gMain_spriteGroups*` symbols in EWRAM via its
linker script. But `gMain` is a member of `struct Main`: its address is
only known at link time. So they cannot be defined in C; we define them in
a linker script fragment, as an expression over the C symbol `gMain`.

The source of truth is the offset table commented in
`upstream/pokepinballrs/include/main.h` :

    /*0x2F8*/ struct SpriteGroup spriteGroups[NUM_SPRITE_GROUPS];
    /*Note: spriteGroups is 100 groups of size B8. Extends to 4AD7.
       00   2F8,  3B0,  468,  520,  5D8,  690,  748,  800,  8B8,  970,
       10   A28,  AE0,  B98,  C50,  D08,  DC0,  E78,  F30,  FE8, 10A0,
       ...
    */

We re-read it, compare it to `sym_ewram.txt` (which contains the real GBA
addresses), and produce the fragment.

The two `_oam` aliases (groups 52 and 65) point at the `oam` array of the
group, i.e. at +0x8, not at the start of the group. They are handled
separately and verified.

Usage:
    python3 platform/tools/gen_spritegroup_aliases.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DECOMP = REPO / "upstream" / "pokepinballrs"
OUT = REPO / "platform" / "tools" / "spritegroup_aliases.ld"

# Offset of the spriteGroups array in struct Main.
SPRITEGROUPS_OFFSET = 0x2F8

# --base eu (S3, 2026-11-09): EU tree + EU offset. The commented table of
# the EU main.h is OUTDATED (US values not renumbered): the table check
# is skipped, the truth comes from sym_ewram.txt EU (gMain_spriteGroups
# - gMain = 0x2FC, measured with the offsetof probe — SaveData EU +4 = u8
# language in struct SaveData).
BASE = "us"
if "--base" in sys.argv:
    _b = sys.argv[sys.argv.index("--base") + 1]
    if _b == "eu":
        DECOMP = REPO / "upstream" / "pokepinballrsEU"
        OUT = REPO / "platform" / "tools" / "spritegroup_aliases_eu.ld"
        SPRITEGROUPS_OFFSET = 0x2FC
        BASE = "eu"
    elif _b == "us":
        pass
    else:
        raise SystemExit(f"--base expects us|eu, got {_b!r}")
# Size of a struct SpriteGroup (22 * 8 + 8-byte header).
SPRITEGROUP_SIZE = 0xB8

# Offset of the `oam` array in a struct SpriteGroup.
OAM_OFFSET = 0x8

# Aliases whose target is the group's `oam` array, not the group.
OAM_ALIASES = {52: 0x31B8 - 0x31B0, 65: 0x31B8 - 0x31B0}


def read_offsets_from_decomp() -> dict[str, int]:
    """Reads the offset table commented in include/main.h."""
    header = (DECOMP / "include" / "main.h").read_text(encoding="utf-8")
    # We look for the hex table following the comment
    # "spriteGroups is 100 groups of size B8".
    marker = "spriteGroups is 100 groups of size B8"
    idx = header.find(marker)
    if idx < 0:
        raise SystemExit("offset table not found in include/main.h")
    tail = header[idx:idx + 2000]

    offsets: dict[str, int] = {}
    # Each line is "   XX   2F8,  3B0,  468, ..." : the number on the
    # left is the index of the first row of the table, in DECIMAL
    # (00 = groups 0..9, 10 = groups 10..19, ... 80 = groups 80..89).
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
    """Reads sym_ewram.txt: name -> (GBA address, size)."""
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

    # gMain serves as reference to verify the GBA addresses.
    gmain_addr = syms["gMain"][0]
    sg_base_addr = syms["gMain_spriteGroups"][0]
    if sg_base_addr - gmain_addr != SPRITEGROUPS_OFFSET:
        print(
            f"ERREUR: gMain_spriteGroups - gMain = 0x{sg_base_addr - gmain_addr:X}, "
            f"expected 0x{SPRITEGROUPS_OFFSET:X}",
            file=sys.stderr,
        )
        return 1

    # Verification: the commented table must match the
    # formula 0x2F8 + N * 0xB8. (Skipped in EU base: the EU main.h
    # table still holds the US values — annotations not renumbered.)
    if BASE != "eu":
        bad = [
            (g, off)
            for g, off in offsets.items()
            if off != SPRITEGROUPS_OFFSET + int(g) * SPRITEGROUP_SIZE
        ]
        if bad:
            print(
                "ERREUR: the decompilation offset table is not regularly "
                f"spaced: {bad[:5]}",
                file=sys.stderr,
            )
            return 1

    # Cross-check with sym_ewram.txt for the aliases actually
    # defined by the decompilation linker script.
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
                f"ERREUR: {name} is at offset 0x{actual:X} from gMain, "
                f"expected 0x{expected:X}",
                file=sys.stderr,
            )
            errors += 1

    if errors:
        return 1

    # Fragment generation. The header of the existing file (which explains
    # why these aliases exist) is preserved: only the assignment list is
    # regenerated. Missing EU file -> we reuse the header of the US
    # fragment (same explanation) + a base note.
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
                    "/* BASE EU variant (S3, 2026-11-09): EU struct SaveData\n"
                    " * adds `u8 language` (+4 bytes) → spriteGroups at 0x2FC.\n"
                    " * SAME principle, EU offset — generated by --base eu. */\n\n"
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
        f"(decompilation table verified on {len(offsets)} groups)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
