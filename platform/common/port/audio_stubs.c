/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sound symbols that the C player does not provide.
 *
 * Since session 2026-11-07 (P2), the full m4a player runs via
 * platform/common/audio/m4a_port.c (origin JVPPBPort, CC0) + audio.c
 * (GBA mixing → NDSP). This file is reduced to the only symbol that
 * m4a_port.c does NOT define:
 *
 *   - SoundMainRAM : m4a.c (m4aSoundInit) copies this 0x800-byte buffer
 *     into its SoundMainRAM_Buffer. On GBA this was the player CODE in
 *     IWRAM ; here the player is C (m4a_port.c : SoundMain) and nobody
 *     executes this buffer — only the existence of the symbol matters (the
 *     source address of a copy, filled with zeros).
 *   - gDpcmSampleBuffer is already provided by gba_ram.c (EWRAM mirror).
 *
 * History (do not reintroduce): the old silent stubs provided
 * SoundMain, MPlayMain, ply_*, TrackStop, RealClearChain, umul3232H32,
 * MPlayJumpTableCopy and m4aSoundVSync — ALL of them are now in
 * m4a_port.c ; redefining them would give a symbol conflict at link time.
 * MPlayJumpTableCopy real + the 16 ply_* were first the stubs for the
 * “PC = 0” crash (2026-10-27, see TODO) ; the C player replaces them.
 *
 * The ABSOLUTE symbols gMaxLines / gNumMusicPlayers (their ADDRESS is the
 * value : m4a.c casts the array name to an integer) are still provided by
 * platform/tools/m4a_params.ld — defining them here as real data
 * gave (u16)&symbol = 0xD000 → m4aSoundInit loop out of bounds.
 */

#include "gba/m4a_internal.h"

/* Layout pin (patch include/gba/m4a_internal.h) : the ToneData union
 * (envelope | keySplitTable) must stay 12 o in ARM32 — beyond that, the
 * voice tables indexed by struct drift. */
_Static_assert(sizeof(struct ToneData) == 12, "ToneData layout");

char SoundMainRAM[0x800];