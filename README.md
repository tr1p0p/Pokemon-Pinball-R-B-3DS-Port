# Pokémon Pinball Ruby & Sapphire — 3DS Port

A **native Nintendo 3DS port** of *Pokémon Pinball: Ruby & Sapphire* (GBA) — not an
emulator. The port recompiles the decompiled game C sources with modern devkitARM
and adds a 3DS presentation layer: the 240×448 GBA table is split across both 3DS
screens (top + bottom, split at Y=232). Licensed **GPL-3.0-or-later**.

Unofficial fan project. No game content is included in this repository.

## Status

**Playable beta.**

| Milestone | Date | Delivered |
|---|---|---|
| 0.6 | 2026-11-23 | Clean rendering + Ruby/Sapphire parity |
| 0.8 | 2026-11-19 | PLUS mod end-to-end |
| 0.9 (capability) | 2026-11-28 | 59.7 fps presentation + native-rate NDSP audio |

Still open: **save (SRAM) persistence**, some presentation bugs and the side
panel — see `docs/doc_eng/HANDOFF.md` and `docs/doc_eng/TODO.md` for the live
list. Roadmap: `docs/doc_eng/arch/11-roadmap-beta.md`.

## Features

- **EU base by default** — 5 languages (EN/FR/DE/ES/IT), no ROM dump needed.
- **US base variant** (`BASE=us`) — non-regression baseline.
- Native GPU rendering with a VirtuaPPU PPU fallback.
- Full GBA m4a audio, native-rate NDSP output.
- PLUS v1.1.6 mod lane (`MOD=plus_v1_1_6`).
- Debug/training lane (`DEBUG=1`).
- `.3dsx` and `.cia` outputs.
- 60 fps presentation (59.7 Hz GBA cadence).

## Play on your 3DS

**Title: Pokemon Pinball RS 3DS**

Pick up one of the built files from your publish, or build it from the pinned
upstream decomp sources:

- **`.3dsx`** — copy `build/3ds/pinball.3dsx` to `sdmc:/3ds/pinball.3dsx` and
  launch it from the Homebrew Menu (Homebrew Launcher).
- **`.cia`** — install with **FBI**; build with `./platform/tools/build.sh cia`
  (needs `makerom`).

The default **`BASE=eu` build needs no ROM dump at all**: all game data is
rebuilt from the public decomp sources at build time, so the game runs entirely
from the homebrew file.

On the SD card the game touches:

- `sdmc:/3ds/pinball.sav` — the GBA-format save; you can bring your own
  Pokémon Pinball GBA save over it.
- `sdmc:/3ds/pinball.cfg` — the port settings (created at first boot).

Not reproducible from the published repo alone: the PLUS mod lane
(`MOD=plus_v1_1_6`) needs a clean USA dump plus an unpublished IPS file, and
`BASE=us` language packs need clean EU+USA dumps (see `platform/tools/README_mod.md`).

## Requirements (build machine)

- Linux
- `build-essential git jq libpng-dev`
- Python ≥ 3.11
- devkitPro: devkitARM, libctru, citro2d, citro3d, 3dstools (install via
  `dkp-pacman`; `DEVKITPRO` defaults to `/opt/devkitpro`)
- Optional: `makerom` (only for the `.cia` target)
- `pret/agbcc` installed into **each** decomp tree (used by the decomp only,
  to pre-generate assets)

## Getting the source

This repository contains the **port layer, patches, tools and docs ONLY**. The
game sources live in two **public upstream decomp repositories**, fetched as
**git submodules** pinned at the exact commits recorded in
`platform/common/port/upstream.lock` (`33ad42e`) and
`platform/common/port/upstream_eu.lock` (`29ae6f4`) — the build hard-fails
otherwise:

```sh
git clone --recurse-submodules https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port.git
```

For an existing clone:

```sh
git submodule update --init
```

`git submodule status` shows a leading-space prefix when a submodule sits at its
pin. The rest of `upstream/` stays gitignored (other reference repos, not
versioned here).

## Setup (fresh clone → build)

1. **Install the prerequisites** above (devkitPro via `dkp-pacman`;
   `DEVKITPRO` defaults to `/opt/devkitpro`).
2. **Install agbcc into each decomp** per its `INSTALL.md`:

   ```sh
   git clone https://github.com/pret/agbcc
   cd agbcc && ./build.sh
   ./install.sh ../pokepinballrs
   ./install.sh ../pokepinballrsEU
   ```

3. **Prepare each decomp once** — this generates the
   `.4bpp`/`.gbapal`/`.bin` assets the port build consumes (a pristine clone
   has none, and `build.sh` would then fall through to the decomp's
   agbcc-based `rom` goal):

   ```sh
   make -C upstream/pokepinballrs tools && make -C upstream/pokepinballrs -j$(nproc)
   make -C upstream/pokepinballrsEU tools && make -C upstream/pokepinballrsEU -j$(nproc)
   ```

4. **Build**:

   ```sh
   ./platform/tools/build.sh all
   ```

   Output: `build/3ds/pinball.3dsx` (+ `.smdh`), `build/pinball_port.elf`.

## Build variants

| Variant | What it needs | Notes |
|---|---|---|
| `BASE=eu` (default) | nothing extra | No original ROM dump required. |
| `BASE=us` | US base tree | Language packs need clean EU+USA dumps, otherwise English-only fallback. |
| `DEBUG=1` | nothing extra | Training/debug lane. **Mutually exclusive with `MOD=`** (hard guard). |
| `MOD=plus_v1_1_6` | clean USA dump + `mods/PokemonPinballRSPlus-v1.1.6.ips` | Neither is published here, so this variant is **not reproducible from this repo alone** (see `platform/tools/README_mod.md`). |
| `cia` target | `makerom` | `./platform/tools/build.sh cia` → `build/3ds/pinball.cia`. |

`platform/tools/rom_identity.py` **SHA-1-gates every build**: the decomp must be
exactly at the pinned commit and its built ROM bit-identical to the oracle —
modified ROMs hard-fail. The default EU build needs no original ROM.

```sh
./platform/tools/build.sh all                 # default EU base
BASE=us ./platform/tools/build.sh all         # US base
DEBUG=1 ./platform/tools/build.sh all         # debug/training lane
MOD=plus_v1_1_6 ./platform/tools/build.sh all # PLUS mod (see table above)
./platform/tools/build.sh cia                 # .cia (needs makerom)
```

## Install on 3DS

Player-facing install and setup: see [Play on your 3DS](#play-on-your-3ds).

Full instructions: `docs/doc_eng/MANUAL.md` (EN) / `docs/MANUAL.md` (FR).

## Controls (summary)

| 3DS | GBA |
|---|---|
| A / ZR / touch screen | left flipper (A) |
| B / ZL | right flipper (B) |
| SELECT + direction | tilt (vanilla behaviour) |
| START | pause |
| D-pad / Circle Pad / C-Stick | directions |
| L / R | passthrough |
| X, Y | unused |
| HOME | clean exit |

Full details (including the in-game button config): `docs/doc_eng/MANUAL.md`.

## Project layout

```
platform/           port layer
  3ds/                3DS target (libctru / citro2d / citro3d)
  common/             shared code (port, PPU, audio, view)
  tools/              build + verification tools (build.sh entry point)
  tests/              comparison harnesses
mods/               mod recipes
docs/               French originals + English mirrors in docs/doc_eng/
platform/tools/build.sh   build entry point
```

`build/`, `upstream/`, `roms/`, `saves/` are local-only and gitignored.

## Documentation

- `docs/doc_eng/ARCHITECTURE.md` — architecture
- `docs/doc_eng/PLAN.md` — plan
- `docs/doc_eng/arch/11-roadmap-beta.md` — beta roadmap
- `PRATIQUES.md` — coding/verification practices
- `docs/doc_eng/LOTUS.md` — AI debug harness
- `CREDITS.md` — credits

## License

GPL-3.0-or-later — see `LICENSE`.

- Vendored VirtuaPPU: GPL-3.0-or-later (`platform/common/ppu/`).
- Audio chain: CC0-1.0 (`platform/common/audio/LICENSE-CC0.txt`).
- Game sources/assets are **NOT** included — the upstream decomp repositories
  keep their own terms. No Nintendo / Game Freak content is redistributed by
  this repository.

## Credits

See `CREDITS.md` — pret/pokepinballrs, Scannalupi300/pokepinballrsEU,
pret/agbcc, VirtuaPPU, zelda-tmc-3ds, jvppbport and others.

## Disclaimer

Unofficial fan project, no affiliation with Nintendo, Creatures Inc. or
GAME FREAK. Do not distribute ROMs or the built game.
