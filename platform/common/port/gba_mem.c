/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA memory model (see gba_mem.h).
 */

#include "gba_mem.h"
#include "board_split.h"

#include <stdlib.h>
#include <string.h>

uint32_t gIoMem[0x100];
uint8_t gEwram[0x40000];
uint8_t gIwram[0x8000];
/* GBA palette as ONE SINGLE BLOCK in hardware order (audit D2,
 * 2026-10-27): 0x05000000 = BG (0x200) THEN 0x05000200 = OBJ (0x200),
 * contiguous. With two arrays, the order in .bss is not guaranteed
 * (observed in the map: gObjPltt BEFORE gBgPltt): a DMA of
 * PLTT_SIZE=0x400 from 0x05000000 overflowed into gIwram[0..0x1FF] and
 * NEVER wrote gObjPltt — dead OBJ palettes + corrupted IWRAM.
 * gBgPltt/gObjPltt remain symbols: aliased onto gPltt in
 * platform/tools/m4a_params.ld (the header's externs keep size,
 * sizeof and indexing). */
uint16_t gPltt[512];
uint8_t gVram[0x18000];
uint16_t gOamMem[0x200];

/* Bounds of the mappable zones, in GBA addresses. */
#define GBA_IO_START 0x04000000u
#define GBA_IO_END 0x04000400u
#define GBA_EWRAM_START 0x02000000u
#define GBA_EWRAM_END 0x02040000u
#define GBA_IWRAM_START 0x03000000u
#define GBA_IWRAM_END 0x03008000u
#define GBA_BG_PLTT_START 0x05000000u
#define GBA_BG_PLTT_END 0x05000200u
#define GBA_OBJ_PLTT_START 0x05000200u
#define GBA_OBJ_PLTT_END 0x05000400u
/* Probe: last game address routed to the store (GDB, who writes ?). */
volatile uint32_t gPortSplitLastWrite;

#define GBA_VRAM_START 0x06000000u
#define GBA_VRAM_END 0x06018000u
#define GBA_OAM_START 0x07000000u
#define GBA_OAM_END 0x07000400u

/* End of the GBA ROM zone (0x08000000). Used only as a membership
 * test bound in gba_ResolveCopySrc(): the ROM is not
 * mappable in RAM (the assets are linked into the port's ELF). */
#define GBA_ROM_START 0x08000000u
#define GBA_ROM_END 0x0A000000u

uint8_t* gba_TryMemPtr(uint32_t addr) {
    /* A4: shadow keys (BG_ADDR_FOR_BOARD_WRAP patched) -> host buffer
     * of board_split.c. Read as written: the game's save attempts
     * (save_and_restore) also go through here. */
    if (port_BoardSplit_IsShadowKey(addr)) {
        return port_BoardSplit_ShadowPtr(addr);
    }
    if (addr >= GBA_IO_START && addr < GBA_IO_END) {
        return (uint8_t*)&gIoMem[addr - GBA_IO_START];
    }
    if (addr >= GBA_EWRAM_START && addr < GBA_EWRAM_END) {
        return &gEwram[addr - GBA_EWRAM_START];
    }
    if (addr >= GBA_IWRAM_START && addr < GBA_IWRAM_END) {
        return &gIwram[addr - GBA_IWRAM_START];
    }
    /* Palette: ONE contiguous BG|OBJ block (the .bss order of the two
     * symbols was not guaranteed — audit D2). */
    if (addr >= GBA_BG_PLTT_START && addr < GBA_OBJ_PLTT_END) {
        return (uint8_t*)&gPltt[(addr - GBA_BG_PLTT_START) >> 1];
    }
    if (addr >= GBA_VRAM_START && addr < GBA_VRAM_END) {
        return &gVram[addr - GBA_VRAM_START];
    }
    if (addr >= GBA_OAM_START && addr < GBA_OAM_END) {
        return (uint8_t*)&gOamMem[(addr - GBA_OAM_START) >> 1];
    }
    return NULL;
}

uint8_t* gba_MemPtr(uint32_t addr) {
    uint8_t* ptr = gba_TryMemPtr(addr);
    if (ptr == NULL) {
        /* Accessing a non-mappable address is a porting bug: we
         * announce it loudly rather than corrupt memory. */
        extern void port_FatalError(const char* message);
        port_FatalError("gba_MemPtr: GBA address not mappable");
        abort();
    }
    return ptr;
}

void gba_MemClear(uint32_t addr, uint32_t size) {
    uint8_t* ptr = gba_ResolveCopyDest(addr, size);
    if (ptr != NULL) {
        memset(ptr, 0, size);
    }
}

void gba_MemCopy(uint32_t dest_addr, const void* src, uint32_t size) {
    uint8_t* dest = gba_ResolveCopyDest(dest_addr, size);
    if (dest != NULL) {
        memcpy(dest, src, size);
    }
}

const void* gba_ResolveCopySrc(const void* src, uint32_t size) {
    /* The source is given as an address (uint32_t). Two cases:
     *   - it is a GBA address: it points into the simulated GBA
     *     memory, and we resolve it to the corresponding array;
     *   - it is a native C pointer (gOamBuffer, gBoardBGTileBuffer,
     *     a local variable of the DMA_FILL macro, ...): we use it
     *     as-is.
     *
     * The distinction is made on the GBA RANGE, which is well defined and
     * cannot collide with the 3DS heap: the heap and the linear
     * 3DS memory live below 0x14000000, and the GBA windows
     * lie between 0x02000000 and 0x08000000.
     *
     * So we test MEMBERSHIP in a GBA window, not a simple
     * "greater than 0x02000000": otherwise a 3DS heap pointer would be
     * wrongly interpreted as a GBA address. */
    (void)size;
    const uint32_t candidate = (uint32_t)(uintptr_t)src;
    if (candidate >= GBA_EWRAM_START && candidate < GBA_ROM_END) {
        /* A4: post-capture read of a reconstructed zone -> store
         * (the gVram maps carry the encoded pool, not the game entries). */
        uint8_t* routed = port_BoardSplit_RouteVram(candidate);
        if (routed != NULL) {
            return routed;
        }
        const uint8_t* mapped = gba_TryMemPtr(candidate);
        if (mapped != NULL) {
            return mapped;
        }
    }
    return src;
}

/* End of the routed zone for a gVram offset (0 = not a routable zone). */
static uint32_t gba_RouteZoneEnd(uint32_t off) {
    if (off < 0x1000u) return 0x1000u;
    if (off >= 0x3000u && off < 0x4000u) return 0x4000u;
    if (off >= 0xD800u && off < 0x10000u) return 0x10000u;
    return 0;
}

uint8_t* gba_ResolveCopyDest(uint32_t addr, uint32_t size) {
    /* Mirror of gba_ResolveCopySrc: a GBA address is resolved to
     * the simulated storage, a NATIVE C pointer (gOamBuffer,
     * gBG0TilemapBuffer, gPaletteFadeBuffers, ...) is used as-is.
     * PAID TRAP (audit D1, 2026-10-27): without this fallback, every DMA to
     * a game symbol (address 0x008xxxxx, outside the GBA windows) was
     * silently ignored → OAM templates never loaded (broken sprites),
     * tilemaps never copied (broken BGs), empty palette fades,
     * ~200 sites including util.c:76/83, display.c, intro.c, high_scores.c. */
    if (port_BoardSplit_IsShadowKey(addr)) {
        port_BoardSplit_NoteShadowWrite(addr);
        return port_BoardSplit_ShadowPtr(addr);
    }
    /* A4: post-capture, the reconstructed zones go into the RAM store
     * (never gVram, which carries the already-encoded pool — re-capturing from
     * gVram = the "flickering layer", paid bug). Pre-capture: normal gVram
     * write + rebuild arming. The BG3 ring (0x8000..0xD800)
     * is not read by board_split: neither routed nor dirty.
     * PAID BUG (2026-10-29): the route ignored the SIZE — a wipe
     * DmaFill16(0, VRAM, VRAM_SIZE) routed onto sOrig3 (4 KB) memset 96 KB
     * from the store → pool/shadow smash + zeroed game store (FadeOut
     * at end-of-ball). A write that overflows the zone is no longer
     * routed: it goes to gVram (display, Fill recomposes) and the game
     * store stays intact (the game reloads its maps afterwards). */
    {
        uint32_t off;
        uint8_t* routed = port_BoardSplit_RouteVram(addr);
        if (routed != NULL) {
            off = addr - GBA_VRAM_START;
            if (size <= gba_RouteZoneEnd(off) - off) {
                /* Write ONLY at this point (Dest): precise arming +
                 * marker for the GDB probe (who writes each frame ?). */
                port_BoardSplit_MarkWriteAt(addr);
                gPortSplitLastWrite = addr;
                return routed;
            }
            /* Overflow: fall through to the gVram path below. */
        }
    }
    if (addr >= GBA_VRAM_START && addr < GBA_VRAM_END) {
        uint32_t off = addr - GBA_VRAM_START;
        if (off < 0x1000u || (off >= 0x3000u && off < 0x4000u)) {
            port_BoardSplit_MarkPoolsDirty();
        } else if (off >= 0xD800u && off < 0x10000u) {
            port_BoardSplit_MarkArtDirty();
        }
    }
    if (addr >= GBA_EWRAM_START && addr < GBA_ROM_END) {
        /* GBA window: TryMemPtr returns NULL for the unmapped ones
         * (ROM 0x08..0x0A, mirrors) — the copy is then cancelled. */
        return gba_TryMemPtr(addr);
    }
    if (addr == 0) {
        /* addr=0 = BIOS zone (write no-op on a real GBA): never
         * dereference. */
        return NULL;
    }
    return (uint8_t*)(uintptr_t)addr;
}

uint16_t gba_ReadReg16(uint16_t offset) {
    return ((const uint16_t*)gIoMem)[offset >> 1];
}

void gba_WriteReg16(uint16_t offset, uint16_t value) {
    ((uint16_t*)gIoMem)[offset >> 1] = value;
}

uint32_t gba_ReadReg32(uint16_t offset) {
    uint32_t lo = gba_ReadReg16(offset);
    uint32_t hi = gba_ReadReg16((uint16_t)(offset + 2));
    return lo | (hi << 16);
}

void gba_WriteReg32(uint16_t offset, uint32_t value) {
    gba_WriteReg16(offset, (uint16_t)(value & 0xFFFF));
    gba_WriteReg16((uint16_t)(offset + 2), (uint16_t)(value >> 16));
}
