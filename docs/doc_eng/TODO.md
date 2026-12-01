# TODO — session tracking

**Status: v1.0.1 (2026-12-01).** Released and clean. All 1.0 lanes shipped:
PLAYER runtime, SRAM persistence, 60 fps, Ruby/Sapphire parity, and the final
presentation polish (full-screen pixel-perfect title/options, jvppbport-style
boxed options, Spoink/cave palette fix, BALL SAVE banner following the ball in
Latios' claws).

**Forward work:** [ROADMAP-1x.md](ROADMAP-1x.md) — testing/QA, better gyro, a
polished stretched mode, an exploratory 3D top-screen study and a DS/DSi
feasibility study.

**Everything below is history** — the `SESSION-*-KICKOFF`/`-PLAN` notes and
`arch/10` referenced there were removed in the 1.0 cleanup.

Legend: `[ ]` to do · `[~]` in progress · `[x]` done · `[!]` blocked / decision needed

---

## Session 2026-12-01 — visual glitch sweep (delivered, eyes pending)

- [x] **Options panel rework** (`options_panel_3ds.c`): 6 rows in a
  jvppbport-style art box (yellow tab, orange frame, striped grey middle,
  bold white `<value>` + arrows) at tile lines 21/23/25/27/29/31; logic,
  labels and EU cursor-table handling untouched.
- [x] **TITLE ✅ / OPTIONS fixed after bad edge replication**: `LvLayout.fillFull`
  extends the title stripes over 400×240 / 320×240 (unchanged). Options now
  fills each physical screen with the game's own orange option background
  (`gBgPltt[3]`) and blits the 256-line canvas 1:1 centred (top window at
  80,40; bottom continuation at 40,72) — no edge smearing, no scaling.
  Other layouts, the board split and the roulette popup are unchanged.
- [x] **Shared OBJ palette 11** (`gpu_render_3ds.c`): private egg/cave and
  Spoink banks (+ 2/5 pause dim) keyed by owner group; atlas cache key uses
  the bank's palette version. The generic PPU fallback was left alone (no
  owner-group hook — a mirror would need game-side plumbing).
- [x] **BALL SAVE popup REVERTED**: the independent BG0+OBJ capture rendered
  a flat grey panel over the table (user verdict). Removed the blit helper
  and gated block; the original floating banner is restored. Roulette popup
  untouched. Fix 2 (shared palette 11) and the pixel-perfect seam stay green.
- [x] `LOTUS.md`: captures are BGRA, top 400×240 / bottom 320×240.

## Session 2026-11-26 — **roulette popup window fixed** ✅ (in-game visual proof)

- [x] **Area intro + center-hole roulette: clean framed window over the table.**
  The split band draw dropped BG0, so the reel drawn at world Y ≈ 267–364
  appeared as a bare stacked "negative" strip with no frame. The port now
  composites the GBA center screen as one popup window over the bands
  (jvppbport `PortPopupWindow` model), scoped to the native GPU split path;
  the PPU fallback keeps the plain bands.
  - `gpu_render_3ds.c`: `GpuRender_CaptureRoulette()` captures BG0+OBJ into a
    256×256 RGBA8 target in two passes; `buildObjWindow` stages only the five
    reel groups by **group pointer** (`fieldSpriteGroups` and `spriteGroups`
    are different index spaces), drops the two TRIM ghosts from the capture,
    and drops all capture groups from band staging while
    `portraitDisplayState == PORTRAIT_DISPLAY_MODE_ROULETTE`.
  - `presenter_3ds.c`: blits only the picture's **32 interior rows** of the
    capture and synthesizes a 1 px black border (the captured 8 px frame ring
    carries blend-ghost neighbours — GBA fades them with BLDCNT, which the
    port does not emulate). Origin is `VIEW_*_OX`; the texture column already
    carries `cameraBaseX` via `sObjXOff`, so no `wx` term.
  - The `>=448 → 600` offscreen clamp pair stays load-bearing: the reel's
    world-Y constants are never rewritten.
- **Verification (user-accepted)**: LOTUS debug warp `mode=none` → real area
  roulette, `rouletteSubOffset` stepped to 0, `portraitDisplayState=1` read
  live; bottom-screen capture shows a thin 1 px black frame around one picture
  with no strips outside. Normal deliverable rebuilt green (78 C files,
  0 failed); card save restored; debug cfg reset to plain boot.
- **Known limits**: the synthetic border is fixed to the bottom screen (both
  roulettes sit at world ≈ 300); spinning frames at `sub≠0` were not
  frame-stepped; no BLDCNT blend emulation, hence the synthesized border.

## Session 2026-11-19 (2) — **LOTUS debug harness integrated** ✅

> Reference: **`docs/doc_eng/LOTUS.md`** (FR `docs/LOTUS.md`) · capability split
> live-probed → memories #44/#46 · HANDOFF §8.

- [x] **MCP wired** (`platform/tools/lotus_mcp.sh` + section `mcp` in
  `~/.config/opencode/opencode.json`): the 23 `tools.lotus.*` are native in
  every session — GDB (`lotus_gdb` loopback + `target remote`), probes
  (`perf`/`logs`/`events`/`backtrace`/`state_hash`), `load_symbols` +
  `symbolize`, `run_until` (exact-frame pause), `lotus_capture` (both screens
  as artifacts). E2E smoke verified after wiring.
- [x] **`-g1` in `CFLAGS_COMMON`** (`platform/tools/build.sh`): port frames
  resolve file:line (was `??:?` — libctru's own DWARF masked the gap).
  Fresh `DEBUG=1 build.sh all` green, ELF 12M / 3DSX 9,8M.
- [x] **Card `pinball` seeded** (`pinball.cfg` + `pinball_debug.cfg` + EU
  `.sav` copied into the card's `sdmc/3ds/`) — warp keys otherwise silently
  ignored (memory #2).
- [x] `.gitignore`: `platform/tools/{*.AppImage,lotus/,lotus-data/}`.
- **Pinned**: the `.bgra` capture artifacts are really **RGBA** (channel order
  to re-pin on a golden frame before any `frame_hash` regression).
- [ ] **Not adopted on purpose**: scenarios/matrix/fork/rewind/movie,
  `gpu_draws` (reserve: arm `gpu_configure` before play). Untested: `surface`
  (needs a known FB address), `disassemble` (needs `llvm-objdump`).
- [ ] **Cross-check rule**: LOTUS workers are upstream builds at fixed pins,
  not our `azahar.appimage` (memory #46) — recoup every LOTUS diagnosis in our
  own emulator before trusting it; visual verdicts stay with the user (rule #16).

## Session 2026-11-19 — lane **R5: PLUS boot-verification round** ✅ (title + dex fixed; US MOD 191/0/0 · 77/77, EU regression 146/27/0 · 78/78)

> Driven by live Azahar gdb probing (stub 127.0.0.1:34567) + offline byte-forensics (ELF/ROM dumps, Morton texture decode, pack-vs-screen diffs). Data was proven byte-perfect end-to-end first; both title bugs were in the presentation layer.

- [x] **Title screen — 2 root causes, both presentation**:
  1. `layout_engine_3ds.c` `lvFill` captured the fill with the backdrop suppressed → BG palette **index 0** (atlas decode zeroes it, OBJ convention; correct layer semantics: idx 0 passes to what's behind) landed alpha-0 over the fill's black target → **full-screen black stripes** (PLUS tile 0 = white via idx 0; vanilla tile 0 uses grays ≥8 → never hit it). `lvRender` gained a `backdrop` flag: the fill capture composites the backdrop (GBA semantics), pieces keep 0.
  2. `title_layout_3ds.c` logo piece `fillUnder=0` → black rect under the piece; the piece source's idx-0 rows are transparent → **black frame around the logo band**. `fillUnder=1` gated `PORT_MOD_PLUS` (vanilla pixel-identical).
- [x] **Boot language screen removed** (`main_3ds.c`, user directive): `Port_LangDataLoad(LANG_EN)` directly — US builds are EN-only and mod builds must keep their embedded assets (the romfs lang packs must never override them). `LangSelect_Run` stays in the tree, unhooked.
- [x] **Dex US `PokedexEntry` stride fix** (`patches.json`, `"eu": "skip"` + `_Static_assert`): GCC sized the struct 0x23A vs the ROM's 0x23C (`dex.inc` `.align 2` pads each entry to 4) → 2 bytes/entry drift → US list rows printed `000` from entry 1 (gdb disasm proved the 570-stride multiply).
- [x] **Dex list desync fix** (mod stack + `_Static_assert`): `NUM_BONUS_SPECIES = SPECIES_NONE − SPECIES_CHIKORITA` silently became **48** when the mod raised `SPECIES_NONE` to 249 → the scroll wrap broke `selected = position + cursorOffset` by exactly **44** (matched the eye report). Pinned to the base-independent formula (= 4).
- [x] **Eyes verified**: title ✅ (white panel + logo + menu + PRESS START), header = cursor ✅, numbers render ✅. Dex odd numbers (894/895, 001–009 extras) = **the mod's own design** — the mod ROM duplicates dex numbers itself (vanilla block byte-identical + extras carry national numbers); `.dexNum` has only the 2 display consumers, no reverse mapping exists.
- [~] **dex drawer bottom-up fix** (previous session's `pokedex_layout_3ds.c` rewrite) is in the tree and in every build — **eyes still pending for the drawer text itself**: a fresh save is all-UNSEEN so the drawer legitimately shows nothing; needs a save with a CAUGHT species.
- [ ] **F4 = the remaining "mod integration"** (what still looks unintegrated): save un-anchor (`pokedexFlags[205]` in the layout-locked `struct Main`) + `gSpeciesInfo` extension → mod species names / portraits / cries / persistence. Until F4: forced UNSEEN = dashes everywhere, by design (stack comment).
- [ ] **Open decisions carried forward**: Option A (**MOD ⇒ `BASE=us` only**, recommended — mods are US-native, memory #39; EU MOD = parked/experimental) and the **mod-function-layer** (behavior edits → one-line `Port_*` hooks + `mod_config.h` + decomp-touch surface gate, per `platform/tools/README_mod.md`).

## Session 2026-11-15/16 — lane **R3, endgame: the 3 remaining screens on the engine** ✅ closed 2026-11-16 (code integrated + built; eyes: **2/5 validated, 4 open bugs** → see below)

> Details, risks and open hypotheses: **`docs/doc_eng/SESSION-R3-PLAN.md` §1b**.

- [x] **Title, bonus, high scores rewritten as pure layout tables** (3 parallel cloud sub-agents, thinking model, one file pair each):
  `title_layout_3ds.{c,h}` = 3 pieces verbatim from `layouts.c` L123-130
  (logo / menu / PRESS START, **no** `Spread()`/`ShiftY` touch stretching), the
  4 `Port_TitleExit*` hooks of R3a kept — **OBSOLETE: title EXIT row removed in `17986d0`**;
  `bonus_layout_3ds.{c,h}` = one `LvLayout` (base → fill → images → pieces),
  photo window `(68,0,264×462)` of the 512×512 table texture = exact 4/7 ratio
  → **whole table, zero distortion**;
  `high_scores_layout_3ds.{c,h}` = one `LvLayout`, the two lists centred by the
  engine (ox 72/32), pow2 256×256 textures + Morton write into `tex.data`
  (the old `C3D_TexInit(240,318)` was silently failing → the whole screen was
  dead on the vanilla path).
- [x] **Presenter integrated once** (`presenter_3ds.c`): all 5 screens go through
  the engine — dex, bonus (branch **before** the split one), title (EXIT row
  **OBSOLETE — removed in `17986d0`**; `titleExitDraw` now
  target-aware at the hinge), field select,
  scores (the OBJ/name-entry pass kept after the `Draw`).
- [x] **R3d pokedex audit** (sub-agent): drawer descriptions were already done
  (GPU `dexRender` round); row portraits fixed — the portrait texture wrote into
  a **linear buffer the GPU never reads** and memcpy'd rows **without the 8×8
  Morton swizzle** → no portrait ever reached the screen; `START:TRANSMISSION`
  + completion medal now parked (`dexParkHeaderSprites`, ids chosen only when
  their attr0 y is the prompt line) — the reference hides them by piece geometry,
  our presenter repaints every OBJ so they leaked over the rows.
- [x] Build **eu DEBUG=1** green: 147 patches / 26 skipped / 0 failures · 78 C
  files / 0 failed · ELF 12M · `.3dsx` 9.8M; engine + 5 layout symbols in the ELF.
- [~] **Eyes pass 2026-11-16 (user drove Azahar, 4 screenshots, eu DEBUG=1
  `build/3ds/pinball.3dsx` 11:03)** — mixed verdict, the lane is **not** fully
  validated:
  - **title ✅ validated** (EXIT row **OBSOLETE — removed in `17986d0`**;
    logo / menu / PRESS START readable, nothing cropped, no black band).
  - **field select ✅ validated** (previous pass).
  - **dex: rows + portraits ✅** (9 rows, portrait per row, no header leak)
    **but the drawer area is EMPTY — the description text never shows** → the
    R3d gap is NOT closed (see the open bug below).
  - **scores: bottom screen ✅** (both stacked lists render, `SCORE` / `HIGH
    SCORE` / `CAUGHT` texts on the bottom screen look correct).
  - **in-game on a bonus board (`field=kyogre`) the presentation is broken**:
    the whole table sits on the **top** screen and the bottom screen is black
    except the score/high-score/caught texts — the reference puts the dimmed
    whole table **on the bottom** with the 240×160 GBA screen above it. The
    **stretched view (`view=2`) was reported good** by the user; the `view=`
    value of the broken screenshot was not recorded (reproduce before fixing).
  - **Options screen ✅ reworked 2026-12-01**: the 6 rows now sit in a
    jvppbport-style box (yellow tab band, orange frame, striped light-grey
    interior, bold white `< value >` labels) at tile lines 21,23,25,27,29,31;
    cursor slots 7..12 unchanged. Options fills both screens 1:1 on a solid
    game-orange backdrop (no edge replication); TITLE keeps its striped fill.
- [~] **Open bugs for the next agent** (all reported by eye, none diagnosed):
  1. **dex drawer text**: renders since 2026-11-17 but wrong (header fragments +
      the same page twice). **Cause found**: the drawer pages are captured through
      `GpuRender_DrawScene(-1, …)`, the legacy path, whose `drawBg` paints world lines
      `[0, y0+h)` with **no top clip** (`gpu_render_3ds.c:247`) — so a band at
      `dstY > 0` bleeds the header over the slots above, and the bottom band
      rendered *last* repaints every slot with the current page. Fix = render
      **bottom-up** (band first, maps restored from `sSaveMap1/2`, then the pages
      from last to first; each render overpaints the previous bleed). The box
      position was always right: canvas `y 80..192`, the reference draws the
      240×112 picture there (`layouts.c:1014`). **Fix in the tree since
      2026-11-19** (committed with the R5 verification round) — **eyes pending
      for the text itself**: an all-UNSEEN save draws no drawer text by design;
      verify on a save with a CAUGHT species.
  2. **bonus board during play**: table on the wrong screen / bottom band missing.
  3. **Options screen**: overlapping text on the bottom canvas — **resolved**
     (art-box rework + full-screen 1:1 fill; see the validation note above).
  4. scores name-entry row wiring never exercised (`PortHighScoreNameEntryRow`
     still unused by the module — `Compute()`'s nameEntry fields read by nobody).
- [ ] **R3 deliverable never started: the bottom-screen side panel** (score /
  minimap, redrawn **1 frame out of 8**). Nothing in `platform/3ds/source/` draws
  it, no `panels` flag in `config_3ds.h`, no minimap exists. The reference is **not**
  jvppbport (its only panel is the options box): it is
  `Refs/pokepinballrsEU/pc/ui.c:1237-1355 DrawPanels` (left = name/Score/Balls/Coins/Mode/Time,
  right = count/Area/species+Hits/portrait/**minimap**), cadence gate `ui.c:1502`
  (`>= 125 ms`) + `pc/hooks.c:938` (`systemFrameCount & 7`), minimap producer
  `pc/video.c:1033-1063`. **Needs a layout decision first** — during play the bottom
  screen is fully taken by band 1 of the table (`VIEW_K`-scaled, ~27.6 px side
  margins), so the panel either shrinks the table view or overlays it, and the
  vanilla-bit-exact default argues against overlaying. **Deferred by the user
  2026-11-15**: finish the eyes validation and the closure of the 5 screens
  first; alternatives considered and rejected for now = overlay in the margins
  / shrink `VIEW_K` / gate on `PORT_VIEW_GBA_PLUS` like `bonusPanelDraw`.
- [x] Repo refactored **English-only** (parallel session): code comments + docs;
  the English reference tree is **`docs/doc_eng/`** — read it instead of the
  French originals.

---

## Session 2026-11-14/15 — lane **R3, 2nd pass: the JVPPBPort layout engine** ✅ (2/5 screens validated)

> Details, GDB methodology and pitfalls paid: **`docs/SESSION-R3-PLAN.md`**.
> Commits: `f690b81` (code of the 4 pieces, not validated) → `4e58023` (engine +
> field select) → `fb2767e` (R3d GPU capture). **`master` = single branch.**

- [x] **Git consolidation** (requested): `eu-integration` ff-merged then
  deleted, 6 worktrees + 7 `hexiel/*` branches deleted, R3c report
  (779 lines) archived outside git in `.hexiel/`.
- [x] **Layout engine ported** (`layout_engine_3ds.{c,h}`): canvas
  **256×448 verbatim** centered (ox 72/32), `pieces` = GBA screen rendered
  offscreen with masked layers then sub-rect blit, `fill` = `GPU_REPEAT`
  tiling, `images` = blit/rect, order `base → fill → tiles → images →
  pieces` = `LayoutBegin`. **One screen = one table transcribed from `layouts.c`.**
- [x] **5 engine fixes, valid for all screens**: UV convention `v = 1 − y/texH`
  (generalized white) · `z` outside `[0,1]` in
  `C2D_DrawRectSolid` (invisible quad, proof by GDB) · `0xAARRGGBB` vs
  `0xAABBGGRR` → `lvArgb` · **`lvBlit` source Y proportional (`× th/ch`)** —
  caused both "frame not filled" AND "photo sliced" · citro2d
  API (offscreen pow2 targets via `TexInitVRAM`+`CreateFromTex`, no
  `C3D_TargetClear`).
- [x] **R3b field select ✅ validated on screen**: pure table from
  `layouts.c:254-382`, thumbnails on the game's **vanilla art**
  (`gFieldSelectMiniFields_Gfx`, cropped 60×105 = exact 4/7 ratio of the frame,
  `y 32..40` label excluded to avoid duplication), `LvImage.fromScreen`.
- [x] **R3d pokédex: capture handed back to the GPU engine** — `dexPixel` (a
  **second** GBA decoder, cause of the black background) removed → `dexRender()`
  **inside** the frame, 6 VRAM targets 256×128, replay kept in the hook.
  **9 rows instead of 5 = "full height" goal reached.**
- [x] **R3d remaining** → resolved in the endgame block above (portraits were
  never uploaded to the GPU; header prompt + medal parked; drawer already done).
- [x] **To port onto the engine** → done in the endgame block above; **validate
  with the eyes still pending**.
- [ ] Azahar captures of the 5 screens + regressions (intro, game, pause),
  `arch/11` R3 ✅. Negative scope: no 60 fps (R6), no mods (R5).

---

## Session 2026-11-14 — lane R2 **part 3: SCREEN modes on the board** ✅ (GBA+ under repair)

> Details + protocol: **`docs/SESSION-R2-PLAN.md` §4B**.
> Commits: `f43fd1b` (board modes) · `d9ed577` (GBA+) · `86f5368`
> ( centering device + cut 24/24 ) — builds EU **137/26/0 · 78/78**,
> US+MOD **177/0/0 · 77/77**.

- [x] **SCREEN line = 4 values** (`view=0..3`, cfg + panel + trainer):
  CURRENT / PIXEL-PERFECT / STRETCHED / GBA+.
- [x] **STRETCHED validated on screen by the user** ("the lanes
  are aligned, stretched mode looks great"):
  `sx = 320/208 ≈ 1,538` in game → the bottom only keeps the columns
  **24..232** = the left decor border + the launch gutter
  (the only 2 trimmable zones of `Refs/img`); **dynamic during the
  launch** (`ballInLaunchChute`/`launcherCharging` → `320/256`, nothing
  trimmed, slider visible); `sy = VIEW_K` shared, black clear.
- [x] **PIXEL-PERFECT**: 1:1 table centered **per screen** (72 top /
  32 bottom) — derived from the lesson below.
- [x] **ARCHITECTURE LESSON (paid, never to redo)**: alignment at the
  hinge is computed in **DEVICE coordinates** — the 2 LCDs being
  centered on the shell, their centers coincide → **center the table
  on each screen** (formula already used by CURRENT:
  `VIEW_TOP_OX`/`VIEW_BOT_OX`); a common `ox=0` shifts the table by 40 px
  on the bottom screen = broken lanes (bug of the 1st version, fixed in
  `86f5368`).
- [~] **GBA+ (value 3): implemented but broken on screen** — A4 patch
  conditional on `gPortCameraNative` (native camera restored), `Fill`
  branch of the 2 bands without `RestageOam` + GBA window stretched 400×240 at
  the top + C2D bonus screen at the bottom (SCORE/HIGH/CAUGHT) — but the render
  **native/Citro2D** assumes screen coordinates that the restored camera
  does not guarantee (duplicated sprites, banner fragments).
  **Retained fix (user verdict): render GBA+ with the emulator PPU
  logic** (`virtuappu_mode1_render_frame`, the real GBA output) then
  present the stretched `sFrame` at the top — the PPU fallback already exists, it
  is just a matter of forcing `gPortNativeGpu = 0` for this mode; the C2D bonus screen
  stays as is.
- [x] **User test**: Options navigable, STRETCHED validated;
  Azahar relaunched on each delivery (`azahar_debug.sh run`).
- [ ] **Remaining**: GBA+ repair (PPU path above) · validation
  of `SESSION-R2-PLAN §4A` items (1/2 filters, gyro on console,
  rumble, showfps) · `arch/11` R2 ✅ + **ff master**.

---

## Session 2026-11-13 — lane R2 **part 2**: code delivered ✅ (validation pending)

> Detailed state + resume protocol: **`docs/SESSION-R2-PLAN.md` §4/§4A**.

- [x] **SCREEN modes** (modeled on TMC `top_view_3ds.c`): `gPortView`
  **0 UPSCALE** (360×240 uniform 1,5× = the old FIT ⇒ **default unchanged**)
  / **1 PIXEL-PERFECT** (240×160 1:1 centered, black bottom) / **2 STRETCHED**
  (400×240 distorted) — panel, `pinball.cfg`, cfg example and docs up to date.
- [x] **Menus on a fixed 2-screen canvas** (§1.2): `mainState == STATE_OPTIONS`
  → forced continuous canvas (old view 2 branch), gate `gPortView != 2`
  removed from the panel; SCREEN no longer applies only to the other scenes.
- [x] **Bugs 3.1 / 3.2 / 3.3 fixed at the root**: panel lowered to tile
  rows 20..23 (**row 19 carries the vanilla frame art** → the
  window stays vanilla-exact), **BOX opaque** rows 20..31 (port tile
  #288 in idx2 = `gOptionsBackground_Pals[2]`), **opaque** glyphs (the
  clear to tile 31 let the backdrop pink show through), and
  `GBA_CONT_DRAW_H = height-8` against `BgCook_Render`'s `H = height + 8`
  which overflowed by one tile and **wrapped onto row 0**
  (root of the "OPTIONS" fragment on the bottom screen).
- [x] **GPU filters**: `C3D_TexSetFilter` **per texture** in
  `BgCook_Render` → only the cooked layers are smoothed (text/sprite
  atlas intact); NET = default unchanged; **LCD grid** = 8×8 alpha tile
  overlay in WRAP REPEAT (2 draws/frame, not 320 rects), native path
  only. No Pica shader (accepted limit).
- [x] **Keys**: **ZL→B, ZR→A**, **C-Stick→D-pad** via the bits
  `KEY_CSTICK_*` already in `hidKeysHeld()` (`hidCstickRead` absent from
  libctru), **touch→A** — `buildKeyInput()` (`platform_3ds.c`).
- [x] **Gyro** (`hidAccelRead` accelerometer ±3 px on `wobX/tiltY`,
  hysteresis, HID service enabled only if ON, default OFF) ·
  **Rumble** (`patches.json` hook → `Port_RumblePattern` on `PlayRumble`,
  mandatory `eu` variant, visual shake at the table frames of
  `pc/input.c`, default OFF) · **showfps** (5th panel row + cfg key +
  citro2d system-font overlay: `fps` + `drops`).
- [x] **Green builds**: EU standard **137/26/0 · 78/78**; EU `DEBUG=1`
  138/26/0; **US+MOD 177/0/0 · 77/77**. The **US regression had been broken
  since part 1** (`gOptionsCursorPositionTable_Default` only exists
  in EU, US table in constant ROM) → writes/restore guarded
  `#ifdef PORT_BASE_EU`: **re-run `BASE=us MOD=... build.sh` after any
  patch touching a decomp symbol**.
- [x] **Docs**: `SESSION-R2-PLAN.md` (§3 bugs, §4 done, §4A resume),
  `arch/11` R2 line, `arch/04` §4 (filters/gyro/overlays), `arch/08`
  update 13/11.
- [~] **Visual validation NOT DONE** — the emulator was busy with the
  user at end of session (instruction: do not launch it):
  A/B captures "options off = vanilla exact" (the board + the other
  scenes; the Options screen is deliberately on canvas), box/text/
  fragment, cursor on 5 rows, filters, gyro on **console**.
  Test knob: `DEBUG=1 build.sh` + `options=1` in
  `sdmc:/3ds/pinball_debug.cfg`.
- [ ] **Closure**: captures, `arch/11` R2 ✅, **commit + ff master**.

---

## Session 2026-11-09 — S2: EU decomp integrated ✅

- [x] **Byte-exact verification**: `make compare` in `Refs/pokepinballrsEU`
  → `pokepinballrs_eu.gba` = `b8b7881e…` = `rom.EU` (848 C fct, texts/tables
  of the 5 languages in source, tools `tools/eu_port/`).
- [x] **Extended B0 pinning**: new `platform/common/port/upstream_eu.lock`
  (commit `29ae6f4c…`, `oracle = "EU"`) + `rom_identity.py` generalized to
  **2 locks** (oracle declared per lock; mismatch = hard error —
  negative test OK) → the `build.sh` hook checks both decomps.
- [x] **Docs**: `arch/07` §0 (M2 replaced, gbarecomp → closed forks),
  `arch/05` §1/§2.3/§5/§6 (double base: US = build 1.0, EU = source of
  truth), `arch/06` §1/§4, `arch/10` (S2 note), `ARCHITECTURE.md` B0.
- Decision: **no RE when the EU source exists** — bank order,
  e-reader, `gSpeciesInfo`, save structs are read instead of probed.
- Not committed: 5 docs + `build.sh` + `rom_identity.py` + `upstream.lock` +
  `upstream_eu.lock` (new). `Refs/` never committed (agbcc copied from
  the US decomp, ignored by the EU `.gitignore`).

---

## Session 2026-11-09 (2) — S3: build on BASE=eu (EU decomp integrated) ✅

- [x] **`BASE` switch** (`build.sh`): **`eu` = DEFAULT**; `us` =
  `MOD=` variant (mandatory, error guard otherwise) + non-regression bench;
  overlays/objects per base (`overlay-$BASE` / `obj-$BASE`) + `-DPORT_BASE_EU`.
- [x] **Dual-tree stack**: `apply_port_patches.py --base us|eu` + 34 edits
  marked `"eu"` in `patches.json` — **26 skips** (19 redirects
  `lang_data` + 7 was-caught 11 c = EU native: `CAUGHT_TEXT_LENGTH 11`,
  `LANG5_…`) + **8 variants** (`main.c`/Port_FrameHook loop + 7 world
  parks), generated by simulator in application order (canonical
  first/last anchoring `\\`, line mapping) self-verified by US replay +
  EU counts → EU **135 applied / 26 skipped / 0 failed**, US **161/0**.
- [x] **EU layout +4**: `sizeof(SaveData)` 0x274→0x278 (u8 `language`) →
  `spriteGroups` **0x2F8→0x2FC** (offsetof probe) → assert in `gba_ram.c`
  under `#ifdef PORT_BASE_EU` + `spritegroup_aliases_eu.ld` (generated
  `gen_spritegroup_aliases.py --base eu`, EU main.h table stale = US annotations
  not renumbered → truth = EU `sym_ewram`).
- [x] **EU `.sav` compatible without code**: `savCopyIsValid` compiles the
  offsets per base (sig @0x268 US / @0x26C EU, identical stride 0x2A0,
  EU save.c = US save.c + `language = LANGUAGE_UNSET`) — diagnosis of the
  2 formats on rejection.
- [x] **`lang_data` neutralized on EU base**: stub `Port_LangDataLoad`,
  pack screen skipped (`main_3ds.c`), romfs packs excluded from the 3dsx.
- [x] **Green builds**: EU **135/26/0 → 78/78 → ELF 11M → 3DSX 9,7M**;
  US regression **161/0 → 77/77 → 8,9M**. EU 3dsx kept at
  `build/3ds/pinball-eu.3dsx`.
- [x] **Runtime verdict (user, 2026-11-09)**: **total success** —
  dex 5 languages correct, portraits/sprites/screens OK, "broken
  translation" bug and species mixup gone **at the root** (native EU base).
  **Alpha → beta.** Some occasional graphical display bugs
  remain (debt `08`).
- [x] **.cia delivered** (`build/3ds/pinball.cia` 4,5 MB — target
  `./platform/tools/build.sh cia`, makerom + `platform/tools/pinball_cia.rsf`,
  gist jakcron format via `Refs/3dbrew`): installable via FBI on N3DS;
  put the EU `.sav` at `/3ds/pinball.sav` on the SD card. Fallback:
  `.3dsx` via Homebrew Menu.
- [ ] **Long-run beta (N3DS)**: log as they come the
  remaining display bugs (debt `08`) and any regressions
  (captures + session notes). The emulator remains the reproduction bench.
- [ ] **Next layer: mods/IPS** (`05` §7, recorded) — D
  (content-based data) = base-agnostic; capacity/code: PLUS validated on
  BOTH bases in R5 (EU dex synthesized EN-everywhere by `gen_mod_dex_eu.py`,
  guard lifted, conventions in `platform/tools/README_mod.md`); remaining
  = visual checks + a future per-language "mod text pack" when a mod
  ships non-EN content.
- [ ] **Lane 60fps** (`04` §6, steps 0-3): measurement on board (existing
  probes), BG cooking by band, ball/camera interpolation
  (prior art `Refs/pokepinballrsEU/pc/video.c`), N3DS/O3DS tiers.

---

## Session 2026-11-09 (4) — lane D: debug build / warp training ✅

- [x] **`DEBUG=1`** (`build.sh`): `-DPORT_DEBUG` macro + stack
  `platform/common/port/patches_debug.json` (dual-tree: `eu`/`us`
  patterns for `src/main.c`, 136 EU edits / 162 US, 0 failed). Hard guard:
  `DEBUG=1` incompatible with `MOD=` (they share the 3rd argument
  of `apply_port_patches.py`).
- [x] **Warp training** (`platform/common/port/trainer.c`, inert without the
  macro): at boot (anchor `main.c` after `InitGame()`, insert `Port_DebugBoot`
  — never `PLATFORM_PC`), reading `sdmc:/3ds/pinball_debug.cfg`
  (`field=` name or 0-7, `mode=none|catch|hatch|evo|travel|jirachi|
  bonus_hole|boss_hole`, `lang=` EU, `seed=`) → sets
  `selectedField`/`tempField`/`isBonusField`/`continueFromSave` (modeled on
  `ApplyRunHeader` from `pc/hooks.c`) + `SetMainGameState(STATE_GAME_MAIN)` =
  skip boot screens. Requests the mode at board-ready (exact condition of
  `PcHook_LoopTop`: `subState==1` + `MAIN_BOARD_STATE_DEFAULT` + main
  fields), port of `StartTrainingMode` (Evolution injects Ralts).
  Missing `.cfg` = return 0 → boot strictly identical to normal.
- [x] **Native debug menu armed**: combo SELECT+↑+R →
  `gMain.modeChangeFlags ^= MODE_CHANGE_DEBUG` (bit x4, never raised by the
  retail), polled by `Port_DebugPoll()` from `Port_FrameHook` — therefore without any
  extra patch. **Root fix along the way**: `gIoMem` (KEYINPUT)
  initialized to `0x03FF` ("nothing pressed") — memset 0 = "all keys
  pressed" on frame 1, the combo armed itself at boot (and the
  "press a key" screens saw a universal ghost hit).
- [x] **SRAM guard**: `gPortSramGuard` (`gba_ram.c`), set at warp;
  **R7 will have to test it before writing the `.sav`** (note placed in `arch/11`
  R7).
- [x] **Trace**: console (`printf`) + `sdmc:/3ds/pinball_debug.log`
  (Azahar does not route the app's stdout — known limit of the repo).
- [x] **Green builds**: `DEBUG=1` EU 78/78 + US 77/77; standard
  build (DEBUG unset) = 135 edits (without the debug stack) and **zero debug symbols in
  the ELF** (`trainer.o` empty, `gPortSramGuard` GC'd; `game_loop.o` disassembly
  identical to HEAD).

---

## Session 2026-11-09 (3) — N3DS beta: diagnostics + `arch/11` roadmap ✅

Field feedback (.cia N3DS) + subagent audits (JVPPBPort, EU `pc/`,
our presentation chain) → **`docs/arch/11-roadmap-beta.md`** (0.5 → 1.0,
lanes R0-R7, milestones 0.6/0.7/0.8/0.9/1.0).

- [x] **HOME crash diagnosed AND fixed**: empty `Platform_Shutdown()` →
  GPU killed with a command list in flight (ref. emerald). Fix: joined PPU
  workers (`virtuappu_mode1_shutdown_workers`, first call in its history) +
  `Platform3DS_Presenter_Exit` (RenderTargetDelete waits for the GPU → TexDelete
  → C2D/C3D) + `GpuRender_Exit` (atlas) + `romfsExit`. Green builds, cia
  regenerated — **to re-test on console**.
- [x] **N3DS boost of the .cia**: RSF `CpuSpeed 804MHz` + `EnableL2Cache` +
  `CanAccessCore2` (ignored by O3DS).
- [x] **"Grid pattern" diagnosed**: H1 strong = quad seams per tile at
  fractional scale (k=240/232, UV without inset); H2 = quad budget.
  Root fix = **R1 BG cooking by band** (convergence of the 2 refs:
  compose the layers, never sample per tile). H2 to be settled in
  1 min on console (`gPortGpuDrops`).
- [x] **Reference evaluations** recorded in `11` §2: JVPPBPort
  (PC/Android port — full table hook kit, options built into the
  Options screen, pokédex capture/relayout, bonus = GBA+attenuated table); EU `pc/`
  (scanline without tile-objects, positions-only interp + cut thresholds,
  flat options, menu with the game's art).
- [x] **Next lane = R1 — ✅ shipped** (per-band BG cooking, `bg_cook_3ds.c/h`);
  R4 (Sapphire) ✅ shipped too → milestone **0.6**.

---

## Session 2026-11-02 — Step 1 + ROOT of the post-game corruption ✅

- [x] **Step 1a — `.sav` validation** (`loadUserSav()`, `main_3ds.c`):
  signature `POKEPINAGB` @`0x268` + checksum folding to `0xFFFF` (`save.c`
  mirror), on both copies (stride `0x2A0`); clean refusal = log + SRAM
  zeroed + normal boot; EU `.sav` identified (signature @`0x26C`).
  Verified off-target AND in emulator (US injected bit-exact; EU rejected).
- [x] **Post-game corruption FIXED (root found)**: the board
  split (`port_BoardSplit_Set(1)` at Ruby/Sapphire init) was never
  disabled off-board → the next menu screens (high score especially)
  write their tilemap into VRAM `0x0000` = area diverted by
  `port_BoardSplit_RouteVram` → swallowed in the split's store, presenter
  in 2 bands on stale board maps = garbage as soon as displayed.
  Fix in `board_split.c`: split active only in
  `STATE_GAME_MAIN`/`STATE_GAME_IDLE`. Verified: full attract
  cycle (intro/title/demo/high score) + re-entries = all clean. **Neither packs
  nor `.sav` at fault** (the plan said "pre-existing screen bug").
- [~] **Control games after the fix**: A (EN + US `.sav`) started
  (menus + Ruby board clean; `mainState=02` = player mode — the remark
  "board init → demo mode" is NOT reproduced on the game state).
  Blocked: input B (launch/roulette) not received at
  `BOARD_INTRO_SUBSTATE_WAIT_FOR_LAUNCH` while A/START pass —
  next lead: `gMain.buttonConfigs` (the `.sav` drives
  `SetButtonConfigInputs(buttonConfigType)`) vs `JOY_HELD` mask.
  B (FR without `.sav`) not done.
- [~] **Step 2 (species mixup) — 2 source causes fixed 2026-11-02
  (night)**:
  1. **Bad extraction (root of the original mixup)**:
     `extract_lang_packs.py` was building `gSpeciesInfo.bin` by reading the
     US offsets **in the EU ROM** (non-matching bytes) →
     `catchIndex`/`eggIndex`/`evolutionTarget`/`speciesIdRS` garbage →
     OOB sprites (`gCatchSpriteGfxPtrs[garbage/5]`,
     `gMonHatchSpriteGroupGfx[garbage/6]`), biased selection (works
     because `evolutionTarget` u8 never negative), wrong cries. Fix:
     record = **USA** ROM (sha1 verified) + name = the EU slot of the language.
     Host validated: 5 packs, `bad_rest=0 bad_name=0`; GDB runtime:
     `gLangSpeciesInfo` = ARCKO/MASSKO + US heads.
  2. **`save_and_restore_game.c` without redirect** (insert 112): the FX
     dispatcher (`FX_MON_SELECTION_NAME`/`FX_MON_WAS_CAUGHT_CUTSCENE`)
     re-stamped the letters from the embedded US table while
     `main_board_to_be_split.c` was stamping from the FR pack.
  3. **UNIQUE ROOT (2026-11-09, gdb captures on fill/restore)**:
     `sizeof(struct PokemonSpecies)` = **22 under GCC15** (align 2) whereas
     the tables (US 205×24 = 0x1338 measured, EU pack 24 o) are
     aligned 4 o by agbcc → **all `gSpeciesInfo[i]` were reading at
     stride 22 = offset 2×i**. Unified symptoms: `eggIndex` garbage
     (169 → `gMonHatchSpriteGroupGfx/Pals[OOB]` → dead pointer → slot13
     zeroed = **black frame**), `catchIndex` garbage (→ `0x8007F54`
     unmapped = **SIGSEGV in `LoadCatchSpriteGraphics` (restore)**),
     name read straddling another entry (cs=145 → name read from entry 133 =
     "VACILYS" on screen) whereas the portrait indexes `cs` directly →
     **portrait/name/sprite inconsistent**. Fix: `aligned(4)` on the
     struct (types.h insert, OamDataSimple/ReplayInputFrame layer) —
     stride 24 verified in the ELF (`24×cs`, +17/+18). Vanilla 161/0,
     MOD 175/0. **On-screen validated 2026-11-09 (user success)**: no more
     sprite/name/portrait mixup, black frame gone, no more restore crash.
     - SEQUENCE (method): Azahar gdb captures (`target remote :34567`,
       breakpoints = OK, offline byte dumps → arithmetic resolution of
       the OOB arrays → isolated element = struct stride) — see HANDOFF.
     - **The "?" portraits are VANILLA** (not a regression): the only
       path drawing the "?" = `PORTRAIT_STATE_EVO_PREVIEW` +
       `pokedexFlags == SPECIES_DEX_UNSEEN` (portrait_gfx index 205) —
       before the fix, garbage `evolutionTarget` masked the real flags.
  - Suspects **ruled out by code + data reading**: full-dex `.sav`
    weights benign (`gCommonAndEggWeights=[10,10,15,15,2,0]`, flags 4 →
    weight 2, no div-by-0; `gEggLocations[...][25]` = PICHU =
    legitimate rare slot); `gSpeciesInfo` = exactly 205 (stack buffer);
    FR names 100 % A-Z (lookup `c-'A'` safe); pick→load sprites order
    correct (sequential substates); restore = post-copy snapshot.
  - Still to confirm **in normal play** (no protocol): name/sprite/portrait
    coherence on Ruby FR; the was-caught banner text
    ("CLTCH!!Q" seen at 02:57, before insert 112); note: the attract
    loop (demo) plays on the SAME board with the same FR pipeline —
    do not confuse demo entity and player entity.
- [x] **Sprite/portrait mixup — 2 shared VRAM mechanisms corrected
  (2026-11-02, night, `patches.json` 113-114)**:
  1. **Catch entity == portraits**: `CATCH_MON_ENTITY_TILES` =
     `PORTRAIT0_TILES` = tile 101 (US macros identical!) — region
     101-136 belongs to the last loader; the entity is (re)loaded only
     by the gated DMA `revealFrameId>2` / exact flash frames
     (20/24/200) / `randomSpriteVariantSeed==5` → missed gate = the entity
     displays **stale** content (attract demo entity/portrait:
     Pichu, Torchic…). Fix: palette+tiles DMA **as soon as** the group is
     activated (`PlayCatchMonAppearsAnimation`).
  2. **Name letters == FX_BASE**: `MON_NAME_TEXT_CHAR(0)` =
     `FX_BASE` = `TILE_INDEX(1,6,0)` (tiles 704+) — scratchpad shared
     with the **mode banner** art (re-DMA per frame,
     `all_board_banners.c:175`), burst (8-10 KB), absorb, puff → the
     unique stamp of `InitWasCaughtBanner` overwritten between frames ("
     CLTCH!!Q", persistent "Vacilys" at the next hatch = tiles from the
     previous banner). Fix: re-stamp the 20 letters **every
     frame** in `AnimateWasCaughtBanner`.
  - Code reads verified: DMA port = immediate memcpy (order OK);
    walker hatch = re-DMA per frame (already robust); `gEggLocations[25]`
    = PICHU (legitimate rare slot); full-dex weights benign.
- [!] **agbcc/GCC15 layout divergence found (not corrected)**:
  `struct ReplayInputFrame` (3×u8) = stride **4** in the data
  (`replay_input_*.bin` = 3600 frames × 4, pad bytes at 0) but **3**
  compiled → the demo replay reads shifted/garbage inputs. Same
  family as `OamDataSimple` (`types.h`) → fix = `aligned(4)` via
  `patches.json`. Also: stray blocks on the FIELD_SELECT
  thumbnails (+ black Sapphire thumbnail) and white seams at the junction of the
  board bands — separate bugs to compare against the refs.
- [x] **Lead ruled out**: `sizeof(struct PinballGame)` = `0x1410` =
  correct (`game_state_*.bin` = 0x1410 useful + 20 o zero padding) — the
  plan's "sizeof vs SRAM window `0x544`" lead is ruled out.
- [x] **"EST ATTRAP" ROOT (2026-11-04, night)**: `build.sh:assemble_data`
  assembled `data/*.s` from the **DECOMP (read-only)** — the DATA
  patches (patches.json → `data/rom_2.s`) were **silently
  ignored** (sprite set 11 never reached the binary, count=10
  verified in-ELF). Fix: `assemble_data` prefers `overlay/data/*.s` when
  it exists. Verified: **count=11 in-ELF**. Lesson: a patch applied to
  the overlay but not consumed by the build = silent patch — check the
  binary, not the patcher.
- [~] **Remaining suspect (if the 11th slot is still missing)**: OAM budget of
  the A4 restage (239 candidates > 128 slots, ejection at end of index — the
  sprites added at the end of a group are skipped). The v3 observer exposes
  now `gPortOamBandCount` (oa0/oa1) + the active flags of the
  name/caught/entity groups → data during 1 catch + 1 hatch.
- Note Step 4: `Refs/board-sprites-fr-ref/` = **official EU ROM**
  (user confirmed) — free extraction.
- [x] **Step 3 — M4 audit tool** (`platform/tools/audit_lang_banks.py`,
  2026-11-04): ALL full-size EU copies per asset (end of the `both`
  decoy) → **37 banks ×5 detected** (slot_options stride
  0x12000, HUD 0x420, travel 0x25E0, board_action 0x2420, bonus_clear
  0x2020, spheal_results 0x800; the `*_filler` ×5 = the
  language segment boundaries); `us_only` = 28 confirmed; **102 candidate string
  banks** (graphic noise to filter). Output:
  `build/lang_banks_audit.json`.
- [x] **Step 4 — 1st wave integrated (packs 30 → 33 files, build 120/0)**:
  1. **End-of-ball recap** (`gBonusSummaryTextTemplates`, rom_2.s
     0x6B0128): EU = 5 sections ×0x1A4 @0x94BFFC, order **decoded as direct
     EN,FR,IT,DE,ES** (IT before DE — "order by bank" rule still!).
     Redirect + 3D buffer s8[7][3][20]. Verified at runtime (FR loaded).
  2. **was-caught phrase** (`gCaughtTextChars`): **EU design DECODED from the code
     (thumb @0x25D44, M3 lift targeted at literals)**: the EU stamp reads
     **11 s16** per language (`cmp #10/ble`) from the section start,
     mapping **`c-'A'`×64 over the 84-entry font**, sections sharing
     their padding. FR = **"EST ATTRAPE" (11)** — the 1st extraction (13,
     separator spaces included) displayed "EST ATTRA" over 10 slots.
     Coordinated integration corrected to 11: redirect s16[11] + 4 stamp
     loops + 3 positioning loops + sprite set rom_2.s 10→11.
     The accents category = ASCII codes reused 0x75+ → entries
     52-83 of the font (the ES 'u' = '!'/'¡' — entry 52 rendered
     visually: two vertical bars).
  3. **EU board font** (`gAlphabetTilesGfx`): 84 entries = 52 US +
     **32 appended accents = the special FR/ES category** (user intuition
     confirmed by measurement). Shared by the 5 packs.
  - **EU text encoding convention** (documented): ASCII game where
    `^` (0x5E) = é, `_` (0x5F) = space (special-case code), `u` (0x75) =
    ¡ (ES) — accents go through the font mapping, not through codes
    >127.
- [x] **Wave 2 `catch_mode_banner` integrated (2026-11-08)**: 5 EU copies
  @0x78EF6C+k×0x4420, order **decoded by tile rendering** (k0 EN ≡ US, k1 FR
  "MODE CAPTURE", k2 DE, k3 IT, k4 ES = LANGS identity) — no more "order to
  validate on screen"; single EU palette 0x7A440C = bit-exact US. On-screen
  rendering to be done by the user (starting Catch 'Em mode).
- [~] **Next waves (detected by the audit, not integrated)**:
  slot_options ×5 (0x12000), HUD ×5, travel ×5, board_action ×4,
  bonus_clear ×5/×15, spheal_results ×4; sorting of the 102 string banks.

---

## Session 2026-11-01/02 — language packs (B2b) + language screen + EU audit ✅
(detail: `docs/HANDOFF.md` §1-2 · resume plan: `docs/arch/10`)

- [x] **B2b `lang_data`**: buffers (19) + pack loader (romfs, atomic
  pack, bit-exact embedded US fallback) + redirection by macros
  (`lang_data_redirect.h`, 17 `patches.json` inserts). `EN` = no pack.
- [x] **Language screen** (citro2d, at every boot, cursor = system
  language) + circle pad (game + screen). Packs embedded `3dsxtool --romfs`.
- [x] **Extraction fixes**: real order of the titlescreen sprites
  `[de,en,fr,it,es]` (`lang_order`), `realign_menu_words()` (US OAM grid),
  `--verify` safeguard (CRC) + glyph sheet.
- [x] **`gSpeciesInfo.name`** (board names) extracted + integrated (packs =
  30 files) — but species mixing at hatch to diagnose.
- [x] **`.sav` loader** (`sdmc:/3ds/pinball.sav`, validated by the game) —
  the "full dex" hack removed on request.
- [x] **EU audit**: +8,4 MB of unpackaged layers (art per banks of
  5 languages, strings, tables) — lesson: `both` ≠ untranslated.
- [ ] **Step 1** (`arch/10`): `.sav` format validation in the
  loader + 2 control games (EN with `.sav` / FR without `.sav`) →
  isolates the **post-game corruption** (open bug).
- [ ] **Step 2**: diagnose the **species mixing** at hatch/catch
  (Pichu sprite / Raichu name / Stalgimin portrait).
- [ ] **Step 3**: "banks per language" audit tool (M4) → full
  inventory (art + strings + tables, order by bank).
- [ ] **Step 4**: extraction + integration per screen (game modes + end
  of ball first, then board, high score, options).
- [ ] **Step 5**: docs (`07` `both` lesson, `README_lang_packs` coverage matrix,
  `PIEGES.md`: 0x544 game state / US-EU `.sav` / `both`).

---

## Session 2026-10-30/31 — PLUS campaign (F1-F3a) + board evaluation ✅
(detail: `docs/HANDOFF.md` §1-2 · arch/01 D14 · arch/03 §6 · arch/04 §6 · arch/05 §5-6)

- [x] **F1 identity + pipeline**: `upstream.lock` (pinned decomp + built
  ROM == oracle, `build.sh` hook), `rom_identity.py` (strict loader),
  `rom_profiles [mod.*]` (base/patch/output SHA-1 + **declared verdicts**),
  `apply_rom_patch.py` (IPS+BPS, cache `build/rom-patches/`, source and patch
  never rewritten), `classify_ips.py` (metrics auditor). Discovery:
  the "class C" of PLUS was a **false positive** (rebuild: 91,8 % of
  chunks found moved) → the class is **declared**, never measured:
  PLUS = **B**, DX = **C** (declared "full code rewrite" fork).
- [x] **F2 PLUS data pack**: `extract_mod_packs.py` + `plus_regions.toml`
  (sha1 gates + boundaries revalidated by anchors) → dex_extra 44 species
  (`0x900A20`, US format 0x23C) + 255×768 portraits (`0x550E40`, 45 new)
  + recipes `mods/plus_v1_1_6/recipes/` + asset coverage **98,2 %**.
- [x] **F3a dex capacity**: `MOD=plus_v1_1_6 ./platform/tools/build.sh all`
  (`patches_mod_plus.json` 14 edits, `gen_mod_rom1.py`, `-DPORT_MOD_PLUS`)
  → dex 205→249, **108 patches/0** mod, **94/0** vanilla bit-exact, pack
  bit-exact in the ELF, Azahar boot OK.
- [x] **Bug found & fixed**: 5 loops `saveData.pokedexFlags[i<NUM_SPECIES]`
  = SaveData struct overflow in mod (save corruption) → bounded to
  `NUM_SPECIES_SAVE`. Paid invariant: **struct Main locked** (alias
  `spriteGroups@0x2F8`) → dex save anchored at 205, vanilla↔mod saves compatible.
- [x] **Board evaluation (D14)**: split = logical(wall)/game/
  presentation sandwich, orthogonal to the board — but the 94 logical patches live in
  the wall → running patched ROMs (R0) **ruled out for the boards**;
  100 % pure-code display ruled out → retained: **GBA contract + native GPU +
  targeted decompilation (R1)**. Discovery: **6 bonus boards already compiled
  in the wall** (spheal/kecleon/dusclops + legends). 60 FPS path costed
  (baking static BGs = the 30→60 lever).

**Active lanes (user order: boards on two screens first):**

- [ ] **B1 — vanilla boards on split**: L3 field select → expose
  spheal/kecleon/dusclops (`*_process3` already compiled, data present) →
  groudon/kyogre/rayquaza legend scenes → **Q6** (BG3 rewritten per frame
  on Spheal/Kyogre = the hard case of the split). Zero mod, zero RE.
- [ ] **B2 — 60 FPS perf**: `gPortPerf*` probes (16,7 ms budget) →
  bake static BGs by band (VRAM versioned, `04` §6) → re-evaluate
  presentation at every sim tick (59,73 Hz already in place).
- [ ] **B3 — PLUS boards**: anatomy of the patched ROM (non-LZ art to identify,
  dispatch + new `*_process3`) → **targeted decompilation** (R1) → port
  as patches on the wall (the split falls away by itself).
- [ ] Side quests (non-blocking): glitched dex numbers (`PrintSelectedMonDexNum`
  /`PrintDexNumbersFromListPosition` = rewritten by PLUS, k-mer coverage
  21 %/9 % → port + F3b portraits); P1 save persistence + P2 `craft_sav`
  (inject `roms/(USA).sav` = dex tester); F2.3 (13 modified assets);
  N1 shop bar.
- [ ] Watch: parks family (HANDOFF §6), wipe (`watch &sOrig3`
  silent), sapphire (inverted gates + FX 44-47).

## Session 2026-10-29 (2) — board lancers ✅ (detail: `docs/HANDOFF.md` §2)

User validation: "The blinks work! Pikachu loads normally,
terrain frame in the right place, capture works! It's a success!"
— 94 patches / 0 failures.

- [x] **L1 "alpha sprite" launcher CLOSED**: cut at x=240 = legit GBA
  (OAM X identical oracle/port); real root = **shared palette
  slot 11** (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`) + 2 patches
  `YV<170 → TRUE` disguised as culling → restored. ~1 s glitch during
  flight = pure GBA (oracle identical, visible for us because
  2 screens) → **accepted by the user**.
- [x] **Capture grid**: culling threshold `baseY >= 200` (GBA screen
  160 px) in world coords → `>= 448` on **13 sites** (portrait/catch×2/
  launcher) — the cases (world Y 292-333) were parked at 600.
- [x] **Board blinks**: `build.sh` data assembled with the **unpatched**
  decomp include → dead ring macro `0x6008xxx`; fix: overlay includes +
  `__ASSEMBLER__` guards (3 overlays) + macro without C
  suffixes (GAS) — **149 keys `0x0602xxxx` in `rom_2.o`** (proof).
- [x] **Pikachu gauge**: GBA park `baseY=180` (OAM y=164 ≥ 160 = hidden)
  missed by the A4 sweep → reset `180 → 600`; `parks_audit` widened
  `{160,164,168,180,184,200,244}`.
- [x] **Tooling**: `b3_compare.py` sFrame = pointer to dereference;
  lightweight GDB watch recipes (never watch on fields that oscillate at
  every frame).

- [ ] **N1. Shop UI bar (evo shop) stuck on the bottom screen** — remains
  until a "clean" event (catch'em) → side quest (lanes B1-B3
  first, block 2026-10-30/31); scene to be reproduced by
  the user.
- [ ] **L2 remaining Y placements**: family of unconverted parks (list
  HANDOFF §6) under watch via widened parks_audit.
- Part B IPS/data/mods → **block 2026-10-30/31** above (F1-F3a
  delivered, lanes B1-B3).

---

## Session 2026-10-29 — visual stabilization ✅ (detail: `docs/HANDOFF.md` §2)

User verdict: "Almost everything is fixed, the board displays well and
the game is playable, no more ghosts, massive evolution" — steady 30 FPS,
capture `session_finale_2026-10-29.png`.

- [x] **BG noise**: root = non-GBA `flipH`/`flipV` in `board_split.c` → real GBA flips (proof: `check_board_data.py`)
- [x] **FPS 30→20**: `ApplyBg1Art` O(dirty×cells)×4 fills → inverted O(cells)
- [x] **Missing sprites** (launcher/boxer/linoone): `cameraYViewport` gates of `ruby_process3_entities.c` (+ saphir ×7 incl. inverted shapes) opened
- [x] **Catch softlock + missing cases**: freeze `cameraYViewport=80` removed (banner scroll + >138 threshold blocked) — positions verified independent of YV
- [x] **Ghosts (mode FX in template position)**: force-TRUE A4 removed → original GBA semantics + culling opened (process0 ×14, indicators ×81 `hudSpriteBaseY`, edge/launcher)
- [x] **VRAM wipe smashing BSS** (`sOrig3` zeroed): `gba_ResolveCopyDest(addr,size)` — routed only if it fits in the zone
- [x] **Pool hardening**: 1023 / transparent slot 0 / OOM sentinel / re-capture by zone + `ZoneMapsPristine` invariant (2-field binaries)
- [x] **Permanent tools**: `platform/tools/gdb/{dump_board,check_board_data,obj_state,parks_audit,dma_obj_watch}`; 82 patches / 0 failures

- [x] **L1. "Alpha sprite" launcher CLOSED** (session 2): x=240 = legit GBA; root = slot 11 palette + `YV<170` gates restored
- [ ] **L2. Element/animation placements**: some at top instead of bottom (world Y / straddle 232)
- [ ] **L3. Field select: missing elements** — non-split scene, never investigated
- [x] **L4. FX_BASE trails**: **moot — no more trails** (user observation, session 2); inter-field DMA mix watched via the same tool on regression
- [ ] **L5. Validations**: end-of-ball cycle without silent `sOrig3` (watch) / `RECAP=0`; saphir (gates + FX 44-47)
- [ ] Then plan continuation: straddle 232 → blend R4 → HUD A7 → view_policy/xBRZ → sound

---

## Track 2(a) — Azahar crash (`PC = 0`) ✅ CLOSED

Three cascading bugs, all found and corrected (detail `docs/HANDOFF.md`):
1. `MPlayJumpTableCopy` no-op → table of 36 pointers never filled (`blx` to 0). Fix: real copy + 16 `ply_*` stubs.
2. `NUM_MUSIC_PLAYERS` cast the symbol name (0xD000) → out-of-bounds loop; `SetSramFastFunc` executed zeros. Fix: `platform/tools/m4a_params.ld` (absolute symbols) + 4 SRAM patches (9 patches total).
3. setjmp/longjmp relay round-trip: the game's suspended context overwritten between two frames → `pop {r4,pc}` reads 0. Fix: rework of `game_loop.c` — `Port_FrameHook` does presentation/clock/interrupts **inline**, normal return into the game (no stack suspension).

- [x] 5. Validation: Azahar = **0 exception, 0 unmapped** (re-checked after A1)

## Phase A — PPU foundation (M1 → M2)

- [x] **A1. Vendorize `virtuappu.c` + linked PPU in the ELF**
  - `platform/common/ppu/src/virtuappu.c` (verbatim copy from the TMC)
  - `build.sh`: `-I ppu/include` added to the 3DS target compilation
  - `virtuappu.h`: console sizes **unconditional** (TMC divergence documented — no PC backend, avoids a different enum depending on per-TU flags)
  - `--gc-sections` root: `Platform_Init()` calls `virtuappu_reset()` + `virtuappu_mode1_bind_gba_memory({gIoMem,gVram,gBgPltt,gObjPltt,gOamMem})`
  - ✅ `virtuappu_reset` + `virtuappu_mode1_bind_gba_memory` in the ELF; bss 682 712 → 1 036 016 o (console buffers: frame_buffer 150 KB + vram 96 KB)
  - ⚠️ Note: the **render** sections (`virtuappu_mode1_render_frame`…) are rooted only at A3 (first call from `Platform_PresentFrame`) — `--gc-sections` discards what is not called
  - ✅ Azahar post-A1: 0 exception (10 s)
- [x] **A2. Parameterize the PPU height** ✅ (see journal)
  - `-DMODE1_GBA_HEIGHT=232` (build.sh PPU **and** 3DS target blocks — inter-TU consistency) = `set_frame_geometry` ceiling; actual height = runtime `virtuappu_registers.frame_height` (232 band 0 / 216 band 1 at A4)
  - `io_snapshots` was **already static** (19 952 o .bss at 232 — the plan was wrong); `render_frame`'s **7 stack arrays** (5 104 o) made static (TMC divergence documented in the code)
  - `mode1_obj_y_wrap_threshold()` = `max(frame_height,160)` → **232** with frame_height 232 ✅ desired band 1 behavior
  - Audits: `mode1_pre_line_source_for_output` (ceiling 160) useless — no HDMA; NATIVE usages in `render_affine_obj_overlay` = separate function (gc-sections) off the path
  - ✅ verified via `nm -S` object (io_snapshots 0x4DF0=19952) + preprocessor; Azahar 0 exception
- [x] **A3. First render** ✅: render wired into `Platform_PresentFrame()`, intro displayed **upright and with correct colors** (LCD rotation corrected), then **0 pixel diff vs mGBA** (B3: field-select + title)
- [x] **A4. 2 bands** (232 + 216) + geometry — **operational** (split restaged in the native frame, `RestageOam` 2 phases: sign-extension `yOffset` + dynamic cap 2026-10-28; straddle seam remains)
- [ ] **A5. Background — static atlas per band** (decision Q1): `gen_board_atlas.py` (598 + 493 tiles), host test `test_board_atlas.c`, index rebuilt before each render
- [ ] **A6. Sprites — 2 OAM buffers, world Y rebuilt, WITHOUT patch** (decision Q2): `world Y = oamSimple->yOffset + group->baseY` (s16), pruning per band (41/36 out of 128), duplication straddling 232, stencil hidden per band, host test `test_oam_band.c`
- [ ] **A7. HUD — 3 modes** (decision Q3): separate BG0-only 240×160 render + C2D overlay, policy in `view_policy.c`

## Phase B — Oracle (partially done)

- [x] **B1. `gbarecomp_oracle` tool built and validated** (ref `Refs/gbarecomp/`, PolyForm NC license = external tool, no vendored code)
  - static libmgba 0.10.5 (without PNG/ELF/ZIP/LZMA/LUA), `arm-recomp-core` submodule initialized, `-DGBARECOMP_BUILD_ORACLE=ON` + `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` + `-DCMAKE_CXX_STANDARD_LIBRARIES=-lz` (CMake 4 + Linux branch missing)
  - USA ROM + **real BIOS** (`~/.config/retroarch/system/gba_bios.bin`, SHA-1 `300c20df…` conform) → LLE boot; screenshot frame 600 = title screen ✓
  - JSON TCP protocol `127.0.0.1:19843` (`emu_step_frames`, `emu_screenshot` RGB888, `read_emu_*`, `emu_set_keys`, `emu_vblank_count`); probe `/tmp/opencode/oracle_probe.py`
- [x] **B2. `docs/PIEGES.md`**: applicable pitfalls (video capture phase, VBlank sync, open-bus, mid-scanline, mosaic, "OFF = byte-to-byte", fail closed, seam-free, authenticated world Y) + justified exclusions (cycles/waitstates/HALT — native frame-cadenced port) + license + build recipe
- [ ] **B3. Phase-aligned diff harness** (our side): IRQ VBlank sync + reconstruction of written PPU registers → replay 74/83 → 83/83 (`diff_video_nba.py` methodology)

## Phase PERF — 60 Hz logic (validated 2026-10-27)

Context: at 20 FPS the game also slows down — 1 loop = 1 tick = 1 VBlankIntrWait (same TMC observation on New3DS: 50 ms render = game at 1/3). Levers taken from the subagents `Refs/zelda-tmc-3ds`:

- [~] **P1. `-O3 -flto` on the PPU** (TMC parity `CMakeLists.txt:130-150`) — done, plus global `-O3` (CFLAGS) — net gain unproven (see profile), kept in parity
- [x] **P1b. Instrumentation**: `gPortPerf{Frame,Render,Blit}Us` (120-frame averages, `svcGetSystemTick`) — GDB probe; profile: frame 58,5 ms / render 14,3 / blit 23,5 / logic+vsync ~20
- [x] **P3 (APPROVED, done). Frame pacer frameskip** ✅ — `platform/common/port/frame_pacer.{c,h}` (TMC model `old3ds_frame_pacer.c`, debt/clamp 4 periods/max 3 skips/compensatory sleep, GBA period 16,7427 ms), wired: `port_WaitForNextFrame` (boundary = BeginTick + skip without vsync), `Port_FrameHook` (present+counter if `Platform_ShouldPresentFrame()`), host test **OK** (`platform/tests/test_frame_pacer.c`). **Measurement: 344 ticks/6,3 s ≈ 59,3 Hz of simulation with only ~18,6 FPS presented (1 present / 3 ticks)** — game at full speed even though rendering is slow
- [x] **P2. Multi-thread rasterizer** ✅: `-DTMC_3DS` in both `build.sh` blocks (with libctru includes in the PPU block — `mode1.c` includes `<3ds.h>`) activates the branch already present in our copy (8-line chunks, 2 workers, atomic dispatch) — `Platform3DS_IsNew3DS()` / `Platform3DS_CanUseCore1()` provided by `platform_3ds.c` (`APT_CheckNew3DS` + `APT_SetAppCpuTimeLimit` quota candidates {80,70,50,30}, failure = single-thread). **Measured: `render_us` 14 268 → 7 932 → 4 157 µs (×3,4)**, ~29 FPS presented (vs 18,6), sim 58-59 Hz intact, 0 exception
- [x] **P3. Frame pacer frameskip** (TMC model `old3ds_frame_pacer.c:92-160`) — done, cf. P3 above
- [x] **P4. Missing sprites + remaining glitches** ✅ **(2026-10-27, root cause corrected)** — user symptoms (ball = pictogram, launcher absent): **`struct OamDataSimple` was 6 o under GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A instead of **0xB8** → the asm tables `spriteGroupAddrs` (no literal 0xB8 in `data/rom_2.s`) read in the middle of neighbouring groups = a "mix" of sprites. Fix: 10th patch (`patches.json` → `include/types.h`) `__attribute__((aligned(4)))` on `OamDataSimple` (reproduces the agbcc pad) + **4 `_Static_assert`** in `gba_ram.c` (8 o / `oam@0x08` / 0xB8 / `spriteGroups@0x2F8`) which fail the build if a GCC upgrade re-nails the layout. Validated by the user: **"95 % of rendering correct, nothing glitched anymore, everything missing has appeared"**.
  - [ ] **P4 remainder**: during the *ball save*, the ball passes **behind the frame** → layer priority problem (OBJ vs BG / window) at that exact point — to be handled with A4/A7 (layer order).
- [ ] **P5. Distribution of elements across the 2 screens + code touch-up** (logo title at top / press-start+menu at bottom, HUD 3 modes — **Phase C done**, foundations ready)

Short measurements: FPS = Azahar status bar ("App: N FPS") on `azahar_debug.sh shot`.

## Phase C — 2-screen presentation (Citro2D) ✅ 2026-10-27

- [x] `platform/3ds/source/presenter_3ds.c` rewritten: `C3D_Init` + `C2D_Init(128)` + `C2D_Prepare`, **`C2D_CreateScreenTarget`** targets (top/bottom — landscape coordinates handled by the tilted citro2d projection), `C3D_TexInitVRAM` texture **512×256** RGBA8 + 240×160 sub-texture (TMC formula `top=1…`), `C3D_SyncDisplayTransfer(GX_BUFFER_DIM(512,256))` transfer **inside** the frame (`C3D_FrameBegin(C3D_FRAME_SYNCDRAW)` → `C3D_FrameEnd(GX_CMDLIST_FLUSH)`), **3-stage TEV ABGR** (`configureAbgrTexEnv`, copied from TMC), CPU cache `svcStoreProcessDataCache(CUR_PROCESS_HANDLE,…)` before the GPU DMA.
- [x] **Bottom screen = mirror of the board** (user choice — replaced by the HUD in A7/D8). Fallback kept: if GPU init fails → old CPU blit (`PHASE_C` message on stdout, never a silent black screen).
- [x] `platform/tools/build.sh` (`link_elf`): `-lcitro2d -lcitro3d` before `-lctru` (devkitPro citro2d 1.7.0 / citro3d 1.7.1, headers in `libctru/include` with `citro2d.h`/`tex3ds.h`).
- [x] **Pitfall paid**: `sFrame` in `.bss` (codebin at 0x0091B200) → **every** GX transfer failed (`Unknown virtual address @ …`, Azahar `gpu.cpp VirtualToPhysicalAddress`) → empty texture → **both screens black**. Fix: `linearMemAlign(…,128)` (linear heap = the only one GX knows how to translate — same choice as TMC `linearMemAlign`).
- [x] Measurements: `blit_us` **23 500 → 7 866-12 858 µs** (the rest is mostly GPU/vsync wait), `render_us` 4 106-4 137 (P2 intact), `frame_us=33441` = **locked 30 FPS** cadence (vs 20-31 before = non-regression; the lock at 2 variances of vsync is to investigate with P5).
- [x] Validated on Azahar (shots `phase_c_01→03`): both screens render, text upright ("SAVER"), colors correct (TEV OK), 0 GX errors, 30 FPS.

## Next phases (plan reminder)
- ~~**C**: 3DS presentation (citro2d, 2 512×256 textures, TEV ABGR)~~ — **✅ done (section above)**
- **D**: 2-pass sharp-bilinear zoom (decision Q5)
- **E**: camera/scroll/HUD/registers (§4.2 of the PLAN)
- **F**: gyro, packaging, audio (delivered 2026-11-28 via NDSP native-rate chain — previously listed as agbplay_core)

## In parallel / deferred

- [ ] Update `docs/HANDOFF.md` (session journal) at end of session
- [~] To-dos kept up to date in `docs/TODO.md` at every step
- [!] Q4 default scale (FIT/PIXEL_1X/XBRZ2_CROP) — when the render is visible
- [!] Q6 bonus boards (Spheal/Kyogre rewrite BG3 per frame) — after Ruby/Sapphire

---

## Journal

| Time | Event |
|---|---|
| resume | Session renamed; PC=0 crash diagnosed in 3 bugs (audio jump table, absolute m4a symbols, setjmp/longjmp relay) and corrected — Azahar 0 exception |
| — | Plan mode: PRATIQUES.md integrated, 6 subagents (3dbrew, TMC, sprites, BG/scroll, PPU), 3 user decisions (Q1 atlas / Q2 zero patch / Q3 3 HUD modes / Q5 sharp-bilinear), plan written |
| 07:26 | **A1 done**: virtuappu.c vendorized, console sizes unconditional, gc-sections root (reset+bind in Platform_Init), PPU linked, build 77/77, Azahar 0 exception |
| 07:40 | Screen fixes: **flicker** (checkerboard painted in only 1 of the 2 buffers → painted in both at init) + **30 FPS** (double `gspWaitForVBlank`: game + platform → keep "1 VBlank block per frame") — Azahar ~60 FPS stable |
| 08:05 | **A2 done**: `-DMODE1_GBA_HEIGHT=232` (build PPU + 3DS blocks), 7 `render_frame` arrays stack→static (5 104 o), OBJ wrap threshold → 232 verified |
| 08:16 | **Phase B**: gbarecomp analyzed (2 subagents) → `docs/PIEGES.md` (applicable + excluded); **`gbarecomp_oracle` built and validated** (static libmgba, hash-verified real BIOS, screenshot = Pinball title screen) |
| 09:30 | **LCD rotation corrected**: the top framebuffer is PORTRAIT 240×400 (`fb[X*w + w-1-Y]`, formula derived from `Refs/3ds-examples`) — the old landscape blit rotated the image 90°; **`platform/tools/azahar_debug.sh` tool** (stop/run/shot/loop timers) — intro displayed upright, correct colors (shots 003-007) |
| 09:37 | GDB probe: mainState=9 (STATE_SCORES_IDLE), DISPCNT=0x1C00 (BG2+BG3+OBJ), scrolls=0, palette not empty, frame 6708 — black screens = transition/attract phases → to settle by oracle comparison (B3); empty bottom screen = **normal** until Phase C (Citro2D, refs `Refs/3dbrew` + `Refs/3ds-examples`) and A7 (bottom HUD) |
| 10:17 | **2-subagent audit (port + GBA rules) → D1 + D2 corrected**: (D1) any DMA to a native game symbol was **silently ignored** (~200 sites: OAM templates → broken sprites, tilemaps → broken BG, fades) → `gba_ResolveCopyDest()` source mirror (gba_mem.c/h, gba_dma.c); (D2) gBgPltt/gObjPltt in .bss not in GBA order → DMA `PLTT_SIZE` overflowed into IWRAM without ever writing the OBJ palette → **contiguous block `gPltt[512]`** + aliases `gBgPltt`/`gObjPltt` in m4a_params.ld. Checks: build 77/77, nm (`gPltt`=0x817db0, `gObjPltt`=0x817fb0=+0x200, `gIwram`=0x8181b0=+0x400 ✓), Azahar relaunched (shots postfix_01/02: ball+sky BG rendered) |
| — | **Deferred (audit)**: D3 VCountIntr cadence 2×/frame (shop/cutscenes), D5 `DmaCopy16` src=0 (intro.c:304), D6 DMA via raw regs (gbplayer, dormant), D7 `CpuSet` dest 0x07000000 (link, dormant); D1/D2 **to validate by dumps vs oracle** (B3) per OAM/tilemap/PLTT zone |
| 15:3x | **Phase PERF**: P1 `-O3 -flto` PPU done; **instrumented profile** (`gPortPerf*`, 120-frame averages, GDB probe): `frame_us=58521 render_us=14268 blit_us=23537` → the **provisional blit (23,5 ms) weighs more than the PPU (14,3)**, rest ≈20 ms = game logic + vsync; global `-O3` (TMC parity) + single bottom clear at init: no net gain measured at this stage (noisy 14-19 FPS sample) — structural gain expected = **P2 PPU threads, P3 pacer, Phase C citro2d** (replaces the blit) |
| 16:0x | **P3 ✅** (59,3 Hz sim measured, smooth animations validated by the user) then **P2 ✅**: `-DTMC_3DS` + `Platform3DS_{IsNew3DS,CanUseCore1}` (APT quota {80,70,50,30}) — `render_us` 14268 → **4157 µs (×3,4)**, presented FPS ~18,6 → **~29**, sim 58-59 Hz, 0 exception — **rest: provisional blit 23,5 ms = 67% of the frame → Phase C citro2d (with 2-screen distribution)** |
| 15:3x | **Tools**: harness GUI env stripped (DISPLAY/XDG/WAYLAND absent) → `run_azahar.sh` default `XDG_RUNTIME_DIR=/run/user/$UID` + `WAYLAND_DISPLAY=wayland-0` + native **wayland** plugin (`AZAHAR_QT_PLATFORM=xcb` as fallback) — relaunch validated PORT_OK; guest stdout ≠ host log → perf published in globals `gPortPerf{Frame,Render,Blit}Us` read by GDB |
| 17:0x | **B3 validated**: `b3_compare.py --offset 370` (the auto +341 was wrong: ambiguous byte anchor on static boots; real value measured via systemFrameCount) → **byte-for-byte identical memory** at ticks 700/2100/3000/3500 (VRAM/palettes/OAM/IO); replay `300:A,700:START,900:A,1300:A` = field-select on both sides |
| 17:3x | **M2 pixel diff: 0 px of difference** after 2 proven PPU fixes: (1) color expansion `v<<3` → `(v<<3)\|(v>>2)` (mGBA) — 91 % of pixels diverged, delta = `v>>2` per channel; (2) BLDALPHA fade in 5 bits (faithful to GBATEK) → **8 bits** like mGBA (`(a*eva+b*evb)>>4`) — port field-select panel 120,80,40 vs oracle 127,86,41 = exact 8-bit formula. `b3_compare.py` gains `--offset` + automatic `sFrame` dump |
| end | **End of session** — board symptoms NOT treated (ball wireframe, launcher, HUD, bottom screen): the replay does not reach the board (the 2nd A does not confirm); next session = see **HANDOFF §2-§4**; git repo initialized (66 files, Refs/build/ROMs ignored) |
| 21:5x | **User observation (resume)**: field corrected in the meantime by D1/D2/color/fade — "**85 % of the game renders correctly; it just lacks the ball (pictogram = swap) and the launcher**" → P4. **Instruction: move on to the rest of the plan, done with instrumentation/oracle — the user is the authority.** `.gitignore`: `Refs/` removed from the ignore (user request — visible for his prompts; project not pushed yet) |
| 22:0x | **Phase C ✅**: `presenter_3ds.c` rewritten (citro2d: `C2D_CreateScreenTarget` 2 screens, 512×256 texture, GX transfer `GX_BUFFER_DIM(512,256)` in the frame, TMC 3-stage TEV ABGR, `svcStoreProcessDataCache` before DMA), `build.sh` `-lcitro2d -lcitro3d`, bottom screen = **mirror** (user choice). **Pitfall paid**: `sFrame` in codebin `.bss` → `Unknown virtual address` at every GX transfer → 2 black screens; fix = `linearMemAlign` (GX only translates the linear heap). Measurements: blit **23 500 → 7 866-12 858 µs**, render 4 106-4 137 (P2 intact), 30 FPS cadence (vs 20-31 before). Validated on Azahar: 2 screens, upright text, correct colors, 0 GX errors (shots `phase_c_01→03`) |
| 22:3x | **P4 ✅ root cause corrected**: 4 `_Static_assert` added (`gba_ram.c`) → **`OamDataSimple` = 6 o under GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A vs **0xB8** → asm tables `spriteGroupAddrs` (no 0xB8) in the middle of neighbouring groups = "ball/pictogram mix". Fix = 10th patch `include/types.h` `__attribute__((aligned(4)))`; build 77/77. **User validated: "nothing glitched anymore, everything missing has appeared" → 95 % rendering**. Noted remainder: ball **behind the frame during the ball save** (layer priority) |
| 23:0x | **A4 analyzed, code not started** (session context exhausted): complete mapping (5 camera sites, culling thresholds, VCountIntr HUD, OAM budget 364>128, uniform OAM formula `y = yOffset + baseY`) → **complete implementation brief = `docs/HANDOFF.md` §6**; next session = A4 in the 1→6 order of the brief |
