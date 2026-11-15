# Pokémon Pinball Ruby & Sapphire — 3DS / DS port

Port of *Pokémon Pinball: Ruby & Sapphire* (GBA, 1999) to Nintendo 3DS and Nintendo DS.

## Layout

```
Refs/pokepinballrs/   Reference decompilation (pret/pokepinballrs) — UNCHANGED
Refs/zelda-tmc-3ds/   Minish Cap 3DS port — architecture reference
Refs/3dbrew/          3DS documentation (Hugo wiki) — hardware reference
platform/common/      Shared 3DS/DS code (GBA memory, DMA, BIOS, PPU)
platform/3ds/         3DS target (libctru / citro2d / citro3d)
platform/ds/          DS target (libnds / calico)
platform/tools/       Build and verification tools
docs/                 Project documentation
```

## Reference build chain (agbcc decomp)

The decompilation builds with `agbcc` and produces a **bit-identical** ROM to the original USA one:

```
cd Refs/pokepinballrs
make tools && make -j$(nproc)
sha1sum pokepinballrs.gba
# 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b  (identical to pokepinballrs.sha1)
```

This is our **oracle**: any change to the decomp must preserve this SHA1.

## Port build chain (modern GCC)

The 3DS/DS port compiles the **same C sources** with `arm-none-eabi-gcc` (modern GCC)
instead of `agbcc`, with:

- `REG_*` redirected to a software I/O memory (`gIoMem`);
- `EWRAM_DATA` / `IWRAM_DATA` sections neutralized (variables in classic `.bss`);
- DMA macros redirected to a `memcpy` adapter;
- BIOS calls reimplemented in C (`port_bios.c`).

## License

GPL-3.0-or-later (inherited from VirtuaPPU / TMC-3DS). See `docs/LICENSE.md`.

## ROMs

ROMs are not versioned. Expected locations:

- `Refs/pokepinballrs/baserom.gba` — USA ROM (decomp reference)
- `Refs/pokepinballrs/baserom_eu.gba` — Europe ROM (multilingual target)
