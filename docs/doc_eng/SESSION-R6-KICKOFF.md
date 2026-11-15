# SESSION R6 — 60 fps + ball/camera interpolation (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisite: R1
> delivered** (BG baking — the quad budget is freed up); R4 recommended.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **lane R6 — 60 fps + interpolation** (`docs/arch/
11-roadmap-beta.md`, milestone 0.9; detailed plan `docs/arch/04` §6).

### Project status (30 s)

- BASE=eu default; R1 delivered: BG baked per band (1 quad/layer), quad
  atlas sprites, presentation at ~30 fps (`gPortPerfFrameUs = 33441`). The sim
  already runs at the exact GBA rate of 59,73 Hz (`frame_pacer`, 280896 cycles).
- `.cia` N3DS-boosted (804 MHz/L2/core2). Live intro measurement: blit=27394 µs
  (to re-measure on board post-R1).

### Mandatory reading (order)

1. `docs/arch/04` §6 (60fps plan, levers, live measurement) + `arch/11` §3 R6 ;
2. **Prior art (the reference)** — `Refs/pokepinballrsEU/pc/video.c`:
   real-time alpha (L1088-1106: `(now − frameTime)/(1/59.7275)×256`,
   clamped [0,256]; redraw only if publish/alpha/view change);
   `pc/ppu.c`: `Lerp` (L135-139), `BgOffsets` (L566-587: BG scroll
   interpolated **only if |Δ| ≤ MAX_BG_STEP 40 px/frame** — beyond that =
   cut), `PrepareSprites` (L183-199: sprites lerped if same OAM shape and
   |Δ| ≤ MAX_SPRITE_STEP 32); **golden rule** (L7-10): tiles, palettes,
   sprite frames and blend registers NEVER interpolated — everything comes
   from the most recent frame;
3. Our loop: `platform/common/port/game_loop.c` (`Port_FrameHook`,
   pacing), `frame_pacer.c`, `platform/3ds/source/platform_3ds.c`
   (`gspWaitForVBlank`, double-blocking forbidden), `presenter_3ds.c`
   (bands, VOFS/HOFS, R1 layer quads), `board_split.c` (restaged OAM).

### R6 specification

1. **Presentation at every tick** (30→60): the sim renders one tick, the
   presenter presents that tick; budget measured post-R1 (probes) — if the
   native path exceeds 16.7 ms on a board, log it (the thread/core2 lever is
   the LAST resort, `04` §6.4);
2. **Positions-only interpolation** (toggle `gPortInterpolate`, default ON
   on N3DS; **OFF = exact reference** for F5/oracle captures):
   - ball + sprites: lerp of positions in the restaged OAM BEFORE
     quad emission (same OAM shape between prev/frame, threshold 32);
   - camera (BG scroll): offset of the baked layer quad in **float UV**
     (R1 layers are baked 1:1 world → a sub-texel shift of the
     quad is seamless), threshold 40 = cut;
   - everything else (tiles, palettes, sprite frames, blend): current
     frame, never lerped;
3. **prev/frame snapshots**: on the GBA machine side these are OUR copies — capture
   per frame the OAM coords + BG offsets (no 5-slot pool nor threads:
   keep 2 frames);
4. **Tiers**: N3DS = 60 + interpolation; O3DS = 30 + ball
   interpolation (the comfort without the quad budget) — the `APT_CheckNew3DS`
   detector exists (`platform_3ds.c:142-166`);
5. **Non-regression**: options off → images bit-identical to today;
   game replays/determinism intact (interpolation only touches
   the display).

### Validation / deliverables

Before/after probes on intro + ruby + sapphire + one Q6 bonus board
(spheal/kyogre), exact captures (options off) identical, visibly smooth
(options on), docs (`04` §6 status, `11` R6 ✅, TODO/HANDOFF), commit + ff
master. Negative scope: no R2/R3/R5, no render thread (unless
measurement proves otherwise), no gameplay changes.

---
*(Generated 2026-11-09 — `7039c95`.)*
