#!/usr/bin/env python3
"""rom_identity.py — chargeur strict B0 (docs arch/05 §M1/M2, arch/09:124).

Trois verrous, zéro acceptation par défaut :
  upstream.lock    décomp US épinglé : commit git exact + ROM bâtie == oracle USA
  upstream_eu.lock décomp EU épinglé : idem contre oracle EU (S2 2026-11-09,
                   source de vérité données/langues — docs arch/07 §0)
  rom_profiles     table append-only (rom.*, mod.*), SHA-1 stricts partout

Chemins des dumps : roms/ d'abord, racine en secours (les y étaient avant).

API : load_profiles / load_upstream / sha1_of / rom_file / fail / check
CLI : rom_identity.py [check]      → vérifie amont + profils + patchs
"""

from __future__ import annotations

import hashlib
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROFILES = ROOT / "platform/common/port/rom_profiles.toml"
UPSTREAMS = (ROOT / "platform/common/port/upstream.lock",
             ROOT / "platform/common/port/upstream_eu.lock")

ROM_FILES = {
    "USA": "Pokemon Pinball - Ruby & Sapphire (USA).gba",
    "EU": "Pokemon Pinball - Ruby & Sapphire (Europe) (En,Fr,De,Es,It).gba",
}

ROM_REQUIRED = ("sha1", "size")
MOD_REQUIRED = ("base", "patch", "patch_sha1", "output_sha1", "output_size",
                "verdict", "verdict_note")
VERDICTS = ("A", "B", "C")


def fail(msg: str) -> None:
    """Erreur dure, style [x] des outils du projet — ne renvoie jamais."""
    raise SystemExit(f"[x] {msg}")


def sha1_of(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def _check_sha1(label: str, value: str) -> None:
    if len(value) != 40 or any(c not in "0123456789abcdef" for c in value):
        fail(f"{label}: sha1 invalide ({value!r})")


def strict_profiles(prof: dict) -> None:
    """Schéma : profils complets, SHA-1 hexadécimaux, bases résolues."""
    roms = prof.get("rom", {})
    if "USA" not in roms:
        fail("rom.USA manquant (profil d'oracle obligatoire)")
    for name, p in roms.items():
        for field in ROM_REQUIRED:
            if field not in p:
                fail(f"rom.{name}: champ '{field}' manquant")
        _check_sha1(f"rom.{name}.sha1", p["sha1"])
    for name, p in prof.get("mod", {}).items():
        for field in MOD_REQUIRED:
            if field not in p:
                fail(f"mod.{name}: champ '{field}' manquant")
        if p["base"] not in roms:
            fail(f"mod.{name}: base '{p['base']}' inconnue dans rom.*")
        _check_sha1(f"mod.{name}.patch_sha1", p["patch_sha1"])
        _check_sha1(f"mod.{name}.output_sha1", p["output_sha1"])
        if p["verdict"] not in VERDICTS:
            fail(f"mod.{name}.verdict {p['verdict']!r} != {'/'.join(VERDICTS)}")


def load_profiles() -> dict:
    with PROFILES.open("rb") as fh:
        prof = tomllib.load(fh)
    strict_profiles(prof)
    return prof


def load_upstream(path: Path = UPSTREAMS[0]) -> dict:
    with path.open("rb") as fh:
        up = tomllib.load(fh)
    for field in ("schema", "decomp", "commit", "built_rom", "oracle"):
        if field not in up:
            fail(f"{path.name}: champ '{field}' manquant")
    return up


def rom_file(label: str) -> Path:
    """Chemin résolu d'un dump : roms/ d'abord, racine en secours.

    Ne vérifie rien (absence = échec naturel à l'ouverture côté outil,
    qui garde son propre contrôle sha1 contre le profil).
    """
    name = ROM_FILES[label]
    for base in (ROOT / "roms", ROOT):
        path = base / name
        if path.exists():
            return path
    return ROOT / "roms" / name


def _check_upstream(path: Path, prof: dict) -> None:
    """1-2. décomp épinglé + ROM bâtie == l'oracle déclaré dans le verrou."""
    up = load_upstream(path)
    lock = path.name
    if up["oracle"] not in prof["rom"]:
        fail(f"{lock}: oracle '{up['oracle']}' inconnu dans rom.*")

    # 1. décomp épinglé
    decomp = ROOT / up["decomp"]
    if not decomp.is_dir():
        fail(f"{lock}: décomp absent ({up['decomp']})")
    head = subprocess.run(["git", "-C", str(decomp), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode == 0:
        got = head.stdout.strip()
        if got != up["commit"]:
            fail(f"{lock}: décomp non épinglé : HEAD {got[:12]} != lock {up['commit'][:12]}"
                 "\n    (checkout du mauvais commit ? voir upstream*.lock)")
    else:
        print(f"[!] {lock} : décomp sans git : commit non vérifiable")

    # 2. ROM bâtie du décomp == oracle déclaré (USA / EU)
    built = decomp / up["built_rom"]
    if built.exists():
        want = prof["rom"][up["oracle"]]["sha1"]
        got = sha1_of(built)
        if got != want:
            fail(f"{lock}: ROM bâtie {built.name}: sha1 {got} != oracle {up['oracle']} {want}")
        print(f"[ok] {lock} : commit {up['commit'][:12]}, ROM bâtie == oracle {up['oracle']}")
    else:
        print(f"[!] {lock} : {up['built_rom']} absent (décomp non construit)")


def check() -> None:
    prof = load_profiles()

    # 1+2. décomps épinglés (US = base de build 1.0, EU = source de vérité)
    for path in UPSTREAMS:
        _check_upstream(path, prof)

    # 3. dumps présents → vérifiés ; absents → note (outils qui en ont besoin
    #    échoueront de toute façon à l'ouverture)
    for label, p in prof["rom"].items():
        path = rom_file(label)
        if not path.exists():
            print(f"[!] rom.{label} absent ({path.name}) — vérification impossible")
            continue
        got, size = sha1_of(path), path.stat().st_size
        if got != p["sha1"] or size != p["size"]:
            fail(f"rom.{label}: sha1/size {got}/{size} != profil {p['sha1']}/{p['size']}"
                 "\n    ROM modifiée/patchée/hackée non supportée — dump propre exigé")
        print(f"[ok] rom.{label} : {got[:12]} ({size} o)")

    # 4. patchs de mods (la sortie n'existe qu'en cache, cf. apply_rom_patch)
    for label, p in prof.get("mod", {}).items():
        path = ROOT / p["patch"]
        if not path.exists():
            print(f"[!] mod.{label} : patch absent ({p['patch']})")
            continue
        got = sha1_of(path)
        if got != p["patch_sha1"]:
            fail(f"mod.{label}: patch sha1 {got} != profil {p['patch_sha1']}")
        print(f"[ok] mod.{label} : patch {got[:12]} ({p['patch'].split('/')[-1]})")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    if cmd != "check":
        fail(f"commande inconnue : {cmd} (attendu : check)")
    check()
