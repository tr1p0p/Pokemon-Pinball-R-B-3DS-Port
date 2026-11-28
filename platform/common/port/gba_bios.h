/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Header for the reimplemented GBA BIOS calls.
 *
 * The SIGNATURES are deliberately identical to those in
 * upstream/pokepinballrs/include/gba/syscall.h, so that the overlay
 * platform/common/port/include/gba/syscall.h can declare these
 * functions without prototype conflict.
 *
 * In particular ArcTan2 returns u16 (not s16): the angle 0x0000..
 * 0xFFFF is unsigned, and that is how the decomp uses it.
 */

#ifndef PINBALL_PORT_GBA_BIOS_H
#define PINBALL_PORT_GBA_BIOS_H

#include <stdbool.h>
#include <stdint.h>

#include "port/gba_types.h"

#include "port/gba_mem.h"

#ifdef __cplusplus
extern "C" {
#endif

/* RegisterRamReset flags (same values as the decomp). */
#define RESET_EWRAM 0x01
#define RESET_IWRAM 0x02
#define RESET_PALETTE 0x04
#define RESET_VRAM 0x08
#define RESET_OAM 0x10
#define RESET_SIO_REGS 0x20
#define RESET_SOUND_REGS 0x40
#define RESET_REGS 0x80
#define RESET_ALL 0xFF

/* CpuSet flags. */
#define CPU_SET_SRC_FIXED 0x01000000
#define CPU_SET_16BIT 0x00000000
#define CPU_SET_32BIT 0x04000000
#define CPU_FAST_SET_SRC_FIXED 0x01000000

u16 Sqrt(u32 num);

/* Angle of the vector (x, y), in 0x0000..0xFFFF (0x10000 = 360°).
 *
 * Reproduces the GBA BIOS bit-for-bit.
 *
 * The arguments are s16, as declared by the decomp
 * (include/gba/syscall.h). On a real GBA, the "swi 0x0A" thunk
 * receives r0/r1 sign-extended by the caller: the s16 prototype
 * therefore reproduces exactly the hardware behavior.
 *
 * port_ArcTan2S32 below exposes the computation core on the BIOS's full
 * 32-bit domain; it is used for validation against hardware
 * dumps, and is not used by the game. */
u16 ArcTan2(s16 x, s16 y);

/* Computation core, full signed 32-bit domain of the GBA BIOS.
 * Used by the test bench only. */
u16 port_ArcTan2S32(s32 x, s32 y);

void CpuSet(const void* src, void* dest, u32 control);
void CpuFastSet(const void* src, void* dest, u32 control);

void RegisterRamReset(u32 resetFlags);
void SoftReset(u32 resetFlags);

void LZ77UnCompWram(const void* src, void* dest);
void LZ77UnCompVram(const void* src, void* dest);
void RLUnCompWram(const void* src, void* dest);
void RLUnCompVram(const void* src, void* dest);

void VBlankIntrWait(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_GBA_BIOS_H */
