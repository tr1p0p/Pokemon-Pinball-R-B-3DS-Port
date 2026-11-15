/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * DMA adapter (see gba_dma.h).
 *
 * Decomp semantics (include/gba/macro.h) :
 *   control = (flags << 16) | units
 *   flags  = DMA_ENABLE | DMA_START_NOW | DMA_16BIT/32BIT | DMA_SRC_* | DMA_DEST_*
 *   units = size / (bit/8), where size is in BYTES.
 */

#include "port/gba_dma.h"
#include "port/gba_mem.h"

#include <stdbool.h>
#include <string.h>

/* DMA probe: every write to the name/phrase letter region
 * (OBJ tiles 704-749 = 0x06015800..0x06015A80) is counted and traced.
 * The region is a SHARED scratchpad (art FX, mode banner, stamps) —
 * these counters identify WHO writes to it and with what, read via GDB. */
volatile uint32_t gPortLetterDmaCount;
volatile uint32_t gPortLetterDmaLastSrc;
volatile uint32_t gPortLetterDmaLastDest;
volatile uint32_t gPortLetterDmaLastSize;

static inline void port_LetterProbe(uint32_t dest_addr, uint32_t src_addr, uint32_t total_bytes) {
    if (dest_addr >= 0x06015800u && dest_addr < 0x06015A80u) {
        gPortLetterDmaCount++;
        gPortLetterDmaLastSrc = src_addr;
        gPortLetterDmaLastDest = dest_addr;
        gPortLetterDmaLastSize = total_bytes;
    }
}

void port_DmaTransfer(uint32_t src_addr, uint32_t dest_addr, uint32_t control) {
    const uint32_t cnt = control >> 16;
    const uint32_t units = control & 0xFFFFu;

    if ((cnt & DMA_ENABLE) == 0) {
        return;
    }
    /* HBlank control (DMA HDMA) is not supported: the Pinball
     * game uses no HBlank-triggered DMA (verified: no
     * DMA_START_HBLANK in src/). So we ignore it, with no consequence. */
    if ((cnt & DMA_START_MASK) == DMA_START_HBLANK) {
        return;
    }
    /* DMA_START_SPECIAL feeds the audio FIFOs (DMA1/DMA2). The port's audio
     * does not go through GBA hardware: m4a.c is replaced by the
     * software synthesizer. So we ignore this mode. */
    if ((cnt & DMA_START_MASK) == DMA_START_SPECIAL) {
        return;
    }

    const bool is32 = (cnt & DMA_32BIT) != 0;
    const bool src_fixed = (cnt & DMA_SRC_FIXED) != 0;
    const bool dest_fixed = (cnt & DMA_DEST_FIXED) != 0;
    const uint32_t unit_size = is32 ? 4u : 2u;
    const uint32_t total_bytes = units * unit_size;

    /* Destination: GBA address → simulated storage, native C pointer
     * (gOamBuffer, gBG0TilemapBuffer, ...) → used as-is (audit D1: the
     * silent rejection of native destinations broke ~200 copies in the
     * game — OAM templates, tilemaps, fades). NULL = nothing to write.
     * size = total_bytes: single path if it fits in the zone (otherwise
     * wipe = gVram path, see gba_ResolveCopyDest). */
    uint8_t* dest = gba_ResolveCopyDest(dest_addr, total_bytes);
    if (dest == NULL) {
        return;
    }

    /* The source is given as an address. Two cases:
     *   - it is a GBA address (0x02xxxxxx..0x07xxxxxx): it points
     *     into simulated GBA memory, we resolve it;
     *   - it is an ordinary C pointer (gOamBuffer, ...): we use it
     *     as-is.
     * gba_ResolveCopySrc() makes this distinction. */
    const uint8_t* s = (const uint8_t*)gba_ResolveCopySrc((const void*)src_addr, total_bytes);
    if (s == NULL) {
        return;
    }
    port_LetterProbe(dest_addr, src_addr, total_bytes);

    if (src_fixed) {
        /* Fill mode: the source is a scalar value the size of
         * the unit. Careful: here src_addr is the address of a local
         * variable (tmp) created by the DMA_FILL macro, not a GBA address.
         * So it must be read as-is. */
        const uint32_t value = is32 ? *(const uint32_t*)s : *(const uint16_t*)s;
        if (is32) {
            uint32_t* d = (uint32_t*)dest;
            for (uint32_t i = 0; i < units; i++) {
                d[i] = value;
            }
        } else {
            uint16_t* d = (uint16_t*)dest;
            for (uint32_t i = 0; i < units; i++) {
                d[i] = (uint16_t)value;
            }
        }
        return;
    }

    if (!dest_fixed) {
        memcpy(dest, s, total_bytes);
        return;
    }

    /* Fixed destination: the same unit is written at each step. */
    if (is32) {
        uint32_t* d = (uint32_t*)dest;
        uint32_t v = *(const uint32_t*)s;
        for (uint32_t i = 0; i < units; i++) {
            d[i] = v;
        }
    } else {
        uint16_t* d = (uint16_t*)dest;
        uint16_t v = *(const uint16_t*)s;
        for (uint32_t i = 0; i < units; i++) {
            d[i] = v;
        }
    }
}

void port_DmaFillTransfer(uint32_t dest_addr, uint32_t control, uint32_t value) {
    const uint32_t cnt = control >> 16;
    const uint32_t units = control & 0xFFFFu;
    if ((cnt & DMA_ENABLE) == 0) {
        return;
    }
    const bool is32 = (cnt & DMA_32BIT) != 0;

    uint8_t* dest = gba_ResolveCopyDest(dest_addr, units * (is32 ? 4u : 2u));
    if (dest == NULL) {
        return;
    }
    if (is32) {
        uint32_t* d = (uint32_t*)dest;
        for (uint32_t i = 0; i < units; i++) {
            d[i] = value;
        }
    } else {
        uint16_t* d = (uint16_t*)dest;
        for (uint32_t i = 0; i < units; i++) {
            d[i] = (uint16_t)value;
        }
    }
}
