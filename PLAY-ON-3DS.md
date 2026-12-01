# Play on your 3DS — v1.0.1

The **v1.0.1** release is a native 3DS port of *Pokémon Pinball: Ruby &
Sapphire* (GBA). No game ROM is included — you must supply your own legally
obtained dump. No PC, repository or decompilation is needed to play.

![QR code for the v1.0.1 pinball.cia](docs/assets/pinball-cia-qr.png)

Or open this link on your 3DS:
https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port/releases/download/v1.0.1/pinball.cia

## Steps

1. Scan the QR code with the 3DS camera, or open the link above in the 3DS
   browser and download `pinball.cia`.
2. Install `pinball.cia` with **FBI** (FBI → *Install from file* → pick the CIA
   on your SD card).
3. On your SD card, make the folder `sdmc:/3ds/pinball/`.
4. Copy **your own** original GBA game dump into it, e.g.
   `sdmc:/3ds/pinball/rom.gba`. Any `*.gba` filename works: the game is
   identified by size, game code and SHA-1, not by filename.
5. Launch **Pokemon Pinball RS 3DS** from the Home Menu. The first boot reads
   your dump, shows a loading bar and creates a verified cache
   (`sdmc:/3ds/pinball/gamedata.bin`); later boots are faster.

## ROM identity and mods

- The published build is the **EU** version: the ROM must be 16,777,216 bytes,
  game code `BPPP`, with a SHA-1 starting `b8b7881e…`. A USA dump is rejected.
- You may add an optional `rom.ips` with the same basename beside your GBA file
  (e.g. `sdmc:/3ds/pinball/rom.ips`). Known mods such as PLUS and DX are
  recognised at boot. **BPS** patches and any IPS that changes the ROM size are
  rejected — keep the clean dump beside the patch.
- A missing or wrong ROM shows an error screen instead of the game.
- Progress is saved to `sdmc:/3ds/pinball.sav`; keep that file to keep your
  game and high scores. Settings live in `sdmc:/3ds/pinball.cfg`.

Full manual (controls, view modes, options): `docs/doc_eng/MANUAL.md`.
Disclosure (unofficial fan port, no ROM or IPS shipped): `DISCLOSURE.md`.
