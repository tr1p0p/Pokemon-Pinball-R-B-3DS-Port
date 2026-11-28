# Port audio chain (P2, session 2026-11-28)

Origin: `JVPPBPort/src/{m4a_port,audio}.c` from
[jonnisvibes/JVPPBPort](https://github.com/jonnisvibes/JVPPBPort), **CC0**
(LICENSE-CC0.txt, license of only TWO files — not the game).

## GBA engine (runs unchanged)

- `m4a_port.c`: C port of the assembler half of the m4a engine (`src/m4a_1.s`) — mixer + sequencer, validated byte by byte against mGBA (music, SFX, cries).
- `audio.c`: emulation of GBA sound hardware (4 PSG channels + reading the PCM DirectSound buffer at the timer rate), 10-bit GBA mixing + DC filter → 48 kHz stereo.
- Engine produces 224 PCM samples per VBlank (`pcmFreq 13379.75 Hz`); per frame via `m4aSoundMain`/`m4aSoundVSync` (main.c, unchanged).

## Native-rate output chain (enabled 2026-11-28)

- `audio_port.h`: `PORT_AUDIO_ENABLED 1`.
- `audio.c`: `PortAudioFrame()` — once per tick, consumes the 224 engine samples in lockstep at 48 kHz (no GBA timer/FIFO phase emulation); mixes DirectSound FIFOs (SOUNDCNT_H routing) + PSG (`RunPsg` at true cycles-per-sample `(16777216 + pcmFreq/2)/pcmFreq = 1254`), PSG gain `PSG_GAIN 4`; no mid-chain clip, DC blocker, ×64 to s16, final s16 clamp as sole clip point (`_Static_assert`s guard it).
- `platform/3ds/source/audio_out_3ds.c`: NDSP backend — channel rate = `pcmFreq`, `NDSP_FORMAT_STEREO_PCM16`, ring of 8 wavebufs (≤1024 frames, frame-accurate: nsamples = frames, never samples), drift correction ±0.25%/refill capped ±1% toward queue depth 3, `ndspChnSetMix` 1.0, `DSP_FlushDataCache` before queueing; `ndspExit()` in `Platform_Shutdown`.

## Fallback & build

- If `ndspInit()` fails (missing `sdmc:/3ds/dspfirm.cdc`) the game runs silently without crashing; a 0-byte `dspfirm.cdc` suffices under Azahar/Citra HLE; real hardware needs the dumped firmware (Luma3DS Rosalina). Seed the file on LOTUS cards for testing.
- `platform/tools/build.sh build_assets` also generates the missing `sound/**/*.bin` (`wav2agb`, `audio_rules.mk`) so clean checkouts build.

## Cadence

`PortAudioFrame()` = 1× per tick (~59.73 Hz) in `game_loop.c` `Port_FrameHook`, before `CallVBlank` (m4aSoundVSync restarts the PCM DMA); the game calls `m4aSoundMain`/`m4aSoundVSync` itself (main.c, unchanged).

## Known gaps (backlog)

- No suspend/aptHook audio resume (shortcut comment in audio_out_3ds.c); drift corrector observed at its +1% cap (a proportional controller would tighten pitch); optional NDSP PSG/PCM hardware offload not done; US-base audio not diffed.

## ARM32 adaptations (on top of the 64-bit upstream)

- `ReadAddress` (GOTO/PATT): **absolute** 4-byte addresses (our songs' `.word label` resolved by OUR linker) — upstream converted them into offsets (a PC pointer does not fit in 4 bytes).
- Registers: `gPortIo` → `gIoMem` (port layer). DMA FIFO source: `REG_DMA1SAD/DMA2SAD`.
- Output: SDL → `audio_port.h` interface → NDSP. Headers: 3 protos + `ToneData` union ported via `patches.json`; `_Static_assert(sizeof(struct ToneData) == 12)` in audio_stubs.c.
