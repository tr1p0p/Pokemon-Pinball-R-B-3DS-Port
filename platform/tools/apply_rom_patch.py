#!/usr/bin/env python3
"""apply_rom_patch.py — pipeline IPS/BPS build-time (B1, docs arch/05 §M2).

Applique le patch d'un profil mod.* sur UNE COPIE de la base, en cache :

    build/rom-patches/<patch_sha1>/<mod>.gba

Ni le dump source ni le fichier .ips/.bps ne sont JAMAIS réécrits ; la
sortie n'est jamais l'identité — elle est revérifiée par son SHA-1 à
chaque réutilisation (cache mods/rom-patches de gbarecomp, adapté au
build ; un cache corrompu est réappliqué automatiquement).

Portes SHA-1 strictes (rom_profiles, chargeur rom_identity) :
  base    == rom.<base>          (dump propre exigé)
  patch   == mod.*.patch_sha1
  sortie  == mod.*.output_sha1 + output_size

Usage : apply_rom_patch.py [mod ...]     (défaut : tous les mod.*)
        apply_rom_patch.py --print-only mod   (chemin de sortie, pour chaînage)
"""

from __future__ import annotations

import hashlib
import sys
from pathlib import Path

from rom_identity import ROOT, fail, load_profiles, rom_file, sha1_of

BUILD = ROOT / "build/rom-patches"


# ---------------------------------------------------------------------------
# IPS (Lunar/IPS32) — records : offset u24, taille u16 ; taille 0 = RLE
# ---------------------------------------------------------------------------
def iter_ips_records(patch: bytes):
    """Yield (offset, size, payload) ; payload toujours materialisé.

    shortcut: la troncature IPS (record offset=0 taille=0) n'est pas
    supportée — aucun de nos mods ne raccourcit la base, le SHA-1 de
    sortie le révélerait. Le décodage se poursuit à une fausse balise
    « EOF » seulement si des octets suivent (0 ou 3 d'extension) :
    vérifié par SHA-1 sur nos patchs.
    """
    if patch[:5] != b"PATCH":
        fail("IPS: en-tête PATCH manquant")
    i, n = 5, len(patch)
    while True:
        if patch[i:i + 3] == b"EOF" and n - i in (3, 6):
            return
        if i + 5 > n:
            fail("IPS: fin de patch prématurée")
        off = int.from_bytes(patch[i:i + 3], "big")
        size = int.from_bytes(patch[i + 3:i + 5], "big")
        i += 5
        if size == 0:  # RLE : u16 longueur + u8 valeur
            if i + 3 > n:
                fail("IPS: RLE tronqué")
            run = int.from_bytes(patch[i:i + 2], "big")
            yield off, run, bytes([patch[i + 2]]) * run
            i += 3
        else:
            if i + size > n:
                fail("IPS: record dépassant le patch")
            yield off, size, patch[i:i + size]
            i += size


def apply_ips(base: bytes, patch: bytes) -> bytes:
    out = bytearray(base)
    for off, size, payload in iter_ips_records(patch):
        if len(out) < off + size:
            out.extend(b"\x00" * (off + size - len(out)))
        out[off:off + size] = payload
    return bytes(out)


# ---------------------------------------------------------------------------
# BPS (beat) — flux linéaire, curseurs relatifs dédiés (spec byuu)
# ---------------------------------------------------------------------------
def _varint(buf: bytes, i: int) -> tuple[int, int]:
    value = shift = 0
    while True:
        b = buf[i]
        i += 1
        value += (b & 0x7F) << shift
        if b & 0x80:
            return value, i
        shift += 7
        value += 1 << shift


def apply_bps(base: bytes, patch: bytes) -> bytes:
    if patch[:4] != b"BPS1":
        fail("BPS: en-tête BPS1 manquant")
    i = 4
    src_size, i = _varint(patch, i)
    tgt_size, i = _varint(patch, i)
    meta_size, i = _varint(patch, i)
    i += meta_size
    if src_size != len(base):
        fail(f"BPS: source_size {src_size} != base {len(base)}")

    out = bytearray(tgt_size)
    end = len(patch) - 12
    to = srel = trel = 0
    while i < end:
        d, i = _varint(patch, i)
        act = d & 3
        length = (d >> 2) + 1
        if act == 0:  # SourceRead : à la position courante de sortie
            if to + length > src_size:
                fail("BPS: SourceRead hors de la source")
            out[to:to + length] = base[to:to + length]
            to += length
        elif act == 1:  # TargetRead : littéraux du patch
            out[to:to + length] = patch[i:i + length]
            i += length
            to += length
        elif act == 2:  # SourceCopy : curseur relatif source
            d2, i = _varint(patch, i)
            srel += -(d2 >> 1) if d2 & 1 else (d2 >> 1)
            if not (0 <= srel and srel + length <= src_size):
                fail(f"BPS: SourceCopy hors limites ({srel}+{length})")
            out[to:to + length] = base[srel:srel + length]
            srel += length
            to += length
        else:  # TargetCopy : lecture octet par octet (RLE auto-recopiant)
            d2, i = _varint(patch, i)
            trel += -(d2 >> 1) if d2 & 1 else (d2 >> 1)
            if not (0 <= trel and trel < to):
                fail(f"BPS: TargetCopy hors limites ({trel} >= {to})")
            if trel + length <= to:
                out[to:to + length] = out[trel:trel + length]
            else:  # la cible se recopie elle-même (dépassement voulu)
                head = bytes(out[trel:to])
                rep, rem = divmod(length, len(head))
                out[to:to + length] = head * rep + head[:rem]
            trel += length
            to += length
    if to != tgt_size:
        fail(f"BPS: sortie {to} != target_size {tgt_size}")
    return bytes(out)


# ---------------------------------------------------------------------------
# Cache + portes
# ---------------------------------------------------------------------------
def apply(name: str) -> Path:
    """Construit (ou réutilise) le cache du mod — renvoie le chemin sortie."""
    prof = load_profiles()
    mods = prof.get("mod", {})
    if name not in mods:
        fail(f"mod inconnu : {name} (disponibles : {', '.join(sorted(mods))})")
    p = mods[name]

    # base : SHA-1 strict contre le profil
    base_path = rom_file(p["base"])
    if not base_path.exists():
        fail(f"base rom.{p['base']} absente : {base_path}")
    want_base = prof["rom"][p["base"]]["sha1"]
    got = sha1_of(base_path)
    if got != want_base:
        fail(f"base {base_path.name}: sha1 {got} != rom.{p['base']} {want_base}"
             "\n    ROM modifiée/patchée/hackée non supportée — dump propre exigé")

    # patch : SHA-1 strict contre le profil
    patch_path = ROOT / p["patch"]
    if not patch_path.exists():
        fail(f"patch absent : {p['patch']}")
    got = sha1_of(patch_path)
    if got != p["patch_sha1"]:
        fail(f"patch {patch_path.name}: sha1 {got} != profil {p['patch_sha1']}")

    # cache : sortie revérifiée à chaque réutilisation
    out_path = BUILD / p["patch_sha1"] / f"{name}.gba"
    if out_path.exists():
        got = sha1_of(out_path)
        if got == p["output_sha1"] and out_path.stat().st_size == p["output_size"]:
            print(f"[ok] cache  : {out_path.relative_to(ROOT)} ({got[:12]})")
            return out_path
        print(f"[!] cache corrompu ({got[:12]}) → réapplication")

    patch = patch_path.read_bytes()
    if patch_path.suffix == ".ips":
        data = apply_ips(base_path.read_bytes(), patch)
    elif patch_path.suffix == ".bps":
        data = apply_bps(base_path.read_bytes(), patch)
    else:
        fail(f"format de patch non supporté : {patch_path.suffix}")

    got, size = sha1_of_bytes(data), len(data)
    if got != p["output_sha1"] or size != p["output_size"]:
        fail(f"{name}: sortie {got}/{size} != profil {p['output_sha1']}/{p['output_size']}"
             "\n    le patch ne produit pas l'image attendue (base inattendue ?)")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_path.with_suffix(".gba.tmp")
    tmp.write_bytes(data)
    tmp.replace(out_path)
    print(f"[ok] appliqué : {out_path.relative_to(ROOT)} ({size} o, {got[:12]})")
    return out_path


def sha1_of_bytes(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def main() -> int:
    mods = load_profiles().get("mod", {})
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not names:
        names = sorted(mods)
    print_only = "--print-only" in sys.argv[1:]
    for name in names:
        out = apply(name)
        if print_only:
            print(out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
