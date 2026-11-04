#!/usr/bin/env python3
"""audit_lang_banks.py — M4 : inventaire exhaustif des couches traduites EU.

Doc 07 §3.2 (méthode M4) / arch/10 Étape 3. Leçon M1 : « both » = leurre —
l'index premier-occurrence matchait la copie EN des banques par langue et
concluait « non traduit ». Ici on cherche TOUTES les copies.

Passe 1 — banques d'assets : pour chaque asset décomp (>= 256 o), TOUTES les
copies EU pleine-taille bit-identiques (cap 32). >= 4 copies à stride constant
= banque de langues. Ordre : la copie bit-identique à l'US = slot EN (ancre
automatique) ; sinon ordre inconnu (validation écran, leçon lang_order).

Passe 2 — us_only : assets absents de l'EU (non-LZ) = contenu traduit
par langue, extraction M3 requise (les 28 connus + nouveaux).

Passe 3 — banques de chaînes : runs imprimables ASCII >= 40 o dans l'EU,
chaînage des runs de MÊME longueur à stride constant (>= 4 maillons) =
banques de textes par langue (récap fin de ball @0x94C100, phrases, ...).
Le scan US sert de témoin (une chaîne US = 1 copie).

Sortie : build/lang_banks_audit.json + résumé console. Status d'intégration
croisé avec eu_regions.toml (assets déjà packés = « intégré »).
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
MIN_COPIES = 4          # seuil banque (5 langues, marge pour le bruit)
COPY_CAP = 32           # cap de copies par asset (au-delà = bruit commun)
RUN_MIN = 40            # longueur min d'un run ASCII (arch/10 §1 : 1472 runs)
MIN_LINKS = 4           # maillons minimum d'une banque de chaînes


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
    """Runs imprimables ASCII (0x20-0x7E) de >= run_min octets : [(off, len)]."""
    rx = re.compile(rb"[\x20-\x7E]{%d,}" % run_min)
    return [(m.start(), len(m.group(0))) for m in rx.finditer(rom)]


def chain_string_banks(runs: list[tuple[int, int]], rom: bytes) -> list[dict]:
    """Chaîne les runs par SEGMENT de langue : stride découvert des deltas
    de runs voisins, maillon = fenêtre imprimable à +stride (les langues
    ont des textes de longueurs différentes dans le même segment)."""
    # deltas candidats : paires de runs proches (< 0x40000), len similaire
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
    ap.add_argument("--decomp", default=root / "Refs/pokepinballrs")
    ap.add_argument("--profiles", default=root / "platform/common/port/rom_profiles.toml")
    ap.add_argument("--regions", default=root / "platform/tools/eu_regions.toml")
    ap.add_argument("--out", default=root / "build/lang_banks_audit.json")
    args = ap.parse_args()

    with Path(args.profiles).open("rb") as fh:
        prof = tomllib.load(fh)
    usa_p, eu_p = Path(args.usa), Path(args.eu)
    for path, label in ((usa_p, "USA"), (eu_p, "EU")):
        if sha1_of(path) != prof["rom"][label]["sha1"]:
            sys.exit(f"[x] ROM {label}: sha1 != profil (dump propre exigé)")
    usa = usa_p.read_bytes()
    eu = eu_p.read_bytes()
    print(f"== ROM USA 0x{len(usa):X} / EU 0x{len(eu):X} conformes aux profils")

    with Path(args.regions).open("rb") as fh:
        regions = tomllib.load(fh)
    known_paths = {a["path"] for a in regions.get("common", {}).get("assets", [])}

    files = index_assets(Path(args.decomp))
    print(f"== {len(files)} assets scannés (>= {MIN_SIZE} o) — recherche de TOUTES les copies EU")

    # ---- passe 1 : banques d'assets ----------------------------------------
    banks, us_only, single = [], [], 0
    for p in files:
        blob = p.read_bytes()
        rel = p.relative_to(args.decomp).as_posix()
        copies = find_all(eu, blob)
        if len(copies) >= MIN_COPIES:
            stride = constant_stride(copies)
            # ancre EN : une copie bit-identique à l'US (l'US EST la copie EN)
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
                single += 1      # stocké LZ77 : présent, op Z (déjà géré M1)
            else:
                us_only.append({"path": rel, "size": len(blob)})
        else:
            single += 1

    banks.sort(key=lambda b: (-b["copies"], b["path"]))
    multi = [b for b in banks if b["stride"]]
    irregular = [b for b in banks if not b["stride"]]

    # ---- passe 3 : banques de chaînes --------------------------------------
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

    # ---- résumé ------------------------------------------------------------
    print(f"\n== BANQUES D'ASSETS (>= {MIN_COPIES} copies EU, stride constant) : {len(multi)}")
    for b in multi[:40]:
        en = f" EN=slot{b['en_slot']}" if b["en_slot"] is not None else " EN=?"
        tag = "intégré" if b["integrated"] else "A INTEGRER"
        offs = " ".join(f"0x{o:X}" for o in b["offsets"][:6])
        more = " …" if len(b["offsets"]) > 6 else ""
        print(f"   [{tag:>9}] {b['path']}  x{b['copies']} stride 0x{b['stride']:X}{en}")
        print(f"              {offs}{more}")
    if irregular:
        print(f"\n== copies multiples à stride irrégulier : {len(irregular)} (info)")
        for b in irregular[:10]:
            print(f"   {b['path']}  x{b['copies']}  " + " ".join(f"0x{o:X}" for o in b["offsets"][:6]))

    print(f"\n== US_ONLY (traduit par langue — extraction M3 requise) : {len(us_only)}")
    for u in us_only:
        print(f"   {u['path']}  ({u['size']} o)")

    print(f"\n== BANQUES DE CHAÎNES EU (runs ASCII >= {RUN_MIN} o, >= {MIN_LINKS} maillons) : {len(str_banks)}")
    print(f"   (témoin US : {len(usa_runs)} runs / EU : {len(eu_runs)} runs)")
    for b in str_banks[:30]:
        offs = " ".join(f"0x{o:X}" for o in b["offsets"][:6])
        more = " …" if len(b["offsets"]) > 6 else ""
        print(f"   stride 0x{b['stride']:X} x{len(b['offsets'])} taille {b['size']:5d}  {offs}{more}")

    print(f"\n== écrit: {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
