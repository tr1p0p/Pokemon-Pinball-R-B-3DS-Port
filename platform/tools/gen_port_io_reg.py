#!/usr/bin/env python3
"""
Generates the GBA header overlay for the native 3DS/DS port.

Input: upstream/pokepinballrs/include/gba/io_reg.h
Output: platform/common/port/include/gba/io_reg.h

Principle:
  - We keep the #define REG_OFFSET_*, REG_ADDR_* and the bit
    constants (DISPCNT_*, BGCNT_*, etc.) entirely.
  - We substitute the `REG_X` accessors (which pointed to
    `(*(vu16 *)REG_ADDR_X)`) with accesses to the software I/O memory
    `gIoMem`, via the port_ReadReg16/port_WriteReg16 helpers.

  We cannot simply change REG_BASE, because REG_ADDR_* is used
  as a raw pointer in src/m4a.c, src/link.c and src/gbplayer.c: those
  pointers must remain valid "virtual" GBA addresses, while
  the REG_* accessors must write into gIoMem.

  So we replace each accessor with a macro that reads/writes at
  the right offset in gIoMem.
"""

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC_IO_REG = REPO / "upstream/pokepinballrs/include/gba/io_reg.h"
OUT_IO_REG = REPO / "platform/common/port/include/gba/io_reg.h"

# 32-bit registers (32-bit access) and 8-bit ones.
ACC_RE = re.compile(
    r"^#define\s+(REG_[A-Z0-9_]+)\s+\(\*\((vu|u)(8|16|32|64)\s*\*\)\s*REG_ADDR_([A-Z0-9_]+)\)\s*$"
)

HEADER = """/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GENERATED OVERLAY — do not edit by hand.
 * Source: upstream/pokepinballrs/include/gba/io_reg.h
 * Regenerate: python3 platform/tools/gen_port_io_reg.py
 *
 * The REG_* accessors are redirected to the software I/O memory
 * gIoMem (see platform/common/port/gba_mem.c).
 *
 * The REG_ADDR_* addresses are ALSO redirected to gIoMem, not left
 * at 0x04000000. Indeed, the decompilation uses REG_ADDR_*
 * as a raw pointer in three files:
 *
 *   - src/m4a.c     : `*(vu8 *)REG_ADDR_VCOUNT`, `(vu8 *)REG_ADDR_NR10`...
 *   - src/link.c   : `*(vu32 *)REG_ADDR_SIOCNT`, `*((u64 *)REG_ADDR_SIOMULTI0)`
 *   - src/gbplayer.c : `(vu32 *)REG_ADDR_DMA3`
 *
 * On 3DS, 0x04000000 is not mappable by the application (it is the
 * system register range). So those raw pointers
 * must point into gIoMem, which is the simulated I/O memory.
 *
 * Consequence: REG_ADDR_X and REG_X designate the same byte. This is
 * coherent, and it is exactly the GBA behaviour where all
 * registers sit in one contiguous window.
 */

#ifndef GUARD_GBA_IO_REG_H
#define GUARD_GBA_IO_REG_H

#ifndef __ASSEMBLER__ /* data .s : no inline C (2026-10-30) */
#include "port/gba_mem.h"
#endif
"""


def main() -> int:
    if not SRC_IO_REG.exists():
        print(f"ERREUR: source not found: {SRC_IO_REG}", file=sys.stderr)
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
            # We recover the offset matching the address.
            for prev in reversed(out):
                pm = re.match(
                    r"^#define\s+REG_OFFSET_" + re.escape(addr_name) + r"\s+(0x[0-9a-fA-F]+)",
                    prev,
                )
                if pm:
                    offset = pm.group(1)
                    break
                # REG_ADDR_ may be defined on an earlier line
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
                kept_addr_only.append(f"{reg} (offset not found)")
                out.append(line)
                continue

            # REG_ADDR_X must point into gIoMem: the decompilation
            # uses it as a raw pointer (m4a.c, link.c, gbplayer.c).
            # So we redefine REG_ADDR_X after each accessor.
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

    # Pass 2: redefine REG_ADDR_X so it points into gIoMem.
    #
    # The decompilation uses REG_ADDR_* as a raw pointer:
    #   m4a.c      : `*(vu8 *)REG_ADDR_VCOUNT`, `(vu8 *)REG_ADDR_NR10`
    #   link.c     : `*(vu32 *)REG_ADDR_SIOCNT`, `*((u64 *)REG_ADDR_SIOMULTI0)`
    #   gbplayer.c : `(vu32 *)REG_ADDR_DMA3`
    #
    # On 3DS, 0x04000000 is not mappable by the application. So
    # those raw pointers must target gIoMem.
    #
    # So we produce:
    #   #define REG_ADDR_X ((u8 *)gIoMem + 0xNN)
    # which preserves the alignment of gIoMem (uint32_t[0x100]).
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
        # offset not found: leave as is (rare)
        return m.group(0)

    body = "\n".join(addr_re.sub(_addr_sub, ln) for ln in body.splitlines())
    out = body.splitlines()

    # The source starts with its own include guard, which the HEADER
    # already redefines: we drop it from the body to avoid a nested #ifndef
    # without a matching #endif.
    body = re.sub(
        r"^#ifndef\s+GUARD_GBA_IO_REG_H\s*\n#define\s+GUARD_GBA_IO_REG_H\s*\n",
        "",
        body,
        count=1,
    )
    # We drop the old trailing include guard and replace it.
    body = re.sub(
        r"\n#endif\s*//\s*GUARD_GBA_IO_REG_H\s*$",
        "\n#endif /* GUARD_GBA_IO_REG_H */",
        body,
    )

    OUT_IO_REG.parent.mkdir(parents=True, exist_ok=True)
    OUT_IO_REG.write_text(HEADER + body + "\n", encoding="utf-8")

    print(f"OK: {replaced} accessors redirected to gIoMem -> {OUT_IO_REG}")
    if kept_addr_only:
        print("Not substituted (offset not found):")
        for k in kept_addr_only:
            print(f"  - {k}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
