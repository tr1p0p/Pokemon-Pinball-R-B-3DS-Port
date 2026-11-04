/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Adaptateur DMA (voir gba_dma.h).
 *
 * Sémantique du décomp (include/gba/macro.h) :
 *   control = (flags << 16) | unités
 *   flags  = DMA_ENABLE | DMA_START_NOW | DMA_16BIT/32BIT | DMA_SRC_* | DMA_DEST_*
 *   unités = size / (bit/8), où size est en OCTETS.
 */

#include "port/gba_dma.h"
#include "port/gba_mem.h"

#include <stdbool.h>
#include <string.h>

/* Sonde DMA : toute ecriture dans la region des lettres du nom/phrase
 * (OBJ tiles 704-749 = 0x06015800..0x06015A80) est comptee et tracee.
 * La region est un scratchpad PARTAGE (art FX, bandeau de mode, stamps) —
 * ces compteurs identifient QUI ecrit et avec quoi, lu via GDB. */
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
    /* Le contrôle HBlank (DMA HDMA) n'est pas supporté : le jeu de Pinball
     * n'utilise pas de DMA déclenché en HBlank (vérifié : aucun
     * DMA_START_HBLANK dans src/). On l'ignore donc sans conséquence. */
    if ((cnt & DMA_START_MASK) == DMA_START_HBLANK) {
        return;
    }
    /* DMA_START_SPECIAL alimente les FIFO audio (DMA1/DMA2). L'audio du port
     * ne passe pas par le hardware GBA : m4a.c est remplacé par le
     * synthétiseur logiciel. On ignore donc ce mode. */
    if ((cnt & DMA_START_MASK) == DMA_START_SPECIAL) {
        return;
    }

    const bool is32 = (cnt & DMA_32BIT) != 0;
    const bool src_fixed = (cnt & DMA_SRC_FIXED) != 0;
    const bool dest_fixed = (cnt & DMA_DEST_FIXED) != 0;
    const uint32_t unit_size = is32 ? 4u : 2u;
    const uint32_t total_bytes = units * unit_size;

    /* Destination : adresse GBA → stockage simulé, pointeur C natif
     * (gOamBuffer, gBG0TilemapBuffer, ...) → tel quel (audit D1 : le
     * refus silencieux des destinations natives cassait ~200 copies du
     * jeu — templates OAM, tilemaps, fondus). NULL = rien à écrire.
     * size = total_bytes : route unique si ça tient dans la zone (sinon
     * wipe = chemin gVram, cf. gba_ResolveCopyDest). */
    uint8_t* dest = gba_ResolveCopyDest(dest_addr, total_bytes);
    if (dest == NULL) {
        return;
    }

    /* La source est donnée sous forme d'adresse. Deux cas :
     *   - c'est une adresse GBA (0x02xxxxxx..0x07xxxxxx) : elle pointe
     *     dans la mémoire GBA simulée, on la résout ;
     *   - c'est un pointeur C ordinaire (gOamBuffer, ...) : on l'utilise
     *     tel quel.
     * gba_ResolveCopySrc() fait cette distinction. */
    const uint8_t* s = (const uint8_t*)gba_ResolveCopySrc((const void*)src_addr, total_bytes);
    if (s == NULL) {
        return;
    }
    port_LetterProbe(dest_addr, src_addr, total_bytes);

    if (src_fixed) {
        /* Mode fill : la source est une valeur scalaire de la taille de
         * l'unité. Attention : ici src_addr est l'adresse d'une variable
         * locale (tmp) créée par la macro DMA_FILL, pas une adresse GBA.
         * Il faut donc la lire telle quelle. */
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

    /* Destination fixe : on écrit la même unité à chaque pas. */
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
