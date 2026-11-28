# 04 — Rendering & presentation

*Extracted from `docs/ARCHITECTURE.md` §2 + §3.4-3.5 + sections Axis R of §5 —*
*updated in session 2026-11-08 (D15 presentation, P1 HUD extracted, plans/panels fixes).*

## 1. Frame pipeline

```
game (decomp, logic unchanged)
  │ writes : gIoMem, gVram, gOamMem, gPltt (RAM — gba_mem.c)
  │ hooks copies (gba_ResolveCopyDest/RouteVram) → dirty + shadow keys
  ▼
┌─ render ────────────────────────────────────────────────────────────┐
│ ACTIVE : gpu_render_3ds.c (Axis R) — native Pica200 quads           │
│ FALLBK : VirtuaPPU 2 CPU passes (232/216) → ABGR buffers → GX       │
└─────────────────────────────────────────────────────────────────────┘
  ▼
presenter_3ds.c : 2 Citro2D targets — top 400×240 / bottom 320×240
  (sFrame in linearMemAlign : GX does not translate .bss — known trap)
  centered strips UNIFORM scale k=240/232 (D15) ; HOFS = wobble X only ;
  HUD extracted per strip (GpuRender_DrawHudBoard), BG0 not painted per strip
```

## 2. Board split in the native frame

Strip preparation (VOFS registers 0/232, `Fill`, restaging) runs **inside**
the native frame, strip after strip, with immediate draw (session 2026-10-28):
before, the 2 fills ran before the frame (the strip 1 restaging overwrote the
strip 0 OAM staging) and the 2 draws read the restored game registers =
mirror on both screens. A/B PPU vs native (`gPortNativeGpu`) = same image →
bug in the split chain, not in the renderers.

**Registers set per strip (2026-11-08)**: VOFS = world origin (0/232) +
wobble Y; **HOFS = wobble X only** (`tiltX + screenShakeX` — `cameraBaseX`
removed from the BG and deferred to sprites via `sObjXOff`); **BG0 cut** from
the 2 strips (HUD = `GpuRender_DrawHudBoard` after the draw, game DISPCNT
restored for the gate); `gIoMem` saved/restored entirely. **No priority
forcing**: the natives (Ruby/Sapphire BG0=0, BG1=1, BG2=2, BG3=3) are
authoritative — the old force touched `io[0x0C>>1]` = BG2CNT (`PIEGES.md` P-k).

## 3. Rendering — `platform/3ds/source/gpu_render_3ds.c` (Axis R)

Model emerald-3ds (`3ds_video.c`):

- **Atlas** 1024×1024 RGBA5551 (linear heap), 16384 slots 8×8, Morton write;
  linear memory flushed **once** per `C3D_FrameEnd` (no per-tile flush).
- **Tile cache**: key `(address/32, palette bank, page)` — `page` (0/1)
  namespace per strip because the split rewrites `gVram` between two passes;
  4/8 bpp decoding + palette on demand, invalidation `memcmp` bytes +
  bank version. No reset mid-frame.
- **BG**: one textured 8×8 quad per tile (flips = negative C2D scale;
  `C2Di_CalcQuad` extends by `|scale|·8` from `pos` — a flip is a UV swap,
  not an offset). Exact GBA scroll/wrap (TextMapOffset).
- **OBJ**: iteration 127→0, GBA order priority 3→0 then BG3..BG0 then OBJ;
  non-affine = 8×8 cells; affine = **M⁻¹** (GBA samples
  `src = center + M·(dst−center)`), exact diagonal in axis-aligned quads,
  rotation via `C2D_DrawImageAtRotated` (shear ignored — known limit).
- **D15 transform**: `DrawScene(width, sx, sy, ox, oy, page)` — width
  (256 table / 240 GBA screen), scale and translation provided by the
  presenter; sprite X = world + `sObjXOff = cameraBaseX`; **tile clip
  [0, width)** (jvppbport rule — otherwise negative X in the black margins).
- **Extracted HUD**: `GpuRender_DrawHudBoard` reads the BG0 map at draw time —
  score rows 62-63 → `hudY+144` (rows 420..435, offsets +8 cols
  17-28 / +4 bolt), timer rows 11-12 → (216,8) top screen; Y **local to the
  strip** (`− worldY0`, `PIEGES.md` P-l).
- **Priorities = game registers** (no forcing; the old force touched
  BG2CNT = the ramps layer → ball above the lanes, P-k).
  Signed Y wrap.
- **Fallback**: VirtuaPPU kept (`gPortNativeGpu = 0` if GPU init fails).

### 3.1 Roots of "full red / black bottom" (fixed, Axis R session)

1. `C2D_Init(128)` → 128 quads/frame **shared** between the 2 screens —
   `C2D_DrawImage` silently rejected (emerald budget: `MAX_DRAWS 12288`).
2. `C3D_FrameEnd(GX_CMDLIST_FLUSH)` **removes** the citro3d linear heap flush
   (`if (!(flags & GX_CMDLIST_FLUSH)) GSPGPU_FlushDataCache(heap)` —
   the atlas and the geo live there) → `C3D_FrameEnd(0)` like emerald.
3. The GEQUAL depth test of `C2D_Prepare` arbitrated mixed z → `Flat2D()`
   (`C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR)`).
4. **Fatal bug**: `slotImage()` returned a `C2D_Image.subtex` pointing into
   **its own frame** — reading after return = UVs overwritten ≈ (0,0) →
   everything sampled at the corner of the atlas. Fix: subtex in the caller's
   frame (emerald pattern `DrawSlotTinted`).
5. palId 256c BG: `c256 ? 32 : entry>>12`; flips: drop the `+8`
   (`C2Di_CalcQuad` extends by `|scale|·8`, fabs on the affine side).

TexEnv ABGR hypothesis **refuted**: `C2D_Prepare` only touches stages 4/5,
`C2Di_Update` reconfigures 0-3 on every mode change.

Atlas: full reset at frame start if full (`GpuRender_BeginFrame`, safe via
SYNCDRAW) — otherwise long sessions = bare background after ~16384 slots.

Live probes (GDB stub :34567): `gPortNativeGpu` (PPU/native toggle mid-session),
`gPortGpuStats / GpuDispcnt / GpuDrops`.

## 4. Presentation — `presenter_3ds.c`

Citro2D/Citro3D: `C3D_FrameBegin(SYNCDRAW)` → draws → `C3D_FrameEnd`; two
`C2D_CreateScreenTarget` (top 400×240, bottom 320×240). Historical path (PPU →
`C3D_SyncDisplayTransfer` 512×256 texture → `C2D_DrawImage`) kept for the
fallback. PERF: `gPortPerfFrameUs/RenderUs/BlitUs` (120-frame averages).

**D15 projection (2026-11-08)**: centered strips at **uniform** scale
`k = 240/232` — top ≈265×240 (margin 67.6), bottom top-aligned ≈265×223.5
(bottom margin 16.5 under the drain); same k on the 2 screens ⇒ aligned
seam, aspect = `upstream/img/`. Non-split: FIT aspect 1.5× on top, mirror
fill on bottom. PPU fallback: same centered projection (240 window).

**SCREEN modes + filters + overlays (lane R2, 2026-11-13)**:
- **3 non-split modes** (`gPortView`, TMC model `top_view_3ds.c`):
  `0 UPSCALE` = 360×240 uniform 1.5× (**default = the old FIT, unchanged**),
  `1 PIXEL-PERFECT` = 240×160 1:1 centered + black bottom, `2 STRETCHED` =
  400×240 distorted. The **menus are pinned to the 2-screen canvas**
  (`mainState == STATE_OPTIONS`) whatever the mode (§1.2 of the R2 plan).
- **Filters**: `gPortConfig.filter` applied **per texture** in
  `BgCook_Render` (`C3D_TexSetFilter`) → only the cooked BG layers are
  smoothed, the atlas (text/sprites) stays NEAREST; `0 NET` = default
  unchanged, `1 LINEAIRE`, `2` = lineaire + **LCD grid** as overlay
  (8×8 tile alpha 64, WRAP REPEAT, 1 draw/screen, native path only).
  No Pica shader (assumed limit); PPU fallback = no filter.
- **R2 overlays**: showfps (citro2d system font, probes
  `gPortPerfFrameUs`/`gPortGpuDrops`), gyro = accelerometer ±3 px added to
  `wobX/tiltY` (default OFF), rumble = visual shake N frames
  (`Port_RumblePattern`, default OFF) — the last two are zero at default so
  the board path is intact.

## 5. State

Native rendering validated (captures `azahar_shots/r9_fixed.png`,
`r12_native3.png`); Phase C Citro2D blit 23.5 → 7.9-12.9 ms; ~95 % correct
rendering on the game side; solid 30 FPS (`frame = 33441`). Open visual debt: see
**UPDATE 2026-11-08 (D15)**: canvas 256 + uniform scale + extracted HUD (P1) +
plans fix (BG2CNT) + panels fix (parks 180→600) — user: "ball/lanes
fixed, board fully playable". Remaining debt: `08` (bumpers, cave,
BALL SAVE→bottom screen, torrent, P2 popup, P3 OAM 16-bit).
`08-etat-dette-et-outils.md`.

## 6. 60 FPS path (evaluation 2026-10-31)

The sim already runs at the exact GBA rate (59.73 Hz, `frame_pacer` = 280896
cycles); presentation is paced at 30 FPS (33.4 ms). "60 FPS without
speedup" = presenting **every sim tick**, render+present budget
**16.7 ms**. The native path builds ~1 quad **per tile** (~1700 BG tiles
per strip + sprites) on the CPU — that is where the budget goes. Levers by
gain/cost:

1. **Measure first**: probes `gPortPerfFrameUs/RenderUs/BlitUs` (120 f)
   — cost 0, may invalidate the order below.
   **Live measurement 2026-11-09 (EU base, intro screen, GDB)**: `frame=33441`,
   `render=2`, `blit=27394` µs — the present is over the 16.7 ms budget → BG
   cooking is indeed the lever. To re-measure **on board** (split path)
   before scheduling the work.
2. **Cooking of static BGs**: the boards are nearly static per frame
   (sprites + a few cells: blinks, HUD) → cook each BG layer into
   **one texture per strip, versioned by VRAM write** (the tile cache already
   has `memcmp` + bank version invalidation; the PPU fallback already
   produces textured strips = structure to reuse). Quads
   ~1700 → ~10-100. **This is the 30→60 lever.** 1-2 sessions.
3. **Ball/camera interpolation (prior art `upstream/pokepinballrsEU/pc/video.c`,
   2026-11-09)**: their native build publishes frames into a pool (5 slots)
   and a render thread displays, **between two game ticks**, the ball and the
   camera at interpolated positions (`alpha` real-time over the
   1/59.73 Hz period; `interpolate` option, off = exact reference, replays
   unchanged). **The game stays strictly at 59.73 Hz** — gameplay integrity
   is not at stake. On our side: strict tick already paid (`frame_pacer`),
   free snapshots (our gVram/gOam/strip copies); what remains: lerp of the
   ball OAM coords in the rendered copy + camera offset of the strip quads +
   `interpolate` toggle (off for F5 captures). ~1 session.
   Their **separate render thread**: NOT to be ported by default (citro3d
   is single-threaded; last resort if step 2 is not enough).
4. Sprites: visible only, GBA order already in place.
5. If short: command building for strip 0/1 on both cores
   (citro3d = single-threaded, take care), 1 linear flush per frame (already).
6. 59.73 vs 60 Hz drift handled by the pacer (debt/jumps).
7. Third-party consoles: N3DS = 60 fps (existing `APT_CheckNew3DS` detector);
   O3DS = 30 fps + ball/camera interpolation (content cost, most of the
   visual comfort without the quad budget).

⚠️ **Q6 first** (see `03` §6): Spheal/Kyogre rewrite BG3 **per frame**
→ BG cooking must be invalidatable per frame (same mechanism as the
tile cache bank version, to be extended to the strips).

### 6.1 EU interpolation — closed as not applicable (recorded 2026-11-27)

Lever 3 is **not** implemented as a frame-generation feature:

- Presentation is VBlank-locked (`gspWaitForVBlank` is the simulation clock),
  so simulation ticks and presentations are both at 16.683 ms — there is no
  gap between the two rates.
- On a pacer-skipped tick the port deliberately does not wait a VBlank
  (`platform_3ds.c:321-326` sleeps only the remainder): there is no
  unsynchronized moment to draw into, and forcing a present there would tear.
- Therefore the EU `alpha` (`pc/video.c:1088-1116`) is always 256 on the
  60 Hz path: the lerp is the identity. On a skip it is 0 and the displayed
  sequence is 0,0,2,2,4,4 — evenly spaced 30 Hz, identical to 0,2,4.
- The EU gains motion because its host presents at the display rate while the
  emulator publishes at 59.73 Hz; the port has no such drift.
- Consequence: the `interpolate` key exists as the roadmap's config surface
  (`11` §3, R6) and stays **0 = exact reference**; enabling it changes
  sub-texel positioning only, never cadence. The EU guards `MAX_BG_STEP 40` /
  `MAX_SPRITE_STEP 32` (`pc/ppu.c:46-49`) are the reason a naive lerp is
  unsafe, not a fix.

### 6.2 60 FPS presentation — delivered 2026-11-28

**Root cause**: after R1's BG baking freed the CPU budget, presentation was
still pinned at 29.9 Hz — the lever was not rendering cost but the present
itself. In the native split GPU path `presenter_3ds.c` opened each frame with
`C3D_FrameBegin(C3D_FRAME_SYNCDRAW)`, which performs a full
`C3D_FrameSync` of the previous frame's GPU queue. That wait measured
**16,520 µs per present**, i.e. the whole 16.7 ms budget, before any draw ran.

**Fix**: `C3D_FrameBegin(0)` in the native split path
(`platform/3ds/source/presenter_3ds.c`). The present stays VBlank-locked; the
wait drops to ~3 µs.

**Measured (LOTUS, debug lane, ruby board, native GPU path)**:

| Probe | Before | After |
|---|---|---|
| present-to-present interval | 33,440 µs (29.9 Hz) | **16,719 µs (59.69 Hz)** |
| GPU present cost | 22,833 µs | 6,193 µs |
| GPU-queue wait at FrameBegin | 16,520 µs | 3 µs |
| band0 / band1 / FrameEnd | — | 2.5 ms / 2.5 ms / 1.2 ms |

**Proof (LOTUS)**: debug lane on the ruby board ran **600 presents / 600 sim
ticks / 600 host frames** over a clean window (no frameskip); both screens
decoded from captures show the real ruby board (79.8 % / 92.0 % non-black).
Deliverable lane final build: both lanes build clean (78 C files, 0 failures),
release ELF sha256 `6c00a4aee7eb4498ba20321e24f2dc9da8fd2e15dd79b2135ad81f60ebc4b0ec`,
boots and renders the title screen correctly on both screens, steady window
**543 presents / 543 sim ticks over 600 host frames** (1:1). Headless input
cannot reach a board in the release lane, so the 59.69 Hz figure is measured
on the debug lane — which shares the identical present code.

**Beta limit**: the present remains VBlank-locked; a present overrunning one
period re-quantizes to 2 VBlanks (documented beta limit).

**Not a speedup**: sim rate is unchanged (~59.8 Hz both before and after) —
60 fps is presentation-only, presenting every sim tick, not faster gameplay.

**Interpolation**: closed as not applicable — see §6.1. The `interpolate`
config key and the 6th options row INTERP were added as the roadmap's config
surface only; no interpolation code was written.
