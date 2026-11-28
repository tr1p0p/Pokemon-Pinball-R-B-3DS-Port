#!/usr/bin/env python3
"""audit_lang_banks.py — M4: exhaustive inventory of the EU-translated layers.

Doc 07 §3.2 (method M4) / arch/10 Step 3. M1 lesson: «both» is a decoy —
the first-occurrence index matched the EN copy of the per-language banks and
concluded "not translated". Here we look for ALL the copies.

Pass 1 — asset banks: for each decomp asset (>= 256 B), ALL full-size
bit-identical EU copies (cap 32). >= 4 copies at constant stride
= language bank. Order: the bit-identical copy to the US = EN slot (automatic
anchor); otherwise unknown order (screen validation, lang_order lesson).

Pass 2 — us_only: assets absent from the EU (non-LZ) = content translated
per language, M3 extraction required (the 28 known + new ones).

Pass 3 — string banks: printable ASCII runs >= 40 B in the EU,
chaining runs of the SAME length at constant stride (>= 4 links) =
per-language text banks (end-of-ball recap @0x94C100, phrases, ...).
The US scan serves as a control (one US string = 1 copy).

Output: build/lang_banks_audit.json + console summary. Integration status
cross-checked with eu_regions.toml (already packed assets = «integrated»).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import tomllib
import zlib
from pathlib import Path

from rom_identity import rom_file

EXTS = {".4bpp", ".1bpp", ".8bpp", ".gbapal", ".lz", ".rl", ".bin"}
MIN_SIZE = 256
MIN_COPIES = 4          # bank threshold (5 languages, margin for noise)
COPY_CAP = 32           # copy cap per asset (beyond that = common noise)
RUN_MIN = 40            # min ASCII run length (arch/10 §1: 1472 runs)
MIN_LINKS = 4           # min links of a string bank


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def sha1_of(path: Path) -> str:
    import hashlib
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def find_all(hay: bytes, needle: bytes, cap: int = COPY_CAP) -> list[int]:
    out, start = [], 0
    while len(out) < cap:
        i = hay.find(needle, start)
        if i < 0:
            break
        out.append(i)
        start = i + 1
    return out


def constant_stride(offsets: list[int]) -> int | None:
    if len(offsets) < 2:
        return None
    strides = {offsets[i + 1] - offsets[i] for i in range(len(offsets) - 1)}
    return strides.pop() if len(strides) == 1 else None


def index_assets(decomp: Path) -> list[Path]:
    return [
        p for root in ("graphics", "data")
        for p in sorted((decomp / root).rglob("*"))
        if p.is_file() and p.suffix in EXTS and p.stat().st_size >= MIN_SIZE
    ]


def scan_runs(rom: bytes, run_min: int = RUN_MIN) -> list[tuple[int, int]]:
    """Printable ASCII runs (0x20-0x7E) of >= run_min bytes: [(off, len)]."""
    rx = re.compile(rb"[\x20-\x7E]{%d,}" % run_min)
    return [(m.start(), len(m.group(0))) for m in rx.finditer(rom)]


def chain_string_banks(runs: list[tuple[int, int]], rom: bytes) -> list[dict]:
    """Chains runs per language SEGMENT: stride discovered from deltas
    of neighboring runs, link = printable window at +stride (languages
    have texts of different lengths in the same segment)."""
    # candidate deltas: close run pairs (< 0x40000), similar length
    from collections import Counter
    deltas = Counter()
    runs_sorted = sorted(runs)
    for i, (o1, l1) in enumerate(runs_sorted):
        for o2, l2 in runs_sorted[i + 1:]:
            d = o2 - o1
            if d > 0x40000:
                break
            if abs(l2 - l1) < 0x400 and d >= 0x100:
                deltas[d] += 1
    strides = [d for d, n in deltas.most_common(24)
               if n >= 8 and d >= 0x100]
    if not strides:
        return []

    def printable_window(off: int, n: int = 32) -> bool:
        w = rom[off:off + n]
        if len(w) < n:
            return False
        printable = sum(1 for c in w if 0x20 <= c <= 0x7E)
        return printable >= n * 9 // 10

    banks = []
    seen: set[tuple[int, int]] = set()
    for o, ln in runs:
        if (o, ln) in seen:
            continue
        for s in strides:
            chain = [o]
            while len(chain) < 6 and printable_window(chain[-1] + s, 32):
                chain.append(chain[-1] + s)
            if len(chain) >= 5:
                for c in chain:
                    seen.add((c, ln))
                banks.append({"offsets": chain, "stride": s, "size": ln})
                break
    return banks


def main() -> int:
    root = repo_root()
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--usa", default=rom_file("USA"))
    ap.add_argument("--eu", default=rom_file("EU"))
    ap.add_argument("--decomp", default=root / "upstream/pokepinballrs")
    ap.add_argument("--profiles", default=root / "platform/common/port/rom_profiles.toml")
    ap.add_argument("--regions", default=root / "platform/tools/eu_regions.toml")
    ap.add_argument("--out", default=root / "build/lang_banks_audit.json")
    args = ap.parse_args()

    with Path(args.profiles).open("rb") as fh:
        prof = tomllib.load(fh)
    usa_p, eu_p = Path(args.usa), Path(args.eu)
    for path, label in ((usa_p, "USA"), (eu_p, "EU")):
        if sha1_of(path) != prof["rom"][label]["sha1"]:
            sys.exit(f"[x] ROM {label}: sha1 != profile (clean dump required)")
    usa = usa_p.read_bytes()
    eu = eu_p.read_bytes()
    print(f"== ROM USA 0x{len(usa):X} / EU 0x{len(eu):X} match the profiles")

    with Path(args.regions).open("rb") as fh:
        regions = tomllib.load(fh)
    known_paths = {a["path"] for a in regions.get("common", {}).get("assets", [])}

    files = index_assets(Path(args.decomp))
    print(f"== {len(files)} assets scanned (>= {MIN_SIZE} B) — searching for ALL EU copies")

    # ---- pass 1: asset banks ----------------------------------------------
    banks, us_only, single = [], [], 0
    for p in files:
        blob = p.read_bytes()
        rel = p.relative_to(args.decomp).as_posix()
        copies = find_all(eu, blob)
        if len(copies) >= MIN_COPIES:
            stride = constant_stride(copies)
            # EN anchor: a bit-identical copy to the US (the US IS the EN copy)
            us_hit = find_all(usa, blob, cap=1)
            entry = {
                "path": rel, "size": len(blob),
                "offsets": copies, "stride": stride,
                "copies": len(copies),
                "en_slot": copies.index(us_hit[0]) if us_hit and us_hit[0] in copies else None,
                "integrated": rel in known_paths,
            }
            banks.append(entry)
        elif not copies:
            lz = p.with_suffix(p.suffix + ".lz")
            if p.suffix != ".lz" and lz.is_file() and find_all(eu, lz.read_bytes(), cap=1):
                single += 1      # stored as LZ77: present, op Z (already handled by M1)
            else:
                us_only.append({"path": rel, "size": len(blob)})
        else:
            single += 1

    banks.sort(key=lambda b: (-b["copies"], b["path"]))
    multi = [b for b in banks if b["stride"]]
    irregular = [b for b in banks if not b["stride"]]

    # ---- pass 3: string banks ---------------------------------------------
    eu_runs = scan_runs(eu)
    usa_runs = scan_runs(usa)
    str_banks = chain_string_banks(eu_runs, eu)
    str_banks.sort(key=lambda b: -b["size"])

    out = {
        "rom": {"usa_sha1": prof["rom"]["USA"]["sha1"],
                "eu_sha1": prof["rom"]["EU"]["sha1"]},
        "asset_banks": banks,
        "us_only": us_only,
        "string_banks": str_banks,
        "stats": {
            "assets_scanned": len(files),
            "asset_banks": len(banks),
            "asset_banks_regular": len(multi),
            "us_only": len(us_only),
            "eu_runs": len(eu_runs), "usa_runs": len(usa_runs),
            "string_banks": len(str_banks),
        },
    }
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(json.dumps(out, indent=1) + "\n")

    # ---- summary ------------------------------------------------------------
    print(f"\n== ASSET BANKS (>= {MIN_COPIES} EU copies, constant stride): {len(multi)}")
    for b in multi[:40]:
        en = f" EN=slot{b['en_slot']}" if b["en_slot"] is not None else " EN=?"
        tag = "integrated" if b["integrated"] else "TO INTEGRATE"
        offs = " ".join(f"0x{o:X}" for o in b["offsets"][:6])
        more = " …" if len(b["offsets"]) > 6 else ""
        print(f"   [{tag:>9}] {b['path']}  x{b['copies']} stride 0x{b['stride']:X}{en}")
        print(f"              {offs}{more}")
    if irregular:
        print(f"\n== multiple copies at irregular stride: {len(irregular)} (info)")
        for b in irregular[:10]:
            print(f"   {b['path']}  x{b['copies']}  " + " ".join(f"0x{o:X}" for o in b["offsets"][:6]))

    print(f"\n== US_ONLY (translated per language — M3 extraction required): {len(us_only)}")
    for u in us_only:
        print(f"   {u['path']}  ({u['size']} B)")

    print(f"\n== EU STRING BANKS (ASCII runs >= {RUN_MIN} B, >= {MIN_LINKS} links): {len(str_banks)}")
    print(f"   (US control: {len(usa_runs)} runs / EU: {len(eu_runs)} runs)")
    for b in str_banks[:30]:
        offs = " ".join(f"0x{o:X}" for o in b["offsets"][:6])
        more = " …" if len(b["offsets"]) > 6 else ""
        print(f"   stride 0x{b['stride']:X} x{len(b['offsets'])} size {b['size']:5d}  {offs}{more}")

    print(f"\n== written: {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
