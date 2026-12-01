# Pokémon Pinball Ruby & Sapphire — 3DS Manual (EN)

Unofficial fan project — native 3DS port of the GBA game. No game content is
included; see the Disclaimer at the end.

## 1. What you need

- A Nintendo 3DS / 2DS family console with **Luma3DS** (homebrew) installed.
- An SD card.
- Optional: **FBI** to install a `.cia` build (the `.3dsx` build needs nothing
  beyond the Homebrew Menu).

## 2. Install

**`.3dsx` (recommended):**

1. Copy the file to `sdmc:/3ds/pinball.3dsx`.
2. Launch it from the Homebrew Menu.

**`.cia`:**

1. Build it with `./platform/tools/build.sh cia` (needs `makerom`) or use a
   pre-built one.
2. Copy it to the SD card and install with **FBI**.

**ROM required at boot:** the build contains no game ROM. Put a clean dump at
`sdmc:/3ds/pinball/rom.gba` before starting. The port checks its size, game code
and strict SHA-1; a missing, wrong-region or wrong file shows an error screen.
Use the EU dump (16 777 216 B, `BPPP`, SHA-1 `b8b7881e…`) for the default
`BASE=eu` build, or the USA dump (8 388 608 B, `BPPE`, SHA-1 `9fec81ce…`) for
`BASE=us`. An optional `rom.ips` beside it is applied over the base image;
BPS files are rejected.

**First boot:** with a valid ROM, the game starts — the presentation splits the
240×448 GBA table across the top and bottom screens (split at Y=232). The port
configuration is created at `sdmc:/3ds/pinball.cfg`.

## 3. Saves

- The game uses the GBA-format `.sav`: **EU format** for the default `BASE=eu`
  build, **US format** for `BASE=us`.
- An existing save can be placed at `sdmc:/3ds/pinball.sav`; it is validated
  (signature + checksum) and loaded at boot. An invalid file is ignored and the
  game boots normally.
- **SRAM save persistence** (flushing in-game progress back to the SD card) is
  a planned **1.0** item — check `docs/doc_eng/TODO.md` for the current state.
  **Saves may not survive across sessions yet.**

## 4. Controls

Source of truth: `platform/3ds/source/platform_3ds.c`, `buildKeyInput()`.

| GBA | 3DS | Note |
|---|---|---|
| A (left flipper) | A, or ZR, or touch screen | ZR puts the flipper under the index finger |
| B (right flipper) | B, or ZL | |
| SELECT | SELECT (+ direction = tilt) | tilt is vanilla behaviour: SELECT+direction |
| START | START | pause menu, vanilla GBA behaviour |
| D-pad | D-pad / Circle Pad / C-Stick (New 3DS) | digital threshold ±20 |
| L / R | L / R | passthrough |
| — | X, Y | unused |
| — | HOME | clean exit |

Notes:

- The Circle Pad and C-Stick act as the D-pad (digital threshold ±20); the
  GBA only has 4 directions.
- The game's own button-config sub-screen (**Options → EDIT**) still exists —
  it is vanilla behaviour. There is **no port-level key remapping**.

## 5. Options menu

The in-game **Options** screen has port-specific rows underneath the GBA
window (source: `platform/3ds/source/options_panel_3ds.c`):

| Row | Values | Meaning |
|---|---|---|
| `FILTRE` | NET / LINEAIRE / GRILLE | no filter / linear / grid |
| `ECRAN` | ACTUEL (upscale) / PIXEL-PERFECT / STRETCHED / GBA+ | screen layout |
| `GYRO` | OFF / ON | console tilt nudge — implemented, **not yet fully validated** |
| `SECOUSSE` | OFF / ON | rumble |
| `SHOWFPS` | OFF / ON | FPS counter |
| `INTERP` | OFF / ON | frame interpolation (R6) |

- **A** cycles the value of the selected row, **←/→** also cycle, **B** exits.
- Settings are saved atomically to `sdmc:/3ds/pinball.cfg` (`view`, `filter`,
  `gyro`, `rumble`, `showfps`, `interpolate` keys).

## 6. Troubleshooting

- **Black screen / app missing from Homebrew Menu**: check the path
  (`sdmc:/3ds/pinball.3dsx`) and your Luma version.
- **ROM error screen**: check that `sdmc:/3ds/pinball/rom.gba` is the clean dump
  matching your build's region (see §2); no BPS patches.
- **No `.cia`**: it must be built with `makerom`
  (`./platform/tools/build.sh cia`).
- **Mod build fails** (`MOD=plus_v1_1_6`): see
  `platform/tools/README_mod.md` — the mod needs a clean USA dump plus the
  IPS file, neither of which is published in this repository.
- **SHA-1 gate failure**: builds are gated against
  `platform/common/port/rom_profiles.toml` and the pinned upstream commits —
  use the exact commits from `platform/common/port/upstream.lock` /
  `upstream_eu.lock`, and clean (unmodified) dumps where a dump is required.

## 7. Disclaimer

Unofficial fan project; no affiliation with or endorsement by Nintendo,
Creatures Inc. or GAME FREAK. This repository does not include any ROM or
original game content: the game needs your own ROM dump at boot, and you must
not distribute ROMs or the built game.
