#!/usr/bin/env python3
"""build_asset_index.py — M1 : matching de contenu assets décomp ↔ ROM.

Doc 06 §4 / 07 §3.2 (méthode M1).

Indexe chaque asset généré par le décomp (>= 256 o), le recherche bit-identique
dans les ROMs USA et EU, regroupe les décalages par segment (delta constant par
segment = validation croisée automatique) et émet les recettes ops
(C = copie, Z = LZ77 GBA décompressé) auto-vérifiées.

Sortie : build/asset_index.json (table {asset -> offset, size, crc, ops}).
Usage :
  platform/tools/build_asset_index.py            # indexe + rapporte
  platform/tools/build_asset_index.py --toml     # imprime le bloc segment_delta
                                                  # à coller dans rom_profiles.toml
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
import tomllib
import zlib
from collections import Counter
from pathlib import Path

from rom_identity import rom_file

EXTS = {".4bpp", ".1bpp", ".8bpp", ".gbapal", ".lz", ".rl", ".bin"}
MIN_SIZE = 256
MAX_MATCHES = 8          # raccourci: au-delà, l'asset est du bruit commun
MIN_CLUSTER = 3          # un delta doit être vu >= 3 fois pour guider l'appariement


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def sha1_of(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def find_all(hay: bytes, needle: bytes, cap: int = MAX_MATCHES) -> list[int]:
    out, start = [], 0
    while len(out) < cap:
        i = hay.find(needle, start)
        if i < 0:
            break
        out.append(i)
        start = i + 1
    return out


def gba_lz77_decompress(data: bytes) -> bytes:
    """Décompresseur LZ77 format GBA (BIOS SWI 0x10), header 0x10."""
    if not data or data[0] != 0x10:
        raise ValueError("pas un bloc LZ77 GBA (header 0x10 attendu)")
    out_size = int.from_bytes(data[1:4], "little")
    out = bytearray()
    i = 4
    while len(out) < out_size:
        flags = data[i]
        i += 1
        for bit in range(8):
            if len(out) >= out_size:
                break
            if flags & (0x80 >> bit):
                b1, b2 = data[i], data[i + 1]
                i += 2
                n = (b1 >> 4) + 3
                off = (((b1 & 0xF) << 8) | b2) + 1
                if off > len(out):
                    raise ValueError("LZ77: offset avant le début du flux")
                for _ in range(n):
                    out.append(out[len(out) - off])
            else:
                out.append(data[i])
                i += 1
    if len(out) != out_size:
        raise ValueError(f"LZ77: taille {len(out)} != {out_size}")
    return bytes(out)


def apply_ops(eu: bytes, ops: list) -> bytes:
    out = bytearray()
    for op in ops:
        if op[0] == "C":
            out += eu[op[1]:op[1] + op[2]]
        elif op[0] == "Z":
            out += gba_lz77_decompress(eu[op[1]:])
        else:
            raise ValueError(f"op inconnu {op[0]!r}")
    return bytes(out)


def load_profiles(path: Path) -> dict:
    with path.open("rb") as fh:
        prof = tomllib.load(fh)
    for name in ("USA", "EU"):
        if name not in prof.get("rom", {}):
            sys.exit(f"[x] profil [rom.{name}] absent de {path}")
    return prof


def profile_deltas(prof: dict) -> dict[int, dict]:
    """Deltas de segment déclarés dans rom_profiles.toml (contrat B0).
    La clé vit sous [rom.EU] car les deltas décrivent le décalage EU↔USA."""
    eu = prof.get("rom", {}).get("EU", {})
    return {d["delta"]: d for d in eu.get("segment_deltas", [])}


def check_rom(path: Path, profile: dict, label: str) -> bytes:
    actual_sha1, actual_size = sha1_of(path), path.stat().st_size
    if actual_sha1 != profile["sha1"]:
        sys.exit(f"[x] ROM {label}: sha1 {actual_sha1} != profil {profile['sha1']}"
                 "\n    dump propre exigé (rom_profiles.toml, SHA-1 strict)")
    if actual_size != profile["size"]:
        sys.exit(f"[x] ROM {label}: taille {actual_size} != profil {profile['size']}")
    return path.read_bytes()


def index_assets(decomp: Path) -> list[Path]:
    files = [
        p for root in ("graphics", "data")
        for p in sorted((decomp / root).rglob("*"))
        if p.is_file() and p.suffix in EXTS and p.stat().st_size >= MIN_SIZE
    ]
    return files


def main() -> int:
    root = repo_root()
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--usa", default=rom_file("USA"))
    ap.add_argument("--eu", default=rom_file("EU"))
    ap.add_argument("--decomp", default=root / "Refs/pokepinballrs")
    ap.add_argument("--profiles", default=root / "platform/common/port/rom_profiles.toml")
    ap.add_argument("--out", default=root / "build/asset_index.json")
    ap.add_argument("--toml", action="store_true",
                    help="imprime le bloc segment_delta à coller dans rom_profiles.toml")
    args = ap.parse_args()

    profiles = load_profiles(args.profiles)
    usa = check_rom(Path(args.usa), profiles["rom"]["USA"], "USA")
    eu = check_rom(Path(args.eu), profiles["rom"]["EU"], "EU")
    print(f"== ROM USA 0x{len(usa):X} et EU 0x{len(eu):X} conformes aux profils")

    files = index_assets(Path(args.decomp))
    print(f"== {len(files)} assets indexés (>= {MIN_SIZE} o)")

    # ---- passe 1 : appariement premier-occurrence, décalages mesurés --------
    entries = []
    for p in files:
        blob = p.read_bytes()
        rel = p.relative_to(args.decomp).as_posix()
        ent = {
            "path": rel, "size": len(blob), "crc32": f"{zlib.crc32(blob):08x}",
            "us_matches": find_all(usa, blob), "eu_matches": find_all(eu, blob),
        }
        # fallback LZ : asset non compressé absent de la ROM (stocké LZ77),
        # son fichier .lz doit y être bit-identique -> op Z sur ce décalage.
        if not ent["us_matches"] and p.suffix != ".lz":
            lz = p.with_suffix(p.suffix + ".lz")
            if lz.is_file():
                ent["lz_path"] = lz.relative_to(args.decomp).as_posix()
                ent["lz_us_matches"] = find_all(usa, lz.read_bytes())
                ent["lz_eu_matches"] = find_all(eu, lz.read_bytes())
        entries.append(ent)

    # ---- deltas de segment : contrat rom_profiles.toml si présent, sinon ----
    # amorçage sur les appariements uniques mesurés (>= MIN_CLUSTER).
    delta_count = Counter()
    for e in entries:
        if len(e["us_matches"]) == 1 and len(e["eu_matches"]) == 1:
            delta_count[e["eu_matches"][0] - e["us_matches"][0]] += 1
    declared = profile_deltas(profiles)
    if declared:
        known = set(declared)
        print(f"== {len(known)} deltas de segment lus dans {args.profiles.name} (contrat)")
    else:
        known = {d for d, n in delta_count.items() if n >= MIN_CLUSTER}
        if not known:
            sys.exit("[x] aucun delta de segment reproductible (>= 3 assets)")
        print("== rom_profiles.toml: aucun segment_deltas — amorçage sur mesure"
              " (--toml pour figer)")

    # ---- passe 2 : appariement des ambigus sur le delta connu le plus proche
    for e in entries:
        e["flags"] = []
        us, eu_m = e["us_matches"], e["eu_matches"]
        pair = None
        if us and eu_m:
            if len(us) == 1 and len(eu_m) == 1:
                pair = (us[0], eu_m[0])                # occurrence unique, non ambigu
            else:
                for a in us:                           # résolution sur delta connu
                    for b in eu_m:
                        if (b - a) in known:
                            pair = (a, b)
                            break
                    if pair:
                        break
                if not pair:                           # dernier recours, la
                    pair = (us[0], eu_m[0])            # vérification ops tranche
                    e["flags"].append("pairage_fallback")
        if pair:
            e["us_offset"], e["eu_offset"] = pair
            e["delta"] = pair[1] - pair[0]
            if declared and e["delta"] not in declared:
                e["flags"].append("delta_inconnu")      # sort du contrat B0
        else:                                          # présent US ou EU seul
            e["us_offset"] = us[0] if us else None
            e["eu_offset"] = eu_m[0] if eu_m else None
            e["delta"] = None
        e["pair_ambigu"] = pair is not None and (len(us) > 1 or len(eu_m) > 1)

    # ---- verdicts ------------------------------------------------------------
    # both = présent bit-identique US+EU ; lz = non compressé absent (stocké
    # LZ77) mais .lz trouvé ; us_only = présent US, absent EU (= contenu
    # traduit/localisé, 07 §4.1) ; unmatched = nulle part = alarme.
    for e in entries:
        if e["eu_offset"] is not None:
            e["verdict"] = "both"
            e["ops"] = [["C", e["eu_offset"], e["size"]]]
        elif e.get("lz_eu_matches"):
            e["verdict"] = "lz"
            e["eu_offset"] = e["lz_eu_matches"][0]
            e["delta"] = e["eu_offset"] - e["lz_us_matches"][0] if e["lz_us_matches"] else None
            e["ops"] = [["Z", e["eu_offset"]]]
        elif e["us_matches"]:
            e["verdict"] = "us_only"
            e["us_offset"] = e["us_matches"][0]
            e["ops"] = []
        elif e["eu_matches"]:
            e["verdict"] = "eu_only"
            e["flags"].append("eu_sans_us")
            e["ops"] = []
        else:
            e["verdict"] = "unmatched"
            e["ops"] = []
        # clés internes non publiées dans la sortie
        for k in ("us_matches", "eu_matches", "lz_us_matches", "lz_eu_matches"):
            e.pop(k, None)

    # ---- auto-vérification : les ops reproduisent bit-exact le fichier -------
    checked = 0
    for e in entries:
        if not e["ops"]:
            continue
        blob = (Path(args.decomp) / e["path"]).read_bytes()
        data = apply_ops(eu, e["ops"])
        if data != blob:
            sys.exit(f"[x] vérification échouée: {e['path']}")
        if len(data) != e["size"] or f"{zlib.crc32(data):08x}" != e["crc32"]:
            sys.exit(f"[x] size/crc incohérent: {e['path']}")
        checked += 1
    print(f"== {checked} recettes auto-vérifiées (ops appliquées == fichier)")

    # ---- clusters + segments --------------------------------------------------
    # tous les deltas observés (y compris ceux des assets ambigus résolus
    # par pairage_fallback, validés par la vérification ops)
    observed = Counter(e["delta"] for e in entries if e["delta"] is not None)
    clusters = []
    for d, n in sorted(observed.items()):
        us = [e["us_offset"] for e in entries if e["delta"] == d and e["us_offset"] is not None]
        eu_o = [e["eu_offset"] for e in entries if e["delta"] == d and e["eu_offset"] is not None]
        clusters.append({
            "delta": d, "count": n, "known": d in known,
            "us": [min(us), max(us)] if us else None,
            "eu": [min(eu_o), max(eu_o)] if eu_o else None,
        })

    verdicts = Counter(e["verdict"] for e in entries)
    flags = Counter(f for e in entries for f in e["flags"])

    out = {
        "rom": {"usa_sha1": profiles["rom"]["USA"]["sha1"],
                "eu_sha1": profiles["rom"]["EU"]["sha1"]},
        "summary": {"total": len(entries), **dict(verdicts),
                    "auto_verified": checked, "flags": dict(flags)},
        "clusters": clusters,
        "assets": entries,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(out, indent=1) + "\n")

    print(f"== verdicts: {dict(verdicts)}")
    print(f"== flags   : {dict(flags) or 'aucun'}")
    print("== clusters de décalage EU↔USA (delta constant par segment):")
    for c in clusters:
        tag = "corroboré" if c["known"] else "peu-corroboré"
        us = f"US 0x{c['us'][0]:06X}..0x{c['us'][1]:06X}" if c["us"] else "US ?"
        eu_o = f"EU 0x{c['eu'][0]:06X}..0x{c['eu'][1]:06X}" if c["eu"] else "EU ?"
        print(f"   delta +0x{c['delta']:06X}  n={c['count']:<5} {us}  {eu_o}  [{tag}]")
    print(f"== écrit: {args.out}")

    if args.toml:
        print("\n# --- à coller dans rom_profiles.toml ---")
        print("# segment_deltas = [ { us, eu, delta, count } ... ]")
        print("segment_deltas = [")
        for c in clusters:
            print(f"  {{ us = [0x{c['us'][0]:06X}, 0x{c['us'][1]:06X}], "
                  f"eu = [0x{c['eu'][0]:06X}, 0x{c['eu'][1]:06X}], "
                  f"delta = 0x{c['delta']:06X}, count = {c['count']} }},")
        print("]")

    # code retour : alarme seulement si un asset reste introuvable en EU
    # (pairage_fallback/delta_inconnu = info, les ops les ont vérifiés bit-exact)
    bad = verdicts.get("unmatched", 0) + verdicts.get("eu_only", 0)
    return 1 if bad > 0 else 0


if __name__ == "__main__":
    sys.exit(main())