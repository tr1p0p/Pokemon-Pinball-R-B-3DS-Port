# SESSION R2 — Options, filters, 3DS keys + gyro (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisites: R1
> delivered** (per-layer textures → filters become a sampling choice);
> ideally R4 (Sapphire parity).

> ## STATUS 2026-11-12 — part 1 delivered, SCOPE CORRECTED
> **Read `docs/SESSION-R2-PLAN.md` BEFORE the prompt**: part 1 already
> delivered (`gPortView` views, `pinball.cfg`, panel built into the Options
> screen + navigation validated) and **3 scope corrections from the user**:
> (1) priority to **TMC-style display modes** (stretched/pixel-perfect/
> upscale — `Refs/zelda-tmc-3ds`), (2) **all menus under JVPPBPort
> 2-screen canvas logic**, Options screen fixed on both screens,
> (3) the panel text bug (a cached value overlapping) noted §3 of the
> plan. The spec below remains valid for everything else.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **lane R2 — options/filters/3DS keys/gyro**
(`docs/arch/11-roadmap-beta.md`, milestone 0.7).

### Project status (30 s)

- BASE=eu default, R1 delivered (BG band baking, `gPortCooked` toggle),
  R4 sapphire at parity. Presentation: per-layer×band textures + 1
  quad/layer (current NEAREST sampling), atlas quad sprites.
- m4a audio runs in the game (m4a_port CPU); no ndsp.
- The `.cia` is N3DS-boosted (804 MHz/L2/core2, RSF `pinball_cia.rsf`).

### Mandatory reading (in order)

1. `docs/arch/11-roadmap-beta.md` §2 (sources) + `arch/04` (presentation);
2. **Options model** — `Refs/pokepinballrsEU/pc/settings.c`: flat struct
   `PcOptions` (host.h L71-95), key→field table `sEntries` (L11-39),
   defaults (L46-58), video options applied instantly;
3. **Menu inside the game's Options screen (JVPPBPort style)** —
   `Refs/jvppbport/JVPPBPort/src/screenmenu.c` (boxes L1-35: PINBALL KEYS /
   SCREEN / MENU KEYS, `PortOptionsRowChange` L306-375) +
   `JVPPBPort/src/ppu.c:849-1078` (`DrawOptionsPanel` rebuilds the panel
   from the Options screen backgrounds themselves: banner, tab
   cut to the name's length, stripes taken even/odd so as to
   join up, rounded bottom — `PanelSource` L906-967; text in the game's
   font, arrows, hand cursor parked off-screen by `options.c` and redrawn
   `ppu.c:1051-1076`) + `options.c` hooks (L36-42 `CURSOR_POS_PORT_SCREEN`,
   L231-260, L525-560 key capture);
4. **Rumble** — `Refs/pokepinballrsEU/src/gbplayer.c` `PlayRumble` (L201-213)
   + `pc/hooks.c` `PcHook_Rumble` (L129-133) + `pc/input.c` L349-370 (table
   pattern→(motor, frames)): transferable;
5. Our input: `platform/3ds/source/main_3ds.c` (`Platform_UpdateInput`
   → `REG_KEYINPUT`), `platform/common/port/game_loop.c`, dual-tree patches
   (`platform/tools/apply_port_patches.py --base`, S3 mechanism proven);
6. 3DS gyro: check in the installed libctru (`/opt/devkitpro/libctru/
   include/3ds/services/hid.h` — `hidGyroRead`/`hidAccelRead`/`hidCstickRead`)
   and the `Refs/3ds-examples` example if present.

### Specification R2

1. **Persistent options**: `sdmc:/3ds/pinball.cfg` (key=value, `sEntries`
   model), **atomic `.tmp`+rename** write (model
   `Refs/jvppbport/JVPPBPort/src/sram.c:86-112`); read at boot, defaults =
   exact vanilla behaviour (no option changes the game by default);
2. **Menu built into the game's Options screen** (no separate overlay):
   GBA-style boxes drawn with the Options screen art (JVPPBPort port
   via dual-tree patches — **careful: EU `options.c` differs from US
   (language entries), generate the `eu` variants with the S3 mechanism**);
   entries: DISPLAY (FILTER <NEAREST/LINEAR/GRID>, SCALE if useful),
   CONTROLS (Circle Pad/ZL/ZR/touch mapping), GYRO <OFF/ON> (sensitivity),
   RUMBLE <OFF/SHAKE> (translate patterns → brief visual shake, off
   by default);
3. **Filters**: NEAREST (default) / LINEAR / LINEAR + light LCD grid
   (generated alpha quad overlay — subtle, bounded, `lcd.c` JVPPBPort
   style but GPU-side); on per-layer textures (R1) sampling is a per-quad
   choice — no D3D shaders (Pica ≠ D3D, an assumed and documented limit);
4. **Gyro = tilt**: tilt the console → the game's tilt/nudge action (threshold
   + hysteresis, ON/OFF option + sensitivity); the game has a button tilt
   action (JVPPB `input.c` maps it to the keyboard) → synthesize REG_KEYINPUT;
5. **Mappable 3DS keys**: Circle Pad (menu/nav), C-Stick, ZL/ZR; key
   capture in the menu (`options.c` L525-560 model);
6. Existing debug toggle (probes) exposed in the menu (showFps).

### Validation / deliverables

Menu navigable with the pad, options persisted and reloaded, gyro tilt
working (console or Azahar? note the emulation limit — test on
console), filters visible without degrading readability, **default =
exact vanilla** (before/after captures identical with options off). Docs
(`11` R2 ✅, `04` §filters, `08`, TODO/HANDOFF), commit + ff master. Negative
scope: no pokédex/screens (R3), no 60fps (R6), no gameplay change.

---
*(Generated 2026-11-09 — `7039c95`.)*
