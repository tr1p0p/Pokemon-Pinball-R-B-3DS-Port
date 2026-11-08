/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: CC0-1.0
 *
 * Interface audio du port : audio.c (mixage GBA, vendорisé de jvppbport)
 * appelle la sortie du plateau via ces 4 fonctions ; la plateforme fournit
 * l'implémentation (3DS : NDSP, platform/3ds/source/audio_out_3ds.c).
 *
 * Cadence : PortAudioFrame() une fois par tick de jeu (~59,73 Hz), avant
 * CallVBlank (qui fait tourner m4aSoundVSync et peut relancer le DMA du
 * buffer PCM — cf. game_loop.c Port_FrameHook).
 */
#ifndef GUARD_AUDIO_PORT_H
#define GUARD_AUDIO_PORT_H

#include "port/gba_types.h"

#define PORT_AUDIO_RATE 48000 /* Hz, sortie stéréo s16 */

/* Drapeau de la chaîne audio — MESURE 2026-11-07 : PortAudioFrame
 * (RunPsg + mixage par tick) coûte ~17 ms/frame (50 ms au lieu de
 * 33,4 → 20 FPS au lieu de 30) : la chaîne est compilée mais branchée
 * nulle part tant que la session audio n'a pas optimisé le mixage PSG.
 * m4a_port (SoundMain) reste actif : le jeu l'appelle lui-même et tient
 * dans le budget. Bascule = 1. */
#define PORT_AUDIO_ENABLED 0

/* audio.c (mixage) — déclarées toujours (audio.c les définit) ; les
 * points d'appel passent par les macros ci-dessous, nulles si désactivé. */
void PortAudioInit(bool8 fast);
void PortAudioFrame(void);

#if PORT_AUDIO_ENABLED
#define PORT_AUDIO_INIT(fast) PortAudioInit(fast)
#define PORT_AUDIO_TICK()     PortAudioFrame()
#else
#define PORT_AUDIO_INIT(fast) ((void)0)
#define PORT_AUDIO_TICK()     ((void)0)
#endif
void PortAudioRestartDma(void); /* appelé par m4a_port.c (m4aSoundVSync) */

/* m4a_port.c : dump des canaux DirectSound (JVPPBPORT_PCMDUMP) */
void PortDumpSoundChannels(void *fileHandle);

/* audio_out_*.c (sortie plateforme) */
int PortAudioOutput_Init(void); /* 1 = périphérique son prêt */
int PortAudioOutput_QueuedFrames(void); /* frames en attente dans le device */
void PortAudioOutput_Push(const s16 *pcm, int frames); /* stéréo s16 */
void PortAudioOutput_Pad(int frames); /* pousse du silence (anti-underrun) */

#endif /* GUARD_AUDIO_PORT_H */