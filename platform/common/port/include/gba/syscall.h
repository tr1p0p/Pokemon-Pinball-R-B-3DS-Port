/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * OVERLAY — do not edit by hand.
 * Replaces upstream/pokepinballrs/include/gba/syscall.h for the native port.
 *
 * Content identical to the decomp's, except for two differences:
 *   1. The BIOS functions are implemented in C by the port
 *      (platform/common/port/gba_bios.c, gba_lz77.c) instead of being
 *      SWI trampolines in assembly.
 *   2. The prototypes of BgAffineSet / ObjAffineSet / MultiBoot, which
 *      do not exist in the port layer, are kept: the decomp does not
 *      call them (checked: 0 occurrences in src/), but keeping them
 *      avoids modifying the game code.
 *
 * The signatures are STRICTLY identical to the decomp's, so that
 * the game code compiles without modification.
 */

#ifndef GUARD_GBA_SYSCALL_H
#define GUARD_GBA_SYSCALL_H

/* The GBA types (u8, s16, ...) and the affine structs are already defined
 * by include/gba/types.h, included BEFORE this file in gba/gba.h.
 * So we do not redeclare them here. */

#define RESET_EWRAM      0x01
#define RESET_IWRAM      0x02
#define RESET_PALETTE    0x04
#define RESET_VRAM       0x08
#define RESET_OAM        0x10
#define RESET_SIO_REGS   0x20
#define RESET_SOUND_REGS 0x40
#define RESET_REGS       0x80
#define RESET_ALL        0xFF

void SoftReset(u32 resetFlags);

void RegisterRamReset(u32 resetFlags);

void VBlankIntrWait(void);

u16 Sqrt(u32 num);

u16 ArcTan2(s16 x, s16 y);

#define CPU_SET_SRC_FIXED 0x01000000
#define CPU_SET_16BIT     0x00000000
#define CPU_SET_32BIT     0x04000000

void CpuSet(const void *src, void *dest, u32 control);

#define CPU_FAST_SET_SRC_FIXED 0x01000000

void CpuFastSet(const void *src, void *dest, u32 control);

void BgAffineSet(struct BgAffineSrcData *src, struct BgAffineDstData *dest, s32 count);

void ObjAffineSet(struct ObjAffineSrcData *src, void *dest, s32 count, s32 offset);

void LZ77UnCompWram(const void *src, void *dest);

void LZ77UnCompVram(const void *src, void *dest);

void RLUnCompWram(const void *src, void *dest);

void RLUnCompVram(const void *src, void *dest);

int MultiBoot(struct MultiBootParam *mp);

#endif // GUARD_GBA_SYSCALL_H
