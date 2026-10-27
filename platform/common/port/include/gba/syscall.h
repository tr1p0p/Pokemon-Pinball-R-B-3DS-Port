/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SURCOUCHE — ne pas modifier à la main.
 * Remplace Refs/pokepinballrs/include/gba/syscall.h pour le port natif.
 *
 * Contenu identique à celui du décomp, à deux différences près :
 *   1. Les fonctions BIOS sont implémentées en C par le port
 *      (platform/common/port/gba_bios.c, gba_lz77.c) au lieu d'être des
 *      trampouilles SWI en assembleur.
 *   2. Les prototypes de BgAffineSet / ObjAffineSet / MultiBoot, qui
 *      n'existent pas dans la couche port, sont conservés : le décomp ne
 *      les appelle pas (vérifié : 0 occurrence dans src/), mais les garder
 *      évite de modifier le code du jeu.
 *
 * Les signatures sont STRICTEMENT identiques à celles du décomp, pour que
 * le code du jeu compile sans modification.
 */

#ifndef GUARD_GBA_SYSCALL_H
#define GUARD_GBA_SYSCALL_H

/* Les types GBA (u8, s16, ...) et les structs d'affine sont déjà définis
 * par include/gba/types.h, inclus AVANT ce fichier dans gba/gba.h.
 * On ne les redéclare donc pas ici. */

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
