# SESSION R2 — PLAN + STATUS (lane R2: options/filters/3DS keys/gyro)

> **R2 relay doc.** Mandatory reading alongside `docs/SESSION-R2-KICKOFF.md`
> (original spec). **Status as of 2026-11-13 — part 1 AND part 2 CODE
> DELIVERED; visual validation pending** (the emulator was busy with the
> user at the end of the session — see §4A); the scope was **corrected by
> the user** (see §1).
> Reference sessions: 2026-11-10/12 (part 1) + 2026-11-13 (part 2),
> R2 commits on `eu-integration`.

---

## 1. CORRECTED SCOPE (user verdict, 2026-11-12 — **takes priority over**
   the original kickoff spec)

1. **The most important option of the lane = the display/render mode of
   the screens**, not the filters. Exact model: `Refs/zelda-tmc-3ds/` —
   `src/port/port_runtime_config.h` (`PortAspectMode`: stretch/fixed-ratio,
   integer `WindowScale` 1..N = pixel-perfect/upscaled, `InternalScale`,
   `UpscaleMethod`) + `port_imgui_display_tab.inc` (UI). So the **ECRAN**
   row of the panel must offer: **STRETCHED / PIXEL-PERFECT / UPSCALE**
   (and not just FIT/GBA/2ECRANS); the filters (NET/LINEAIRE/GRILLE) become
   a secondary option.
2. **All menus MUST follow the JVPPBPort logic**: continuous canvas on the
   **2 screens** (PC model = linked double display "no-split",
   `PortRenderBegin/End` + `portMenuSize` in `Refs/jvppbport/JVPPBPort/src/
   ppu.c`). The Options screen is **fixed on 2 screens** (no view toggle).
   What "matters" for display is the **board / center of the gameplay**
   (existing split, untouched).
3. **Known text bug**: the panel's value text keeps the previous choice in
   memory and **overlaps** — see §3 (bug 1).

## 2. DELIVERED (part 1 — session 2026-11-10/12)

- **Presentation views** (`presenter_3ds.c`, ~40 l.): `gPortView` 0/1/2
  on non-split scenes — 0 = FIT+historical mirror (exact vanilla, default),
  1 = GBA window 1:1 centered top, 2 = straddling canvas (top 0..239,
  continuation 160..239, bottom 240..255 of the BG maps; anchor re-aligned
  "continuous through the hinge"). Board (split/VOFS/wobble) **never
  touched**.
- **Persistent config** (`platform/3ds/source/config_3ds.c/h`):
  `sdmc:/3ds/pinball.cfg` read at boot (`Config3DS_Load`, before
  `Platform_Init`), atomic write `.tmp`+rename (`Config3DS_Save`) — keys
  `view= filter= gyro= rumble=` (last 2 inert, step 4).
- **Options panel integrated into the game's Options screen**
  (`platform/3ds/source/options_panel_3ds.c`): 4 rows (FILTRE/ECRAN/
  GYRO/SECOUSSE) in BG0 tile rows 19..22 (y152..183, below the vanilla
  BUTTON CONFIG box), JVPPBPort string-art font (CC0) converted to 4bpp
  tiles (auto outline, tile base 192 — beyond the 192 tiles of the baked
  text, max referenced 148), palette 0 (idx1 white / idx2 outline = the
  game's text look), cursor slots 7..10 repositioned each frame.
  Single hook: `patches.json` → `src/options.c` `case OPTIONS_STATE_MAIN`
  → `PortOptionsPanel_Frame()` (prototype in the overlay layer
  `platform/common/port/include/gba/gba.h`).
- **Full navigation validated in session**: DOWN@6 enters the panel, DOWN
  inside the panel = intercepted (vanilla **inert** on slots 7..10 in
  STATE_MAIN: `cursorPosition++` bounded `<6`), UP = vanilla (7→6),
  B = vanilla (unconditional), A/←→ = cycle value + `Config3DS_Save`,
  A@CREER = vanilla EDIT sub-screen (table restored + cells cleared, state
  3 checked against the enum), A@vanilla rows 0..5 = panel cleared before
  the BGM/SE sub-screen.
- **Annotated template file**: `platform/3ds/pinball_debug.cfg.example`
  (view/filter/gyro/rumble/showfps + field/mode/lang/seed training).

### Mechanisms to know ( high rediscovery cost )

- **Display source of truth = `gPortView`** (volatile probe, presenter).
  `gPortConfig.view` = persisted copy. Panel/label read `gPortView`,
  `Config3DS_Save` persists `gPortView`. The debug knob (`trainer.c`) only
  touches `gPortView`.
- **2 cfg files, 2 scopes**: `pinball.cfg` = all builds (`config_3ds.c`);
  `pinball_debug.cfg` = **only `DEBUG=1`** (`trainer.c`, inert otherwise).
  Azahar reads `~/.local/share/azahar-emu/sdmc/` (not the real sdmc of the
  console).
- **Vanilla `options.c` navigation** (EU): slots 0=BGM 1=SE 2..5=TYPE A-D
  6=CREER 7..12=EDIT sub-screen (free in STATE_MAIN) 13/14=rumble GBP;
  DOWN never passes 6; UP = `--`; enum `stateMain` MAIN=0 BGM=1 SE=2
  BTNCFG_SELECT=3 BTNCFG_INPUT=4.
- Builds: `DEBUG=1 ./platform/tools/build.sh` (training) vs without
  (normal); harness `azahar_debug.sh run/shot` + GDB stub `:34567`
  (prints via `x/wd &gPortView`).

## 3. KNOWN BUGS (status 2026-11-13: 1, 2, 3 FIXED in part 2)

1. ~~**Panel text that "keeps the previous choice" and overlaps**~~
   **FIXED**: the root cause was not a forgotten clear but
   TRANSPARENCY — `PanelBox()` repaints the whole row before the text
   (obsolete glyphs disappear with the background), and the text tiles are
   now **opaque** (background = idx2, no more 0 = pink backdrop between
   the glyphs). Clearing to tile 31 (the old fix) let the pink show
   through: no longer do it.
2. ~~**Pink background** behind the panel~~ **FIXED**: ROM proof —
   `gOptionsText_Tilemap` rows 19..31 = blank tile 31 (transparent,
   → BG1 → backdrop idx0 = pink `0x7D9F`) and row 19 (y152..159)
   is **still inside the window** (vanilla frame art, BG1 0x25/0x01).
   Hence: panel moved down to rows 20..23 (below the window, the window
   stays vanilla-exact) + **BOX** opaque full continuation rows 20..31
   (port tile #288 in idx2 = brown `(132,74,0)` =
   `gOptionsBackground_Pals[2]`).
3. ~~**"OPTIONS" fragment on the bottom screen**~~ **FIXED**: root cause =
   `BgCook_Render` draws `H = height + 8` texels → on the bottom screen
   (oy = −240) the extra 8 px overflow PAST row 31 of the 32×32 map and
   **wrap to row 0** = the title. Fix at the call site:
   `GBA_CONT_DRAW_H = GBA_CONT_H - 8` (the cook restarts at 256 =
   exactly the continuation 240..255; the non-cooked fallback shows an
   8 px band instead of 16 — without wrap).
4. (Minor) `pinball_debug.cfg` without `view=` no longer overwrites
   anything — OK, but boot order is `Config3DS_Load` → `Port_DebugBoot`
   (debug takes priority if present): keep in mind for tests.
5. **(NEW, fixed during the session)** part 1 referenced
   `gOptionsCursorPositionTable_Default` which **only exists in the EU
   base** (US: table is a ROM constant) → **US regression link
   failure**. Fix: table writes/restores guarded with `#ifdef PORT_BASE_EU`
   (on US, slots 7..11 keep the US hand positions, harmless).
   Lesson: run `BASE=us MOD=plus_v1_1_6 build.sh` after every patch
   that touches a decomp symbol.

## 4. PART 2 — DONE (code delivered 2026-11-13, green builds)

1. ✅ **ECRAN render modes** (§1.1, TMC `top_view_3ds.c`): `gPortView`
   0 **UPSCALE** (360×240 uniform 1.5× = the old FIT ⇒ byte-unchanged
   default) / 1 **PIXEL-PERFECT** (240×160 1:1 centered, black bottom) /
   2 **STRETCHED** (400×240, distorted). Panel + `pinball.cfg` + docs up
   to date. Scope: `presenter_3ds.c` only (no board path).
2. ✅ **Menus in a 2-screen canvas** (§1.2): `mainState == STATE_OPTIONS`
   → continuous canvas **forced** (old view 2 branch), gate
   `gPortView != 2` removed from the panel. The panel is therefore always
   drawn; ECRAN now applies only to the other non-split scenes.
3. ✅ **Text bug + panel box** (§3.1, §3.2): full continuation box
   (rows 20..31, opaque tile #288 idx2), panel moved down to 20..23
   (row 19 = inside the window → the window stays vanilla-exact),
   opaque glyphs.
4. ✅ **GPU filters**: `C3D_TexSetFilter` applied **per texture** in
   `BgCook_Render` (font/sprite atlases never touched → crisp text);
   NET = default = unchanged rendering. **LCD grid** (filter 2) =
   `C2D_DrawImageAt` overlay: 8×8 tile (lines every 4 px, alpha 64) in
   WRAP REPEAT per screen = **2 draws/frame** (not 320 rects).
   No shaders (Pica ≠ D3D, accepted limitation); PPU fallback, no filter.
5. ✅ **Keys + gyro + rumble + showfps**:
   - keys (`buildKeyInput`): **ZL→B, ZR→A**, **C-Stick→D-pad** via the
     `KEY_CSTICK_*` bits already in `hidKeysHeld()` (`hidCstickRead`
     absent from libctru), **touch→A**;
   - **gyro** = `hidAccelRead` (accelerometer, not `hidGyroRead`) → ±3 px on
     `wobX/tiltY`, hysteresis ±80 mg (≈40 raw @512/g — **threshold and sense
     to calibrate on console**), HID service enabled only if the option is
     ON, default OFF;
   - **rumble** = `patches.json` hook → `Port_RumblePattern()` on
     `PlayRumble` (`eu` variant: `#ifdef PLATFORM_PC` block absent from
     the US) → visual shake N frames (frame table from `pc/input.c`),
     default OFF;
   - **showfps** = 5th panel row + cfg key → citro2d overlay
     (system font, `lang_select.c`) « fps  d drops » at the top of the top screen.
6. ✅ **Docs**: this file, `arch/11` (R2 line), `arch/04` §filters,
   `arch/08` update, `TODO` session block. **Negative scope respected**:
   no pokédex (R3), no 60 fps (R6), no gameplay.

**Benches**: EU standard **137 patches / 26 skipped / 0 failed, 78/78**;
EU `DEBUG=1` 138/26/0; **US + MOD `177/0/0, 77/77`** (regression — the
new gbplayer patch carries its US variant).

## 4A. PENDING VALIDATION (to do on resume)

- [ ] **A/B captures "options off = exact vanilla"** (defaults: view 0 =
      UPSCALE = old FIT, filter NET, gyro/rumble/showfps OFF) — the
      panel/canvas forced on the Options screen is intended (§1.2): the
      vanilla comparison covers the BOARD and the other scenes.
- [ ] Verify on screen: box with no pink, opaque white text, **no more
      "OPTIONS" fragment at the bottom**, hand cursor on the 5 rows,
      EDIT enter/exit (slots 7..11 restored in EU).
- [ ] Filters 1/2 visible (LINEAIRE on the cooked layers, 4 px grid),
      showfps readable, gyro/thresholds on **console** (Azahar has no
      accelerometer), rumble on board.
- [ ] Test knob: `DEBUG=1 build.sh` + `options=1` in
      `sdmc:/3ds/pinball_debug.cfg` → direct boot on the Options screen
      (keyboard navigation is not instrumented).
- [ ] Then: `arch/11` R2 ✅, captures, commit + ff master.

## 4B. PART 3 — SCREEN MODES ON THE BOARD (2026-11-14, committed)

User verdict after the Azahar test: **"the lanes are aligned, the
stretched mode looks great"** ✓ — STRETCHED validated on screen.

**Delivered** (`f43fd1b` + `d9ed577` + `86f5368`):

- **ECRAN row = 4 values** (`view=0..3`, cfg/panel/trainer):
  `0 ACTUEL` (board: k jvppbport 240/232 unchanged; menus: the old
  upscale = default), `1 PIXEL-PERFECT` (board: 1:1 table, centered per
  screen 72/32), `2 STRETCHED`, `3 GBA+`.
- **STRETCHED** (`boardGeom`):
  - **sx = 320/208 ≈ 1,538 in game** → the bottom keeps only the columns
    **24..232** = 24 columns of decor border on the left + 232..256 (the
    launch gutter) on the right — **exactly the 2 croppable zones**
    spotted on `Refs/img` (table top + gutter already out of frame);
    the top fills 394/400.
  - **Dynamic**: `ballInLaunchChute || launcherCharging` →
    `320/256` (nothing cropped) during the launch, then it snaps back
    in game — the user's idea.
  - **sy = VIEW_K** shared (same distortion on both sides, bottom band
    16,5 px like ACTUEL); clear **black** (my color
    `boardBackdrop()` read `gBgPltt[0]` = the GBA backdrop grey →
    grey band, fixed).
- **ARCH LESSON (paid for)**: hinge alignment is computed in **DEVICE
  coordinates**. The 2 LCDs are centered on the case → their centers
  coincide in x → **center the table on EACH screen** (the formula
  ACTUEL already uses: `VIEW_TOP_OX`/`VIEW_BOT_OX`) = continuous table.
  Left-aligning (`ox=0` shared — the error of the 1st version) shifts
  the table by 40 px on the bottom screen = broken lanes + asymmetric
  empty band. Pixel-perfect follows: 72 top / 32 bottom.
- **GBA+ (3): implemented but BROKEN on screen** (capture 14/11:
  doubled sprites, banner fragments, straddling HUD). Chain put in
  place: conditional patch A4 on `gPortCameraNative` (native camera
  restored), branch `split && GBA+` = `Fill` of the 2 bands **without
  `RestageOam`** + GBA window 240×160 stretched 400×240 on top, bonus
  C2D screen at the bottom (SCORE = `gCurrentPinballGame->scoreHi/scoreLo`,
  HIGH = max of the `gMain_saveData.highScores[2][8].data.parts`, CAUGHT =
  `gBoardConfig.caughtSpeciesCount`).
  **Diagnosis**: native/Citro2D rendering assumes screen coordinates
  (raw OAM, culling, sObjXOff) that the restored camera does not yet
  guarantee — the ~135 world→screen sites of the port rest on the A4
  neutralization.
  **Proposed fix (user verdict): rebuild GBA+ with the emulator PPU logic**
  (`virtuappu_mode1_render_frame` on the GBA window, the real GBA
  rendering) rather than the native path — the PPU reads gIoMem/gVram/
  gOamMem as they are = exactly the GBA output with the restored camera;
  then present the `sFrame` stretched 400×240 on top (the PPU fallback
  already exists, it suffices to force `gPortNativeGpu = 0` for this
  mode) + the bonus screen at the bottom (C2D, already good).

**Benches**: EU 137/26/0 · 78/78; US+MOD 177/0/0 · 77/77 (after each
patch touching a decomp symbol).

**Remaining**: (a) GBA+ via the PPU path (above); (b) product validation
of the §4A items (filters, gyro on console, rumble, showfps); (c)
`arch/11` R2 ✅ + ff master once (b) and (a) are done.

## 5. KEY REFS

- JVPPBPort: `screenmenu.c` (boxes), `ppu.c:849-1078` DrawOptionsPanel,
  `ppu.c:1142-1160` PortRenderBegin (centered window + edges),
  `touch.c` PortSetMenuSize / `portMenuSize` (`ppu.c:521-531`),
  `layouts.c` (row spread), `text.c` (glyph font — source of
  our panel font).
- TMC: `port_runtime_config.h`, `port_imgui_display_tab.inc`,
  `port_filter.c/h`.
- EU: `src/options.c` (hook), `Refs/pokepinballrsEU/src/options.c` for
  the vanilla diffs.
