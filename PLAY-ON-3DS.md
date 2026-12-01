# Play on your 3DS

This is an early release (v0.9.0).

![QR code for pinball.cia](docs/assets/pinball-cia-qr.png)

Or open this link on your 3DS:
https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port/releases/download/v0.9.0/pinball.cia

## Steps

1. Scan the QR code with your 3DS, or open the link above in the 3DS browser.
2. Download `pinball.cia`.
3. Install it with FBI.
4. Make a folder `sdmc:/3ds/pinball/` on your SD card.
5. Copy **your own** original GBA game dump into it as `rom.gba`.
6. Launch the installed game from your 3DS Home Menu.

The published build is the **EU** version: the ROM must be 16,777,216 bytes,
with a SHA-1 starting `b8b7881e…` and game code `BPPP`.

You can add an optional `rom.ips` with the same name beside `rom.gba`. BPS
patches and IPS patches that change the ROM size are rejected.

A missing or wrong ROM shows an error screen instead of the game.

No game ROM is included — you must supply your own dump. No PC, repo or
decompilation is needed to play.
