#!/usr/bin/env python3
"""
Merges the reference decomp with the port patches.

The decomp (upstream/pokepinballrs/ US or upstream/pokepinballrsEU/ EU) is the
bit-exact reference: it must NEVER be modified. The 3DS/DS port, on the
other hand, compiles with a modern compiler (arm-none-eabi-gcc), stricter
than agbcc on several points:

  1. hi_scores.c   : GetNewHighScoreIndex declared `s32` in functions.h
                     but defined `int` in the .c.
  2. pokedex.c     : BlitGlyphToTileBuffer declared `int` then defined `s32`.
  3. main_board_to_be_split.c :
                     gHatchedWalkerAnimTileBuffer is `const` here but
                     non-const in main_board_catch_normal_and_jirachi_modes.c.
                     GCC then refuses to merge the declarations in the same
                     section.

This script produces a "corrected" source tree in build/port/src, from
the decomp + the patches described in port/overlay/patches.json.
The patches are exact text substitutions, verified: if the original
text no longer matches, the script fails (no silent patch).

Usage : python3 platform/tools/apply_port_patches.py <decomp_dir> <out_dir>
            [--base us|eu] [patches_variante.json]
        (the variant stack — e.g. patches_mod_plus.json — is applied AFTER
        the base stack, patterns targeting the already-patched text; --base picks
        the "eu" variant / the "eu" skips described in patches.json)
"""

import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
PATCHES = REPO / "platform/common/port/patches.json"


def main() -> int:
    argv = sys.argv[1:]
    # --base us|eu: choice of the decompilation base. In eu mode, each
    # edit may carry an "eu" field: {"old","new"} = EU variant
    # (patterns adapted to the EU tree) or "skip" = purely US edit
    # (language redirections: the EU handles multilingual natively —
    # docs arch/07 §0, arch/05 §5).
    base = "us"
    if "--base" in argv:
        k = argv.index("--base")
        if k + 1 >= len(argv):
            print("ERROR: --base expected us|eu", file=sys.stderr)
            return 2
        base = argv[k + 1]
        del argv[k:k + 2]
        if base not in ("us", "eu"):
            print(f"ERROR: --base expected us|eu, got {base!r}", file=sys.stderr)
            return 2

    if len(argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2

    decomp = Path(argv[0]).resolve()
    out = Path(argv[1]).resolve()

    if not PATCHES.exists():
        print(f"ERROR: patch file not found: {PATCHES}", file=sys.stderr)
        return 1

    patches = json.loads(PATCHES.read_text(encoding="utf-8"))
    # 3rd argument = VARIANT patch stack (e.g. patches_mod_plus.json),
    # applied AFTER the base stack: the "mod" patterns target the text
    # already patched by the base. Same schema, same count==1 counting.
    if len(argv) == 3:
        extra = Path(argv[2]).resolve()
        if not extra.exists():
            print(f"ERROR: variant patches not found: {extra}", file=sys.stderr)
            return 1
        for rel_path, edits in json.loads(extra.read_text(encoding="utf-8")).items():
            patches.setdefault(rel_path, []).extend(edits)
    applied = 0
    skipped = 0
    failed = 0

    # We first copy the entirety of the decomp's sources and headers,
    # so that the port compiles a self-contained tree and does not depend
    # on the reference directory at runtime.
    for sub in ("src", "include"):
        src_dir = decomp / sub
        for path in src_dir.rglob("*"):
            if not path.is_file():
                continue
            rel = path.relative_to(decomp)
            dest = out / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(path.read_bytes())

    # HEADER OVERLAY
    # -------------------
    # Some decomp headers must be REPLACED by their port version
    # (platform/common/port/include/gba/*.h): that is where the REG_*
    # registers are redirected to software I/O memory, the DMA macros
    # to the software adapter, and the EWRAM_DATA / IWRAM_DATA sections
    # to the classic .bss.
    #
    # Why a COPY and not a plain -I?
    #   The decomp uses quoted includes ("global.h",
    #   "gba/gba.h"). Yet GCC looks up a quoted include
    #   FIRST relative to the directory of the including file: global.h
    #   (in include/) including "gba/gba.h" means the decomp's
    #   include/gba/gba.h is found — BEFORE any
    #   search in the -I paths. No -I ordering can therefore make
    #   the overlay win.
    #   -> the files must be replaced IN PLACE.
    overlay_inc = REPO / "platform/common/port/include"
    overlay_count = 0
    if overlay_inc.is_dir():
        for path in overlay_inc.rglob("*"):
            if not path.is_file():
                continue
            rel = path.relative_to(overlay_inc)
            dest = out / "include" / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(path.read_bytes())
            overlay_count += 1

    for rel_path, edits in patches.items():
        src = decomp / rel_path
        if not src.exists():
            print(f"ERROR: source not found: {src}", file=sys.stderr)
            return 1

        text = src.read_text(encoding="utf-8")
        for edit in edits:
            e = edit
            if base == "eu":
                tag = edit.get("eu")
                if tag == "skip":
                    skipped += 1
                    continue
                if isinstance(tag, dict):
                    e = tag
            old = e["old"]
            new = e["new"]
            count = text.count(old)
            if count == 0 or (count != 1 and not e.get("all")):
                print(
                    f"ERROR: {rel_path} (base {base}): pattern expected 1 time, found {count} times:\n"
                    f"  {old[:120]!r}",
                    file=sys.stderr,
                )
                failed += 1
                continue
            # "all": replacement of all occurrences (parks generated
            # by gen_parks.py: the same literal patterns recur per
            # file — converting EVERY site is the goal).
            text = text.replace(old, new)
            applied += 1

        dest = out / rel_path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text, encoding="utf-8")

    print(f"Patches applied: {applied}  skipped (base {base}): {skipped}  failures: {failed}")
    print(f"Header overlay installed: {overlay_count} files")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
