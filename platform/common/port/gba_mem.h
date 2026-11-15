/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA memory model: the GBA hardware addresses (VRAM, PLTT, OAM, EWRAM,
 * IWRAM) are resolved to C allocations.
 */

#ifndef PINBALL_PORT_GBA_MEM_H
#define PINBALL_PORT_GBA_MEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* GBA hardware zones, at the real hardware sizes.
 * gIoMem is a uint32_t array to guarantee 32-bit access
 * alignment; the other zones are aligned by the compiler. */
extern uint32_t gIoMem[0x100];  /* 0x04000000 - 0x040003FF */
extern uint8_t gEwram[0x40000];     /* 0x02000000 - 0x0203FFFF (256 KB) */
extern uint8_t gIwram[0x8000];      /* 0x03000000 - 0x03007FFF (32 KB)  */
extern uint16_t gBgPltt[256];       /* 0x05000000 - 0x050001FF           */
extern uint16_t gObjPltt[256];      /* 0x05000200 - 0x050003FF           */
extern uint8_t gVram[0x18000];      /* 0x06000000 - 0x06017FFF (96 KB)  */
extern uint16_t gOamMem[0x200];     /* 0x07000000 - 0x070003FF (128 obj) */

/* Resolution of a GBA address to a native pointer.
 * Returns NULL if the address is not mappable. */
uint8_t* gba_TryMemPtr(uint32_t addr);

/* Aborting variant: exits the game on an invalid address. */
uint8_t* gba_MemPtr(uint32_t addr);

void gba_MemClear(uint32_t addr, uint32_t size);
void gba_MemCopy(uint32_t dest_addr, const void* src, uint32_t size);

/* I/O register read/write (16/32 bits). */
uint16_t gba_ReadReg16(uint16_t offset);
void gba_WriteReg16(uint16_t offset, uint16_t value);
uint32_t gba_ReadReg32(uint16_t offset);
void gba_WriteReg32(uint16_t offset, uint32_t value);

/* Resolution of a DMA source: the source can be a native C pointer
 * (array, EWRAM/IWRAM buffer) or a GBA address. */
const void* gba_ResolveCopySrc(const void* src, uint32_t size);

/* Resolution of a copy destination: the mirror of the source —
 * GBA address → simulated storage, native C pointer (gOamBuffer, ...) →
 * as-is. WITHOUT this, every DMA to a game symbol was silently
 * ignored (audit D1: sprites/BG broken). NULL = nothing to write.
 * size = bytes to write: a write larger than the routed zone
 * (e.g. full VRAM DmaFill 0x18000 from 0x06000000 — FadeOutScreen)
 * is NEVER routed (otherwise out-of-zone memset = BSS smash: shadow store
 * pool) : it goes to gVram display, the game store stays intact. */
uint8_t* gba_ResolveCopyDest(uint32_t addr, uint32_t size);

/* Access to the GBA IWRAM (0x03000000-0x03007FFF) by internal offset
 * (0x0000-0x7FFF). Used by SOUND_INFO_PTR / INTR_CHECK /
 * INTR_VECTOR, which point into the last 16 bytes of IWRAM. */
static inline void* port_IwramPtr(uint16_t offset) {
    return &gIwram[offset];
}

/* "lvalue" accessors into the software I/O memory. The decomp's REG_*
 * macros must remain assignable (REG_DISPCNT = ...), so we return
 * references to the real storage.
 *
 * static inline: these accessors are used in the main loop
 * (several hundred times per frame), the pointer copy must
 * be compiled into a simple address move. */
static inline uint16_t* port_Reg16(uint16_t offset) {
    return &((uint16_t*)gIoMem)[offset >> 1];
}

static inline uint32_t* port_Reg32(uint16_t offset) {
    return &gIoMem[offset >> 2];
}

static inline uint8_t* port_Reg8(uint16_t offset) {
    return &((uint8_t*)gIoMem)[offset];
}

static inline uint64_t* port_Reg64(uint16_t offset) {
    return (uint64_t*)&gIoMem[offset >> 2];
}

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_GBA_MEM_H */
