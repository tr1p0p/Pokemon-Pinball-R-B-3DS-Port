# SESSION R1 — BG band baking (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session (repo up to date:
> `eu-integration` == `master` == `748d0d2`).

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**, working
base). This session runs the **lane R1 — BG band baking** of the roadmap
`docs/arch/11-roadmap-beta.md` (milestone 0.6). Double objective:

1. **Kill the "grid"**: N3DS beta artifact = visible tile grid
   (seams of the 8×8 quads placed at fractional scale k=240/232 ≈ 1.0345,
   UVs at the edges without half-texel inset, backdrop showing through
   between quads — H1, diagnosis 2026-11-09);
2. **Make the quad cost drop** (~1700 quads/BG/band → ~10-100: 1 quad
   per layer per band) — prerequisite of the 60fps lane (`04` §6).

### Project status (30 seconds)

- Default build **BASE=eu** (native multilingual EU decomp,
  `Refs/pokepinballrsEU` pinned with `upstream_eu.lock`); `BASE=us` = non-
  regression bench (161/0) + `MOD=` variant. Green builds: EU 78/78 → 3dsx
  9.7M → cia 4.5M. Alpha→beta validated by the user (dex 5 languages,
  portraits, sprites OK).
- ACTIVE rendering = native citro3d path "1 quad per tile" from a 1024²
  RGBA5551 atlas (16384 8×8 slots, memcmp invalidation + palette version);
  FALLBACK = VirtuaPPU CPU 2 passes to `sFrameTex`/`sBandTex1` (512×256) —
  per-band texture structure **already there** to reuse. Split 240×448 into
  two bands 232+216, OAM restaged ≤128/band. Constant 30 fps.
- Live probes (Azahar GDB stub :34567): `gPortPerfFrameUs/RenderUs/BlitUs`
  (intro measurement: 33441/2/27394 µs — presentation exceeds the 16.7 ms
  budget), `gPortGpuDrops` (to read on console during the grid: if drops →
  H2 quad budget takes precedence over H1, but R1 fixes both).

### Mandatory reading BEFORE any code (in order)

1. `docs/arch/11-roadmap-beta.md` §2-3 (R1, sources of inspiration);
2. `docs/arch/04-rendu-presentation.md` §1-6 (current chain, 60fps path,
   Q6); `docs/arch/03-memoire-split-board.md` §6 (R0/split, VRAM budgets);
3. `docs/PRATIQUES.md` (project rules); `docs/arch/08` (open debt);
4. References (never modify, read only):
   - `Refs/pokepinballrsEU/pc/ppu.c`: `FetchTextRow` (L218-277 — composing
     a BG line with exact GBA semantics, transparent = 0x8000),
     `Band` rowKey/lineKey cache (L353-366, L676-704 — refetch only dirty
     lines), `RenderOutLine` (per-pixel priorities/blend);
     `Refs/pokepinballrsEU/pc/gba_bios.c` `CaptureLine`/`RunLine` (L59-87,
     L238-269 — **the IO registers per scanline** exist in this game:
     blend/mosaic mid-frame, shop panel, cutscene bars);
   - `Refs/jvppbport/JVPPBPort/src/staticview.c`: `PortStreamedWrite`
     (L368-421) + `sRowTiles[56][0x400]` — the GBA only keeps 22 rows of
     board tiles in VRAM out of 56 (wrap `(r+10)%22`); the port keeps a
     full copy UPDATED by DMA interception; `sLit`/`sLitSet` (L60-71,
     L394-417) = "lit" tiles (arrows, H-O-L-E, Saver) re-journaled and
     **re-applied immediately** after each row reload (the
     anti-flicker fix); `PortBoardBuffersWritten` (L324-335, called from
     bios.c on LZ77) = invalidation on VRAM write;
   - `Refs/emerald-3ds/3ds_port/src/3ds_video.c` L4345-4420: rendering of
     each BG layer into a whole 1:1 offscreen target then scaled once per
     layer (a seam is impossible there) — the architecture argument.

### R1 specification (what to build)

- **Per band (232 / 216) and per BG layer (BG0..BG3)**: a dedicated
  RGBA5551 texture (≈256×232+256×216 ×4 layers ≈ **0.94 MB** linear — to
  check against the budget; the 2 MB atlas remains for sprites/OBJ);
- Composition with exact GBA semantics (tilemap + atlas tiles OR direct
  gVram decoding — implementation's choice, document the trade-off) with
  **per-line dirty tracking** (rowKey model: hash/key of the tilemap line
  + VRAM/palette state of its tiles); the vertical scroll slides over
  lines already baked;
- **Invalidation**: hook into VRAM writes (the routing
  `gba_ResolveCopySrc/Dest` of `gba_mem.c` + the shadow keys
  `port_BoardSplit_RouteVram` already exist) → mark dirty the lines of the
  touched bands; palettes via the existing `palVersion` mechanism;
- **Q6 guard**: Spheal/Kyogre rewrite BG3 **per frame** → these layers
  must be invalidated every frame (accepted cost, measure it);
- **Per-scanline registers**: if BLDCNT/BGHOFS/blend change mid-frame
  (windows, cutscenes), cut the baking band at the lines where they
  differ (runs of identical lines) — do NOT bake over a mid-frame effect;
- **Output**: 1 quad per layer per band (integer UVs, scroll = texel
  offset), OAM sprites **unchanged** (current atlas quads), existing HUD
  extraction unchanged; behind a `gPortCooked` (new toggle probe, default
  on after validation; the per-tile path kept as fallback);
- **Hard invariant**: zero modification of game code (D14 wall), PPU
  fallback intact (`gPortNativeGpu`), vanilla bit-exact (the US build
  stays green).

### Proposed work plan

0. Read docs+refs, write a mini implementation plan in the report;
   **lane D DELIVERED — use `DEBUG=1 ./platform/tools/build.sh all`**:
   direct warp to the 8 boards (cfg `sdmc:/3ds/pinball_debug.cfg`,
   `field=kyogre|…`, `mode=catch|…`, trace `sdmc:/3ds/pinball_debug.log`),
   combo SELECT+↑+R = native debug menu (ball movement/speed). Ideal to
   measure Q6 (Spheal/Kyogre) without going through the intro —
   `docs/SESSION-D-KICKOFF.md`;
1. Measure the initial state **on board** (probes + `gPortGpuDrops`,
   intro AND ruby in game) — re-fix H1/H2 by measurement;
2. Bake BG1-3 first (most static), BG0/HUD afterwards if useful;
3. `gPortCooked` toggle + validation: Azahar before/after captures (the
   grid must disappear), before/after probes, harness
   `platform/tests/b3_compare.py` vs oracle;
4. Sapphire/bonus boards: check Q6 (BG3 per frame) and the real cost;
5. Docs updated at the end: `04` §5-6 (new architecture), `11` (R1 ✅),
   `08` (residual debt), `TODO`/`HANDOFF` (session block) — then commit
   (repo style, one long descriptive line, clean tree, `Refs/` never
   committed) and fast-forward `master`.

### What the session does NOT do

No 60fps (R6), no options/filters (R2), no UI (R3), no mods (R5), no
modification of the decomp or of `Refs/*`, no renumbering of the patch
wall. If H2 (drops) is confirmed dominant by measurement, the budget fix
(`C2D_Init`) is allowed **in addition**, never instead of R1.

---
*(Generated 2026-11-09, end of beta-diagnostic session — commit `748d0d2`.)*
