/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Modèle mémoire GBA : les adresses matérielles GBA (VRAM, PLTT, OAM, EWRAM,
 * IWRAM) sont résolues vers des allocations C.
 */

#ifndef PINBALL_PORT_GBA_MEM_H
#define PINBALL_PORT_GBA_MEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Zones matérielles GBA, aux tailles du vrai hardware.
 * gIoMem est un tableau de uint32_t pour garantir l'alignement des accès
 * 32 bits ; les autres zones sont alignées par le compilateur. */
extern uint32_t gIoMem[0x100];  /* 0x04000000 - 0x040003FF */
extern uint8_t gEwram[0x40000];     /* 0x02000000 - 0x0203FFFF (256 Ko) */
extern uint8_t gIwram[0x8000];      /* 0x03000000 - 0x03007FFF (32 Ko)  */
extern uint16_t gBgPltt[256];       /* 0x05000000 - 0x050001FF           */
extern uint16_t gObjPltt[256];      /* 0x05000200 - 0x050003FF           */
extern uint8_t gVram[0x18000];      /* 0x06000000 - 0x06017FFF (96 Ko)  */
extern uint16_t gOamMem[0x200];     /* 0x07000000 - 0x070003FF (128 obj) */

/* Résolution d'une adresse GBA vers un pointeur natif.
 * Renvoie NULL si l'adresse n'est pas mappable. */
uint8_t* gba_TryMemPtr(uint32_t addr);

/* Variante abortante : quitte le jeu sur une adresse invalide. */
uint8_t* gba_MemPtr(uint32_t addr);

void gba_MemClear(uint32_t addr, uint32_t size);
void gba_MemCopy(uint32_t dest_addr, const void* src, uint32_t size);

/* Lecture/écriture register I/O (16/32 bits). */
uint16_t gba_ReadReg16(uint16_t offset);
void gba_WriteReg16(uint16_t offset, uint16_t value);
uint32_t gba_ReadReg32(uint16_t offset);
void gba_WriteReg32(uint16_t offset, uint32_t value);

/* Résolution d'une source DMA : la source peut être un pointeur C natif
 * (tableau, tampon EWRAM/IWRAM) ou une adresse GBA. */
const void* gba_ResolveCopySrc(const void* src, uint32_t size);

/* Résolution d'une destination de copie : symétrique de la source —
 * adresse GBA → stockage simulé, pointeur C natif (gOamBuffer, ...) →
 * tel quel. SANS ça, tout DMA vers un symbole du jeu était ignoré
 * silencieusement (audit D1 : sprites/BG cassés). NULL = rien à écrire.
 * size = octets à écrire : une écriture plus grande que la zone routée
 * (ex. DmaFill VRAM complet 0x18000 depuis 0x06000000 — FadeOutScreen)
 * n'est JAMAIS routée (sinon memset hors-zone = smash BSS : store pool
 * /ombre) : elle part en gVram display, le store game reste intact. */
uint8_t* gba_ResolveCopyDest(uint32_t addr, uint32_t size);

/* Accès à l'IWRAM GBA (0x03000000-0x03007FFF) par offset interne
 * (0x0000-0x7FFF). Utilisé par SOUND_INFO_PTR / INTR_CHECK /
 * INTR_VECTOR, qui pointent dans les 16 derniers octets de l'IWRAM. */
static inline void* port_IwramPtr(uint16_t offset) {
    return &gIwram[offset];
}

/* Accesseurs "lvalue" vers la mémoire I/O logicielle. Les macros REG_*
 * du décomp doivent rester assignables (REG_DISPCNT = ...), on renvoie donc
 * des références vers le stockage réel.
 *
 * static inline : ces accesseurs sont utilisés dans la boucle principale
 * (plusieurs centaines de fois par frame), la copie de pointeur doit
 * être compilée en un simple déplacement d'adresse. */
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
