# 10 — Plan: actual coverage of EU translations + repairs

*Session plan 2026-11-02+ — follow-up to the 2026-11-01 session (B2b
integration delivered, `HANDOFF` §1). Companion: `06` (data/languages), `07`
(EU extraction), `09` (extraction session).*

> **Update S2 (2026-11-09)**: the EU decomp (`upstream/pokepinballrsEU`,
> byte-exact, pinned `upstream_eu.lock` — `07` §0) answers a large part of
> steps 1-3 **by reading the source**: `.sav`/language field confirmed
> (§1 no.5), bank order per symbol per language, full e-reader,
> `gSpeciesInfo`. Steps 2/3 move from "probes/detection" to
> "targeted verification" — M4 detection remains useful for **validating our
> packs** against the source truth.

## 1. Audit findings (the gaps)

| # | Finding | Evidence |
|---|---|---|
| 1 | **EU contains translated art PER LANGUAGE — never packaged** | `catch_mode_banner.4bpp` = **5 EU copies** (@0x4420 apart: FR = the "MODE CAPTURE" asset of the refs), `shop.4bpp` = 6 copies, `board_action_board_action_text_*` = multiple banks. The M1 index matched the **EN copy** (identical to US) → verdict `both` → we believed "untranslated" |
| 2 | **String banks per language** | `EU+0x94C100` = end-of-ball recap in EN/FR/IT/DE (`POK^MON_ATTRAPES / SOUS-TOTAL`, `POK^MON_CATTURATI`, `GEF.POK^MON`); 1472 ASCII runs ≥ 40 o to inventory |
| 3 | **Data tables**: `gSpeciesInfo.name` (board names) integrated on 2026-11-01 (30-file packs) but **species mix-up** at hatch | sprite = Pichu, name = Raichu, portrait = Stalgimin for ONE entity |
| 4 | **Post-game corruption** (high score screen) present on 3 builds: CAUGHT hack, SHARED hack, `.sav` alone | origin unknown; the 2 decisive checks were never done: **game in EN**, **game without `.sav`** |
| 5 | **`.sav` US ≠ `.sav` EU** | signature `POKEPINAGB` @`0x268` (US) vs @`0x26C` (EU = struct shifted by 4 o — language lead **present in EU source**: `struct SaveData.language`, `main.h`, `07` §0; exact offset to verify) |
| 6 | Method error: **`both` ≠ "untranslated"** | M1 "found bit-identical in EU" = often the EN copy of a per-language bank |

Scale of the problem: US = 8.4 MB / EU = 16.8 MB → **+8.4 MB of layers**
(banks ×5 languages: art, strings, tables). The refs
`upstream/board-sprites-fr-ref/` show the target (board + modes fully
translated in EU French). Provenance to confirm: some text in these
images ("RACCOURCI", "SCARHINO") is not ASCII in the EU ROM →
probably art (pixels); if an asset cannot be found even in art = out of
scope (no fan translation).

## 2. Execution steps (imposed order: repair before broadening)

### Step 1 — Secure the `.sav` loader + isolate the corruption
1. `loadUserSav()` (`platform/3ds/source/main_3ds.c`): **validate before
   injecting** — signature `POKEPINAGB` @`0x268` (US offset of the
   `signature` field in `struct SaveData`, `0x4+0x264`) + checksum that folds to
   `0xFFFF` (algorithm in `save.c`). Invalid file / EU format = log +
   normal boot (never silent injection).
2. **2 control games** (corruption isolation, ≤ 2 attempts):
   - EN (native fallback, zero pack) + `.sav` → if corrupted: not the packs;
   - FR **without** `.sav` (file renamed) → if corrupted: not the `.sav`;
   - cross → culprit identified (FR packs of the high score screen:
     EU font 0x7800 truncated to DMA 0x7200, EU tilemap/palette; or pre-existing
     screen bug: board background + split + atlas `getTileSlot`).
3. Secondary leads noted: `sizeof(struct PinballGame)` vs the SRAM
   window (`SaveGameToSram` writes at `0x544`); the COMPLETION
   banner (`CheckAllPokemonCaught()`) — enabled by `.sav` = 205×CAUGHT.

### Step 2 — Diagnose the species mix-up (hatch/catch)
Hypotheses to discriminate (GDB probes + dumps) — **S2: read the EU source
first** (`gSpeciesInfo`, egg/weight selection: `07` §0):
1. my EU table mapping is shifted (names poured into the neighbouring species);
2. the `.sav` = 205 flags set to 4 → `gCommonAndEggWeights[gMain_saveData.pokedexFlags[…]]`
   (`main_board_catch_hatch_picker.c:211`) biases the egg selection;
3. `catchIndex`/`eggIndex` (`struct PokemonSpecies`) which drive
   portrait (`gMonPortraitGroupGfx`) and walker (`gHatchedWalkerAnimTileBuffer`).
Check: compared dump of US table / pack file / `gLangSpeciesInfo`
buffer on 3 entries (EU offsets +7/+17/+27 → US +7); reading of the hatch indices
on screen. Minimal fix according to the verdict (and cut suspect 2 by
re-testing with a `.sav` with varied flags if available).

### Step 3 — Audit tool for "banks per language" (M4)
New mode of `build_asset_index.py` (or `extract_lang_packs.py --audit`):
for each US asset, find **all** the full-size EU copies (not
just the 1st), detect banks at fixed stride, publish
`{asset → [offsets × 5], language order}`. Re-verify the 28 `us_only`
AND the `both` (options, pause, game over, high score = probably
translated). Output: the full inventory of translated layers (art,
strings, tables) + a **per-bank** order table in `eu_regions.toml`
(lesson: titlescreen `lang_order` = [de,en,fr,it,es]: each bank has
its own order, verified on screen).

### Step 4 — Extraction + integration per screen
The `lang_data` pipeline is the right architecture (pack → buffers → macros
→ US fallback): we add files/buffers/macros, nothing to reinvent.
Order: game modes (catch/evolve/hatch) + end of ball first, then
board, high score, options. Re-alignment to US of the word runs when the OAM
grid requires it (`realign_menu_words`, titlescreen lesson). The packs will
grow (~+0.5–1 MB each) — the price of coverage.

### Step 5 — Docs
- `07`: the lesson **M1 `both` = a trap on per-language banks** →
  method M4 (banks) + screen-by-screen validation;
- `README_lang_packs`: screen → files → status coverage matrix;
- `HANDOFF`: open bugs (corruption, mix-up) + debt;
- `PIEGES.md`: the 3 traps paid for (0x544 = game state; `.sav` US/EU;
  `both` ≠ untranslated).

## 3. Target architecture (robustness)

- **`lang_data` pipeline** (established): `extract_lang_packs.py` →
  `build/lang_packs/<lang>/` (manifest CRC) → romfs → `Port_LangDataLoad`
  (buffers, size check, atomic pack) → `lang_data_redirect.h` (macros) →
  embedded US fallback. Any new layer = +1 pack file, +1 buffer,
  +1 macro, +N `patches.json` inserts.
- **Extraction**: M1 (matching) is no longer enough → **M4 banks per language**
  (copies at fixed stride, language order per bank, screen validation);
  data tables (C/asm) come out of `src/` and the US/EU ROMs
  (`species_names` in `eu_regions.toml` = the first of its kind).
- **Verification**: screen → source → status matrix (in
  `README_lang_packs.md`), Azahar visual checks, GDB for state.

## 4. File-by-file status (shortcuts)

- Language: `platform/common/port/lang_data.{c,h}` (19 buffers + loader) +
  `lang_data_redirect.h` (macros) + `platform/3ds/source/lang_select.c`
  (citro2d screen, at each boot);
- `.sav`: `loadUserSav()` in `main_3ds.c` → `sdmc:/3ds/pinball.sav`
  (emulator: `~/.local/share/azahar-emu/sdmc/3ds/pinball.sav`);
  `saves/*.sav`: **34836 = US format** (to load), **34767 = EU format**
  (must NOT be injected until the loader validates);
- Packs: `build/lang_packs/` (30 files/pack, regenerated by
  `python3 platform/tools/extract_lang_packs.py`, `--verify` at build);
- Execution: `./platform/tools/build.sh all` (vanilla) or
  `MOD=plus_v1_1_6 ./platform/tools/build.sh all`; test =
  `./platform/tools/azahar_debug.sh run` + `shot`.
