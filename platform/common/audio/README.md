# Port audio chain (P2, session 2026-11-07)

Origin: `JVPPBPort/src/{m4a_port,audio}.c` from
[jonnisvibes/JVPPBPort](https://github.com/jonnisvibes/JVPPBPort), **CC0**
(LICENSE-CC0.txt, license of only TWO files — not the game).

- `m4a_port.c`: C translation of the assembler half of the m4a sound engine
  (src/m4a_1.s) — mixer + sequencer, validated byte by byte against mGBA
  by the author (music, SFX, cries).
- `audio.c`: emulation of GBA sound hardware (4 PSG channels + reading the
  PCM DirectSound buffer at the timer rate), 10-bit GBA mixing + DC
  filter → 48 kHz stereo.

## ARM32 adaptations (on top of the 64-bit upstream)

1. `ReadAddress` (GOTO/PATT): **absolute** 4-byte addresses (our songs'
   `.word label` resolved by OUR linker) — upstream converted them into
   offsets because a PC pointer does not fit in 4 bytes.
2. Registers: `gPortIo` → `gIoMem` (port layer).
3. DMA FIFO source: read from `REG_DMA1SAD/DMA2SAD` (the pointer fits
   in the 32-bit GBA register) — upstream's `PortAudioSetDmaSource`
   hook + its patch in m4a.c become unnecessary.
4. Output: SDL → `audio_port.h` interface → **NDSP**
   (`platform/3ds/source/audio_out_3ds.c`, ring buffer in linear heap).
5. Headers: 3 protos + the `ToneData` union ported via
   `patches.json` (include/gba/m4a_internal.h); pin
   `_Static_assert(sizeof(struct ToneData) == 12)` in audio_stubs.c.

## Cadence

`PortAudioFrame()` = 1× per tick (~59.73 Hz) in `game_loop.c
Port_FrameHook`, **before** `CallVBlank` (m4aSoundVSync restarts the PCM DMA
— same order as upstream). The game calls `m4aSoundMain`/
`m4aSoundVSync` itself (main.c, unchanged).
