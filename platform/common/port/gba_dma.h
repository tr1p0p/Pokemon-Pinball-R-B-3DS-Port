/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Adaptateur DMA : le code décompilé utilise massivement
 * DmaCopy16/DmaCopy32 sur le canal 3 pour alimenter VRAM/PLTT/OAM.
 * Sur GBA, ces opérations sont des copies matériel ; ici, on les réalise
 * par memcpy vers les zones mémoire GBA résolues.
 */

#ifndef PINBALL_PORT_DMA_H
#define PINBALL_PORT_DMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Drapeaux DMA GBA — valeurs identiques à celles de
 * Refs/pokepinballrs/include/gba/io_reg.h (lignes 630-650), qui restent la
 * référence utilisée par le code décompilé. Voir gba_dma_flags.h pour le
 * détail et la raison de cette duplication contrôlée. */
#include "port/gba_dma_flags.h"

/* Copie DMA.
 *
 * `src` et `dest_addr` sont des ADRESSES GBA, pas des pointeurs C.
 *
 * Pourquoi ? Parce que le code décompilé écrit par exemple :
 *
 *     DmaCopy16(3, PLTT, gPaletteFadeBuffers[0], PLTT_SIZE);
 *
 * où PLTT est la constante 0x05000000 (l'adresse de la palette en
 * VRAM). Sur GBA, cela compile : 0x05000000 est un accès mémoire
 * direct. En port, la mémoire GBA est simulée dans des tableaux C, et
 * 0x05000000 n'est pas un pointeur valide.
 *
 * On prend donc les deux extrémités sous forme d'adresse entière
 * (uint32_t), et l'adaptateur les résout vers les tableaux.
 *
 * `dmaNum` est ignoré : le décomp n'utilise que le canal 3 pour la
 * vidéo, et 1/2 pour l'audio qui passe par un chemin séparé. */
void port_DmaTransfer(uint32_t src_addr, uint32_t dest_addr, uint32_t control);

/* Remplissage (mode fill : la source est une valeur scalaire). */
void port_DmaFillTransfer(uint32_t dest_addr, uint32_t control, uint32_t value);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_DMA_H */
