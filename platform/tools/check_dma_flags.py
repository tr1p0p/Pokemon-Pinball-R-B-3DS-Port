#!/usr/bin/env python3
"""
Checks that the port layer's DMA flags match exactly those of the
reference decomp.

Both files define the same constants:
  - upstream/pokepinballrs/include/gba/io_reg.h   (reference, readable by the decomp)
  - platform/common/port/gba_dma_flags.h        (controlled copy for the port layer)

The duplication is needed so that the port layer does not include
the full io_reg.h header (which depends on the decomp). This script guarantees
that they do not diverge.

Output: code 0 if everything matches, 1 otherwise.
"""

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DECOMP = REPO / "upstream/pokepinballrs/include/gba/io_reg.h"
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
            print(f"ERROR: file not found: {path}", file=sys.stderr)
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
        errors.append(f"missing from the port layer: {name} = 0x{decomp_flags[name]:X}")
    for name in extra:
        errors.append(f"present only in the port layer: {name} = 0x{port_flags[name]:X}")
    for name in differing:
        errors.append(
            f"diverging value: {name} "
            f"decomp=0x{decomp_flags[name]:X} port=0x{port_flags[name]:X}"
        )

    if errors:
        print("Divergent DMA flags:")
        for e in errors:
            print(f"  - {e}")
        return 1

    print(
        f"OK: {len(port_flags)} DMA flags identical between the decomp and the port layer."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
