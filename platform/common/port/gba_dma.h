/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * DMA adapter: the decompiled code makes heavy use of
 * DmaCopy16/DmaCopy32 on channel 3 to feed VRAM/PLTT/OAM.
 * On GBA, these operations are hardware copies; here we perform them
 * with memcpy into the resolved GBA memory zones.
 */

#ifndef PINBALL_PORT_DMA_H
#define PINBALL_PORT_DMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* GBA DMA flags — same values as those in
 * upstream/pokepinballrs/include/gba/io_reg.h (lines 630-650), which remain the
 * reference used by the decompiled code. See gba_dma_flags.h for the
 * detail and the reason for this controlled duplication. */
#include "port/gba_dma_flags.h"

/* DMA copy.
 *
 * `src` and `dest_addr` are GBA ADDRESSES, not C pointers.
 *
 * Why? Because the decompiled code writes for example:
 *
 *     DmaCopy16(3, PLTT, gPaletteFadeBuffers[0], PLTT_SIZE);
 *
 * where PLTT is the constant 0x05000000 (the palette address in
 * VRAM). On GBA, this compiles: 0x05000000 is a direct memory
 * access. In the port, GBA memory is simulated in C arrays, and
 * 0x05000000 is not a valid pointer.
 *
 * So we take both ends as integer addresses
 * (uint32_t), and the adapter resolves them to the arrays.
 *
 * `dmaNum` is ignored: the decomp uses only channel 3 for
 * video, and 1/2 for audio, which goes through a separate path. */
void port_DmaTransfer(uint32_t src_addr, uint32_t dest_addr, uint32_t control);

/* Fill (fill mode: the source is a scalar value). */
void port_DmaFillTransfer(uint32_t dest_addr, uint32_t control, uint32_t value);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_DMA_H */
