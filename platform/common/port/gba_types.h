/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA scalar types, for the port layer (which does not depend on the decomp).
 *
 * The decomp defines the same types in include/gba/types.h. So this header
 * must be used ONLY from the port layer, never from game code: the game must
 * use include/gba/types.h, so it stays compilable as-is on GBA.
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
