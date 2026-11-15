/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * LZ77 decompression (GBA BIOS format) — see gba_bios.c for the rest
 * of the BIOS calls.
 *
 * Format of a compressed block:
 *   byte 0 : 0x10 (LZ77 type)
 *   bytes 1-3 : decompressed size (24 bits, little endian)
 *   then groups: 1 flag byte (MSB first) followed by 8
 *   items, each either:
 *     - literal (1 byte), if the flag is 0;
 *     - pair (distance, length) on 2 bytes, if the flag is 1:
 *         length = (byte >> 4) + 3      (3..18)
 *         distance = ((byte & 0xF) << 8 | next byte) + 1
 *
 * FIDELITY TO THE BIOS: the GBA BIOS truncates the length of a block that
 * would exceed the destination size (instead of failing), which is
 * essential here: the game's Ruby/Sapphire tilesets deliberately
 * overflow (see tools/gbagfx/lz.c : « Some Ruby/Sapphire tilesets
 * overflow »). So we reproduce this behavior instead of returning
 * an error.
 */

#include "port/gba_bios.h"

#include <string.h>

void LZ77UnCompWram(const void* src, void* dest) {
    const u8* in = (const u8*)src;
    u8* out = (u8*)dest;

    const u32 destSize = (u32)in[1] | ((u32)in[2] << 8) | ((u32)in[3] << 16);
    u32 srcPos = 4;
    u32 destPos = 0;

    if (destSize == 0) {
        return;
    }

    for (;;) {
        u8 flags = in[srcPos++];
        int i;

        for (i = 0; i < 8; i++) {
            if (flags & 0x80) {
                u32 blockSize;
                u32 blockDistance;
                u32 blockPos;
                u32 j;

                blockSize = (u32)(in[srcPos] >> 4) + 3u;
                blockDistance = (u32)((in[srcPos] & 0xF) << 8 | in[srcPos + 1]) + 1u;
                srcPos += 2;

                /* Truncation, as on the BIOS. */
                if (destPos + blockSize > destSize) {
                    blockSize = destSize - destPos;
                }

                blockPos = destPos - blockDistance;
                for (j = 0; j < blockSize; j++) {
                    out[destPos++] = out[blockPos + j];
                }
            } else {
                out[destPos++] = in[srcPos++];
            }

            if (destPos >= destSize) {
                return;
            }

            flags = (u8)(flags << 1);
        }
    }
}

/* The VRAM variant writes in 16 bits: the hardware BIOS refuses
 * 8-bit writes to VRAM. The port has no physical VRAM
 * (gVram is an aligned byte array), so the same code works,
 * provided the content is manageable in little endian. We
 * reuse LZ77UnCompWram. */
void LZ77UnCompVram(const void* src, void* dest) {
    LZ77UnCompWram(src, dest);
}
