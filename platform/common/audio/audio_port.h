/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: CC0-1.0
 *
 * Port audio interface: audio.c (GBA mixing, vendored from jvppbport)
 * calls the platform output through these 4 functions; the platform provides
 * the implementation (3DS: NDSP, platform/3ds/source/audio_out_3ds.c).
 *
 * Cadence: PortAudioFrame() once per game tick (~59.73 Hz), before
 * CallVBlank (which runs m4aSoundVSync and may restart the DMA of the
 * PCM buffer — see game_loop.c Port_FrameHook).
 */
#ifndef GUARD_AUDIO_PORT_H
#define GUARD_AUDIO_PORT_H

#include "port/gba_types.h"

#define PORT_AUDIO_RATE 48000 /* Hz, stereo s16 output */

/* Audio chain flag — MEASUREMENT 2026-11-07: PortAudioFrame
 * (RunPsg + per-tick mixing) costs ~17 ms/frame (50 ms instead of
 * 33.4 → 20 FPS instead of 30): the chain is compiled but wired
 * nowhere until the audio session has optimized PSG mixing.
 * m4a_port (SoundMain) stays active: the game calls it itself and fits
 * in the budget. Toggle = 1. */
#define PORT_AUDIO_ENABLED 0

/* audio.c (mixing) — always declared (audio.c defines them); the
 * call sites go through the macros below, no-ops when disabled. */
void PortAudioInit(bool8 fast);
void PortAudioFrame(void);

#if PORT_AUDIO_ENABLED
#define PORT_AUDIO_INIT(fast) PortAudioInit(fast)
#define PORT_AUDIO_TICK()     PortAudioFrame()
#else
#define PORT_AUDIO_INIT(fast) ((void)0)
#define PORT_AUDIO_TICK()     ((void)0)
#endif
void PortAudioRestartDma(void); /* called by m4a_port.c (m4aSoundVSync) */

/* m4a_port.c: DirectSound channel dump (JVPPBPORT_PCMDUMP) */
void PortDumpSoundChannels(void *fileHandle);

/* audio_out_*.c (platform output) */
int PortAudioOutput_Init(void); /* 1 = sound device ready */
int PortAudioOutput_QueuedFrames(void); /* frames queued in the device */
void PortAudioOutput_Push(const s16 *pcm, int frames); /* stereo s16 */
void PortAudioOutput_Pad(int frames); /* pushes silence (anti-underrun) */

#endif /* GUARD_AUDIO_PORT_H */