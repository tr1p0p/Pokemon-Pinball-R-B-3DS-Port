/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * En-tête des appels BIOS GBA réimplémentés.
 *
 * Les SIGNATURES sont volontairement identiques à celles de
 * Refs/pokepinballrs/include/gba/syscall.h, afin que la surcouche
 * platform/common/port/include/gba/syscall.h puisse déclarer ces
 * fonctions sans conflit de prototype.
 *
 * En particulier ArcTan2 renvoie u16 (et non s16) : l'angle 0x0000..
 * 0xFFFF n'est pas signé, et c'est ainsi que le décomp l'utilise.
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

/* Drapeaux de RegisterRamReset (mêmes valeurs que le décomp). */
#define RESET_EWRAM 0x01
#define RESET_IWRAM 0x02
#define RESET_PALETTE 0x04
#define RESET_VRAM 0x08
#define RESET_OAM 0x10
#define RESET_SIO_REGS 0x20
#define RESET_SOUND_REGS 0x40
#define RESET_REGS 0x80
#define RESET_ALL 0xFF

/* Drapeaux de CpuSet. */
#define CPU_SET_SRC_FIXED 0x01000000
#define CPU_SET_16BIT 0x00000000
#define CPU_SET_32BIT 0x04000000
#define CPU_FAST_SET_SRC_FIXED 0x01000000

u16 Sqrt(u32 num);

/* Angle du vecteur (x, y), en 0x0000..0xFFFF (0x10000 = 360°).
 *
 * Reproduit bit-à-bit le BIOS GBA.
 *
 * Les arguments sont s16, comme le déclare le décomp
 * (include/gba/syscall.h). Sur le vrai GBA, le thunk « swi 0x0A »
 * reçoit r0/r1 sign-extensionnés par l'appelant : le prototype s16
 * reproduit donc exactement le comportement matériel.
 *
 * port_ArcTan2S32 ci-dessous expose le cœur de calcul sur le domaine
 * complet 32 bits du BIOS ; il sert à la validation contre les dumps
 * matériels, et n'est pas utilisé par le jeu. */
u16 ArcTan2(s16 x, s16 y);

/* Cœur de calcul, domaine 32 bits signé complet du BIOS GBA.
 * Utilisé par le banc de test uniquement. */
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
