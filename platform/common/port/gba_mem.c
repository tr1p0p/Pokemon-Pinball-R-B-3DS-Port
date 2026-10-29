/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Modèle mémoire GBA (voir gba_mem.h).
 */

#include "gba_mem.h"
#include "board_split.h"

#include <stdlib.h>
#include <string.h>

uint32_t gIoMem[0x100];
uint8_t gEwram[0x40000];
uint8_t gIwram[0x8000];
/* Palette GBA en UN SEUL BLOC dans l'ordre matériel (audit D2,
 * 2026-10-27) : 0x05000000 = BG (0x200) PUIS 0x05000200 = OBJ (0x200),
 * contigus. Avec deux tableaux, l'ordre en .bss n'est pas garanti
 * (constaté dans la carte : gObjPltt AVANT gBgPltt) : un DMA de
 * PLTT_SIZE=0x400 depuis 0x05000000 débordait dans gIwram[0..0x1FF] et
 * n'écrivait JAMAIS gObjPltt — palettes OBJ mortes + IWRAM corrompue.
 * gBgPltt/gObjPltt restent des symboles : aliasés sur gPltt dans
 * platform/tools/m4a_params.ld (les externs du header gardent taille,
 * sizeof et indexation). */
uint16_t gPltt[512];
uint8_t gVram[0x18000];
uint16_t gOamMem[0x200];

/* Bornes des zones mappables, en adresses GBA. */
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
/* Probe : derniere adresse jeu routee vers le store (GDB, qui écrit ?). */
volatile uint32_t gPortSplitLastWrite;

#define GBA_VRAM_START 0x06000000u
#define GBA_VRAM_END 0x06018000u
#define GBA_OAM_START 0x07000000u
#define GBA_OAM_END 0x07000400u

/* Fin de la zone ROM GBA (0x08000000). Utilisee uniquement comme borne
 * de test d'appartenance dans gba_ResolveCopySrc() : la ROM n'est pas
 * mappable en RAM (les assets sont lies dans l'ELF du port). */
#define GBA_ROM_START 0x08000000u
#define GBA_ROM_END 0x0A000000u

uint8_t* gba_TryMemPtr(uint32_t addr) {
    /* A4 : clés-ombre (BG_ADDR_FOR_BOARD_WRAP patché) -> tampon hôte
     * de board_split.c. Lu comme écrit : les tentatives de sauvegarde
     * du jeu (save_and_restore) passent aussi par ici. */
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
    /* Palette : UN bloc contigu BG|OBJ (l'ordre en .bss des deux
     * symboles n'était pas garanti — audit D2). */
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
        /* L'accès à une adresse non mappable est un bug de portage : on
         * l'annonce bruyamment plutôt que de corrompre la mémoire. */
        extern void port_FatalError(const char* message);
        port_FatalError("gba_MemPtr: adresse GBA non mappable");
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
    /* La source est donnée sous forme d'adresse (uint32_t). Deux cas :
     *   - c'est une adresse GBA : elle pointe dans la mémoire GBA
     *     simulée, et on la résout vers le tableau correspondant ;
     *   - c'est un pointeur C natif (gOamBuffer, gBoardBGTileBuffer,
     *     une variable locale de la macro DMA_FILL, ...) : on l'utilise
     *     tel quel.
     *
     * La distinction se fait sur la PLAGE GBA, qui est bien définie et
     * ne peut pas entrer en collision avec le tas 3DS : le tas et la
     * mémoire linéaire 3DS vivent sous 0x14000000, et les fenêtres GBA
     * sont comprises entre 0x02000000 et 0x08000000.
     *
     * On teste donc l'APPARTENANCE à une fenêtre GBA, et pas un simple
     * "supérieur à 0x02000000" : sinon un pointeur du tas 3DS serait
     * interprété à tort comme une adresse GBA. */
    (void)size;
    const uint32_t candidate = (uint32_t)(uintptr_t)src;
    if (candidate >= GBA_EWRAM_START && candidate < GBA_ROM_END) {
        /* A4 : lecture post-capture d'une zone reconstruite -> store
         * (les maps de gVram portent le pool encodé, pas les entrées jeu). */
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

/* Fin de zone routée pour un offset gVram (0 = pas une zone routable). */
static uint32_t gba_RouteZoneEnd(uint32_t off) {
    if (off < 0x1000u) return 0x1000u;
    if (off >= 0x3000u && off < 0x4000u) return 0x4000u;
    if (off >= 0xD800u && off < 0x10000u) return 0x10000u;
    return 0;
}

uint8_t* gba_ResolveCopyDest(uint32_t addr, uint32_t size) {
    /* Symétrique à gba_ResolveCopySrc : une adresse GBA est résolue vers
     * le stockage simulé, un pointeur C NATIF (gOamBuffer,
     * gBG0TilemapBuffer, gPaletteFadeBuffers, ...) est utilisé tel quel.
     * PIÈGE PAYÉ (audit D1, 2026-10-27) : sans ce fallback, tout DMA vers
     * un symbole du jeu (adresse 0x008xxxxx, hors fenêtres GBA) était
     * ignoré silencieusement → templates OAM jamais chargés (sprites
     * cassés), tilemaps jamais copiées (BG cassés), fondus palette vides,
     * ~200 sites dont util.c:76/83, display.c, intro.c, high_scores.c. */
    if (port_BoardSplit_IsShadowKey(addr)) {
        port_BoardSplit_NoteShadowWrite(addr);
        return port_BoardSplit_ShadowPtr(addr);
    }
    /* A4 : post-capture, les zones reconstruites vont dans le store RAM
     * (jamais gVram, qui porte le pool déjà encodé — re-capturer depuis
     * gVram = la "couche qui clignote", bug payé). Pre-capture : ecriture
     * gVram normale + armement du rebuild. L'anneau BG3 (0x8000..0xD800)
     * n'est pas lu par board_split : ni route ni dirty.
     * BUG PAYÉ (2026-10-29) : la route ignorait la TAILLE — un wipe
     * DmaFill16(0, VRAM, VRAM_SIZE) routé sur sOrig3 (4 Ko) memset 96 Ko
     * depuis le store → smash du pool/ombre + store game zéro (FadeOut
     * en end-of-ball). Une écriture qui déborde la zone n'est plus
     * routée : elle part en gVram (display, Fill recompose) et le store
     * game reste intact (le jeu recharge ses maps ensuite). */
    {
        uint32_t off;
        uint8_t* routed = port_BoardSplit_RouteVram(addr);
        if (routed != NULL) {
            off = addr - GBA_VRAM_START;
            if (size <= gba_RouteZoneEnd(off) - off) {
                /* Écriture SEULEMENT à ce point (Dest) : armement précis +
                 * témoin pour le probe GDB (qui écrit à chaque frame ?). */
                port_BoardSplit_MarkWriteAt(addr);
                gPortSplitLastWrite = addr;
                return routed;
            }
            /* Débordement : tomber dans le chemin gVram ci-dessous. */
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
        /* Fenêtre GBA : TryMemPtr renvoie NULL pour les non mappées
         * (ROM 0x08..0x0A, miroirs) — la copie est alors annulée. */
        return gba_TryMemPtr(addr);
    }
    if (addr == 0) {
        /* addr=0 = zone BIOS (write no-op sur le vrai GBA) : ne jamais
         * déréférencer. */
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
