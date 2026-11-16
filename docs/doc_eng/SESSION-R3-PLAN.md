# SESSION R3 — UI SCREENS — STATE OF DELIVERY 2026-11-14 (session stopped partial)

> **This file is the state of the R3 lane** (mirror of `SESSION-R2-PLAN.md`). Read it
> **before** `SESSION-R3-KICKOFF.md` on return — the kickoff's « state 30 s » assumes
> the lane untouched, the reality has diverged.
> Branch `eu-integration` @ `3c5b76c`, BASE=eu. Session of 2026-11-14 = nocturnal
> **code only** (user absent, validation next day), stopped on explicit request
> « the session takes too much time ».

## 0. **STATE 2026-11-15 (endgame)** — read this first; §1 below is the 2026-11-14 snapshot

All 5 R3 screens now go through the **one layout engine** (`layout_engine_3ds`,
JVPPBPort model) and the tree **builds green** (`eu DEBUG=1`: 147 patches / 26
skipped / 0 failures · 78 C files / 0 failed · ELF 12M · `.3dsx` 9.8M). What
changed since §1:

| piece | endgame state |
|---|---|
| **title** | `title_layout_3ds.{c,h}` = 3 pieces verbatim from `layouts.c` L123-130 (logo `dx 8 dy 48` / menu box `dx 8 dy 237` OBJ / PRESS START `dx 8 dy 363`), fillBg = BG1 stripes. `Spread()`/`ShiftY` touch stretching **not ported** (memory #20). The 4 `Port_TitleExit*` hooks + the R3a **EXIT row** preserved (`TitleExitLayout`: menu box cut at the row line, gap-stretched in 3; reference piece 4 not transcribed → flippers invisible on that row). |
| **bonus** | `bonus_layout_3ds.{c,h}` = one `LvLayout` (base → fill → images → pieces). Photo = window `(68,0,264×462)` of the 512×512 table texture → **exact 4/7 ratio, whole table, no distortion** (old 400×240 top-band limit resolved). dim 77, frame `0xFFE6E6E6`, layers = **live DISPCNT bits** (never `LV_LAYER_ALL`). |
| **high scores** | `high_scores_layout_3ds.{c,h}` = one `LvLayout`, the two lists centred by the engine (ox 72 top / 32 bottom). **Two latent bugs fixed**: `C3D_TexInit(240,318)` failed (citro3d 1.7.1 needs pow2 → the whole screen was dead, `Init` returned false, the branch never ran) and the cook wrote a **linear side buffer the GPU never reads**; now pow2 256×256 + **Morton into `tex.data`**. OBJ/name-entry pass still in the presenter (GBA coords, top screen). |
| **field select** | unchanged, validated by eye. |
| **pokedex (R3d)** | portraits fixed — **row portraits were never uploaded** (`dexTexMake` allocated a linear side buffer, rows memcpy'd without the 8×8 Morton swizzle). `START:TRANSMISSION` + completion medal now parked by id (`dexParkHeaderSprites`, prompt = attr0 y 148) — the reference hides them by piece geometry, our presenter repaints every OBJ so they leaked over rows 0-2. Drawer descriptions were already done. |

- [~] **Eyes pass 2026-11-16** (user drove Azahar, 4 screenshots, `eu DEBUG=1`
  `build/3ds/pinball.3dsx` 11:03, `pinball_debug.cfg` = plain boot /
  `field=kyogre`; the shots are outside git at
  `~/Images/2026-11-16T21:05:30,…` title / `21:06:37,…` dex / `21:08:00,…`
  Options / `21:10:48,…` kyogre board):
  | screen | verdict |
  |---|---|
  | **title + EXIT row** | ✅ **validated** (logo, menu, PRESS START, EXIT readable at the hinge, no crop, no black band) |
  | **field select** | ✅ validated (previous pass) |
  | **dex** | 🟡 rows (9), **portraits** and the header leak fixed all render fine, but the **drawer box is empty — no description text** |
  | **scores** | 🟡 the **bottom** screen is fine (2 stacked lists, `SCORE`/`HIGH SCORE`/`CAUGHT` texts correct) |
  | **bonus board in play** (`field=kyogre`) | ❌ presentation broken: whole table on the **top** screen, bottom screen black + only the score texts (the reference puts the dimmed table on the **bottom** + the 240×160 GBA screen above it). **`view=2` (stretched) reported good** — the `view=` of the broken shot was not recorded |
  | **Options screen** | ❌ overlapping garbled text on the bottom canvas (R2 2-screen canvas + the new title layout both draw there) |
- [x] **Debug `.cfg` warps reach only boards/modes** (`field=kyogre`+ = bonus
  boards 2..7, `mode=`, `lang=`, `seed=`, `options=1`, `view=`): bonus = `field=kyogre`,
  title = plain boot. **Scores and the dex have no cfg key** — reach them by
  in-game navigation (title menu item / dex); no warp key was added for them.
- [x] **Closure 2026-11-16**: session concluded on the user's call; commits on
  `master` (`ab847d5` code+docs, `83c73d7` README/.gitignore, `57c30bd` docs).
  **R3 is NOT marked ✅ on the roadmap**: 4 open bugs stay in
  **`docs/doc_eng/TODO.md`** (dex drawer text, bonus board in play, Options
  canvas, scores name-entry wiring) + the **side panel deferred**. Next session
  = **cleanup of those rendering bugs** or **R4 (Sapphire parity)**.

## 1. State per deliverable (order of internal delivery R3a→d)

| piece | state | artefact |
|---|---|---|
| **R3a — bonus + title (EXIT)** | ✅ **complete, integrated, built** (eyes pending) | worktree `team-r3a-bonus-title` (same worktree as R3b): deliverable 1 `title_layout_3ds.{c,h}` (hooks `Port_TitleExitInput/Draw/Take`, **zero SRAM writes** = R7) + `build.sh` gate `-DPORT_R3_TITLE_EXIT=1` **per file on `titlescreen.c`** (global = also opens the R3d insert in pokedex.c → broken link); deliverable 2 dispatch `STATE_TITLE` → continuous canvas (without it `TITLE_EXIT_Y 176` would fall to 264 px = off-screen); deliverable 3 `bonus_layout_3ds.{c,h}` = 2 px frame `0xFFE6E6E6` + GBA screen 240×160 ×1,3 centered (4,16) at bottom + dimmed top; deliverable 4 `table_photo_3ds.{c,h}` = target 512×256 **per field**, capture 1/30 frames in the `split` branch after band 0, dim 0.70 = `77/256` in TEV. Symbols verified in the ELF. |
| **R3b — field select 2 miniatures** | ✅ **complete, integrated, built** (eyes pending) | `field_select_layout_3ds.{c,h}`: 2 cards 108×184 (X 8/124, Y 48 → 232 ≤ 240), 2 px orange frame, unselected at `FS_DIM` 110/256, **contain** without crop (scale 0,3979), flat fallback `FS_DARK` = "no photo". Dispatch `STATE_FIELD_SELECT` in the continuous canvas. Game OBJ put back on top via `gPortSceneBackdrop=0` + `io[0] &= ~0x0F00`. **Photo extended to both bands** (target 512×512, `TABLE_PHOTO_OX 67,59` **shared** by the 2 bands + `TABLE_PHOTO_OY1 240` — R2's per-screen ox trap avoided). |
| **R3c — high scores 2 stacked lists** | ✅ **coded + WIRED** (not committed, user's choice) | `platform/3ds/source/high_scores_layout_3ds.{c,h}` (584+183 l.) **+** `patches.json` entry `src/high_scores.c` (`PortCaptureBgMap`/`PortHighScoreNameEntryRow`, verbatim fragment of the `.h`) **+** branch in `presenter_3ds.c` on `STATE_SCORES_*` **+** toggle `gPortSceneBackdrop` (`gpu_render_3ds.c/.h`) to put the OBJ layer back on top. Build `146/26/0 · 78/78 · ELF 12M · 3DSX 9,8M`, symbols in the ELF. **Remaining: eyes verdict.** |
| **R3d — pokédex 2 pages** | 🟡 **diagnosed, capture to redo on the GPU** | module `pokedex_layout_3ds.{c,h}` (988 l.) wired (branch before `BonusLayout_Active()`, `pokedex` gate in `build.sh`) but **black background**. GDB probe established: the hook **runs** (`Port_DexCapturePages backdrop=1` on entry), the buffers exist, `dispcnt=0x1EC0` (BG1 lit ✓), the push map is correct (RAM buffer == VRAM mirror byte for byte), and **the vanilla composition renders perfectly** what the capture renders empty. Cause #1 found and fixed: `dexPixel` reads `GpuRender_TexPal()` whose mirror was only refreshed in `GpuRender_DrawScene` → palette at 0 → black captures → added `GpuRender_SyncPalette()` called at the top of the hook (`sBack`: black → gray ✓). Cause #2 unresolved: `sList` (the rows) stays **100 % at zero**. **Decision: abandon `dexPixel`** (second implementation of the GBA decoder, distinct from the rendering one) → capture by **engine rendering** into an offscreen target, done **inside** the frame (`PokedexLayout_Draw`), the replay staying in the hook. |
| dual-tree patches.json | ⏳ staged, not integrated | branch `hexiel/team-dual-tree-survey` @ `504adf2` : `platform/common/port/patches.json` +68 lines — title EXIT (4 pieces, with mandatory `eu` variants: US 4/5 items vs EU 5/6 items, option LANGUAGES arch/07 §0) + dex pages capture hook (`Port_DexCapturePages`, anchors identical US/EU → no `eu` variant needed); JSON validated parseable by the member |
| captures Azahar / regressions / docs ✅ R3 | ❌ not started | zero screenshot, no build re-run on `eu-integration` |

## 2. Verified / unverified state

- **R3c module** : the member reported compile OK + bug fix inside its worktree
  (`-Wall -Wextra` 0 warnings, `HS_PIECES_PER_LIST` 8→15 due to `-Warray-bounds`,
  texture flush reduced to valid lines) — **verdict not re-run on `eu-integration`**
  (the `build3ds` call of this session was interrupted). On return, first thing :
  `target=compile base=eu` full green before anything else.
- The 3 other pieces returned empty : the team members were interrupted at step 0
  (no file, no reading). No conclusion to draw on the brief — it must be repeated
  shorter.

## 3. Git state — updated 2026-11-14 (2nd pass, in progress)

```
eu-integration @ 504adf2 (dual-tree R3 MERGED) — working tree DIRTY, NOT COMMITTED
  ?? docs/SESSION-R3-PLAN.md · M .gitignore · M docs/arch/11-roadmap-beta.md
  M platform/common/port/patches.json   (+1 entry : src/high_scores.c = R3c)
  M platform/3ds/source/gpu_render_3ds.{c,h} · M presenter_3ds.c
  ?? platform/3ds/source/high_scores_layout_3ds.{c,h}
```

- **R3c = CODED AND WIRED, not committed (user's choice: validate with the eyes
  later)** — details §1. Symbols verified in the ELF :
  `HighScoresLayout_Draw`, `PortCaptureBgMap`, `PortHighScoreNameEntryRow`,
  `gPortSceneBackdrop`.
- dual-tree **merged** : 172 entries, **EU 146/26/0 · US 172/0 · 0 failures**.
- Worktrees : `team-r3a-bonus-title` ff'd to `504adf2` **+ symlinks `Refs`,
  `roms`, `platform/tools/bin`** (absent from a fresh worktree = build
  impossible otherwise). `team-r3b-field-select` / `team-r3d-pokedex` are still
  at `3c5b76c` → **ff before use**, otherwise their `patches.json` doesn't have
  the R3 entries.

## 4. What R3 imposes on the architecture (to respect)

- **`port_BoardSplit_Set` is ON only for `FIELD_RUBY` / `FIELD_SAPPHIRE`** —
  `SetupDisplayRegistersForField` (`all_board_pinball_game_main.c` L217)
  poses `Set(0)` then `Set(1)` for those two cases only. So **bonus boards
  (`selectedField >= FIELD_BONUS_START`) render through the CLASSIC branch,
  not the split branch** (paid discovery 2026-11-14, R3a deliverable 3 — the
  brief said the opposite).
- **One photo mechanism serves two screens** : the dimmed backdrop behind a
  bonus board (R3a) AND the two Field Select miniatures (R3b,
  `gPortTablePictures` on the JVPPBPort side). Store it **per field**
  (`table_photo_3ds.{c,h}`, `TablePhoto_Capture/Get/LastMainField`) —
  capture happens in the split branch (ruby/sapphire is where the main
  tables are drawn), bonus reads `TablePhoto_LastMainField()` because
  `selectedField` already holds a bonus field by then.
  First play = no photo = the documented clean fallback (the spec assumes it).
- Reference geometry (`JVPPBPort/include/jvppbport.h`) : `PORT_CANVAS 256×448`,
  `PORT_TABLE 256×448` — **their PC canvas IS our two screens** (we use
  240 wide, 447 lines). Any `FS_*` / `BONUS_*` constant from `layouts.c`
  scales from there.
- **The R3d gate shares the R3a macro name** (`PORT_R3_TITLE_EXIT`) — it is
  what `patches.json` staged, so keep it. Opening it means adding `"pokedex"`
  to the **per-file** `-D` list in `build.sh` (currently `titlescreen` only).
  Never make it global : `#ifndef PORT_R3_TITLE_EXIT` inside `pokedex.c`
  would then yield 1 and the missing `Port_DexCapturePages` breaks the link.

- Module = new files, additive hooks in `presenter_3ds.c`, default gate off →
  vanilla path bit-identical (invariant A3 : `sFrame` from the PPU untouched).
- Dual-tree shape to copy : `old`/`new` + an `eu` object when anchors diverge
  (cf. the staged branch), gate `#ifndef X #define X 0 #endif` local +
  `-DX=1` in build.sh to open, externs implemented in R3 files (broken link only
  if gate opens).

## 5. How to resume — live order (2026-11-14, 2nd pass)

1. ~~`build` green with the 2 new R3c files~~ ✅ (use the `all` target, see §6).
2. ~~Merge of `hexiel/team-dual-tree-survey`~~ ✅ ff, 172 entries, EU 146/26/0
   · US 172/0.
3. ~~**Finish R3c** : `patches.json` entry + presenter hook~~ ✅ — **eyes
   verdict pending** (user chose to defer the capture).
4. **R3a deliverable 1** (title EXIT row) : sub-agent launched in worktree
   `team-r3a-bonus-title` (brief = 3 reads → new `title_layout_3ds.{c,h}` →
   presenter overlay + `-DPORT_R3_TITLE_EXIT=1` → `build.sh all` green).
   Integration : copy the 2 new files, re-apply its `presenter_3ds.c` /
   `build.sh` hunks by hand (my tree is dirty with R3c → no merge possible).
5. **R3a deliverable 2** (bonus : dimmed table + GBA screen + frame,
   `layouts.c:1031-1090`, photo in-process from the cooked R1 layers).
6. **R3b retry** : `field_select_layout_3ds.c/h` (photo cache = last
   snapshot of the cooked layers per table, "no photo" fallback).
7. **R3d retry** (biggest) : `pokedex_layout_3ds.c/h` must implement the
   staged `Port_DexCapturePages(int backdrop)`.
8. Only then : Azahar captures (bonus, title, field select, scores, dex
   EN/FR), regression on existing paths (intro, game, pause), docs R3 ✅ +
   commit + ff master — the user validates each screen (eyes rule).
9. Perimeter negative : no 60fps (R6), no mods (R5), no board dispatch rework.

## 6. Rules learned during this nocturnal session (to avoid repeating the failure)

- One **sub-agent write per deliverable**, its own worktree, brief self-contained
  (file of reading → source of truth `Refs/jvppbport/` → done criterion =
  `build3ds` green + diff reported). The 3 retries of this session died at 0 step
  with a long brief — the brief must stay short and the member must start
  immediately with reading.
- The presenter `presenter_3ds.c` (1055 lines) and `patches.json` are shared
  between pieces → each sub-agent works in **new files** + minimal additive hook,
  `patches.json` only via the dedicated member.
- The main session verifies the build itself after each integration (a
  `build3ds target=compile` per milestone).

### Lessons added 2026-11-14 (2nd pass)

- **`build.sh compile` does NOT compile `platform/3ds/source/*.c`** — those
  objects are built inside `link_elf` (targets `link` / `3dsx` / `all`).
  « 78/78 » from `compile` says nothing about the 3DS target files. Real gate
  = `BASE=eu ./platform/tools/build.sh all`.
- **Verify the binary, not the patch** : `nm build/pinball_port.elf | grep
  <sym>` after each integration (a module present but unreferenced is
  GC-collated by `--gc-sections` = dead code, and its undefined externs
  resolve silently).
- **JVPPBPort paths** : the *game* sources live in `Refs/jvppbport/src/`
  (`titlescreen.c`, `pokedex.c`, `field_select.c`, `high_scores.c`) ; only
  the *port* layer is in `Refs/jvppbport/JVPPBPort/src/` (`layouts.c`,
  `ppu.c`, `screenmenu.c`). The kickoff's directory prefix
  `JVPPBPort/src/<game>.c` **does not exist** — the *line numbers* it cites
  are still valid (e.g. `src/pokedex.c` is 2795 lines, `PortCaptureSecondPage`
  at L2588).
- **A fresh worktree cannot build** without symlinks `Refs`, `roms`,
  `platform/tools/bin` (all absent = gitignored) → `ln -sfn` them first.
- **citro2d runs with the depth test DISABLED** (`C3D_DepthTest(false, …)`,
  presenter ~L779) → submission order is the only order. Anything composed
  after `GpuRender_DrawScene` sits on top, and its **unconditional backdrop
  rect** erases whatever was composed before it — that is exactly what the
  `gPortSceneBackdrop` toggle (gpu_render_3ds.c) exists for.
- **Two stacked 150-line lists fit the 2-screen canvas at 447 lines** :
  `Compute(447)` puts the hinge inside `HS_PANEL_GAP` (Ruby ends 236,
  Sapphire starts 242). To centre a module's canvas per screen, call
  `Compute` twice — `w = 400` (top) then `w = 320` (bottom) — `l->x` /
  `l->canvasW` follow, and shift `listTop[] -= 240` for the bottom copy.
  **No change to the module is needed** (the rect drawn at (0,0,canvasW,447)
  covers a 240-tall screen entirely).

### Lessons added 2026-11-15 (layout engine debugging, field select pilot)

- **`lvBlit` : the source Y of a blit must be PROPORTIONAL to the
  destination** — `ty + (y0-cy)*th/ch`, not `ty + (y0-cy)`. Paid for a long
  time as « the frame is not filled » AND « the photo is cropped in strips »
  (the « ugly » of the JVPPBPort photo came from there). The pieces never
  showed it because `th == ch` for them — hence the false
  « blend BG1 » diagnosis. Single fix in `layout_engine_3ds.c`.
- **`LvLayout.screenLayers`** : the table decides the layers of its source
  image. Useful to rule out a layer that the game mixes via `BLDCNT`
  (`RenderFieldSelectSprites` mixes BG1 onto BG2 at 8/8) and that our native
  compositor would paint opaque. **Our engine does NOT do the GBA's BG/BG
  blend** — keep that in mind for the other screens.
- **Vanilla geometry of the field select** (decoded from
  `gFieldSelectWindowTilemap` = BG2 tilemap, charblock 2 =
  `gFieldSelectMiniFields_Gfx`) : card at x 32..104 / 136..208 ;
  **RUBIS/SAPHIR label at y 32..40** (to exclude when drawing our own tab,
  otherwise duplicate layers) ; **illustration y 40..144**
  (72×104, it fills the whole card). Retained crop **60×105** →
  ratio 4/7 = exactly `FS_PREVIEW 116×203` → single scale
  ×1,933, zero distortion.
- **`BGCNT_TXT256x256` = map size (256×256 px), NOT the color
  depth** : without `BGCNT_256_COLOR`, BG2 is in **4bpp** (32 B/tile →
  448 tiles). And the BG palette has no alpha (bit 15 ignored) : only
  index 0 is transparent.
- **`GpuRender_TexPal()` is refreshed ONLY in `GpuRender_DrawScene`** :
  any out-of-frame capture reading this mirror (R3d reads `dexPixel` at the
  init of the dex) sees a stale palette → all colors at 0 = black captures.
  Added `GpuRender_SyncPalette()` (gpu_render_3ds.{c,h}) to call before
  any such capture. Measured : `sBack` black → gray after the fix.
- **`dexPixel` (pokedex_layout_3ds) is a SECOND implementation of the
  GBA decoder**, distinct from `GpuRender_DrawScene` — and it is the one at
  fault (cause #2 unresolved : `sList` at 100 % while the vanilla renders
  exactly those lines). Rule : **never re-implement the decoder**,
  capture with the engine (render into an offscreen target).
- **GDB on Azahar (stub :34567)** : the `commands`/`silent`/`end`
  blocks only work in a **`-x` file**, never with `-ex` ; to bypass a
  function without debug info : `return (int)0` in the block. ⚠ `finish` in
  a `commands` block **interrupts the list** and makes GDB exit in batch
  mode → do not use it. An inlined `static` function has **no**
  symbol in the ELF (`nm` can show it, `break` fails) : target a
  caller. `nm` + `dump memory` on the ELF (without remote) give the bytes
  — handy for decoding tilemap/palette/gfx outside the emulator. **Do not dump
  the render target texture from the CPU** : the alpha channel is never
  written by the compositor → undecodable. ⚠ `pkill -f <pattern>` kills
  itself if the pattern appears in its own line → use `[p]attern`.
