# Pokémon Pinball Ruby & Sapphire — 3DS / DS Port

**Status**: **v0.9.0 released 2026-12-01** (`4bc2e6b`) — playable port, PLAYER runtime (player GBA ROM discovered on SD by size + game code + SHA-1). Sections below describe the historical roadmap; DS remains non-priority.
**Licence**: GPL-3.0-or-later (inherited from VirtuaPPU / zelda-tmc-3ds).
**Priority platform**: 3DS (`.3dsx` / `.3ds` / `.cia`). The DS is a secondary target.

---

## 1. Guiding principle

The port is a **native rewrite**, not an emulator. We are not trying to execute
the game's ARM code: we recompile **the same C sources** of the decomp with a
modern compiler (`arm-none-eabi-gcc`), and we reimplement the GBA hardware
(registers, DMA, BIOS, PPU) in C so that the game runs on 3DS/DS hardware.

```
        ┌──────────────────┐          ┌──────────────────┐
        │  pokepinballrs   │          │  zelda-tmc-3ds   │
        │  (decomp, pure C)│          │  (PPU, display,  │
        │  77 .c files     │          │   upscale, audio)│
        └────────┬─────────┘          └────────┬─────────┘
                 │ C sources                   │ port layer
                 ▼                              ▼
        ┌──────────────────────────────────────────────────────┐
        │  platform/common/  (portable 3DS + DS)               │
        │   port/  — GBA memory, DMA, BIOS, PPU, presentation  │
        └──────────────────────────┬───────────────────────────┘
                                   │
                    ┌──────────────┴──────────────┐
                    ▼                             ▼
            ┌───────────────┐            ┌───────────────┐
            │  platform/3ds │            │  platform/ds  │
            │  libctru      │            │  libnds       │
            │  PICA200      │            │  (later)      │
            └───────────────┘            └───────────────┘
```

`upstream/pokepinballrs/` stays **unchanged**: it is the reference oracle. The port
applies patches during the copy (`platform/tools/apply_port_patches.py`),
never in the original.

---

## 2. Established facts (verified, not assumed)

### 2.1 The game

| Element | Verified value |
|---|---|
| Screens | **a single** GBA screen 240×160 (BG0-BG3 text + OBJ, vertical camera) |
| Board | **448 px** tall (Y 0..447), 240 px wide — 56 tile rows × 8 px, confirmed by dump of the tilemap `ruby_board_bg3_tilemap.bin` (4096 bytes, rows 0..55 non-empty) |
| Camera | Y scroll bounded to [100, 356] (Ruby) / [76, 356] (Sapphire), centered on the ball |
| Physics | **already in world coordinates** (`positionQ8` Q24.8, `positionQ1`, `positionQ0`) — the camera never enters the physics nor the collision |
| Sprites | screen position = world − camera, written explicitly by each entity |
| Collision | 100% in world coordinates (`PixelWalkCollisionDetection`, ½ px/step) |
| HUD | anchored to the screen (`gBG0TilemapBuffer`, `REG_BG0VOFS = 352`), **does not follow** the board |
| Inputs | 5 logical actions: 2 flippers + 3 tilt axes (`include/constants/pinball_inputs.h`) |
| Flippers | pivot Y = 384, drain Y = 448, resting balls Y ≈ 369 |
| Capture holes | Ruby Y 141..149, 214..226, 68..86 ; Sapphire Y 172..180, 183..199 ; center hole Y 279 |
| VRAM recycling | ring of 22 tile rows (176 px) + `gScrollTileUpdateTable` (35 entries) |

**Major consequence**: the gameplay does **not** need to be rewritten. What must be
rewritten is the **camera** and the **sprite placement**.

### 2.2 Reference chain (the oracle)

`upstream/pokepinballrs` recompiles **bit-for-bit identical** with agbcc:

```
sha1 = 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b
```

This is the oracle: any modification of the decomp must preserve this hash. The port,
for its part, compiles the same sources with modern GCC — it is a **distinct** chain,
with its own fixes.

### 2.3 The PPU of zelda-tmc-3ds

`upstream/zelda-tmc-3ds/src/port/ppu/` (VirtuaPPU, GPL-3.0-or-later) is **vendored** into
`platform/common/ppu/`. It covers exactly Pinball's profile:

- mode 0, 4 text BGs, tilemaps 256×512 (`size_flag = 3` → 64×64 tiles) ✔
- BG and OBJ mosaic ✔
- OBJ in 1D mapping ✔
- OBJ affine ✔
- blending ✔

Pinball uses **neither** windows **nor** affine BG (`REG_BG2PA`…`REG_BG3Y`
are written **zero times** in `src/`) ⇒ the PPU is reusable as-is.

Known PPU limitations (to lift for our split):
- `render_min_x` is wired to 0 → **no vertical viewport** ;
- `mode1_pre_line_source_for_output()` returns −1 beyond line 160 → no HDMA beyond ;
- `mode1_obj_y_wrap_threshold()` depends on the frame height → raised to 232, the
  Y wrap of sprites changes ;
- the buffers are sized by `MODE1_GBA_WIDTH` / `MODE1_GBA_HEIGHT` ⇒ we need
  `MODE1_GBA_HEIGHT ≥ 232` everywhere.

### 2.4 What zelda-tmc-3ds does NOT do (and therefore what we do not have to reproduce)

TMC **never rendered more than 160 lines**: the `MODE1_GBA_HEIGHT=180` mode was
attempted and **abandoned** (« the engine's main loop fundamentally assumes 160-line
frames »). Its *shadow tilemap* mechanism serves to invent columns that the
engine never streamed — **useless here**: a pinball table has no
"streamed world", all pixels already exist in GBA VRAM.

On the other hand we **reuse**: rendering into an external buffer at explicit steps
(`virtuappu_mode1_set_output_buffer`), the pure presentation policy testable off-host
(`top_view_3ds.c`, 39 lines), the **xBRZ** upscaler (`port_upscale.h`),
double buffering, the mandatory cache flush before transfer.

---

## 3. Architecture decisions (validated)

| # | Decision | Justification |
|---|---|---|
| **D1** | **Split display of the board into 2 bands**, top screen = upper band, bottom screen = lower band | explicitly requested ; removes camera zoom |
| **D2** | Boundary at **Y = 232** | tile-aligned ; keeps Ruby capture hole B (214..226) whole in the upper band, the center hole (279) and the flippers (384) in the lower band ; `ballInLowerHalf` goes from 244 to 232 |
| **D3** | **Camera removal**: all screen positions become absolute (world Y) | the board is fully visible, no more scroll nor clipping via `cameraYViewport` |
| **D4** | **Tile recycling removed**: we rasterize 2 fixed bands | the GBA recycled 22 rows (176 px) to fit in 64 KB of VRAM ; on 3DS we rasterize 240×232 directly |
| **D5** | **Physics and collision unchanged** | already in world coordinates ; this is the heart of the gameplay, we do not touch it |
| **D6** | ~~Assets **re-linked in the ELF** (no ROM in data)~~ — **revised in v0.9.0**: the player's ROM is discovered on SD (size + game code + SHA-1) and loaded into the ELF stubs, with a `gamedata.bin` cache | simple, the game reads its own symbols ; leaves the door open for the multilingual European ROM later |
| **D7** | **xBRZ ×2 then cropping** for display | crisp pixel-art ; implies seeing a sub-part of the band (see §5.2) |
| **D8** | HUD: **3 modes implemented**, choice in the options ; default = **bottom screen** (like the GBA game) | the player keeps their bearings |
| **D9** | Touch: **not used** | the 2 buttons remain the flippers ; no reassignment |
| **D10** | 3DS gyro → the game's 3 tilt axes | natural mapping ; optional gimmick, absent on DS |
| **D11** | Sound via **`agbplay_core`** (MP2K, LGPL-3.0) mixed on CPU then sent to the 3DS **DSP**, no PSG emulation — **superseded 2026-11-28**: the GBA m4a engine runs unchanged and the native-rate output chain is NDSP (`audio_out_3ds.c`, 224 samples/VBlank → `pcmFreq 13379.75 Hz`) | the API is m4-compatible ⇒ the game calls `m4aSongNumStart` unmodified ; same format as the 249 tracks ; the DSP is made for this (`3dbrew` documents `dsp::DSP`) |
| **D12** | Licence **GPL-3.0-or-later** | imposed by VirtuaPPU |
| **D13** | **Priority target: 3DS + USA ROM** (8 MB, one language, sha1 `9fec81ce…`). The European ROM (16 MB, 5 languages) comes only **after** a stable version. **DS target not a priority.** | the decompilation covers the USA ROM and its behavior is verifiable bit-for-bit ; the European ROM is not covered by the decomp (no multi-language strings). **v0.9.0 (2026-12-01): 3DS target shipped, DS still not a priority** |
| **D14** | Boards on two screens: GBA contract preserved, mod **boards ported to source** (detail: `arch/03` §6) | a modified binary does not contain our patches: recomp = split lost except by re-implementation via binary |
| **D15** | **Static view (2026-11-08)**: table canvas **256×448** (32 columns, model `upstream/jvppbport/` CC0), bands centered at **uniform scale k=240/232** (same scale on both screens), **HUD extracted** from the BG0 map lines (score rows 62-63 → table bottom rows 420..435, timer rows 11-12 → (216,8) top screen), popups = screen layer at world spot (**P2**), priorities = game registers (no forcing) | captures `upstream/img/` = verified rendering target ; user choice = aspect of the captures (no 400/320 stretching) ; D7/XBRZ2_CROP remains an optional mode (Axis 4) |

---

## 4. The 2-band split — geometry and gameplay

### 4.1 Breakdown

```
World Y
  0 ┌──────────────────────────────────┐
    │  TOP BAND  (0 .. 231)             │  → TOP SCREEN 3DS (400×240)
    │  • ramps, Whiscash, Chikorita      │     camera is in this zone
231 ├──────────────────────────────────┤  ← boundary (Y = 232)
    │  BOTTOM BAND  (232 .. 447)        │  → BOTTOM SCREEN 3DS (320×240)
    │  • flippers (384), drain (448),    │     the player looks here
    │    slingshots, center hole (279)   │
447 └──────────────────────────────────┘
```

240 px wide in both cases.

### 4.2 What changes in the game code

The exact list, by file, with the order of intervention:

| # | File | Modification |
|---|---|---|
| 1 | `src/all_board_process2.c:8-90` | `InitFrameProcess2_CameraShakeDrain_AllBoards`: no more camera ⇒ initialize the offsets to 0 |
| 2 | `src/all_board_process2.c:92-179` | `UpdateFrameProcess2_CameraShakeDrain_MainBoards`: remove the ball tracking, the ±80 deadzone, the smoothing |
| 3 | `src/all_board_process2.c:171-174` | no more copy of the scroll into `bgOffsets[1]`/`[2]` |
| 4 | `src/all_board_process2.c:420-487` | `ProcessMainBoardBallDrainAndLaunch`: the drain (448) must stay visible in the lower band |
| 5 | `src/all_board_process7.c:51-57` | threshold `ballInLowerHalf` 244 → **232** |
| 6 | `src/all_board_process7.c:18-102` | ball rendering: `baseY` becomes absolute ; choose the band according to world Y |
| 7 | `src/all_board_process7.c:145-206` | ball trail: same (it currently only uses `cameraBaseY` → existing inconsistency to fix) |
| 8 | `src/all_board_process4.c:58-91` | flippers: absolute position, banded onto the lower band |
| 9 | `src/all_board_process0_sprite_init.c:37-101` / `:126-189` | culling via `cameraYViewport` disappears (the whole board is visible) |
| 10 | `src/util.c:68-96` | `LoadSpriteSets`: no more 8-bit Y masking per camera ; two passes or single OAM |
| 11 | `src/main.c:305-331` | `DefaultMainCallback`: write the registers for **two** render planes |
| 12 | `src/all_board_setup.c:210-244` | `UpdateScrollingBackgroundTiles`: removed (D4) |
| 13 | `src/all_board_setup.c:77-201` | `loadFieldBoardGraphics`: no more initialization of the scroll ring |
| 14 | `src/all_board_pinball_game_main.c:210-295` | `SetupDisplayRegistersForField`: adapt the BG config to the 2 bands |
| 15 | `include/gba/defines.h:90-95` | `BOARD_ROW_OFFSET` / `BOARD_ROW_COUNT` / `WRAP_ROW` / `BG_ADDR_FOR_BOARD_WRAP`: obsolete |
| 16 | `src/save_and_restore_game.c:125,128,208,211` | save/restore: adapt to the new offset values |

**DO NOT TOUCH** (already in world coordinates):
`src/all_board_process6_collision.c:628-767` (`PixelWalkCollisionDetection`,
`CheckFlipperCollision`), `src/ruby_collision.c:16-109`, `src/sapphire_collision.c:101-159`.

### 4.3 Gameplay points of attention

1. **The flippers must always be visible.** On GBA, when the ball is
   high (Y 141), the camera hides the flippers (Y 384). With the split, the flippers
   are **always** on the bottom screen ⇒ the player keeps their bearings. This is the
   main gain of the split.
2. **The `ballInLowerHalf` threshold** (244 → 232) is used by the collision
   (`ruby_collision.c:124`, `sapphire_collision.c:109`) to choose the collision
   layer. Moving it to 232 must stay consistent with the fact that the bumpers
   (Y 144..186) are in the upper band.
3. **The center hole** (ejection at Y 279) is in the lower band ⇒ visible at all times.
4. **OAM budget**: 84 SpriteSets = 364 entries for a maximum of 128 on GBA. Culling
   via `cameraYViewport` kept it in check. Without a camera, we need a culling per
   **band** (one pass per band) or a sort by bands. The 3DS has margin in VRAM
   (128 hardware sprites remain the limit of the PPU ⇒ we will cull per band).

---

## 5. 3DS presentation

### 5.1 Target render chain

```
top band    240×232 ─┐
                       ├─→ PPU (rasterizes the band) ─→ framebuffer ABGR8888 (explicit pitch)
bottom band 240×232 ─┘                                    │
                                                            ├─→ top view    : xBRZ ×2 → 480×464 → crop 400×240
                                                            └─→ bottom view : xBRZ ×2 → 480×464 → crop 320×240
                                                                                      │
                                                                    C3D_SyncDisplayTransfer → 512×256
                                                                                      │
                                                                    C2D_DrawImage → target 240×400 (top) / 240×320 (bottom)
```

### 5.2 The tension to resolve: ×2 versus "seeing everything"

A band is **232 px** tall. At ×2 it makes 464 px, but the 3DS screen only
displays **240** of them. It is therefore **mathematically impossible** to see a whole
232 px band at ×2 pixel-perfect on a 240 px screen.

Consequence: the ×2 mode is a **zoom**. It shows 120 px of source height
(200 px of width on the top screen, 160 on the bottom screen).

The port therefore implements a **configurable view policy**, testable off-host
(on the model of TMC's `top_view_3ds.c`):

| Mode | Behavior | Sees the whole band? |
|---|---|---|
| `FIT` (default) | the band is scaled to fill the screen (non-integer) | **yes** |
| `PIXEL_1X` | 1:1 centered, black bars | **yes** |
| `XBRZ2_CROP` | ×2 xBRZ then cropping, vertical cropping driven by the ball | no (zoom) |

The policy is **a pure function** (input: source dimensions, target
dimensions, mode ; output: source/target rectangles) → testable on the host, like TMC.

**Decision (2026-11-08, D15)**: the current mode is neither `FIT` (fill
each screen, nor the common scale) nor `PIXEL_1X`: it is **the uniform
scale `k = 240/232`** (height of the upper band) applied to the 2
screens, table centered ⇒ seam aligned, aspect = `upstream/img/`.
`view_policy.c` (common/view) is not wired into this path: reconcile
in Axis 4 (add a `UNIFORM` mode there).

**Resolved (v0.9.0)**: the uniform `k = 240/232` scale stays the default;
`view_policy.c` was never wired in (Axis 4 shipped without a `UNIFORM` mode).

### 5.3 PICA200 pitfalls to respect (all documented in TMC)

- The framebuffer is **ABGR8888** (**red is in the alpha channel**): writing plain
  RGBA gives a red screen. The 3 TEV steps of `ConfigureAbgrTextureEnv` are required.
- The destination of a `C3D_SyncDisplayTransfer` must always be **512×256**.
- `C3D_SyncDisplayTransfer` **does not block** within a frame ; the real blocking is
  `C3D_FrameBegin`.
- `C3D_FrameBegin` **without timeout** freezes the main thread if the GPU blocks.
- Linear filtering samples the right edge ⇒ **guard texels mandatory**.
- The `compact` flag must be **identical at all calls**, otherwise the pitch
  does not match the painting stride ⇒ corrupted image.
- A failing `C3D_TexInitVRAM` is fatal for the top screen.

---

## 6. Action axes

### Axis 0 — Technical foundation ✅ **DONE**

- agbcc chain of the decomp: **bit-identical** rebuild (sha1 `9fec81ce…`).
- `gcc-c++` and `libpng-devel` installed ; host tools (`gbagfx`, `preproc`,
  `ramscrgen`, `scaninc`, `wav2agb`, `gbafix`) compiled.
- **Note v0.9.0**: these prerequisites only concern the build machine — the
  published build ships no ROM; the PLAYER runtime discovers it on the
  console's SD card.
- Generated GBA header overlay: `io_reg.h` (136 accessors → `gIoMem`),
  `syscall.h`, `macro.h`, `gba_c_defines.h`.
- Port layer: `gba_mem.c`, `gba_dma.c`, `gba_bios.c`, `gba_lz77.c`, `fatal.c`.
- **`ArcTan2`, `Sqrt`, `LZ77UnCompWram` bit-exact** vs the GBA BIOS
  (hardware dump from retrointernals: **393 216 points, 0 deviation**).
- **77/77 files** of the game compile with modern GCC + overlay.
- PPU vendored in `platform/common/ppu/`.
- 3DS test build validated (`.3dsx` + `.smdh`), **GDB stub of Azahar validated
  end-to-end**.

### Axis 1 — Asset assembly + 3DS build ✅ **DONE**

1. Generate the asset rules for the port chain (`.incbin` towards the same
   files generated by the decomp).
2. Assemble `data/rom_1.s`, `data/rom_2.s`, `data/sound_data.s` and the
   `src/*.s` (except `crt0.s` and `libagbsyscall.s`, replaced by the port layer).
3. Write the link script (`platform/tools/link_port.ld`): EWRAM/IWRAM in normal
   RAM, `.rodata` from the `.incbin`s.
4. 3DS CMake (`platform/3ds/CMakeLists.txt`): `ctr_create_3dsx`, `ctr_generate_smdh`.
5. **First milestone**: a `.3dsx` that boots in Azahar, with the GDB stub
   hooked to `AgbMain` — this is the project's **number 1 priority**.

### Axis 2 — PPU: render a band ✅ **DONE**

1. Port `port_gba_mem.c` → link `gIoMem/gVram/gBgPltt/gObjPltt/gOamMem` to the PPU.
2. Neutralize `REG_KEYINPUT` with a software input buffer.
3. Run `AgbMain` up to the first render.
4. Compare the resulting framebuffer to a **reference capture** of the original
   game (mGBA / image of the USA ROM) — the PPU must be pixel-identical.

### Axis 3 — Split into 2 bands (D1-D5) ✅ **DONE**

1. Split constants (`platform/common/port/board_split.h`): 448 px, boundary 232.
2. Have the PPU rasterize a 232-line band (`MODE1_GBA_HEIGHT = 232`):
   - add a **vertical viewport** to the PPU (`render_min_y`) ;
   - handle `mode1_obj_y_wrap_threshold()` ;
   - check the buffers sized by `MODE1_GBA_HEIGHT`.
3. Rasterize band 1 (Y 0..231) then band 2 (Y 232..447).
4. Remove the camera and make sprite positions absolute (list §4.2).
5. Verify: the ball, the flippers, the capture holes are all on the right screen.

### Axis 4 — 3DS presentation ✅ **DONE**

1. Vendor the xBRZ upscaler (`src/port/port_upscale.h` of TMC).
2. Write the view policy (`platform/common/view/view_policy.c`) + host tests.
3. 3DS presenter: targets 240×400 (top) and 240×320 (bottom), transfer 512×256,
   TEV ABGR, guard texels, double buffering.
4. Selectable `FIT` / `PIXEL_1X` / `XBRZ2_CROP` modes.

### Axis 5 — Gameplay ✅ **DONE**

1. Ball, trail, flippers: absolute placement + band selection.
2. Per-band OAM culling.
3. HUD: 3 modes (bottom / top / duplicated) + entry in the game's options.
4. Capture holes, animations, banners, panels (wallet/shop).
5. Mapping table of 3DS buttons → GBA `KEYINPUT` (active-low).

### Axis 6 — Gyro / tilt (D10) ✅ **DONE**

1. Read the 3DS gyro via `hid` (accelerometer + gyroscope, `HID_Shared_Memory` offsets
   0x108 / 0x158 documented in 3dbrew).
2. Calibration at power-on (rest position).
3. Conversion to `PINBALL_INPUT_TILT_LEFT/RIGHT/UP`.
4. Option in the menu, disabled by default.

### Axis 7 — Sound via `agbplay_core` (D11) ✅ **DONE (superseded by m4a/NDSP)**

⚠ superseded 2026-11-28: `agbplay_core` was not used — the JVPPBPort m4a
engine (`m4a_port.c`) + the native-rate NDSP output chain (`audio_out_3ds.c`)
replaced this axis (enabled 2026-11-28; see the D11 note and §8 below).

**Path chosen on 2026-10-27: `agbplay_core`** (no MP2K conversion, no
GBA PSG emulation).

1. Vendor `upstream/zelda-tmc-3ds/src/third_party/agbplay_core/` into
   `platform/common/audio/agbplay_core/` (+ `LICENSE`, `COPYING.LESSER`).
2. The API is **m4-compatible** (`m4aSoundInit`, `m4aSongNumStart`,
   `m4aMPlayAllStop`, `SoundMixer`, `Rom::LoadFromBufferRef`) ⇒ the game calls
   `m4aSongNumStart` unmodified.
3. The MP2K format is **identical** to that of the 249 tracks of `sound/songs/`:
   build the "ROM" agbplay expects (table + headers) from
   `data/sound_data.s`.
4. The mixer produces 16-bit PCM → send it to the 3DS **DSP** (`dsp::DSP`).
   Study `3dbrew` → `dsp::DSP` / `dsp::H264` (sound bank) and NSPC.
5. Wiring: `m4a.c` of the decomp is replaced by an adapter (like
   `port_m4a_backend` + `port_m4a_stubs` in TMC).
6. agbplay is **C++20**: those files compile with `-std=gnu++20`, the
   rest of the project stays in C11.

### Axis 8 — Packaging ✅ **DONE**

`.3dsx` (homebrew launcher) → `.3ds` (cartridge) → `.cia` (installable).
Tools: `3dsxtool` ✔, `smdhtool` ✔, `makerom` ✔ (`~/.local/bin/makerom`),
`bannertool` ✔ (**compiled locally** in `platform/tools/bin/`, v1.2.3).

### Axis 9 — DS target ⬜ — **NOT A PRIORITY**

Explicitly deferred on 2026-10-27: the priority is a **stable 3DS build with
the USA ROM**. `libnds` + `calico` are missing, and will not be installed for
the time being. Known constraints: ARM9 at 67 MHz ⇒ the software PPU will probably be
too slow ⇒ we will need either an optimized PPU or native 2D rendering (DS BG/OBJ) instead
of the GBA PPU. **Decision to be made once the 3DS is stabilized.**

---

## 7. Directory tree

```
platform/
├── common/
│   ├── port/          portable layer : GBA memory, DMA, BIOS, LZ77, board split
│   │   ├── include/gba/   header overlay (io_reg, syscall, macro, defines)
│   │   └── patches.json   patches applied to the decomp copy
│   ├── ppu/           PPU VirtuaPPU vendored (GPL-3.0-or-later)
│   └── view/          presentation policy (view_policy) + upscale
├── 3ds/
│   ├── source/        libctru : display, inputs, gyro, audio, main loop
│   └── CMakeLists.txt
├── ds/               DS target (later)
├── tests/            host tests (no SDK) : BIOS, view policy, split
└── tools/            generators : io_reg, patches, DMA flag verification
docs/                 PLAN, ARCHITECTURE, HANDOFF, decisions
upstream/             unchanged references
```

---

## 8. Points to resolve later

**Resolved on 2026-10-27**:

1. ~~**Audio path**~~ → **NDSP native-rate chain**: GBA m4a engine unchanged (`m4a_port.c`, 224 samples/VBlank, `pcmFreq 13379.75 Hz`), output via `audio_out_3ds.c` (enabled 2026-11-28).
2. ~~**Priority target**~~ → **3DS + USA ROM** first. The multilingual
   European ROM will come **after** a stable version. The decomp does not contain
   the European strings: we would then have to re-link the assets with the European
   offsets or load the ROM as data (TMC approach).
   **✅ v0.9.0: done — the player's ROM is discovered on SD and loaded into
   the ELF stubs.**
3. ~~**DS target**~~ → **not a priority**, deferred.
4. **"PLUS" mode** (modified 16 MB ROM): out of scope of the decompilation.
5. **Bonus / bonus arenas**: these boards are designed for the single GBA screen ; transposing
   them onto 2 screens is less relevant. Scope decision to be taken —
   **secondary**, Ruby/Sapphire gameplay comes first.

**Still open**:

6. ~~**Default display scale**~~ → **settled (v0.9.0)**: uniform `k = 240/232`
   scale, confirmed on screen.

---

## 9. Milestones

| Milestone | Content | Validation |
|---|---|---|
| **M0** | Technical foundation | ✅ done: bit-exact decomp, 77/77 compile, bit-exact BIOS |
| **M1** | `.3dsx` that boots | ✅ done: Azahar loads the `.3dsx` + GDB port open (1st-render crash fixed later) |
| **M2** | First PPU render | ✅ done: framebuffer pixel-identical to the reference |
| **M3** | 2-band split | ✅ done: ball and flippers on the right screen |
| **M4** | 3DS presentation | ✅ done: uniform `k = 240/232` scale, crisp image on both screens |
| **M5** | Full gameplay | ✅ done: a game playable end to end |
| **M6** | Options (HUD, scale) + gyro | ✅ done: extended options menu |
| **M7** | DSP sound | ✅ done: music + effects (native-rate NDSP) |
| **M8** | Packaging | ✅ done: `.3dsx` / `.3ds` / `.cia` |
| **M9** | (optional) DS | ⬜ not a priority — `.nds` |
| **M10** | v0.9.0 — PLAYER runtime | ✅ shipped 2026-12-01 (`4bc2e6b`): SD ROM identified by SHA-1, `gamedata.bin` cache, CIA UID `0xFF000` |
