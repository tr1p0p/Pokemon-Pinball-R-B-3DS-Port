# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-11-09 — **EU base = port default, alpha → beta**

## 1.0 closure — 2026-12-01

**Status: v1.0.1, released 2026-12-01.** Hotfix: clean HOME exit (APT handshake).
Shipped: the **PLAYER** runtime (player's GBA ROM discovered on SD by size +
game code + SHA-1, `gamedata.bin` cache + loading bar), **SRAM persistence** to
`sdmc:/3ds/pinball.sav`, **60 fps** presentation, full Ruby/Sapphire parity,
and the final presentation polish — full-screen pixel-perfect title and options
screens, jvppbport-style boxed options, the Spoink/cave shared-palette fix, and
the **BALL SAVE** banner following the ball in Latios' claws. Builds are green;
the repository is cleaned of the finished kickoff notes and ready to publish.

Forward work: `docs/doc_eng/ROADMAP-1x.md` (FR `docs/ROADMAP-1x.md`).
**Everything below this section is history** — the beta lanes D→R7 are done.
The `SESSION-*-KICKOFF`/`-PLAN` notes and the old `arch/09`/`arch/10` notes
referenced in that history were removed in the 1.0 cleanup.

> **CURRENT STATUS — v0.9.0 released 2026-12-01 (`4bc2e6b`):** **PLAYER** runtime — the player's GBA ROM is discovered on SD by size + game code + SHA-1 (`sdmc:/3ds/pinball/`, `sdmc:/3ds/`, `sdmc:/`), loaded into the ELF stubs with a `sdmc:/3ds/pinball/gamedata.bin` cache + loading bar; no title EXIT row; CIA UID `0xFF000`; **R4 (Sapphire parity) and R6 (60 fps) shipped**. Everything below is session history.
>
> **NEXT SESSIONS (roadmap `arch/11`, order D ✅ → R1 → R4 → R2 → R3
> → R5 → R6 → R7):** the ready-to-paste kickoff prompts are in
> **`docs/SESSION-Rn-KICKOFF.md`** (R1, R4, R2, R3, R5, R6, R7).
> **Lane D SHIPPED**: `DEBUG=1 ./platform/tools/build.sh all` = debug build
> (warp to the 8 boards + 7 modes via `sdmc:/3ds/pinball_debug.cfg`, skip
> boot screens, **in-game Training menu SELECT+↓+R** (boards → modes, model
> `pc/ui.c` BuildTraining/BuildTrainingModes), combo SELECT+↑+R = native debug
> menu of the game, trace `sdmc:/3ds/pinball_debug.log`, keeps `gPortSramGuard`)
> — see `docs/SESSION-D-KICKOFF.md`.
>
> **R1 ✅ shipped** (per-band BG cooking, `bg_cook_3ds.c/h`). **R4 ✅ shipped**
> (Sapphire parity, eyes-validated 2026-11-23). **R2 part 1 ✅ 2026-11-12**
> (presentation views `gPortView`, cfg `pinball.cfg`, panel built into the
> Options screen + nav validated) — **R2 scope corrected by the user** and
> full state = **`docs/SESSION-R2-PLAN.md`** (read before the R2 kickoff);
> next: TMC-style render modes + all menus on 2-screen canvas + panel text
> bug.
>
> **R3 (UI screens) = CLOSED 2026-11-16 by the eyes pass, but NOT validated
> ✅**: all **5 screens present through the one layout engine** (`layout_engine_3ds`,
> JVPPBPort model), tree **builds green** (`eu DEBUG=1` 147/26/0 · 78/78 C ·
> ELF 12M · 3dsx 9.8M), commits `f690b81 → … → ab847d5`. Verdicts: **title + EXIT
> row ✅, field select ✅, dex 🟡 (9 rows + portraits fine, drawer text empty),
> scores 🟡 (bottom screen fine), bonus board in play ❌, Options screen ❌**.
> **4 open rendering bugs + the never-started side panel** (score/minimap, 1 f/8,
> deferred) are tracked in **`docs/TODO.md`** — the next session is either a
> **cleanup session on those bugs** or **R4 (Sapphire parity)**. Full state =
> **`docs/SESSION-R3-PLAN.md` §0** (read it before the R3 kickoff).
>
> ⚠️ **Docs and code comments are English-only now**: the reference tree is
> **`docs/doc_eng/`** (the French `docs/` tree is an older snapshot, kept as history).

> Also read `docs/ARCHITECTURE.md` (map of the docs), `docs/arch/` (bricks:
> state/debt `arch/08`, **Part B `arch/05-07`**, **recovery plan
> `arch/10`**), `docs/TODO.md` (tracking). PRATIQUES = the project's rules.
>
> **START HERE — R3 endgame 2026-11-15/16 is the most recent work** (blockquote
> above + `docs/TODO.md` first block); the 2026-11-09 and older sections below
> are history.
> History — session 2026-11-09: B2b sections (2026-11-01/02) below. Commits: `da28bbe` S2+S3
> (EU base = port default, alpha→beta, .cia shipped). **Merge 2026-11-09:
> `master` == `eu-integration` (fast-forward, `da28bbe`) — the WORKING base
> is `eu-integration`, synced onto master; future merges to master are
> ff or simple merges** (end of the campaign rule
> « no reverse merge »). Builds: EU **135/26/0 → 78/78 →
> 3dsx 9.7M + cia 4.5M**, US **161/0** (non-regression), MOD= **175/0**
> (BASE=us). Clean tree; `Refs/` never committed. Runtime verdict from the
> user: **total success** (dex in 5 languages, portraits/sprites);
> display bugs remain (debt `08`) — beta on the long haul.

## 0. SESSION 2026-11-08/09 — what to know when coming back

1. **Wave 2 shipped + validated on screen**: `catch_mode_banner` ×5 (bank
   order **decoded from the PNG rendering of the tiles** from the US OAM
   `gMainModeStartBannerSpriteSet`: k0 EN≡US, k1 FR "MODE CAPTURE", k2 DE,
   k3 IT, k4 ES — LANGS identity; EU palette 0x7A440C bit-exact to US, no
   pal/language). Integration: buffer `gLangCatchModeBanner[0x4420]` +
   **LOCALE macro** in front of `gModeBannerTilemaps` in `data/rom_2.s` (THE
   trap: including all of `lang_data_redirect.h` there would also rename the
   `gCaughtTextChars`/`gBonusSummaryTextTemplates` definitions present
   in rom_2.s → undefined ref on the English fallback). Extractor guard: bank0
   ≡ US. Verified on screen "MODE CAPTURE" FR ✓.
2. **Step 2: ROOT CAUSE = stride of `struct PokemonSpecies` 22 (GCC15)
   vs 24 (agbcc/tables)** → every `gSpeciesInfo[i]` read 2×i bytes too
   early. All symptoms at once: `eggIndex`=169 → OOB tables →
   dead pointer → slot13 zeroed = **black screen at hatch**; `catchIndex`
   OOB → `0x8007F54` unmapped = **SIGSEGV in `LoadCatchSpriteGraphics`
   (restore)**; name read straddling another entry (cs=145 → name read from
   entry 133 "VACILYS") vs portrait indexed directly by `cs` = **portrait/
   name/sprite mixup**. Fix = `__attribute__((aligned(4)))` (insert in
   `include/types.h`, the OamDataSimple layer already present) — stride 24
   verified in-ELF (`24×cs`, +17/+18). **Validated on screen: success.**
3. **The "?" portraits = VANILLA** (expected): the only path is evo-preview
   with `pokedexFlags == SPECIES_DEX_UNSEEN` → art `SPECIES_NONE`(205).
   Before the fix, garbage `evolutionTarget` forced portraits of arbitrary
   species.
4. **gdb method that gave everything** (to reuse): `target remote :34567`
   (Azahar stub), **functional breakpoints** (`break <sym> -ex continue`
   in `-batch`: command errors do not kill the batch), memory dumps →
   offline decoding (PNG tiles + OAM/ELF parsing) → **arithmetic**
   resolution of OOB arrays (index = (value-entry)/stride) =
   what proved eggIndex=169 even before the crash. Session traps:
   `pkill -f '[a]rm-none…'` in the SAME command as the gdb launch =
   auto-SIGTERM (separate them!); `silent` is unknown to this gdb; `readelf -S`
   in awk = flaky columns → parse it in python.
   - ELF landmarks **(regenerate with `nm` — valid for this binary)**:
     `gCurrentPinballGame` ptr `0x81e4e4` (→ `gPinballGameState`,
     `currentSpecies` @+0x598, `portraitRenderMode` @+0x747,
     `portraitDisplayState` @+0x6C4, `catchTilePalette` @+0x6D3,
     `portraitGfxIndex` @+0x749), `gMain`+`0x2F8` = `spriteGroups` (stride
     0xB8: active u16, baseX/Y s16, oam[22]×8), `gOamBuffer` `0x8e4f24`
     (128×8 o), OBJ VRAM = `gVram+0x10000` (tile N = +N×32),
     `gObjPltt` `0x889b24` (slot13 = shared mon/location palette BY
     DESIGN), `gLangSpeciesInfo` `0x91fb08` (205×24).
5. **S2 — EU decomp integrated (2026-11-09)**: `Refs/pokepinballrsEU` checked
   **byte-exact** on our side (`make compare` → `pokepinballrs_eu.gba` =
   `b8b7881e…` = `rom.EU`; 848 C functions, texts/tables of the 5 languages
   in source, `_En/_Fr/…` symbols, `.dexLang` charmap) and pinned in
   `platform/common/port/upstream_eu.lock` (commit `29ae6f4c…`) —
   `rom_identity.py` now handles **2 locks** (oracle declared per
   lock, USA/EU; mismatch = hard error, negative test OK) → the
   `build.sh` hook checks both decomps. Decision: **build 1.0 = US decomp
   (unchanged), EU = source of truth for data/languages — no RE when the
   source exists** (bank order, e-reader, `gSpeciesInfo`, save structs
   are all readable). Docs: `arch/07` §0 (M2 replaced, gbarecomp → closed
   forks), `arch/05` §1/§2.3/§5/§6, `arch/06` §1/§4, `arch/10` (S2 note),
   `TODO` (2026-11-09 block). ⚠️ **Not committed**: 5 docs + `build.sh` +
   `rom_identity.py` + `upstream.lock` + `upstream_eu.lock` (new);
   EU tree clean, agbcc copied from the US decomp (ignored by its
   `.gitignore`).
6. **S3 — build on BASE=eu (2026-11-09): EU is the DEFAULT**:
   `build.sh BASE=eu|us` (eu default; MOD variants run on both bases since
   R5 — see `platform/tools/README_mod.md`);
   overlays/objects per base + `-DPORT_BASE_EU`. Dual-tree
   `patches.json` stack (`--base`): **26 jumps** (lang_data redirections +
   was-caught 11 c = native EU) + **8 generated variants** (FrameHook + 7 world
   parks, application order simulator, US replay controls + counts) → EU
   **135/26/0**, US **161/0**. EU layout **+4** (SaveData + `language`):
   assert in `gba_ram.c` + `spritegroup_aliases_eu.ld` (truth = EU sym_ewram,
   the EU `main.h` table is stale). EU `.sav` accepted without code (offsets
   compiled per base); `lang_data` stubbed in EU, romfs packs out of the 3dsx.
   **Green builds: EU 78/78 → ELF 11M → 3dsx 9.7M; US 77/77 → 8.9M.**
   ⚠️ Not committed: `build.sh`, `apply_port_patches.py`, `patches.json`
   (34 markings), `gba_ram.c`, `lang_data.c`, `main_3ds.c`,
   `gen_spritegroup_aliases.py` + `spritegroup_aliases_eu.ld` (new) +
   docs (05/07/TODO/HANDOFF/ARCHITECTURE).
   **Runtime verdict (user): TOTAL SUCCESS** — dex in 5 languages,
   portraits/sprites correct, translation bugs gone at the root
   → **alpha → beta** (display bugs remain, debt `08`).
   **Also shipped**: `build.sh cia` target (makerom + `pinball_cia.rsf`,
   4.5 MB — installable with FBI on N3DS, EU `.sav` in `/3ds/pinball.sav`).
7. **Lane D — debug build / warp training (2026-11-09): SHIPPED**:
   `DEBUG=1 ./platform/tools/build.sh all` → `-DPORT_DEBUG` + the
   `patches_debug.json` stack (1 dual-tree edit of `src/main.c`, anchor after
   `InitGame()` — **never `PLATFORM_PC`**); `platform/common/port/
   trainer.c` (inert without the macro) reads `sdmc:/3ds/pinball_debug.cfg`
   (`field=` 0-7 or name, `mode=` 7 modes, `lang=` EU, `seed=`) and warps
   straight into `STATE_GAME_MAIN` (model `ApplyRunHeader` from
   `Refs/pokepinballrsEU/pc/hooks.c`); the mode starts once the board is
   ready (`subState==1` + `MAIN_BOARD_STATE_DEFAULT`, fields 0-1);
   **in-game Training menu**: combo **SELECT+↓+R** → list of the 8 boards →
   8 mode entries (model `pc/ui.c` BuildTraining/BuildTrainingModes),
   BG0 tilemap drawn at the start of `Port_FrameHook` (before presentation,
   snapshot/restore of the lines), keys swallowed while it opens, board
   auto-launched in that mode; combo **SELECT+↑+R** = **native** debug menu
   (`MODE_CHANGE_DEBUG`); the combos read the real KEYINPUT
   post-`PumpServices` (not `gMain.heldKeys` — phantom edge on frame 1);
   trace `sdmc:/3ds/pinball_debug.log`; guard **`gPortSramGuard`**
   (`gba_ram.c`) = nothing saved in training, **R7 will have to
   test it before writing the `.sav`**. Absent `.cfg` = identical normal
   boot. Related root fix: KEYINPUT (`gIoMem+0x130`) initialized to
   `0x03FF` — before, frame 1 saw "all keys pressed" (combo armed at
   boot). Green DEBUG builds: EU 78/78, US 77/77; standard build
   unchanged (135 edits, no debug symbols in the ELF).
8. **Next layer — beta roadmap (`arch/11`)**:
   a. **R1 per-band BG cooking** (2-3 s) — kills the "grid pattern" + unlocks
      60fps; invalidation on VRAM write (keeps the Q6 Spheal/Kyogre guard),
      per-line registers for the cuts;
   b. **R4 Sapphire parity** (1-2 s) → milestone **0.6**;
   c. R2 options/filters/3DS keys + gyro (console tilt), R3 UI screens
      (JVPPBPort-style pokédex, bonus, field select) → milestone **0.7**;
   d. R5 mods/IPS (05 §7) → 0.8; R6 60fps/interpolation → 0.9 (**R4 ✅ 2026-11-23, R6 ✅ shipped — v0.9.0**);
   e. R7 SRAM persistence + engine ABI + F5 parity → **1.0**.
   (Detail, sources and sizes: `docs/arch/11-roadmap-beta.md`.)


## 1. SESSION RESULT

**Language pack integration (B2b) shipped + language selection screen +
`.sav` loader — and an audit proving the packs cover LESS than the real
translation of the EU ROM.**

1. **B2b `lang_data`**: `platform/common/port/lang_data.{c,h}` — 19 buffers
   (dex, species names, glyph sheet, titlescreen, high score, field
   select, end-of-ball, catch pal, zigzagoon) + pack loader
   (`romfs:/<lang>/…`, check `len == size`, atomic pack) + **embedded US
   fallback** (the decomp's `.incbin`s, historical over-reads reproduced:
   `gTitlescreenBg_Gfx` reads 0xA000 for 0x8000, `gHighScoreText_Gfx` 0x7200
   for 0x4800…). Redirection via macros (`lang_data_redirect.h`, 17
   `patches.json` inserts) — consumers' expressions do not
   change. `EN` = **no pack** (the US decompilation wins, bit-exact).
2. **Language screen** (`platform/3ds/source/lang_select.c`, citro2d,
   shown at every boot before the intro): initial cursor = system language
   (`CFGU_GetSystemLanguage`), A confirms → `Port_LangDataLoad()`. D-Pad +
   **circle pad** (also added to `buildKeyInput` for the game).
3. **Packs**: `build/lang_packs/` = **30 files per pack** (29 + the table
   `data/species/gSpeciesInfo.bin`). Extraction fixes: the titlescreen
   sprites are in real order **[de,en,fr,it,es]** (`lang_order` in
   `eu_regions.toml`, measured on screen) + `realign_menu_words()` (+2-tile
   realignment onto the US OAM grid + removal of the 5th LANGUAGE entry).
   Safeguards: `--verify` (CRC) at build, glyph sheet (identical `0x2820`
   filler, accents appended).
4. **`.sav` loader** (`loadUserSav()` in `main_3ds.c`): copies
   `sdmc:/3ds/pinball.sav` into the emulated SRAM before `AgbMain`; the game
   validates signature + checksum through its own path. The verification
   hack (artificial dex) was **removed** on request — a real `.sav`
   instead (`saves/…34836.sav` = US format, installed on the emulated SD).
5. **EU audit (the discovery)**: the EU ROM is **16.8 MB vs 8.4 MB** —
   +8.4 MB of per-language layers our packs do not cover. See `arch/10`
   §1: art translated in banks of 5 copies (`catch_mode_banner` …),
   string banks (FR/IT/DE end-of-ball recap @`0x94C100`), tables.

## 2. DECISIONS & HIGHLIGHTS

### 2.1 `both` ≠ "not translated" (the lesson of the session)
The M1 index ("found bit-identical in the EU") matches **the EN copy** of the
per-language banks → verdict `both` → we believed the screen was untranslated
while the FR/DE/IT/ES copies exist in the ROM. Any conclusion "the EU keeps
English" drawn from a `both` must be **re-checked** (Step 3 of the plan).

### 2.2 US `.sav` ≠ EU `.sav`
`struct SaveData`: signature `POKEPINAGB` @`0x268` (US) vs `@0x26C` (EU,
struct shifted by 4 bytes). An EU `.sav` injected into the US code = shifted
data (high scores, buttons, and the game state if `saveDataValid=1` →
corrupted board). The loader must **validate the format** (Step 1).

### 2.3 `SRAM+0x544` = game state, not a flag
`SaveGameToSram`/`RestoreGameState(1)` write/read back the whole
`gCurrentPinballGame` at `0x544` (the `saveDataValid` field at the head).
A single "valid" byte over a zeroed state makes CONTINUE active → empty board
restored (paid bug, fixed). The title menu stays in the "no save" variant
until a valid `.sav` is loaded.

### 2.4 Open bugs
1. **Post-game corruption** (high score screen, start = at the display):
   present with the CAUGHT hack, the SHARED hack, and a US `.sav`. Missing
   controls: a game in EN, a game without `.sav` (Step 1 of the plan). GDB
   clues: the COMPLETION banner was active (rare path); atlas `sUsed`
   7316/16384 (no overflow); `gScrollXOffset = 0` (expected ruby background).
2. **Species mixup at hatch/catch**: Pichu sprite / Raichu name /
   Stalgimin portrait for one entity; the name does display in French (the
   `gSpeciesInfo` pack works). Hypotheses in `arch/10` Step 2.

### 2.5 What is translated and verified on screen
- Title menu (all 5 languages, localized words + titles) ✓;
- Dex: names/categories/descriptions (entry) ✓ + FR names on board ✓;
- Options screen = English **verified identical US↔EU** (`both` with no
  sister copies found) — but to be re-checked by M4 (2.1).

## 3. FORBIDDEN (rules — consolidated)

- **`both` ≠ untranslated**: never conclude "the EU keeps English" without
  having looked for the **sister copies** (per-language banks) of the asset.
- **Never inject a `.sav` without validating** the `POKEPINAGB` signature
  @`0x268` + checksum (US format) — an EU file = a 4-byte shift everywhere.
- **`SRAM+0x544` = full game state** (`gCurrentPinballGame`): never drop an
  isolated byte on it.
- **Each language bank has its own order** (titlescreen sprites =
  [de,en,fr,it,es]) → per-bank order table in `eu_regions.toml`, never
  assumed.
- **Any `i < NUM_SPECIES` loop touching `gMain_saveData`** → bounded to the
  actual field size (save rule, see 2.2 of the previous handoff).
- Vanilla without `MOD=`: the `rom_identity` + `apply_port_patches` gate must
  stay green (0 failures; the edit count rises with the
  `lang_data_redirect.h` inserts).
- NEVER put a "full dex" hack back into the code: the rare paths (COMPLETION
  banner) artificially triggered = debug false positives (see 2.4).
- GDB: targeted reads + immediate `detach`; Azahar: `run` before `shot`.
- `Refs/` and ROMs/`.sav`/patches never committed.

## 4. TOOLS & STATE

- Language: `extract_lang_packs.py` (30 files/pack, `--verify` = CRC without
  the ROM); `eu_regions.toml` (regions + sprite `lang_order` +
  `[species_names]` — the first data table extracted);
  `lang_data.c` (buffers + loader); `lang_select.c` (screen);
  `build.sh` (romfs into the `.3dsx` via `3dsxtool --romfs`).
- `.sav`: `loadUserSav()` (`main_3ds.c`) → `sdmc:/3ds/pinball.sav`;
  test files: `saves/pokemon-pinball-ruby-and-sapphire.34836.sav`
  (**US**, to load — currently on the emulated SD
  `~/.local/share/azahar-emu/sdmc/3ds/pinball.sav`) and `…34767.sav`
  (**EU**, DO NOT load without the Step 1 fix).
- Build: `./platform/tools/build.sh all` (vanilla, 111+ edits/0 failures) or
  `MOD=plus_v1_1_6 …`; test: `./platform/tools/azahar_debug.sh run|shot`
  (screenshots in `/tmp/opencode/azahar_shots/`); GDB:
  `arm-none-eabi-gdb -batch -ex "target remote :34567" …` (Azahar
  stub).
- Refs: `Refs/board-sprites-fr-ref/` = the visual target (board + translated
  modes). Provenance to confirm (EU vs fan — some texts absent in the EU
  ROM's ASCII).

## 5. ORDER OF THE NEXT SESSION (plan `arch/10`)

1. **Step 1** — validate the `.sav` format in `loadUserSav()` + **2 control
   games** (EN with `.sav`; FR without `.sav`) → isolates the corruption.
2. **Step 2** — diagnose the species mixup (hatch/catch): table dumps +
   `eggIndex`/`catchIndex`/`gCommonAndEggWeights` paths.
3. **Step 3** — "per-language banks" audit tool (M4) → complete inventory
   of the translated layers (art + strings + tables).
4. **Step 4** — extraction + integration screen by screen (game modes +
   end-of-ball first).
5. **Step 5** — docs (`07` the `both` lesson, `README_lang_packs` coverage
   matrix, `PIEGES.md` the session's 3 traps).

## 6. HANDED-OVER DEBT

- The **e-reader** family still deferred (EU table 15p×25col vs US code
  14p×24 + pagination not extracted) — decision of the 2026-11-01 session.
- `realign_menu_words` re-alignment: 2nd block (lines 13-22) and right column
  not re-cropped; `saved` variants not validated on screen.
- Real save persistence (P1): `gPortSram` = RAM only, the `.sav` is
  re-read at every boot; axis 8 (FS packaging) still open.
- `gSpeciesInfo` only covers the 205 species (the bonus/egg species have no
  names in this table, as in vanilla).
- Boards (B1-B3), 60 FPS perf, PLUS/DX mods: see the 2026-10-30/31 handoff.

## 7. R5 boot-verification round — 2026-11-19 (PLUS on US MOD)

- **Title fixed — 2 presentation root causes** (data was byte-perfect all
  along, proven by live gdb dumps + offline renders): `lvRender` gained a
  `backdrop` flag for the fill capture (BG index 0 must composite to
  `pal[0]`, not alpha-0 → full-screen stripes), and the logo piece's
  `fillUnder=1` is gated `PORT_MOD_PLUS` (black frame). Eyes: title ✅.
- **Boot language screen removed** (user directive): `main_3ds.c` calls
  `Port_LangDataLoad(LANG_EN)` directly — US = EN-only, romfs lang packs can
  no longer override mod assets. `LangSelect_Run` unhooked, kept.
- **Dex fixes**: US `PokedexEntry` forced `aligned(4)` + `_Static_assert`
  (`patches.json`, `eu: skip`) — GCC sized 0x23A vs the ROM's 0x23C → 2
  bytes/entry drift → US rows printed `000`; `NUM_BONUS_SPECIES` pinned to
  the base-independent formula (mod stack + assert) — `SPECIES_NONE` 205→249
  had made it 48, breaking the scroll-wrap invariant by exactly 44 (the
  eye-reported desync). Eyes: numbers ✅ header=cursor ✅. Drawer bottom-up
  fix committed too — drawer text eyes still pending (needs a CAUGHT save).
- **Dex "duplicate numbers" (894/895, 001–009 extras) = the mod's own
  design**, present in the mod ROM itself; `.dexNum` is display-only.
- **Builds**: US MOD `191/0/0 · 77/77` · EU vanilla regression `146/27/0 ·
  78/78`.
- **Next**: F4 (save un-anchor + `gSpeciesInfo` extension) = the remaining
  mod integration (dashes-by-design until then); open decisions: **Option A**
  (MOD ⇒ `BASE=us` only, recommended) + the **mod-function-layer**
  (hooks + `mod_config.h` + surface gate, `README_mod.md`). Full record:
  `docs/TODO.md` block 2026-11-19.

## 8. LOTUS debug harness integrated — 2026-11-19

Full reference: **`docs/doc_eng/LOTUS.md`** (FR mirror `docs/LOTUS.md`).

- [x] **MCP wired**: `platform/tools/lotus_mcp.sh` (regenerates
  `lotus-data/host.json` = CITnLO worker + assets `pinball`/`elf` + card
  storage) registered in `~/.config/opencode/opencode.json` → the 23
  `tools.lotus.*` are native in every session (E2E smoke: load → 600 frames →
  perf → load_symbols → 2 captures → stop).
- [x] **`-g1` in `CFLAGS_COMMON`** (`platform/tools/build.sh`): our frames now
  resolve file:line (`0x18e158` → `gpu_render_3ds.c:543`); verified with a
  fresh `DEBUG=1 build.sh all` (ELF 12M / 3DSX 9,8M, no size blow-up).
- [x] **Card `pinball` seeded** with `pinball.cfg`, `pinball_debug.cfg` and the
  EU `.sav` copied from `~/.local/share/azahar-emu/sdmc/3ds/` — without them
  the warp keys are silently ignored (memory #2).
- [x] `.gitignore`: `platform/tools/{*.AppImage,lotus/,lotus-data/}`.
- **Gotchas** (details in LOTUS.md): `.bgra` artifacts are really **RGBA**
  (pin on a golden frame before any frame_hash); `lotus_gdb` lease is
  exclusive; `gpu_draws` needs `gpu_configure` armed before play; `disassemble`
  needs `llvm-objdump` (absent → gdb `x/i`); LOTUS workers = upstream builds,
  not our appimage (memory #46) — cross-check before trusting.
- **Not adopted**: scenarios/matrix/fork/rewind/movie, `gpu_draws` (reserve).
  `azahar_debug.sh` + `screenshot.sh` unchanged.

## 9. Forgejo publication + `Refs/` → `upstream/` rename — 2026-11-28

- **Repo published**: https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port
  — branch `main` (local `master` tracks it; push with `git push origin master:main`),
  56 commits; the Forgejo init stub (1 commit, `753872de`) was replaced by force-push.
- **SSH**: push works via `forgejo@forge.enmarge.art:…` — the YunoHost Forgejo has
  NO `git` user (root cause of the earlier refusal); the public key must be added
  in the Forgejo profile as the full `ssh-ed25519 AAAA… comment` line, NOT the
  SHA256 fingerprint (fingerprint → `extractTypeFromBase64Key: invalid key format:
  illegal base64 data at input byte 6`).
- **Publication package** (commits `4c8f94a` path fixes, `19f6a61` docs): LICENSE
  (GPL-3.0-or-later, full text), README.md + README.fr.md, CREDITS.md, player
  manual `docs/MANUAL.md` + `docs/doc_eng/MANUAL.md`, hardened `.gitignore`
  (`upstream/`, ROMs, `.hexiel/`, `nano` — nested repos and game content
  structurally unuploadable), hardcoded-path fixes in `platform/tests/b3_compare.py`
  and `platform/tools/run_azahar.sh`.
- **`Refs/` → `upstream/` (commit `eb9e828`)**: 198 occurrences in 73 tracked files
  — `build.sh` DECOMP roots, BOTH `upstream.lock` files (they are the real source
  `rom_identity.py` reads — `rom_identity.py` itself has no hardcoded path), 16 tool
  scripts incl. 3-component `os.path.join(ROOT, "Refs", …)` forms, `.gitignore`,
  `patches.json` comment strings, code comments, READMEs, living docs
  (ARCHITECTURE/PLAN/PRATIQUES/PIEGES/arch/01-08,10,11 + doc_eng mirrors). Dated
  logs (SESSION-*, TODO, HANDOFF entries predating this, arch/09, a4_vram_budget)
  intentionally keep `Refs/`. Physical directory renamed on disk;
  `python3 platform/tools/rom_identity.py check` green afterwards (both locks
  resolve at `upstream/`, SHAs match, ROMs+mod patches verified); py_compile clean
  on all touched scripts; `segment_gfx.py` CRLF preserved.
- **Not done / known gaps**: full rebuild NOT re-run after the rename
  (path-prefix-only change, build gate green); phase 2 = convert
  `upstream/pokepinballrs` (`33ad42e`) + `upstream/pokepinballrsEU` (`29ae6f4`) to
  git submodules at the SAME paths (locks stay valid) — DONE in this session:
  both decomps are now git submodules at the pinned SHAs;
  phase 3 = tags + Forgejo Releases attaching .3dsx/.cia — ✅ **v0.9.0 Release +
  player QR shipped 2026-12-01** (`4bc2e6b`, tag `v0.9.0`). EU `.3dsx` build needs
  no ROM on the build machine; the player runtime discovers it on SD. US language
  packs and MOD builds need clean dumps + unpublished IPS.
