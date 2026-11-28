#!/usr/bin/env python3
"""gen_mod_dex_eu.py — EU-format dex entries for a mod variant (R5 item 3).

The mod packs (extract_mod_packs.py) carry the added-species dex entries in
the US format (struct PokedexEntry 0x23C, US glyph codes — see
upstream/pokepinballrs/src/pokedex.c). The EU base uses the multilingual struct
(0xAAC, upstream/pokepinballrsEU/src/pokedex.c):

    0x000  u16 dexNum[3]
    0x006  u16 height[2][4]     [0] imperial (EN), [1] metric (FR/DE/IT/ES)
    0x016  u16 weight[2][5]
    0x02A  s16 name[3][10]      slots EN, FR, DE (IT/ES reuse EN)
    0x066  s16 category[5][11]  EN, FR, DE, IT, ES
    0x0D4  s16 description[5][6*42]

Instead of assembling a raw blob (which would mean reimplementing the
per-language glyph encodings of tools/preproc), this tool EMITS SOURCE with
the vanilla directives (.dexLang/.dexName/.dexCategory/.dexText, the
mechanism of data/src/pokedex_entries.inc) and lets the EU preproc encode
it — the same pipeline the vanilla data goes through.

Text policy per docs arch/05 §7.3 (decision "simple 1.0" at the first beta
mod): the mod's EN text is duplicated into EVERY language slot while we
wait for a real "mod text pack" — names under .dexLang EN/FR/DE, category
and description under EN/FR/DE/IT/ES.

Height/weight: the imperial cells are copied from the US pack bit-exact
(US == EU vanilla encoding, --selftest proves it on all 205 vanilla
entries); the metric cells are computed from the imperial digits and
validated against all 205 vanilla EU entries (--selftest).

shortcut: no per-language height/weight or translation for mod species —
upgrade to the "mod text pack" (05 §7.3 option a) when it exists.

Usage: gen_mod_dex_eu.py <mod> <out.inc>
       gen_mod_dex_eu.py --selftest
"""

from __future__ import annotations

import re
import struct
import sys
from pathlib import Path

from extract_dex_packs import load_encoding
from rom_identity import ROOT

US_ENTRY = 0x23C
US_NAME_OFF = 0x18
US_CAT_OFF = 0x2C
US_DESC_OFF = 0x42

BLANK = 10                 # 10 = blank cell (vanilla convention, dex.inc)
POKEMON_NAME_LENGTH = 10
POKEMON_CATEGORY_NAME_LENGTH = 11
POKEMON_DEX_LINE_LENGTH = 42
DEX_NUM_DIGITS = 3
LANGS = ["EN", "FR", "DE", "IT", "ES"]
NAME_LANGS = ["EN", "FR", "DE"]   # name[3]: IT/ES reuse the EN slot

US_DEX_INC = "upstream/pokepinballrs/data/pokedex_entries/dex.inc"
EU_DEX_INC = "upstream/pokepinballrsEU/data/src/pokedex_entries.inc"


def fail(msg: str) -> "SystemExit":
    return SystemExit(f"[x] gen_mod_dex_eu: {msg}")


# --- cell helpers (digit cells: 0-9 = digit, 10 = blank) -------------------

def cells_to_num(cells: list[int]) -> int:
    """Leading blanks stripped, remaining digits read as one number."""
    v = 0
    for c in cells:
        if c == BLANK:
            continue
        v = v * 10 + c
    return v


def num_to_cells(num: float, decimals: int, width: int) -> list[int]:
    """'X.Y' formatted, dot removed, right-aligned in `width` cells."""
    digits = f"{num:.{decimals}f}".replace(".", "")
    if len(digits) > width:
        raise fail(f"{num!r} needs {len(digits)} cells, width {width}")
    return [BLANK] * (width - len(digits)) + [int(ch) for ch in digits]


def metric_cells(ft: int, inches: int, lbs: float) -> tuple[list[int], list[int]]:
    """(height[1] 4 cells, weight[1] 5 cells) — formula validated on the
    205 vanilla EU entries by --selftest."""
    meters = round((ft + inches / 12.0) * 0.3048, 1)
    kg = round(lbs * 0.45359237, 1)
    return num_to_cells(meters, 1, 4), num_to_cells(kg, 1, 5)


def internal_blank(cells: list[int]) -> bool:
    """A BLANK after the first digit — violates the vanilla cell layout."""
    seen = False
    for c in cells:
        if c == BLANK:
            if seen:
                return True
        else:
            seen = True
    return False


def parse_imperial(hw: list[int]) -> tuple[int, int, float]:
    """US/EU shared heightWeight[9] -> (feet, inches, lbs).
    Layout validated by --selftest on the 205 vanilla entries."""
    h, w = hw[:4], hw[4:]
    if internal_blank(h) or internal_blank(w):
        raise fail(f"blank inside imperial cells (vanilla layout violation): {hw}")
    val = lambda c: 0 if c == BLANK else c
    ft = val(h[0]) * 10 + val(h[1])
    inches = val(h[2]) * 10 + val(h[3])
    lbs = cells_to_num(w) / 10.0
    return ft, inches, lbs


# --- text decode (US dex glyph codes -> source tokens) ---------------------

def decode_words(words, enc: dict[int, str]) -> list:
    """Each word -> str token (known glyph) or int token (raw {XXXX} code)."""
    out = []
    for w in words:
        if w == 0:
            out.append(" ")
        elif w in enc:
            out.append(enc[w])
        else:
            out.append(w)     # raw glyph, re-emitted as {XXXX}
    return out


def tokens_to_text(tokens: list) -> str:
    return "".join(t if isinstance(t, str) else f"{{{t:04X}}}" for t in tokens)


def text_to_words(text: str, code_of: dict[str, int]) -> list[int]:
    """Mirror of preproc ReadDexString: char -> code, '{XXXX}' -> raw."""
    words = []
    i = 0
    while i < len(text):
        if text[i] == "{":
            j = text.index("}", i)
            words.append(int(text[i + 1:j], 16))
            i = j + 1
        else:
            ch = text[i]
            if ch not in code_of:
                raise fail(f"character {ch!r} not in the dex encoding table")
            words.append(code_of[ch])
            i += 1
    return words


def q(s: str) -> str:
    """Quote a dex string literal (the table has no '\"', so this is total)."""
    if '"' in s:
        raise fail(f"unexpected quote in dex text: {s!r}")
    return f'"{s}"'


# --- entry conversion ------------------------------------------------------

def render_entry(pack: bytes, index: int, enc: dict[int, str], code_of: dict[str, int]) -> str:
    if len(pack) != US_ENTRY:
        raise fail(f"entry {index}: size {len(pack)} != {US_ENTRY}")
    u = struct.unpack_from(f"<{US_ENTRY // 2}H", pack)

    dexnum = list(u[0:DEX_NUM_DIGITS])
    hw = list(u[DEX_NUM_DIGITS:DEX_NUM_DIGITS + 9])
    if any(c > BLANK for c in dexnum + hw):
        raise fail(f"entry {index}: cell > 10 in header {dexnum} {hw}")
    if internal_blank(dexnum):
        raise fail(f"entry {index}: non-leading blank in dexNum {dexnum}")

    # imperial cells are COPIED into the EU entry (US == EU vanilla encoding);
    # only the metric slot is computed from the parsed values.
    ft, inches, lbs = parse_imperial(hw)
    met_h, met_w = metric_cells(ft, inches, lbs)

    name_words = list(u[US_NAME_OFF // 2:US_NAME_OFF // 2 + POKEMON_NAME_LENGTH])
    cat_words = list(u[US_CAT_OFF // 2:US_CAT_OFF // 2 + POKEMON_CATEGORY_NAME_LENGTH])
    desc_words = list(u[US_DESC_OFF // 2:US_DESC_OFF // 2 + 6 * POKEMON_DEX_LINE_LENGTH])

    def roundtrip(words, text, strip_lead: bool) -> None:
        got = text_to_words(text, code_of)
        pad = [0] * (len(words) - len(got))
        rebuilt = (pad + got) if strip_lead else (got + pad)
        if rebuilt != list(words):
            raise fail(f"entry {index}: text round-trip mismatch\n  src {words}\n  got {rebuilt}")

    # Name: .dexName pads right; category .dexCategory pads LEFT (US pack is
    # right-aligned, same as the vanilla EU EN slot); lines pad right.
    # Stripping is byte-exact: pad value 0 == the code of " ".
    name_text = tokens_to_text(decode_words(name_words, enc)).rstrip(" ")
    roundtrip(name_words, name_text, False)
    cat_text = tokens_to_text(decode_words(cat_words, enc)).lstrip(" ")
    roundtrip(cat_words, cat_text, True)
    lines = []
    for l in range(6):
        chunk = desc_words[l * POKEMON_DEX_LINE_LENGTH:(l + 1) * POKEMON_DEX_LINE_LENGTH]
        text = tokens_to_text(decode_words(chunk, enc)).rstrip(" ")
        roundtrip(chunk, text, False)
        lines.append(text)

    label_no = index + 206   # 205 vanilla entries precede the pack (species 0..204)
    dex_str = "".join("-" if c == BLANK else str(c) for c in dexnum)
    out = ["\t.align 2, 0",
           f"dexEntryEu{label_no}:: @ {dex_str} {name_text} (mod, EN text in all language slots)",
           "\t.2byte " + ", ".join(str(c) for c in dexnum),
           "\t.2byte " + ", ".join(str(c) for c in hw[:4] + met_h) + "  @ height",
           "\t.2byte " + ", ".join(str(c) for c in hw[4:] + met_w) + "  @ weight"]

    # names: vanilla order EN, FR, DE (IT/ES reuse the EN slot)
    for lang in NAME_LANGS:
        out.append(f"\t.dexLang {lang}")
        out.append(f"\t.dexName {q(name_text)}")
    # categories / descriptions: 5 languages, EN right-aligned, others
    # left-aligned — the vanilla per-language directives of pokedex_entries.inc
    for lang in LANGS:
        out.append(f"\t.dexLang {lang}")
        directive = ".dexCategory" if lang == "EN" else ".dexCategoryLeftAligned"
        out.append(f"\t{directive} {q(cat_text)}")
    for lang in LANGS:
        out.append(f"\t.dexLang {lang}")
        for text in lines:
            out.append(f"\t.dexText {q(text)}")
    out.append("\t.dexLang US")   # restore the default encoding, as the vanilla file ends
    return "\n".join(out) + "\n"


def render_entries(mod: str) -> str:
    """The full extra block to splice after the gPokedexEntries .include."""
    pack = ROOT / "build/mod_packs" / mod / "pokedex_entries_extra.bin"
    if not pack.exists():
        raise fail(f"pack absent: {pack} (run extract_mod_packs.py {mod})")
    data = pack.read_bytes()
    if len(data) % US_ENTRY:
        raise fail(f"pack size {len(data)} not a multiple of {US_ENTRY}")
    enc = load_encoding()                       # code -> char (US preproc table)
    code_of = {ch: w for w, ch in enc.items()}  # the tables are collision-free
    n = len(data) // US_ENTRY
    header = (f"@ Extra dex entries for MOD={mod} — generated by gen_mod_dex_eu.py,\n"
              f"@ DO NOT EDIT. {n} entries x 0xAAC (EU struct PokedexEntry), appended\n"
              f"@ after gPokedexEntries so species 205..{205 + n - 1} index contiguously.\n")
    body = "".join(render_entry(data[i * US_ENTRY:(i + 1) * US_ENTRY], i, enc, code_of)
                   for i in range(n))
    return header + body


# --- selftest: vanilla US <-> EU agreement, metric formula -----------------

def _nums(line: str) -> list[int]:
    return [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\d+", line)]


def selftest() -> int:
    us_rows = [_nums(r) for r in re.findall(r"\.2byte ([^\n]+)",
               (ROOT / US_DEX_INC).read_text(encoding="utf-8"))]
    eu_rows = [_nums(r) for r in re.findall(r"\.2byte ([^\n]+)",
               (ROOT / EU_DEX_INC).read_text(encoding="utf-8"))]
    if len(us_rows) != 205 or len(eu_rows) != 615:
        raise fail(f"unexpected row counts: US {len(us_rows)}, EU {len(eu_rows)}")
    bad_dex = bad_imp = bad_met = 0
    for i in range(205):
        u, e_dex, e_h, e_w = us_rows[i], eu_rows[3 * i], eu_rows[3 * i + 1], eu_rows[3 * i + 2]
        if u[:3] != e_dex:
            bad_dex += 1
        if u[3:7] != e_h[:4] or u[7:12] != e_w[:5]:
            bad_imp += 1                      # US imperial cells == EU [0] cells
        ft, inches, lbs = parse_imperial(u[3:12])
        met_h, met_w = metric_cells(ft, inches, lbs)
        if met_h != e_h[4:] or met_w != e_w[5:]:
            bad_met += 1
    print(f"selftest: dexNum match {205 - bad_dex}/205  "
          f"imperial US==EU {205 - bad_imp}/205  metric formula {205 - bad_met}/205")
    if bad_dex or bad_imp or bad_met:
        raise fail("vanilla mismatch — do not ship")
    return 0


def main() -> int:
    argv = sys.argv[1:]
    if argv == ["--selftest"]:
        return selftest()
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    mod, out = argv
    text = render_entries(mod)
    dest = Path(out)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(text, encoding="utf-8")
    n = text.count("dexEntryEu")
    print(f"== mod dex (EU) : {n} entries -> {dest} ({dest.stat().st_size} o)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
