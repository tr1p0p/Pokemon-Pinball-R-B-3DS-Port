#!/usr/bin/env python3
"""classify_ips.py — auditeur de verdict par hack (B1, docs arch/05 §3-4).

La classe A/B/C est DÉCIDÉE (analyse sémantique, figée dans rom_profiles
avec son verdict_note) : une mesure d'octets ne suffit pas à la trancher —
démontré le 2026-10-30 : les k-mers .text de DX sont TROUVÉS en plus forte
proportion que ceux de PLUS (71 % vs 57 %) alors que DX est le fork de code
annoncé (« full code rewrite », fiche romhacking 10087) et PLUS un ajout de
contenu. Les métriques ci-dessous restent publiques pour outiller F2/F4 et
vérifier la cohérence du verdict :

  layout    blocs 4 Ko encore à leur offset  → « préservé » (A) ou
              « reconstruit » (B/C) ; classe A déclarée avec layout
              reconstruit = WARN (incohérence).
  contenu   chunks 2 Ko de la base retrouvés dans la sortie (même-offset /
              déplacés / absents) → extraction par contenu (F2) faisable ?
  code      k-mers 8 o du .text vanilla présents quelque part (index aligné 4)
              → volume de code conservé, la voie S (F4) s'appuie dessus.
  IPS       écritures records ∩ plage .text vanilla (info) ; entry point (info,
              la croissance d'en-tête le déplace légitimement).

Usage : classify_ips.py [mod ...]     (défaut : tous les mod.*)
"""

from __future__ import annotations

import random
import re
import struct
import sys

from rom_identity import ROOT, fail, load_profiles, rom_file
import apply_rom_patch

KMER = 8          # fragiles de code/données
BLOCK = 4096      # blocs d'identité en place
BLOCKS = 1000     # tirages d'identité en place
CHUNK = 2048      # fenêtres de mobilité globale
SAMPLES = 400     # tirages de mobilité globale
PRESERVED_MIN = 0.90  # seuil « layout préservé » (signal, WARN si incohérent)


def text_range() -> tuple[int, int]:
    """Plage fichier .text (map décomp) = adresses - 0x08000000 (ROM)."""
    path = ROOT / "Refs/pokepinballrs/pokepinballrs.map"
    for line in path.read_text().splitlines():
        m = re.match(r"^\.text\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)$", line)
        if m:
            start = int(m.group(1), 16) - 0x08000000
            return start, start + int(m.group(2), 16)
    fail("map: section .text introuvable (ligne « .text 0x… 0x… »)")


def mobility(base: bytes, out: bytes, offsets) -> tuple[int, int, int]:
    """(même-offset, déplacés, absents) — chunks retrouvés par contenu."""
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
    """% de k-mers 8 o du .text vanilla retrouvés dans la sortie.

    Index aligné 4 (alignement ARM) des k-mers de la sortie — une passe,
    O(1) ensuite (un find par k-mer coûterait 37585 × 17 Mo de scans).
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
    out_path = apply_rom_patch.apply(name)   # portes SHA-1 incluses
    base = rom_file(p["base"]).read_bytes()
    out = out_path.read_bytes()

    rng = random.Random(1)
    blocks = [rng.randrange(0, len(base) - BLOCK) for _ in range(BLOCKS)]
    inplace = sum(base[b:b + BLOCK] == out[b:b + BLOCK] for b in blocks) / BLOCKS
    layout = "préservé" if inplace >= PRESERVED_MIN else "reconstruit"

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
    entry = "inchange" if base[:4] == out[:4] else f"{base[:4].hex()} -> {out[:4].hex()}"

    # cohérence du verdict déclaré vs mesure (signal, jamais fatal sauf A)
    warns = []
    if p["verdict"] == "A" and layout != "préservé":
        warns.append("classe A déclarée mais layout RECONSTRUIT (incohérent)")
    if p["verdict"] in ("B", "C") and layout != "reconstruit":
        warns.append(f"classe {p['verdict']} déclarée mais layout préservé (étrange)")

    pct = lambda k, tot: f"{k * 100 / tot:5.1f} %" if tot else "  n/a"
    n_all = a_same + a_moved + a_absent
    print(f"== {name} — {p['label']}")
    print(f"   sorties         : {out_path.relative_to(ROOT)} ({len(out)} o)")
    print(f"   layout          : {layout} (blocs {BLOCK} o à leur offset :"
          f" {inplace * 100:.1f} %, {BLOCKS} tirés)")
    print(f"   contenu         : même-offset {pct(a_same, n_all)} / déplacés"
          f" {pct(a_moved, n_all)} / absents {pct(a_absent, n_all)}"
          f" (chunks {CHUNK} o, {SAMPLES} tirés)")
    print(f"   code .text      : {code * 100:.1f} % de k-mers {KMER} o retrouvés"
          f" ({t0:#x}-{t1:#x})")
    if text_write is not None:
        print(f"   écritures IPS dans .text vanilla : {text_write * 100:.1f} % (info)")
    print(f"   entry point ARM : {entry}")
    print(f"   VERDICT (rom_profiles) : {p['verdict']} — {p['verdict_note']}")
    for w in warns:
        print(f"   [!] {w}")
    print()


def main() -> int:
    mods = sorted(load_profiles().get("mod", {}))
    names = [a for a in sys.argv[1:] if not a.startswith("--")] or mods
    unknown = [n for n in names if n not in mods]
    if unknown:
        fail(f"mod inconnu : {', '.join(unknown)} (disponibles : {', '.join(mods)})")
    for name in names:
        audit(name)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
