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

/* Audio chain flag: 1 — the native-rate transport is active. PortAudioFrame()
 * consumes the m4a engine's PCM FIFO and PSG channels at the engine's NATIVE
 * rate (~gSoundInfo.pcmFreq ≈ 13379 Hz; gSoundInfo.pcmSamplesPerVBlank
 * samples per game tick), and the 3DS NDSP output resamples it to 48 kHz. The
 * old 48 kHz timer/FIFO-phase emulation (~17 ms/frame) is replaced by
 * native-rate consumption (see audio.c). */
#define PORT_AUDIO_ENABLED 1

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

/* audio_out_*.c (platform output). PortAudioOutput_Init fails gracefully when
 * there is no DSP hardware (ndspInit fails), leaving the game running silent;
 * Push/Pad are no-ops then. */
bool PortAudioOutput_Init(void); /* true = sound device ready */
bool PortAudioOutput_Ready(void); /* init succeeded */
void PortAudioOutput_Exit(void); /* tear down NDSP on shutdown */
int PortAudioOutput_QueuedFrames(void); /* frames queued in the device */
void PortAudioOutput_Push(const s16 *pcm, int frames); /* stereo s16 */
void PortAudioOutput_Pad(int frames); /* pushes silence (anti-underrun) */

#endif /* GUARD_AUDIO_PORT_H */