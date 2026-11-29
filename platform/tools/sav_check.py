#!/usr/bin/env python3
"""Host-side validator for a pinball .sav (lane R7-P1 self-check).

Mirrors savCopyIsValid() + save.c LoadSaveDataFromSram(): the 32 KB
window holds two copies of struct SaveData at +0x4 and +0x2A4 (stride
0x2A0); each copy must match the signature ("POKEPINAGB") and have a
folded-u16 checksum == 0xFFFF.

Usage: python3 sav_check.py path [--size N] [--us|--eu]
"""
import sys

SIGNATURE = b"POKEPINAGB"
COPY1, COPY2 = 0x4, 0x2A4
STRIDE = 0x2A0
# Format: signature offset within a copy + size of the copy (save.c EU =
# save.c US + `language = LANGUAGE_UNSET`).
SIZES = {"US": (0x264, 0x274), "EU": (0x268, 0x278)}
SIGNATURE_OFFS = {"US": 0x268, "EU": 0x26C}  # copy1 signature (absolute)


def fold_checksum(data, base, size):
    """Fold the u16 words of [base, base+size); same rule as save.c."""
    cs, off, n = 0, base, size
    while n > 1:
        cs += (data[off] << 8) | data[off + 1]
        off += 2
        n -= 2
    if n != 0:
        cs += data[off] & 0xFF00
    return (cs & 0xFFFF) + (cs >> 16)


def check_copy(base, size, fmt, data):
    so, sz = SIZES[fmt]
    sig_off = base + so
    ok = data[sig_off:sig_off + 10] == SIGNATURE
    ok = ok and fold_checksum(data, base, sz) == 0xFFFF
    # saveChangeCounter is at sig_offset + 12 (s8[10] -> u16 checksum ->
    # aligned u32); only valid when the checksum passes.
    return ok, (data[sig_off + 12] if ok else None)


def infer(fmt, data):
    if data[0x268:0x268 + 10] == SIGNATURE:
        return "US"
    if data[0x26C:0x26C + 10] == SIGNATURE:
        return "EU"
    return fmt


def main():
    args = sys.argv[2:]
    size_override = None
    fmt = None
    for a in args:
        if a == "--size":
            size_override = int(args[args.index(a) + 1])
        elif a in ("--us", "--eu"):
            fmt = "US" if a == "--us" else "EU"
    with open(sys.argv[1], "rb") as f:
        data = f.read()
    if len(data) < 0x8000:
        print(f"sav: {len(data)} bytes — too small (need 32768)")
        return 1
    fmt = fmt or infer(fmt, data)
    size_override = max(size_override or 0x274, SIZES[fmt][1])
    print(f"sav: {len(data)} bytes, format {fmt}, size {size_override:#x}")
    for base, name in ((COPY1, "copy 1"), (COPY2, "copy 2")):
        ok, counter = check_copy(base, size_override, fmt, data)
        print(f"  {name} @ {base:#x}: valid={ok}, saveChangeCounter="
              f"{counter if counter is not None else '?'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
