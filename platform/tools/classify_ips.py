#!/usr/bin/env python3
"""classify_ips.py — verdict auditor per hack (B1, docs arch/05 §3-4).

The A/B/C class is DECIDED (semantic analysis, frozen in rom_profiles
with its verdict_note): a byte measurement is not enough to settle it —
demonstrated 2026-10-30: the .text k-mers of DX are FOUND in higher
proportion than those of PLUS (71 % vs 57 %) while DX is the announced
code fork ("full code rewrite", romhacking entry 10087) and PLUS a content
addition. The metrics below stay public to tool F2/F4 and
to check the coherence of the verdict:

  layout    4 KB blocks still at their offset  → "preserved" (A) or
              "reconstructed" (B/C) ; class A declared with a
              reconstructed layout = WARN (incoherent).
  content   2 KB chunks of the base found in the output (same-offset /
              moved / absent) → content extraction (F2) feasible ?
  code      8 B k-mers of the vanilla .text present somewhere (index aligned 4)
              → amount of code kept, path S (F4) relies on it.
  IPS       record writes ∩ vanilla .text range (info) ; entry point (info,
              the header growth legitimately moves it).

Usage : classify_ips.py [mod ...]     (default: all mod.*)
"""

from __future__ import annotations

import random
import re
import struct
import sys

from rom_identity import ROOT, fail, load_profiles, rom_file
import apply_rom_patch

KMER = 8          # code/data fragments
BLOCK = 4096      # in-place identity blocks
BLOCKS = 1000     # in-place identity draws
CHUNK = 2048      # global mobility windows
SAMPLES = 400     # global mobility draws
PRESERVED_MIN = 0.90  # "preserved layout" threshold (signal, WARN if incoherent)


def text_range() -> tuple[int, int]:
    """File .text range (decomp map) = addresses - 0x08000000 (ROM)."""
    path = ROOT / "upstream/pokepinballrs/pokepinballrs.map"
    for line in path.read_text().splitlines():
        m = re.match(r"^\.text\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)$", line)
        if m:
            start = int(m.group(1), 16) - 0x08000000
            return start, start + int(m.group(2), 16)
    fail('map: .text section not found (line ".text 0x… 0x…")')


def mobility(base: bytes, out: bytes, offsets) -> tuple[int, int, int]:
    """(same-offset, moved, absent) — chunks found by content."""
    same = moved = absent = 0
    for off in offsets:
        j = out.find(base[off:off + CHUNK])
        if j < 0:
            absent += 1
        elif j == off:
            same += 1
        else:
            moved += 1
    return same, moved, absent


def text_present(base: bytes, out: bytes, t0: int, t1: int) -> float:
    """% of the 8 B vanilla .text k-mers found in the output.

    4-aligned index (ARM alignment) of the output k-mers — one pass,
    O(1) afterwards (one find per k-mer would cost 37585 × 17 MB of scans).
    """
    idx: set[int] = set()
    get = struct.unpack_from
    for i in range(0, len(out) - KMER + 1, 4):
        idx.add(get("<Q", out, i)[0])
    total = found = 0
    for i in range(t0, t1 - KMER + 1, KMER):
        total += 1
        if get("<Q", base, i)[0] in idx:
            found += 1
    return found / total if total else 0.0


def audit(name: str) -> None:
    prof = load_profiles()
    p = prof["mod"][name]
    out_path = apply_rom_patch.apply(name)   # SHA-1 gates included
    base = rom_file(p["base"]).read_bytes()
    out = out_path.read_bytes()

    rng = random.Random(1)
    blocks = [rng.randrange(0, len(base) - BLOCK) for _ in range(BLOCKS)]
    inplace = sum(base[b:b + BLOCK] == out[b:b + BLOCK] for b in blocks) / BLOCKS
    layout = "preserved" if inplace >= PRESERVED_MIN else "reconstructed"

    off_ok = len(base) - CHUNK
    a_same, a_moved, a_absent = mobility(
        base, out, [rng.randrange(0, off_ok) for _ in range(SAMPLES)])

    t0, t1 = text_range()
    code = text_present(base, out, t0, t1)

    text_write = None
    if p["patch"].endswith(".ips"):
        written = in_text = 0
        for off, size, _payload in apply_rom_patch.iter_ips_records(
                (ROOT / p["patch"]).read_bytes()):
            written += size
            in_text += max(0, min(off + size, t1) - max(off, t0))
        text_write = in_text / written if written else 0.0
    entry = "unchanged" if base[:4] == out[:4] else f"{base[:4].hex()} -> {out[:4].hex()}"

    # coherence of the declared verdict vs measurement (signal, never fatal except A)
    warns = []
    if p["verdict"] == "A" and layout != "preserved":
        warns.append("class A declared but layout RECONSTRUCTED (incoherent)")
    if p["verdict"] in ("B", "C") and layout != "reconstructed":
        warns.append(f"class {p['verdict']} declared but layout preserved (strange)")

    pct = lambda k, tot: f"{k * 100 / tot:5.1f} %" if tot else "  n/a"
    n_all = a_same + a_moved + a_absent
    print(f"== {name} — {p['label']}")
    print(f"   outputs         : {out_path.relative_to(ROOT)} ({len(out)} B)")
    print(f"   layout          : {layout} (blocks {BLOCK} B at their offset :"
          f" {inplace * 100:.1f} %, {BLOCKS} drawn)")
    print(f"   content         : same-offset {pct(a_same, n_all)} / moved"
          f" {pct(a_moved, n_all)} / absent {pct(a_absent, n_all)}"
          f" (chunks {CHUNK} B, {SAMPLES} drawn)")
    print(f"   code .text      : {code * 100:.1f} % of {KMER} B k-mers found"
          f" ({t0:#x}-{t1:#x})")
    if text_write is not None:
        print(f"   IPS writes in vanilla .text : {text_write * 100:.1f} % (info)")
    print(f"   entry point ARM : {entry}")
    print(f"   VERDICT (rom_profiles) : {p['verdict']} — {p['verdict_note']}")
    for w in warns:
        print(f"   [!] {w}")
    print()


def main() -> int:
    mods = sorted(load_profiles().get("mod", {}))
    gate = "--gate" in sys.argv[1:]
    names = [a for a in sys.argv[1:] if not a.startswith("--")] or mods
    unknown = [n for n in names if n not in mods]
    if unknown:
        fail(f"unknown mod: {', '.join(unknown)} (available: {', '.join(mods)})")
    if gate:
        # build.sh gate: mod.* profile exists, carries a verdict, and its
        # gates (base/patch/output sha1) apply — no measurements, fast.
        prof = load_profiles()
        for n in names:
            if not prof["mod"][n].get("verdict"):
                fail(f"{n}: no verdict in rom_profiles — audit first")
        return 0
    for name in names:
        audit(name)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
