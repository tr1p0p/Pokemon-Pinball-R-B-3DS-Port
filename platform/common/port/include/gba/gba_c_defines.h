/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GENERATED OVERLAY — do not edit by hand.
 * Source: upstream/pokepinballrs/include/gba/gba_c_defines.h
 * Regenerate: python3 platform/tools/gen_port_overlays.py
 *
 * Differences from the decomp:
 *  - EWRAM_DATA / IWRAM_DATA no longer produce a dedicated section: the
 *    port has no GBA linker script, the variables stay in the
 *    regular .bss (the memory adapter makes them accessible).
 *  - SOUND_INFO_PTR / INTR_CHECK / INTR_VECTOR are GBA IWRAM
 *    addresses. On the native port, interrupts are handled by the platform;
 *    so we point at real locations in the I/O memory.
 */

#ifndef GUARD_GBA_C_DEFINES
#define GUARD_GBA_C_DEFINES

#ifndef __ASSEMBLER__ /* data .s : no C inline (2026-10-30) */
#include <stddef.h>
#include "port/gba_mem.h"
#endif

/* Data sections.
 *
 * The port does NOT keep dedicated EWRAM_DATA / IWRAM_DATA sections.
 * Indeed, the port has no GBA linker script: the variables
 * stay in the regular .bss, and the memory adapter (gba_mem.c)
 * makes them accessible through their C symbol.
 *
 * An attempt at a shared "ewram_data" section was made to
 * solve a declaration merging problem (see §Problem
 * below), but GCC refuses the multi-section syntax with a
 * "used" attribute:
 *
 *   error: wrong number of arguments specified for 'section' attribute
 *
 * The solution kept is therefore the simplest one: no-ops. The
 * const/non-const merging problem is resolved IN THE GAME CODE, by an
 * explicit patch (see platform/common/port/patches.json, entry
 * src/main_board_to_be_split.c): `const` is removed from the declaration.
 * This is better, because the buffer really is modified through DmaCopy16.
 *
 * These two macros stay defined because the game code uses them
 * everywhere: making them no-ops is enough for it to compile as is. */
#define IWRAM_DATA
#define EWRAM_DATA

#define ALIGNED(n) __attribute__((aligned(n)))

/* GBA IWRAM area (0x03007FF0..0x03007FFF): the port reserves
 * there the equivalent of the interrupt vector and of the interrupt
 * control, so that the decompiled code stays compilable as is. */
#define SOUND_INFO_PTR (*(struct SoundInfo **)port_IwramPtr(0x7FF0))
#define INTR_CHECK (*(u16 *)port_IwramPtr(0x7FF8))
#define INTR_VECTOR (*(void **)port_IwramPtr(0x7FFC))

#endif
