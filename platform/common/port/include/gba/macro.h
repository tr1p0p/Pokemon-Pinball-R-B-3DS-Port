/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SURCOUCHE GÉNÉRÉE — ne pas modifier à la main.
 * Source : Refs/pokepinballrs/include/gba/macro.h
 * Régénérer : python3 platform/tools/gen_port_overlays.py
 *
 * Différence essentielle : DmaSet / DmaCopyXX / DmaFillXX sont redirigés
 * vers l'adaptateur logiciel port_DmaTransfer / port_DmaFillTransfer.
 *
 * Sur GBA, DmaSet écrit trois registres DMA (source, destination, contrôle)
 * et le hardware effectue le transfert. En port natif, on exécute la copie
 * immédiatement : le code décompilé appelle DmaCopy16 puis continue à lire
 * la destination, ce qui est exact sur GBA (le DMA est immédiat pour un
 * canal non synchronisé) et le reste donc ici.
 */

#ifndef GUARD_GBA_MACRO_H
#define GUARD_GBA_MACRO_H

#ifndef __ASSEMBLER__ /* data .s : pas de C inline (2026-10-30) */
#include "port/gba_dma.h"
#include "port/gba_mem.h"
#endif

/* --- Contrôle CPU (CpuSet / CpuFastSet) : remplis par port_bios.c --- */

#define CPU_FILL(value, dest, size, bit)                                          \
{                                                                                 \
    vu##bit tmp = (vu##bit)(value);                                               \
    CpuSet((void *)&tmp,                                                          \
           dest,                                                                  \
           CPU_SET_##bit##BIT | CPU_SET_SRC_FIXED | ((size)/(bit/8) & 0x1FFFFF)); \
}

#define CpuFill16(value, dest, size) CPU_FILL(value, dest, size, 16)
#define CpuFill32(value, dest, size) CPU_FILL(value, dest, size, 32)

#define CPU_COPY(src, dest, size, bit) CpuSet(src, dest, CPU_SET_##bit##BIT | ((size)/(bit/8) & 0x1FFFFF))

#define CpuCopy16(src, dest, size) CPU_COPY(src, dest, size, 16)
#define CpuCopy32(src, dest, size) CPU_COPY(src, dest, size, 32)

/* --- DMA : redirection vers l'adaptateur logiciel ---
 *
 * Les extrémités sont passées sous forme d'ADRESSE ENTIERE (uint32_t),
 * et non de pointeur C. En effet, le code décompilé écrit par exemple :
 *
 *     DmaCopy16(3, PLTT, gPaletteFadeBuffers[0], PLTT_SIZE);
 *
 * où PLTT vaut 0x05000000 (adresse de la palette). Sur GBA, cela compile
 * (accès mémoire direct) ; en port, la mémoire GBA est simulée dans des
 * tableaux C, donc l'adresse doit être RÉSOLUE par l'adaptateur.
 *
 * Un vrai pointeur C (gOamBuffer, gBoardBGTileBuffer, ...) passe aussi
 * par le même chemin : gba_ResolveCopySrc distingue les deux cas.
 * (Sur ARM 32 bits, un pointeur tient dans un uint32_t.)
 */

#define DmaSet(dmaNum, src, dest, control) \
{                                          \
    port_DmaTransfer((uint32_t)(src), (uint32_t)(dest), (uint32_t)(control)); \
}

/* Remplissage : la valeur est passée explicitement à l'adaptateur. */
#define DMA_FILL(dmaNum, value, dest, size, bit)                                              \
{                                                                                             \
    vu##bit tmp = (vu##bit)(value);                                                           \
    port_DmaFillTransfer((uint32_t)(dest),                                                    \
                         (DMA_ENABLE | DMA_START_NOW | DMA_##bit##BIT | DMA_SRC_FIXED |      \
                          DMA_DEST_INC)                                                       \
                             << 16                                                            \
                         | ((size) / (bit / 8)),                                             \
                         (uint32_t)tmp);                                                      \
}

#define DmaFill16(dmaNum, value, dest, size) DMA_FILL(dmaNum, value, dest, size, 16)
#define DmaFill32(dmaNum, value, dest, size) DMA_FILL(dmaNum, value, dest, size, 32)

#define DMA_CLEAR(dmaNum, dest, size, bit)  \
{                                           \
    u32 _size = size;                       \
    DmaFill##bit(dmaNum, 0, dest, _size);   \
}

#define DmaClear16(dmaNum, dest, size) DMA_CLEAR(dmaNum, dest, size, 16)
#define DmaClear32(dmaNum, dest, size) DMA_CLEAR(dmaNum, dest, size, 32)

#define DMA_COPY(dmaNum, src, dest, size, bit)                                              \
    port_DmaTransfer((uint32_t)(src), (uint32_t)(dest),                                   \
                     (DMA_ENABLE | DMA_START_NOW | DMA_##bit##BIT | DMA_SRC_INC |          \
                      DMA_DEST_INC)                                                         \
                         << 16                                                               \
                     | ((size) / (bit / 8)))

#define DmaCopy16(dmaNum, src, dest, size) DMA_COPY(dmaNum, src, dest, size, 16)
#define DmaCopy32(dmaNum, src, dest, size) DMA_COPY(dmaNum, src, dest, size, 32)

#define DmaCopyLarge(dmaNum, src, dest, size, block, bit) \
{                                                         \
    const void *_src = src;                               \
    void *_dest = dest;                                   \
    u32 _size = size;                                     \
    while (1)                                             \
    {                                                     \
        DmaCopy##bit(dmaNum, _src, _dest, (block));       \
        _src += (block);                                  \
        _dest += (block);                                 \
        _size -= (block);                                 \
        if (_size <= (block))                             \
        {                                                 \
            DmaCopy##bit(dmaNum, _src, _dest, _size);     \
            break;                                        \
        }                                                 \
    }                                                     \
}

#define DmaCopyLarge16(dmaNum, src, dest, size, block) DmaCopyLarge(dmaNum, src, dest, size, block, 16)

#define DmaCopyLarge32(dmaNum, src, dest, size, block) DmaCopyLarge(dmaNum, src, dest, size, block, 32)

#define DmaFillLarge(dmaNum, value, dest, size, block, bit) \
{                                                           \
    void *_dest = dest;                                     \
    u32 _size = size;                                       \
    while (1)                                               \
    {                                                       \
        DmaFill##bit(dmaNum, value, _dest, (block));       \
        _dest += (block);                                   \
        _size -= (block);                                   \
        if (_size <= (block))                               \
        {                                                   \
            DmaFill##bit(dmaNum, value, _dest, _size);     \
            break;                                          \
        }                                                   \
    }                                                       \
}

#define DmaFillLarge16(dmaNum, value, dest, size, block) DmaFillLarge(dmaNum, value, dest, size, block, 16)

#define DmaFillLarge32(dmaNum, value, dest, size, block) DmaFillLarge(dmaNum, value, dest, size, block, 32)

#define DmaClearLarge(dmaNum, dest, size, block, bit) \
{                                                           \
    void *_dest = dest;                                     \
    u32 _size = size;                                       \
    while (1)                                               \
    {                                                       \
        DmaFill##bit(dmaNum, 0, _dest, (block));       \
        _dest += (block);                                   \
        _size -= (block);                                   \
        if (_size <= (block))                               \
        {                                                   \
            DmaFill##bit(dmaNum, 0, _dest, _size);     \
            break;                                          \
        }                                                   \
    }                                                       \
}

#define DmaClearLarge16(dmaNum, dest, size, block) DmaClearLarge(dmaNum, dest, size, block, 16)

#define DmaClearLarge32(dmaNum, dest, size, block) DmaClearLarge(dmaNum, dest, size, block, 32)

#define DmaCopyDefvars(dmaNum, src, dest, size, bit) \
{                                                    \
    const void *_src = src;                          \
    void *_dest = dest;                              \
    u32 _size = size;                                \
    DmaCopy##bit(dmaNum, _src, _dest, _size);        \
}

#define DmaCopy16Defvars(dmaNum, src, dest, size) DmaCopyDefvars(dmaNum, src, dest, size, 16)
#define DmaCopy32Defvars(dmaNum, src, dest, size) DmaCopyDefvars(dmaNum, src, dest, size, 32)

#define DmaFillDefvars(dmaNum, value, dest, size, bit) \
{                                                      \
    void *_dest = dest;                                \
    u32 _size = size;                                  \
    DmaFill##bit(dmaNum, value, _dest, _size);         \
}

#define DmaFill16Defvars(dmaNum, value, dest, size) DmaFillDefvars(dmaNum, value, dest, size, 16)
#define DmaFill32Defvars(dmaNum, value, dest, size) DmaFillDefvars(dmaNum, value, dest, size, 32)

#define DmaClearDefvars(dmaNum, dest, size, bit) \
{                                                \
    void *_dest = dest;                          \
    u32 _size = size;                            \
    DmaClear##bit(dmaNum, _dest, _size);         \
}

#define DmaClear16Defvars(dmaNum, dest, size) DmaClearDefvars(dmaNum, dest, size, 16)
#define DmaClear32Defvars(dmaNum, dest, size) DmaClearDefvars(dmaNum, dest, size, 32)

/* DmaStop : le port n'a pas de contrôleur DMA ; les registres DMA existent
 * dans gIoMem, on les manipule donc comme sur GBA (sans effet réel). */
#define DmaStop(dmaNum)                                         \
{                                                               \
    vu16 *dmaRegs = (vu16 *)REG_ADDR_DMA##dmaNum;               \
    dmaRegs[5] &= ~(DMA_START_MASK | DMA_DREQ_ON | DMA_REPEAT); \
    dmaRegs[5] &= ~DMA_ENABLE;                                  \
    dmaRegs[5];                                                 \
}

#define IntrEnable(flags)                                       \
{                                                               \
    u16 imeTemp;                                                \
                                                                \
    imeTemp = REG_IME;                                          \
    REG_IME = 0;                                                \
    REG_IE |= flags;                                            \
    REG_IME = imeTemp;                                          \
}                                                               \

#endif // GUARD_GBA_MACRO_H
