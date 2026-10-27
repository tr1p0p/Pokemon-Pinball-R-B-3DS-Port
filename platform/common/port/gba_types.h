/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Types scalaires GBA, pour la couche port (qui ne dépend pas du décomp).
 *
 * Le décomp définit les mêmes types dans include/gba/types.h. Ce header
 * est donc à n'utiliser QUE depuis la couche port, jamais depuis le code
 * du jeu : ce dernier doit utiliser include/gba/types.h, afin d'être
 * compilable tel quel en GBA.
 */

#ifndef PINBALL_PORT_GBA_TYPES_H
#define PINBALL_PORT_GBA_TYPES_H

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef volatile uint8_t vu8;
typedef volatile uint16_t vu16;
typedef volatile uint32_t vu32;
typedef volatile uint64_t vu64;
typedef volatile int8_t vs8;
typedef volatile int16_t vs16;
typedef volatile int32_t vs32;
typedef volatile int64_t vs64;

typedef float f32;
typedef double f64;

typedef u8 bool8;
typedef u16 bool16;
typedef u32 bool32;

#endif /* PINBALL_PORT_GBA_TYPES_H */
