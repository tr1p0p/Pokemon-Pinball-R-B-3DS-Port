#!/usr/bin/env python3
"""rom_identity.py — strict B0 loader (docs arch/05 §M1/M2, arch/09:124).

Three locks, zero default acceptance:
  upstream.lock    pinned US decomp: exact git commit + built ROM == USA oracle
  upstream_eu.lock pinned EU decomp: same against the EU oracle (S2 2026-11-09,
                   data/language source of truth — docs arch/07 §0)
  rom_profiles     append-only table (rom.*, mod.*), strict SHA-1s everywhere

Dump paths: roms/ first, repo root as fallback (they used to live there).

API : load_profiles / load_upstream / sha1_of / rom_file / fail / check
CLI : rom_identity.py [check]      → checks upstream + profiles + patches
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
    """Hard error, project tools' [x] style — never returns."""
    raise SystemExit(f"[x] {msg}")


def sha1_of(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def _check_sha1(label: str, value: str) -> None:
    if len(value) != 40 or any(c not in "0123456789abcdef" for c in value):
        fail(f"{label}: sha1 invalid ({value!r})")


def strict_profiles(prof: dict) -> None:
    """Schema: complete profiles, hexadecimal SHA-1s, resolved bases."""
    roms = prof.get("rom", {})
    if "USA" not in roms:
        fail("rom.USA missing (oracle profile required)")
    for name, p in roms.items():
        for field in ROM_REQUIRED:
            if field not in p:
                fail(f"rom.{name}: field '{field}' missing")
        _check_sha1(f"rom.{name}.sha1", p["sha1"])
    for name, p in prof.get("mod", {}).items():
        for field in MOD_REQUIRED:
            if field not in p:
                fail(f"mod.{name}: field '{field}' missing")
        if p["base"] not in roms:
            fail(f"mod.{name}: base '{p['base']}' unknown in rom.*")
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
            fail(f"{path.name}: field '{field}' missing")
    return up


def rom_file(label: str) -> Path:
    """Resolved path of a dump: roms/ first, repo root as fallback.

    Checks nothing (absence = natural failure when the tool opens it,
    which keeps its own sha1 check against the profile).
    """
    name = ROM_FILES[label]
    for base in (ROOT / "roms", ROOT):
        path = base / name
        if path.exists():
            return path
    return ROOT / "roms" / name


def _check_upstream(path: Path, prof: dict) -> None:
    """1-2. pinned decomp + built ROM == the oracle declared in the lock."""
    up = load_upstream(path)
    lock = path.name
    if up["oracle"] not in prof["rom"]:
        fail(f"{lock}: oracle '{up['oracle']}' unknown in rom.*")

    # 1. pinned decomp
    decomp = ROOT / up["decomp"]
    if not decomp.is_dir():
        fail(f"{lock}: decomp absent ({up['decomp']})")
    head = subprocess.run(["git", "-C", str(decomp), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode == 0:
        got = head.stdout.strip()
        if got != up["commit"]:
            fail(f"{lock}: decomp not pinned: HEAD {got[:12]} != lock {up['commit'][:12]}"
                 "\n    (wrong commit checked out? see upstream*.lock)")
    else:
        print(f"[!] {lock} : decomp without git: commit not verifiable")

    # 2. built ROM from the decomp == declared oracle (USA / EU)
    built = decomp / up["built_rom"]
    if built.exists():
        want = prof["rom"][up["oracle"]]["sha1"]
        got = sha1_of(built)
        if got != want:
            fail(f"{lock}: built ROM {built.name}: sha1 {got} != oracle {up['oracle']} {want}")
        print(f"[ok] {lock} : commit {up['commit'][:12]}, built ROM == oracle {up['oracle']}")
    else:
        print(f"[!] {lock} : {up['built_rom']} absent (decomp not built)")


def check() -> None:
    prof = load_profiles()

    # 1+2. pinned decomps (US = build base 1.0, EU = source of truth)
    for path in UPSTREAMS:
        _check_upstream(path, prof)

    # 3. dumps present → verified; absent → note (tools that need them
    #    will fail anyway on open)
    for label, p in prof["rom"].items():
        path = rom_file(label)
        if not path.exists():
            print(f"[!] rom.{label} absent ({path.name}) — cannot verify")
            continue
        got, size = sha1_of(path), path.stat().st_size
        if got != p["sha1"] or size != p["size"]:
            fail(f"rom.{label}: sha1/size {got}/{size} != profile {p['sha1']}/{p['size']}"
                 "\n    modified/patched/hacked ROMs not supported — clean dump required")
        print(f"[ok] rom.{label} : {got[:12]} ({size} B)")

    # 4. mod patches (the output only exists in cache, see apply_rom_patch)
    for label, p in prof.get("mod", {}).items():
        path = ROOT / p["patch"]
        if not path.exists():
            print(f"[!] mod.{label} : patch absent ({p['patch']})")
            continue
        got = sha1_of(path)
        if got != p["patch_sha1"]:
            fail(f"mod.{label}: patch sha1 {got} != profile {p['patch_sha1']}")
        print(f"[ok] mod.{label} : patch {got[:12]} ({p['patch'].split('/')[-1]})")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    if cmd != "check":
        fail(f"unknown command: {cmd} (expected: check)")
    check()
