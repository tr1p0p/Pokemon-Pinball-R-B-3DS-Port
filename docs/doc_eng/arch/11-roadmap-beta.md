# 11 — Beta roadmap: from 0.5 to 1.0

*Session 2026-11-09 — alpha closure, N3DS beta diagnosis, evaluation of the
rendering references (`upstream/jvppbport/`, `upstream/pokepinballrsEU/pc/`).*
*Companions: `04` (render/60fps), `05` §7 (mods & languages), `03` (split/memory), `08` (debt).*

> **Historical — complete through v1.0.0 (2026-12-01).** All lanes D→R7 below
> are done; this document is kept for context only. Current work is in
> [`ROADMAP-1x.md`](../ROADMAP-1x.md). The `SESSION-*` kickoff/plan notes cited
> below were removed in the 1.0 cleanup.

## 1. Project state — version 0.5 (user verdict 2026-11-09)

**Acquired (validated on screen/by user)**:
- Native EU base = default of the port (S3): dex 5 languages, portraits, sprites,
  screens — translation bugs dead at the root; EU `.sav` accepted;
- `.cia` installable on N3DS (FBI) + `.3dsx` (Homebrew Menu) — **playable**;
- native striped rendering 240×448 (ruby "rather solid"), VirtuaPPU fallback,
  94-patch port wall carried to both bases, PPU oracle + differential harness;
- ROM/IPS identity (classes A/B/C), content-based extraction (98.2 %), US
  `lang_data` packs (re-enableable), `MOD=plus_v1_1_6` variants (BASE=us);
- complete m4a audio (adapted JVPPBPort chain, `m4a_port.c`), constant 30 fps; native-rate NDSP output chain enabled 2026-11-28 (`audio_out_3ds.c`) and validated (dropped_frames=0, ~59.3 fps unaffected).

**Beta N3DS findings (2026-11-09, sub-agent audits)**:
| Finding | Diagnosis | Handling |
|---|---|---|
| **Crash on HOME button** | `Platform_Shutdown()` empty → `gfxExit()` kills the GSP with the GPU command list in flight (ref. emerald 3ds_video.c: "target deletion waits for queued GPU work"). Invisible on Azahar. | ✅ **fixed on 2026-11-09**: joined PPU workers + `Platform3DS_Presenter_Exit` (RenderTargetDelete → TexDelete → C2D/C3D) + `romfsExit`. SRAM persistence = separate P1 (lost game, not a crash) |
| **"Gridding" of tiles drawing itself** | H1 (high): 1 8×8 quad per tile at **fractional** scale (k=240/232) + UVs at edges with no inset → seams/outline + backdrop showing through; Azahar (upscale) hides it, 1:1 LCD shows it. H2 (medium): C2D quad budget exceeded (`gPortGpuDrops` to read on console). H3-H5 ruled out by construction | **R1** (BG baking per stripe) — the underlying fix, see §3 |
| Rendering "rather poor" overall | no baking (everything per-tile/per-frame), no filters, no options | **R1 → R2** |

## 2. What the references bring (audits 2026-11-09)

| Ref. | What it is | To adopt | NOT to adopt |
|---|---|---|---|
| **JVPPBPort** (PC/Android SDL2, software rendering, whole-table view) | the most complete port "feature-wise" | **whole-view hook kit**: streaming of the 56 tile rows + re-journal of board lights reapplied immediately (THE anti-flicker fix), 16-bit OAM, simulated camera −2048, HUD ripped out of BG0, edge extension, private egg/Spoink palette, wobble; **options built into the game's Options screen** (GBA-style boxes drawn with the game's art, tabs, key capture); **full-height pokédex** (page capture replayed + decoded portraits + all-displayed drawer + long bar); **bonus boards** = GBA screen + dimmed table + frame (zero specific code); field select 2 thumbnails; baked table photos (to redo **in-process**, not a fork); clean exit: snapshot-save + atomic SRAM `.tmp`+rename; "cabinet" touch | ppu.c as-is, SDL/android layer, CPU filters lcd.c (LCD grid on a 3DS screen = nonsense), fork() for cooks, PC assumptions (512 sprites, infinite CPU). **No gyro/3DS-keys** — to invent |
| **pokepinballrsEU `pc/`** (native Windows build of the EU decomp) | the "accuracy + options" reference | **per-scanline rasterizer** (no tile objects → **no seam possible**); line cache (rowKey: only refetch dirty lines); **position-only interpolation** (BG scroll + sprites, cut thresholds MAX_BG_STEP 40 / MAX_SPRITE_STEP 32, tiles/palettes never interpolated); frame pool 2-5 + timestamped publish; lowLatency (apply display registers at the start of V-Blank = 1 frame gained); flat options struct + paged/hints menu (ui.c); **menu/overlay drawn with the game's art** (Options screen + dex font); side panels + minimap (1 frame/8); rumble → pattern table transposable (3DS gyro) | multi-worker (single-threaded on our side), whole-table at 4 re-executions/frame (over 3DS budget), HLSL (Pica ≠ D3D), deterministic replay |

**Convergence of the two references**: "1 quad per tile" is the common weak point
identified — their answer is the same move: **compose layers into buffers, never
sample per tile again**. That is exactly the planned BG baking (`04` §6 lever 2).

## 3. Beta lanes → 1.0

| Lane | Content | Sources | Size | Depends on |
|---|---|---|---|---|
| **D — debug/training build** (cross-cutting tool) ✅ | direct warp to the 8 boards (field 0-7, `FIELD_BONUS_START 2`) + Catch/Hatch/Evo/Travel/Jirachi/bonus/boss hole modes (port of the "Training" from `upstream/pokepinballrsEU/pc/hooks.c`: `SetTrainingHeader`, `StartTrainingMode`), **game-native** debug menu armed (MODE_CHANGE_DEBUG), boot screen skip; `DEBUG=1` build.sh + dual-tree `patches_debug.json`; config `sdmc:/3ds/pinball_debug.cfg`; SRAM "nothing is saved" guard (respected by R7); kickoff `docs/SESSION-D-KICKOFF.md` | EU `pc/hooks.c`/`ui.c`, decomp debug menu | ~1 s | none — **delivered 2026-11-09** (`platform/common/port/trainer.c`; usage: `DEBUG=1 ./platform/tools/build.sh all`, cfg `field=`/`mode=`/`lang=`/`seed=`, **in-game Training menu SELECT+↓+R** (boards → modes, model `pc/ui.c` BuildTraining), combo SELECT+↑+R = native debug menu, trace `sdmc:/3ds/pinball_debug.log`) |
| **R0 — quick fixes** (0.6) | ✅ clean exit + N3DS boost (`CpuSpeed 804MHz`, `L2`, `core2` in the RSF; `osSetSpeedupEnable` to evaluate); the "read `gPortGpuDrops`/`gPortGpuStats` on console" note **closed 2026-11-19**: read live through the gdb stub (`gPortGpuDrops=0`, stats flowing) — H1/H2 arbitration moot since R1 delivered | audit 3 | ~¼ s | — |
| **R1 — render core: BG baking per stripe** (0.6) | 1 texture per layer×stripe (256×232 / 256×216), composed with the exact GBA semantics (EU scanline model `FetchTextRow`), **invalidated on VRAM write** (existing memcmp+`palVersion` mechanism, extended to stripes; keeps **Q6**: Spheal/Kyogre rewrite BG3 per frame); 1 quad/layer/stripe (~10-100 instead of ~1700); scroll = integer texel offset. Kills the gridding + unlocks 60fps **✅ delivered (`bg_cook_3ds.c/h`, cf. HANDOFF)** | EU `pc/ppu.c` (rowKey, per-line IO), emerald offscreen, JVPPB streaming rows | 2-3 s | R0 |
| **R2 — options, filters, 3DS keys** (0.7) | flat options struct (`settings.c` model); **menu built into the game's Options screen** JVPPBPort-style (GBA boxes with the game's art, dex font); keys: Circle Pad (ball? no — dummy), mappable C-Stick/ZL/ZR, **gyro = tilt/nudge** (HID New3DS, toggle option); Pica-achievable filters: NEAREST / linear / "sharp" via TEV + optional light LCD grid; text overlay (dex font) — **+ fix 12/11: priority of screen render modes of TMC type (stretched / pixel-perfect / upscale — `upstream/zelda-tmc-3ds`), ALL menus under the JVPPBPort 2-screen canvas logic (Options fixed on 2 screens), panel text bug noted; part 1 delivered see `SESSION-R2-PLAN.md`; **part 2 code delivered 2026-11-13** (ECRAN TMC modes, forced Options canvas, box + bugs 3.1/3.2/3.3, filters + LCD grid, ZL/ZR/C-Stick/touch keys, gyro, rumble, showfps — EU 137/0, US 177/0) **; part 3 (board) delivered 2026-11-14: ECRAN = 4 values CURRENT/PIXEL-PERFECT/STRETCHED/GBA+ applied to the board — STRETCHED validated on screen ("lanes aligned": per-screen centering = device coords, 320/208 cut = columns 24..232 = left border + gutter, gutter cropped except during launch); GBA+ broken on screen → repair chosen = render it with the emulator PPU logic instead of the native/Citro2D one (see `SESSION-R2-PLAN.md` §4B); remaining: §4A validation (filters/gyro/rumble/showfps) then R2 ✅ + ff master** | JVPPB `screenmenu.c`+`ppu.c:849-1078`, EU `ui.c`/`settings.c` | 2-3 s | R1 |
| **R3 — UI screens** (0.7) | full-height pokédex (page capture + decoded portraits + drawer + long bar); bonus board presentation (full GBA + dimmed table + frame); field select 2 thumbnails; stacked high scores; bottom-of-screen side panel (score/minimap 1 f/8) — **status 2026-11-15: pivot to the JVPPBPort LAYOUT ENGINE, 2 screens validated on screen** — instead of tuning 4 in-house modules, `platform/3ds/source/layout_engine_3ds.{c,h}` carries their model (`PortLayout` = fill + images + tiles + pieces, canvas **256×448** verbatim centered ox 72/32, piece = GBA screen rendered offscreen with hidden layers then blitted sub-rect, fill = `GPU_REPEAT` tiling); each screen becomes a **table transcribed from `layouts.c`**. **Engine fixes paid once and for all**: UV convention `v = 1 − y/texH`, `z` outside `[0,1]` in `C2D_DrawRectSolid` (invisible quad), colors `0xAARRGGBB`→`0xAABBGGRR` (`lvArgb`), and above all **non-proportional `lvBlit`** (source Y at 1:1 instead of `× th/ch` → empty bottom + sliced photos). **R3b field select validated on screen** (pure table, thumbnails on the vanilla art `gFieldSelectMiniFields_Gfx` cropped 60×105 = exact 4/7 ratio of the frame, `LvImage.fromScreen`). **R3d pokédex: capture moved back to the GPU engine** (`dexPixel` removed → `dexRender()`, 6 VRAM 256×128 targets, capture moved into the frame) — the dex displays **9 rows instead of 5** (full-height goal reached); remaining: drawer, row portraits, moving 2 sprites. **Endgame 2026-11-15: the 3 remaining screens ported as pure tables and presenter-integrated** — title = 3 pieces verbatim (`layouts.c` L123-130, no touch `Spread`/`ShiftY`) + the R3a EXIT row kept; bonus = one `LvLayout`, photo window `(68,0,264×462)` of the 512×512 table = **exact 4/7 ratio, whole table, zero distortion**; scores = one `LvLayout` + **two latent bugs fixed** (`C3D_TexInit(240,318)` non-pow2 → `Init` false → the screen was dead on the vanilla path; the cook wrote a linear side buffer the GPU never reads → now Morton into `tex.data`); pokedex = portrait upload fixed (same `tex.data`/Morton bug) + `START:TRANSMISSION`/medal parked by id. **5/5 screens present through the engine, build `eu DEBUG=1` green 147/26/0 · 78/78 C · ELF 12M · `.3dsx` 9.8M**. **Eyes 2026-11-16 (user drove): title + EXIT row ✅, field select ✅, dex 🟡 (rows + portraits fine, **drawer text empty**), scores 🟡 (bottom screen fine), bonus board in play ❌ (table on the top screen, bottom black), Options screen ❌ (overlapping text on the bottom canvas) → R3 NOT validated ✅: 4 open bugs + the never-started side panel (score/minimap 1 f/8, deferred) stay in `TODO.md`.** Commits `f690b81` → `4e58023` → `fb2767e` → `ab847d5` (master only)** **2026-11-19: the drawer bottom-up fix committed with the R5 round (in every build — drawer text eyes still pending, an all-UNSEEN save draws nothing by design; verify on a CAUGHT save) and the title re-validated ✅ under PLUS** | JVPPB `layouts.c`/`pokedex.c:2575-2790` | 2-3 s | R1 (cook), R2 (options) |
| **R4 — Sapphire parity** (0.6) | full sapphire board pass (indicators, Zigzagoon, Seedot shop, hatch machine, kyogre/spheal bonus boards) with `b3_compare` harness vs oracle; adjust `a4_budget_vram` (ruby-only today). **✅ eyes-validated 2026-11-23 (user): Sapphire displays with the same fidelity as Ruby — the port transcribes the GBA code identically on both boards, "everything good"; the lane closes retroactively (no dedicated session was needed)** | our base | 1-2 s | R1 recommended |
| **R5 — mods/IPS** (0.8) | see `05` §7: first data mod → recipes (base-agnostic); `eu` variants of capacity stacks; mod-text pack arbitration. **✅ delivered 2026-11-19 (eyes pass)**: PLUS boots end-to-end on US MOD (`191/0/0 · 77/77`) — title presentation fixed ×2 (fill backdrop index-0, logo piece `fillUnder`), dex US `0x23C` stride + `NUM_BONUS_SPECIES` desync fixed (both asserted), boot language screen removed; recipes/interception/multi-mod conventions/EU synthesis committed (`faca129`, `106356d`, `ea13594`). **Remains**: Option A decision (**MOD ⇒ `BASE=us` only**, recommended — mods are US-native), mod-text pack arbitration (interim = EN-everywhere), **F4** species integration (dashes by design until then), drawer-text eyes; EU variants built but parked | `05` §7, F2/F3 | 2-4 s | — |
| **R6 — 60fps + interpolation** (0.9) | presentation at every tick (budget freed by R1) + ball/camera interpolation EU `pc/video.c`-style (cut thresholds, off = exact); N3DS/O3DS tiers **✅ delivered 2026-11-28**: 59.69 Hz presentation (16,719 µs), 600/600 presents per tick on the ruby board, SYNCDRAW wait removed; EU interpolation closed N/A (config toggle + options row only), see `04` §6.1/§6.2 | `04` §6, EU `pc/video.c` | 1-2 s | R1 |
| **R7 — longevity & 1.0** | SRAM persistence (P1: flush `.sav`, RSF `DirectSdmcWrite` — **the flush MUST test `gPortSramGuard`** (`platform/common/port/gba_ram.c`) and not write when it is ≠ 0: guard set by the warp training lane D, "nothing is saved in training mode"); engine ABI (06 §3) → `.pak`/SD; player doc; F5 parity (console captures vs oracle); final packaging | `06` §3, `05` §5 | 2 s | everything |

**Milestones**: **0.6** = R0+R1+R4 (clean rendering + playable sapphire) → **0.7** = R2+R3
(options/filters + screens) → **0.8** = R5 mods → **0.9** = R6 60fps → **1.0** = R7.
~12-17 sessions. Anti-scatter rule: **one lane at a time**, each lane delivered =
green build + on-screen user verdict + up-to-date doc; no R1×R3 intersection before 0.6.
**Status 2026-11-23**: 0.6 **COMPLETE** (R4 eyes-validated 2026-11-23: Sapphire displays with
Ruby's fidelity per the user's verdict — the skipped lane closes retroactively, no dedicated
session needed), 0.7 pending the R2 part A eyes pass (filters/gyro/rumble/showfps never
formally recorded) + the 4 R3 open bugs, **0.8 REACHED 2026-11-19** modulo the three R5
decisions above; next = F4 + the R5 decisions (or close 0.7).

**0.9 REACHED 2026-12-01 (`4bc2e6b`)**: v0.9.0 released — PLAYER runtime (player GBA ROM discovered on SD by size + game code + SHA-1, `sdmc:/3ds/pinball/gamedata.bin` cache + loading bar, CIA UID `0xFF000`); R4 (Sapphire parity) and R6 (60 fps) shipped.

**Kickoff prompts** — the `docs/SESSION-*-KICKOFF.md` / `-PLAN.md` notes that
used to accompany these lanes were removed in the 1.0 cleanup (all lanes are
complete). See [`ROADMAP-1x.md`](../ROADMAP-1x.md) for current work.

## 4. Session discoveries (do not lose)

- The streaming of GBA tile rows (22 rotating rows out of 56, wrap `(r+10)%22`)
  and the re-journal of "lit" tiles (JVPPB `staticview.c`) explain board
  behaviours so far mysterious — to reuse for R1/R4;
- IO registers **per scanline** (mid-frame blend/mosaic) exist in this game
  (shop panel, cutscene bars): any baking must capture per line and
  cut the stripes at changes (EU `gba_bios.c CaptureLine`);
- ArcTan2 with exact BIOS rounding conditions the ball speed cap
  (JVPPB `bios.c`) — our `gba_bios.c` to check on this point (R4);
- our perf probes + GDB :34567 stub remain the measuring bench; re-measure on
  board after R1. **LOTUS added 2026-11-19** (`docs/doc_eng/LOTUS.md`): the same
  probes (perf/logs/events/backtrace/state_hash), exact-frame `run_until`,
  screen captures and an RSP gdb server are now MCP tools in every session —
  on upstream workers (memory #46), `azahar_debug.sh` stays our harness on our
  own emulator;
- **Presentation traps of content mods (2026-11-19, PLUS title)**: a layout
  *fill* capture must composite the backdrop (`lvRender` gained a `backdrop`
  flag) — the atlas zeroes BG palette index 0 (OBJ convention), so without the
  backdrop those pixels land alpha-0 over the fill's black target = full-screen
  stripes; and a vanilla-transcribed piece with `fillUnder=0` lays a black rect
  under its source — mod art using index 0 flashes black through it (gate such
  transcription choices per mod: `PORT_MOD_PLUS`, as done for the title logo piece);
- **any macro derived from `SPECIES_NONE` is a time bomb for mods**: `NUM_BONUS_SPECIES
  = SPECIES_NONE − SPECIES_CHIKORITA` silently became 48 when the mod raised
  `SPECIES_NONE` 205→249, breaking the dex scroll invariant `selected = position +
  cursorOffset` by exactly 44 (the eye-reported desync) — pin base-relative
  formulas; `_Static_assert`s now guard both stacks;
- **IPS mods are US-native** (patched code, text tables and asset offsets assume
  the US decomp): running them on the EU base breaks rendering and the dex —
  Option A (MOD ⇒ `BASE=us` only) is the recommended policy.
