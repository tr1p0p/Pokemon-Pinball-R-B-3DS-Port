# Credits

## Core projects

- **[pret/pokepinballrs](https://github.com/pret/pokepinballrs)** — US
  disassembly/decompilation of *Pokémon Pinball: Ruby & Sapphire*; the
  non-regression base of this port.
- **[Scannalupi300/pokepinballrsEU](https://github.com/Scannalupi300/pokepinballrsEU)**
  — EU base: the European decompilation (5 languages), the port's default base.
- **[pret/agbcc](https://github.com/pret/agbcc)** — the pre-GCC arm-none-eabi
  toolchain used by both decomps (to pre-generate assets and build the
  oracle ROMs).

## Vendored code

- **VirtuaPPU** by Mathéo Vignaud — `platform/common/ppu/`,
  GPL-3.0-or-later. See `platform/common/ppu/README.md` for provenance.
- **zelda-tmc-3ds** by EstebanPdN — build-chain inheritance (the 3DS port
  toolchain this project builds on).
- **Audio chain** — `platform/common/audio/`, CC0-1.0, see
  `platform/common/audio/LICENSE-CC0.txt`.

## Reference projects (consulted, not vendored)

- **jvppbport** (jonnisvibes) — presentation reference for every screen layout
  (also the model for the port options panel and font).
- **mstan/gbarecomp** — GBA PPU reference.
- **pret/pokeemerald** — decompilation practices and engine reference.
- **ZallaxDev/emerald-3ds** — 3DS port reference.
- **Pinball-NS** (ReiniShari) — DS pinball reference.
- **gbatek** (mgba-emu) — GBA hardware documentation.
- **3dbrew** (mikage-emu) — Nintendo 3DS hardware documentation.
- **devkitPro** — devkitARM, libctru, citro2d, citro3d, 3dstools.

## Tooling

- **LOTUS debug harness** (estyseesghosts) — AI/interactive debugging harness
  used in development (see `docs/doc_eng/LOTUS.md`).

## Mods

- **Pokémon Pinball Ruby & Sapphire PLUS v1.1.6** — community patch. Its
  recipes live in `mods/`; the patch itself is **not distributed here**
  (see `platform/tools/README_mod.md`).

## Disclaimer

Pokémon © Nintendo / Creatures Inc. / GAME FREAK. This is an unofficial fan
project with no affiliation to, or endorsement from, any of those companies.
