/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Flags of the GBA DMA channels.
 *
 * These values are identical to those in
 * upstream/pokepinballrs/include/gba/io_reg.h (lines 630-650). They are
 * duplicated here so that the port layer does not have to include
 * the full io_reg.h header, which depends on the decomp.
 *
 * Any change to one of the two files must be reflected in
 * the other: platform/tools/check_dma_flags.py checks it.
 */

#ifndef PINBALL_PORT_GBA_DMA_FLAGS_H
#define PINBALL_PORT_GBA_DMA_FLAGS_H

/* Control bits of the DMA channel (bits 0-15). */
#define DMA_DEST_INC 0x0000
#define DMA_DEST_DEC 0x0020
#define DMA_DEST_FIXED 0x0040
#define DMA_DEST_RELOAD 0x0060
#define DMA_SRC_INC 0x0000
#define DMA_SRC_DEC 0x0080
#define DMA_SRC_FIXED 0x0100
#define DMA_REPEAT 0x0200
#define DMA_16BIT 0x0000
#define DMA_32BIT 0x0400
#define DMA_DREQ_ON 0x0800
#define DMA_START_NOW 0x0000
#define DMA_START_VBLANK 0x1000
#define DMA_START_HBLANK 0x2000
#define DMA_START_SPECIAL 0x3000
#define DMA_START_MASK 0x3000
#define DMA_INTR_ENABLE 0x4000
#define DMA_ENABLE 0x8000

#endif /* PINBALL_PORT_GBA_DMA_FLAGS_H */
