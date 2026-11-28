# 08 — State, session log & open debt

*Extracted from `docs/ARCHITECTURE.md` §5-6 — end-of-session state 2026-10-29 (2),*
*kept as-is; the corresponding architecture has been moved into `02`-`04`.*
*(redirects rather than duplicates).*

## 1. Done

Phase C Citro2D (blit 23.5 → 7.9-12.9 ms), P4 sprite mix fixed (`OamDataSimple`
padding), A4 2-band split operational (OAM restaging, tile pages,
write store), camera neutralized, parks fixed, matrices in reserved blocks.
95 % correct rendering on the game side (user observation); remainder:
ball behind the frame during the *ball save* (OBJ/BG priority).

**UPDATE 2026-11-08 (commit `bc51130`, 126 patches / 0 failure)**: D15
presentation (canvas 256, uniform scale k=240/232, extracted HUD
`GpuRender_DrawHudBoard`), plans fix ("prio force" on BG2CNT = ramps → ball
above the lanes), panels fix (parks screen 180 → world 600 ×5). User:
"ball/lanes fixed, board fully playable, very good stabilization". ⚠️ The
remainder "ball behind the frame during the ball save" above is debt
**predating the priorities fix**: to revalidate in game before keeping it.

**UPDATE 2026-11-13 (lane R2 part 2 — code delivered, validation pending)**:
panel bugs **3.1** (text "keeping the old choice"), **3.2**
(pink background) and **3.3** ("OPTIONS" fragment at the bottom) are fixed at
the root — opaque box lines 20..31 + opaque glyphs (draining tile
31 let the pink backdrop show through) + `GBA_CONT_DRAW_H = height-8`
(vs the cook's `H = height + 8`, which overflowed past line 31
and wrapped to line 0); the panel sits below the window (line
19 carries the vanilla frame art) so **the window stays
vanilla-exact**. **Debt added**: (a) A/B validation not done
(emulator busy at end of session); (b) gyro thresholds and direction (±3 px,
hysteresis ≈40 raw @512/g) to be tuned **on console**; (c) LCD grid =
UV > 1 + WRAP REPEAT on an 8×8 tile → to confirm on screen (if C2D clamps
the UVs: single 8×8 pattern, visible in the corner); (d) PPU fallback = no
SCREEN modes, no Options canvas, no filters, no overlays (assumed
degradation); (e) the **US** regression broke the link
(`gOptionsCursorPositionTable_ Default` only exists in EU) → guard
`PORT_BASE_EU`: rerun `BASE=us MOD=plus_v1_1_6 build.sh` after any patch
touching a decomp symbol.

## 2. Log (arch content moved)

- **Axis R** (roots of "full red / black bottom", GDB probes, atlas reset) →
  **`04-rendu-presentation.md`** §3.1.
- **NoSplit goal + Pinball-NS autopsy** → **`03-memoire-split-board.md`** §5.
- **Restructured board split** (fills/draws in the native frame, A/B PPU/native) →
  **`04-rendu-presentation.md`** §2.
- **Axis S native sprite pipeline + camera freeze (and its removal)** →
  **`03-memoire-split-board.md`** §2.4-3.

### 2.1 Session 2026-10-29 — visual stabilization (7 roots, all confirmed by offline dump/recon)

1. **BG noise = non-GBA `flipH`/`flipV`** in `board_split.c` (nibble swap with no
   byte order / first 16 bytes) — self-consistent canon but wrong on
   display, **identical in PPU and native** → real GBA flips (509/928 cells
   repaired in strip 0).
2. **FPS 30→20 = `ApplyBg1Art`** O(dirty tiles × cells) ×4 fills after
   the indicator gates open → inverted to O(cells).
3. **Missing sprites = gates `cameraYViewport >115/>130/>168`** of
   `ruby_process3_entities.c` (boxer/linoone/launcher never called at YV=80) +
   sapphire ×7 including **inverted shapes `if (0x76 < YV)`**.
4. **Softlock catch/cases missing = YV freeze** (banner scroll + threshold >138) →
   freeze removed; verified: `cameraYViewport` is only used for gates/
   `hudSpriteBaseY`/debug, **never for positions**.
5. **Ghosts = force-TRUE A4** (all groups active each frame = overwriting the
   GBA state machine) → force-TRUE **patches removed**, original semantics
   restored + culling opened: process0 ×14, indicators ×81 `hudSpriteBaseY`,
   edge/launcher, ruby/sapphire process3.
6. **VRAM wipe (`FadeOutScreen` 0x18000) routed without the size** → memset 96 KB
   from `sOrig3` = BSS smash + zero store → `gba_ResolveCopyDest(addr,size)`:
   routed only if the write fits in the zone (otherwise gVram display).
7. **Pool hardening**: 1023 tiles (10 bits − free bucket), slot 0 = reserved
   zero tile, OOM → sentinel 0xFFFF, per-zone **re-capture** kept by an
   invariant (`ZoneMapsPristine`, measured on the binaries of the 2 fields).
   Tools: `platform/tools/gdb/` (`dump_board.gdb` + `check_board_data.py` =
   **assert of the BG data layer** — invisible to the PPU-vs-GPU diff,
   `obj_state` + `parks_audit`, `dma_obj_watch`).

User result: "Almost everything is fixed, the game is playable, no more
ghosts, massive improvement" — capture `session_finale_2026-10-29.png`,
solid 30 FPS (`frame = 33441`).

### 2.2 Session 2026-10-29 (2) — board launchers (94 patches / 0 failure)

1. **L1 launcher "sprite alpha" closed**: identical OAM X oracle/port (the
   x=240 cut is a legitimate GBA one); real root = **palette slot 11 shared**
   (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`, only one winner per frame chosen
   by `if (cameraYViewport < 170)`) — 2 "culling" patches in disguise forced the
   wrong frame → restored. ~1 s glitch during flight = pure GBA (oracle
   identical; visible only on our side because the 2 screens render everything) →
   **accepted** (same root as the "nest fire" bugs).
2. **Capture grid**: culling threshold `baseY >= 200` expressed in GBA
   screen (160 px) became a park in **world** coordinates with `cameraYOffset=0`
   → world positions [200,448) parked at 600. **13 sites → `>= 448`**
   (portrait/catch/launcher) — cases at world Y 292-333 recovered.
3. **Board blinks**: `build.sh` assembled `data/*.s` with the decomp include
   **unpatched** → dead `0x6008xxx` ring macro (unrouted zone, rewritten by
   `Fill`); fix = overlay includes + `__ASSEMBLER__` guards on the 3 overlays +
   macro without C suffixes (GAS) → **149 keys `0x0602xxxx` in `rom_2.o`**
   (proof), lamps/holes/trap/power-up/saver/arrows blink.
4. **Pikachu gauge**: GBA park `baseY=180` (OAM y=164 ≥ 160 = hidden) outside the
   A4 `200→600` sweep → reset `180→600` (the slide event remains);
   `parks_audit` widened to `{160,164,168,180,184,200,244}`.

## 3. Open debt (state at end of session 2026-10-29 (2))

- **N1 — Shop UI bar (evo shop) stuck on the bottom screen**: persists until a
  "clean" event (catch'em) → **1st item next session** (scene to
  reproduce; suspect = shop UI group never disabled on shop exit).
- **Field select: missing elements** — non-split scene, never investigated (L3).
- **Unconverted park family** (watch list): `to_be_split` 632/672/674/711/…,
  `pichu_entity` 283/391, `portrait_display` `>=180` clamps,
  `groudon/kyogre/rayquaza` (`>= 200` in screen, bonus scenes not exposed) —
  see HANDOFF §6; `parks_audit` widened.
  **→ `portrait_display`: `>=180/200` clamps RESOLVED on 2026-11-08**
  (5 patches → 600; scene anchors 267/300/333 kept = correct world
  positions of the center hole).
- **Y=232 seam straddle** (sprites crossing — the Pinball-NS case).
- Validation of **sapphire** (inverted gates + FX 44-47) and confirmation of the
  end-of-game wipe (`watch &sOrig3` silent, `RECAP=0`).
- **Invisible bumpers** (item 6 §5.5 ARCHITECTURE — **confirmed open by the
  user 2026-11-08**): bump zones active while the bumper Pokémon
  are no longer "in the pond zone" — activation logic
  (`ruby/sapphire_collision.c` + `main_board_bumpers.c`), not a display fix.
- **Hatch cave**: display always wrong — carryover of the 8 px offset
  (suspects: asm anchors of the tables / sapphire tilemap `defines.h:89` /
  renderer composition).
- **"BALL SAVE" frame → bottom screen** (user decision) = **P2**: during
  `MODE_CHANGE_BALL_SAVER` the popup is camera-framed → spot the popup in the
  bottom strip (jvppbport model). **Resolved for both roulettes 2026-11-26**
  (see `docs/doc_eng/TODO.md`): the GBA center screen is composited as one
  popup over the split bands; the picture's 32 interior rows are blitted and
  the 1 px border is synthesized because the captured frame ring carries
  GBA blend ghosts the port cannot alpha out.
- **Center hole torrent suction missing**: direct game writes into the
  ring (0x8000..0xD800) — neither routed nor dirty → center window
  content never refreshed (leftover VRAM purge).
- **P2 (popup layer) then P3 (16-bit OAM)** = levers for items N1 / field
  select / edges / BALL SAVE — see TODO block (7).
- **Part B — IPS/data/languages**: `05`/`06`/`07` above, to be implemented
  after the visual items.

## 4. Upcoming (order Part A → B)

**P2 (popup layer: N1 + BALL SAVE + banners/portraits) → P3 (16-bit
OAM: field select + edges)** → bumpers (logic) → torrent (ring
writes) → straddle → BLDCNT/BLDY blend (R4) → FastCells
batching if Old3DS (R6) → A7 native HUD + view_policy (Axis 4) → sound (agbplay) →
**Part B** (`06` §6: B0 → B1 → B2 → B2b → B3 → B4).

## 5. Tools

- `platform/tools/build.sh` — full chain (assets/overlay/compile/data/link/3dsx);
  patches in `platform/common/port/patches.json`; link `-lcitro2d -lcitro3d -lctru`.
- `platform/tools/azahar_debug.sh` — run/shot/stop (⚠️ never `pkill -f azahar`,
  use the `[a]zahar` patterns; captures to `/tmp/opencode/azahar_shots/`).
- `/tmp/opencode/b3/` — B3 harness vs mGBA (`b3_compare.py`, `--offset 370`),
  GDB probes (`probe_a4s1.gdb`, stub `:34567`, `gPort*` symbols).
- `platform/tools/gdb/` — `dump_board.gdb`, `check_board_data.py` (BG data
  layer assert), `obj_state`, `parks_audit`, `dma_obj_watch`.
- `platform/tools/gen_parks.py` — sweep of literal `baseY` parks (portrewrite
  rule r.3); `platform/tools/gfx_segmenting/` — gfx asset cutting
  (Part B); `platform/tools/gdb/probe_state|probe_sprites|probe_bd.gdb` —
  targeted probes (states/actives, sprites, strips) on the :34567 stub.
- **Azahar capture without stealing focus**: internal Ctrl+P →
  `~/.local/share/azahar-emu/screenshots/` (run `AZAHAR_QT_PLATFORM=xcb`
  for xdotool — window "Azahar <ver>", not "Qt Selection Owner").
- References: `upstream/emerald-3ds` (native video engine + builder), `upstream/gbarecomp`
  (static recompilation, IPS launcher), `upstream/zelda-tmc-3ds` (VirtuaPPU,
  Citro3D patterns, dual-region EU), `upstream/Pinball-NS` (GBC split), `upstream/3dbrew`.
