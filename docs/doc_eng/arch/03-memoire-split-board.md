# 03 — GBA memory & split board

*Extract from `docs/ARCHITECTURE.md` §3.2-3.3 + Split/Axe S sections of §5 — updated in session 2026-10-30.*

## 1. GBA memory — `platform/common/port/`

- `gba_mem.c`: `gIoMem / gEwram / gIwram / gBgPltt+gObjPltt / gVram / gOamMem`
  + **copy resolution** (D1: DMA to native symbols via
  `gba_ResolveCopyDest`); `gba_ResolveCopyDest(addr, size)` routes the write
  **only if it fits in the zone** (otherwise `gVram` display) — root of the
  VRAM wipe bug (96 Kb memset from `sOrig3` = BSS smash).
- `gba_ram.c`: the IWRAM/EWRAM/SRAM symbols that the GBA ld scripts would place;
  carries the `_Static_assert` layout checks (see `02-jeu-overlay-patchs.md` §3).
- Copy hooks → dirty + shadow keys (consumed by the split and the renderer's
  tile cache, `04-rendu-presentation.md`).
- `board_split.c/h` (A4): the split manager.

## 2. Split board — `board_split.c`

### 2.1 Absolute world (Option A)

Camera neutralized, `baseY` = world everywhere; OAM restaging per band
`wy = yOffset + baseY`, Y wrapped on exit (`y ≥ height → −256`).

### 2.2 Tile pages per band

- The 56 rows of the board are **resident in RAM** (`gBoardBGTileBuffer/Alt`);
  the GBA ring (WRAP_ROW %22) is dropped.
- `BuildBand` re-encodes the cells into a per-band pool (depallette/flips);
  `Fill(band)` writes pool+map into `gVram` (the band's line range).
- **Dynamic writes** (lights, traps): macro `BG_ADDR_FOR_BOARD_WRAP`
  → key `0x06020000 + d*1024 + x*32` routed into a store (RouteVram),
  merged into the map at every fill.
- **Real GBA** flips (the non-GBA nibble-swaps were the root of the "BG noise"
  — 509/928 cells repaired in band 0).

### 2.3 OAM restaging

Sprites grouped by bands, affine matrices in the reserved blocks 24..31
(entries 96..127), sprites capped at 96.

### 2.4 Link with the renderer (Axe S, resolved 2026-10-29)

OAM staging (`RestageOam` = cap/slots) is **removed from the native path**; the
renderer reads the game structures directly:

```
buildObjWindow(worldY0, height)  1×/band  (!active filter, world window)
→ gOamBuffer[id].y + (group->baseY & ~0xFF)   (position written EVERY FRAME
  by the entity's process + reconstruction of the GBA u8: ball 362 → 106+256,
  parks baseY 600 naturally outside the window)
→ drawStagedObjs(prio)  (descending ids, GBA order)
```

`RestageOam` remains for the PPU fallback alone.

**Registers set per band (2026-11-08)**: VOFS = world origin + wobble Y;
**HOFS = wobble X alone** (`tiltX + screenShakeX` — `cameraBaseX` removed from
the BG, carried over to the sprites via `sObjXOff` = world X delta); **BG0 cut
from the bands** (HUD extracted by `GpuRender_DrawHudBoard`); native priorities
left as they are (BG3=3 / BG2=2 / BG1=1 — the old "force" touched
`io[0x0C>>1]` = BG2CNT, `PIEGES.md` P-k).

## 3. Culling — gates systematically opened

The camera freeze (`cameraYViewport = 80`, patch64) was **removed**
(2026-10-29): it blocked the key logic on `YV` (banner scroll = catch sequence,
`>138` threshold of `CheckCatchTileRevealState`) → softlock. Replaced by
**systematically opening the culling gates**: process0 ×14, indicators ×81
(`hudSpriteBaseY`), edge/launcher, ruby/sapphire process3 (inverted forms
`if (0x76 < YV)` included).

Verified: `cameraYViewport` serves **only** the gates / `hudSpriteBaseY` / debug —
**never positions** (`cameraYOffset = 0` + `cameraXOffset ≈ 0` remain the
position terms).

## 4. "Hidden" parks convention

The GBA hid sprites with off-screen `baseY` (OAM y ≥ 160). In absolute world
(camera at 0) these positions become visible → sweep `≥ 200 → 600` (and
`180 → 600` pikachu gauge), and the on-screen culling thresholds
`baseY >= 200` redated to `>= 448` in world (13 sites: portrait/catch/launcher).

`parks_audit` monitors `{160,164,168,180,184,200,244}` — **family not
converted** (in debt: `to_be_split` 632/672/674/711, `pichu_entity` 283/391,
`portrait_display` clamps `>=180`,
`groudon/kyogre/rayquaza` — see `08-etat-dette-et-outils.md`).

## 5. NoSplit goal (reaffirmed 2026-10-28)

Like `upstream/Pinball-NS` (GBC "full table" mod): the whole table = **one**
continuous field**; on 3DS, the 2 screens compose the world 0..447 (bands 232/216,
D2) — exactly the behavior of the previous PPU build. Reference architecture
(session "Autopsie Pinball-NS single field", `ses_e809088a7ffeu7G9muCZiazQsC`):
composition by bands (136+144+10 lines), 1:1 copy with no scaling, explicit crop
at the head of the top band, one OAM per page, local Ys per band, HUD in a
dedicated band, boundary handled on the sprite side (ball halo).

## 6. Two-screen boards strategy (evaluation 2026-10-31, D14)

The split-board is a **3-layer sandwich** — the key to everything that follows:

```
① LOGIC (source wall)     the 94 patches: world camera (cameraYOffset=0),
                          culling >=448, parks converted → the game "sees" the
                          whole board 240×448 instead of a 240×160 window
② BOARD (game, decomp)    per-field dispatch: ConfigureBoardProcessesForField()
                          + gBoardProcPairs[7 slots] + BoardStateDispatcher
                          (init/update/teardown) + data (collision, palsets,
                          BG LZ77, sprite groups)
③ PRESENTATION (split)    bands 0/232 (232+216) → top 400×240 / bottom 320×240
```

- **Split ↔ board orthogonality**: layer ③ does not know the board's identity —
  any board that respects the VRAM/OAM/palette contract (GBA writes) inherits
  the split. **But layer ① lives in the wall**: a patched mod binary does not
  contain our 94 patches → "running the patched ROM" (recomp) would lose the
  split unless it were re-implanted in hooks **per binary**. Hence D14: GBA
  contract kept, mod boards **ported into source** (targeted decompilation).
- **The bonus boards are already in the wall**: `spheal/kecleon/dusclops_process3`
  + legend scenes `groudon/kyogre/rayquaza_process3` are compiled into our binary
  (pals/collision/BG data present). They are out of play by **debt**, not by
  absence: field select (L3) never investigated, "unexposed" scenes (`08` §2),
  **Q6 = Spheal/Kyogre rewrite BG3 per frame** (the hard case of the split:
  BG layer invalidation every frame on the 2 bands).
- **PLUS** adds ~2 bonus boards: dissection of the patched ROM needed
  (dispatch + `*_process3` + art — the art is **not** in the expected 32 Kb LZ
  format: 0 new block measured, format to identify).
- Retained work order (lanes): **B1 vanilla boards → B2 60 perf →
  B3 PLUS boards**, detailed in `01-vision-et-decisions.md` §4.
