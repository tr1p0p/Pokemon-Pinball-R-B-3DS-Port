# Pokémon Pinball Ruby & Sapphire — port 3DS / DS

Portage de *Pokémon Pinball: Ruby & Sapphire* (GBA, 1999) vers Nintendo 3DS et Nintendo DS.

## Layout

```
Refs/pokepinballrs/   Décompilation de référence (pret/pokepinballrs) — INCHANGÉE
Refs/zelda-tmc-3ds/   Port 3DS de Minish Cap — référence d'architecture
Refs/3dbrew/          Documentation 3DS (wiki Hugo) — référence matérielle
platform/common/      Code partagé 3DS/DS (mémoire GBA, DMA, BIOS, PPU)
platform/3ds/         Cible 3DS (libctru / citro2d / citro3d)
platform/ds/          Cible DS (libnds / calico)
platform/tools/       Outils de build et de vérification
docs/                 Documentation du projet
```

## Chaîne de référence (décomp agbcc)

La décompilation se compile avec `agbcc` et produit une ROM **bit-identique** à l'original USA :

```
cd Refs/pokepinballrs
make tools && make -j$(nproc)
sha1sum pokepinballrs.gba
# 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b  (identique à pokepinballrs.sha1)
```

C'est notre **oracle** : toute modification de la décomp doit préserver ce SHA1.

## Chaîne de port (GCC moderne)

Le port 3DS/DS compile les **mêmes sources C** avec `arm-none-eabi-gcc` (modern GCC)
au lieu d'`agbcc`, avec :

- les `REG_*` redirigés vers une mémoire I/O logicielle (`gIoMem`) ;
- les sections `EWRAM_DATA` / `IWRAM_DATA` neutralisées (variables en `.bss` classique) ;
- les macros DMA redirigées vers un adaptateur `memcpy` ;
- les appels BIOS réimplémentés en C (`port_bios.c`).

## Licence

GPL-3.0-or-later (hérité de VirtuaPPU / TMC-3DS). Cf. `docs/LICENSE.md`.

## ROMs

Les ROMs ne sont pas versionnées. Emplacements attendus :

- `Refs/pokepinballrs/baserom.gba` — ROM USA (référence de la décomp)
- `Refs/pokepinballrs/baserom_eu.gba` — ROM Europe (cible multilingue)
