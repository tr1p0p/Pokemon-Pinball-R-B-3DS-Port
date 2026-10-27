/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Décompression LZ77 (format BIOS GBA) — voir gba_bios.c pour le reste
 * des appels BIOS.
 *
 * Format d'un bloc compressé :
 *   octet 0 : 0x10 (type LZ77)
 *   octets 1-3 : taille décompressée (24 bits, little endian)
 *   puis des groupes : 1 octet de drapeaux (MSB = premier) suivi de 8
 *   éléments, chacun soit :
 *     - littéral (1 octet), si le drapeau est à 0 ;
 *     - couple (distance, longueur) sur 2 octets, si le drapeau est à 1 :
 *         longueur = (octet >> 4) + 3      (3..18)
 *         distance = ((octet & 0xF) << 8 | octet suivant) + 1
 *
 * FIDÉLITÉ AU BIOS : le BIOS GBA tronque la longueur d'un bloc qui
 * dépasserait la taille de destination (au lieu d'échouer), ce qui est
 * essentiel ici : les tilesets Ruby/Sapphire du jeu overflowent
 * volontairement (cf. tools/gbagfx/lz.c : « Some Ruby/Sapphire tilesets
 * overflow »). On reproduit donc ce comportement au lieu de renvoyer
 * une erreur.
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

                /* Tronquage comme sur le BIOS. */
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

/* La variante VRAM écrit en 16 bits : le BIOS Hardware refuse les
 * écritures 8 bits en VRAM. Le port n'a pas de VRAM matérielle
 * (gVram est un tableau d'octets aligné), le même code fonctionne donc,
 * à condition que le contenu soit manageable en little endian. On
 * réutilise LZ77UnCompWram. */
void LZ77UnCompVram(const void* src, void* dest) {
    LZ77UnCompWram(src, dest);
}
