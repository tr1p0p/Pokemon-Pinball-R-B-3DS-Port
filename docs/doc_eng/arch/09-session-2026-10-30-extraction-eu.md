# 09 — Session 2026-10-30: EU extraction done → 5 language packs + B2b integration plan

*Session doc (Part B) — executes `07` (EU extraction, methods M1 + M3),
consumes `05` §M1 and `06` §3-5, and prepares the B2b integration (`06` §5.2).*
*Detailed technical contract: `platform/tools/README_lang_packs.md`.*

## 1. Session outcome

**The 5 EU language packs exist and are self-validated**:

```
build/lang_packs/<en|fr|de|it|es>/     5 × 29 files × 334 230 o
  manifest.json   {path, size, crc32, eu}   ← integration contract
  …               23 common files + 6 files per language
```

Execution order respected (07 §3.2): **M1 first**, then **M3 anchored** on
the residue. **gbarecomp (M2) was never needed** — the anchor covered
100 % of the "28 translated" and of the text banks. The toolchain is
re-deterministic: `python3 platform/tools/extract_lang_packs.py` regenerates everything.

## 2. Deliverables

| File | Role |
|---|---|
| `platform/common/port/rom_profiles.toml` | partial B0: SHA-1 USA/EU profiles + **contract of 63 segment deltas** EU↔USA (05 §M1) |
| `platform/tools/build_asset_index.py` | M1 (06 §4): index of the 1476 assets → self-verified `C`/`Z` recipes + clustering of the deltas |
| `platform/tools/extract_dex_packs.py` | dex 5 languages (205 × 0x23C, US format) + EU glyph sheet, masked anchor `0xFFF0` |
| `platform/tools/eu_regions.toml` | **EU regions truth** (sha1-gated): addresses, sizes, orders, exclusions, hypotheses |
| `platform/tools/extract_lang_packs.py` | assembles the 5 complete packs + manifests |
| `platform/tools/preview_tiles.py` | QA: decodes 4/8bpp → PNG (visual checks of the session) |
| `platform/tools/README_lang_packs.md` | B2b integration contract (files, buffers, hypotheses) |

Outputs (gitignored): `build/asset_index.json`, `build/lang_packs/`.

## 3. What the EU ROM revealed (measurements 2026-10-30)

Reproduces **07 §1.2 to the digit**: 1476 assets = **1435 bit-identical
US+EU, 28 us_only (linguistic content), 13 LZ**; 63 segment deltas
clustered.

New EU structures (beyond `07`):

| Structure | Measurement |
|---|---|
| **dex/species block** | `0xAAC` = 42 o header (21w) + **3 name slots of 60 o** (EN, FR, DE — ES/IT reuse EN) + **5 categories of 110 o** + **5 × 504 o** of descriptions (6 lines × 42w), order **EN, FR, DE, IT, ES** |
| Bit-exact match failure | cause = **width nibbles** (`k` = 0x3266 US vs 0x3265 EU), identical glyphs → masked search `& 0xFFF0` |
| **Glyph sheet** | EU `0x136D3C + 20448` (US 16416 + **4032 inserted**, exact sum; accents `Ü=0x4046`… outside the US table) |
| **e-reader text** | EU table `0x937700`, **5 × `0x8CA`** = 15 pages × 3 lines × 25 columns (US 14×3×24); EN page bit-identical to US; order **EN, FR, DE, IT, ES** (decoded and verified) |
| **e-reader font** | EU `0x18781C + 0x7C00` — bound derived from the structural neighbour (`intro/scene1torchic/sprites.gbapal` EU `0x18F65C` − `.space 0x240` of `rom_1.s`) |
| **titlescreen sprites** | **10 sheets** = 2 variants × 5 languages: `0x20D6BC` (no_saved) and `0x23075C` (saved), stride `0x7020`, size `0x7000`; pairs `(k, k+5)` = same language (title slice bit-identical); languages 0..4 = **en, fr, de, it, es** (screen readings: "FIELD SELECT", "LANGUE", "Bereit/SPIELAUSWAHL", "Giocatore", Spanish) |
| **Tilemaps ×5** | titlescreen `0x202CBC + {0, 0x800×3…}` (5 × `0x800`, only differences = title line) and high_score `0x13BD5C, 0x14457C, 0x14557C, 0x14657C, 0x14757C` (5 × `0x1000`) |
| **high_score font** | EU `0x13CD5C + 0x7800` (DMA 2 × `0x3C00` read in the pools, exact layout closure) |
| Fonts/dex/animations | **a single EU copy** shared by the 5 languages (self-anchoring: 1 hit) — accents built into the unique copy |

Localization methods used (no ROM execution, 07 §3.4 respected):
bit-identical + masked search, **literals/pools `(src, dst, size)`** of the
EU code, **pointer ladders**, **US contiguity preserved**
(identical `.space` pads), **contract deltas**, **EU self-anchoring**
(neutral sources = 10 frame copies for the sprites), **PNG renders** to
read the languages. Structural closure (known `both` neighbour − pad) validated
the bounds of the e-reader font; the EU code loads `(base dex, block
0xAAC)` — cross-validation of the dex structure by the binary itself.

## 4. Packs: content

- **29 files = 23 common** (identical in all 5: glyphs, fonts, pals,
  neutral bg/tilemaps/arts, EU anomalies) **+ 6 per language**:
  `gPokedexEntries.bin`, e-reader table, `sprites_saved_game`,
  `sprites_no_saved_game`, `titlescreen_bg_tilemap`,
  `high_score_table_text_tilemap`.
- Each pack is **self-contained** (invariant 06 §5.1), files at **decomp
  paths** (pack asset-root or direct mapping to `lang_data`).
- `en` = bit-exact US fallback (verified); FR/DE/IT/ES sample
  decodings confirmed on screen ("ARCKO est doté…", "GECKARBOR…", e-reader tables).

## 5. Validations performed

- Strict USA/EU SHA-1 (rom_profiles) in every tool; `eu_regions.toml`
  sha1-gated.
- 1448 M1 recipes applied = bit-exact decomp files (crc32).
- Dex: EN rebuilt ≡ US; 5 e-reader tables decoded; structures
  validated by the EU code pool (`base 0x63910`, `block 0xAAC`).
- Max e-reader glyph referenced `0x4B20` < font size.
- Manifests: unique paths, CRCs re-verified on disk, 23 identical commons,
  6 variants ≠ between EN/FR.

## 6. Upcoming integration (B2b — plan)

Depends on B2 (hook + ABI) for the transport, but **testable early**: the packs
are flat files.

1. **Loader**: read the selected pack's `manifest.json` → for each
   file, inject the bytes into the corresponding `lang_data` buffer,
   with `len == size` and `crc32` verification (06 §3: explicit failure).
2. **Consumer buffers** (seam `06` §5.2, to do before B3 visual):
   `gPokedexEntries` (pokedex.c: dex), `gEReaderTextGlyphTable` +
   e-reader base (ereader.c), titlescreen sprites/tilemaps (titlescreen.c),
   high score text+tilemap (high_scores.c), `gPokedexTextGlyphs_Gfx` (sheet).
3. **Selection**: `osGetSystemLanguage` → index 0..4 = **en, fr, de, it, es**
   (EU order), in-game override; no pack or missing language = **bit-exact
   English fallback** (current behavior unchanged, 06 §5.2).
4. **First control render**: validate the §7 hypotheses (tilemaps,
   saved/no, height/weight header) — one permutation = 1 line in
   `eu_regions.toml` + regeneration.
5. **Clean cut**: do not mix this seam with visual stabilization
   sessions (06 §5.2 warning); regenerate the packs via
   `extract_lang_packs.py` (deterministic) and wire their CRC into the ABI (06 §3).

## 7. Hypotheses to validate at first render (07 §5)

| Hypothesis | If false |
|---|---|
| bank order = **en, fr, de, it, es** layout (confirmed: dex, e-reader, sprites; assumed: the 5 tilemaps) | reorder `offsets` in `eu_regions.toml` |
| sprite groups 0-4 = **no_saved**, 5-9 = **saved** (EU vs US loader order + density) | permute `no_saved_base`/`saved_base` |
| EU `heightWeight` headers (18w) ignored — US header kept (language-neutral hypothesis) | check the dex display (units/integers) |
| anomalies extracted by contiguity/delta without content check: `mon_portraits/207`, `slot_options_97`, `compressed_numbers`, `debug_ascii_font` | visual check of the relevant screen (07 §5) |

## 8. Not done / session debt

- **gbarecomp (M2) never run**: the M3 anchor sufficed; the 07 §5
  fallback remains available should a future need for EU code mapping
  arise (tools never installed → build on the fly, timebox §3.3).
- **Full B0**: `upstream.lock` + strict loader of `rom_profiles` remain.
- **Full B2**: `build_asset_index.py` ships the index + the recipes;
  the `build.sh` hook (asset-root) and the engine ABI remain.
- **B2b**: buffer seam = the §6 integration (next session).
- `data/unused_rom_tail.bin` **excluded** from the packs (outside list 07 §4.1).
- `Refs/gbatek/` added during the session but never consulted (no hardware
  detail raised — 100 % static extraction).
