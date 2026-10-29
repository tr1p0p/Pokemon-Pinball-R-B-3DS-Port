/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SURCOUCHE GÉNÉRÉE — ne pas modifier à la main.
 * Source : Refs/pokepinballrs/include/gba/gba_c_defines.h
 * Régénérer : python3 platform/tools/gen_port_overlays.py
 *
 * Différences par rapport au décomp :
 *  - EWRAM_DATA / IWRAM_DATA ne produisent plus de section dédiée : le
 *    port n'a pas de script de liaison GBA, les variables restent dans
 *    le .bss classique (l'adaptateur mémoire les rend accessibles).
 *  - SOUND_INFO_PTR / INTR_CHECK / INTR_VECTOR sont des adresses IWRAM
 *    GBA. En port natif, l'interruption est gérée par la plateforme ;
 *    on pointe donc vers des emplacements réels de la mémoire I/O.
 */

#ifndef GUARD_GBA_C_DEFINES
#define GUARD_GBA_C_DEFINES

#ifndef __ASSEMBLER__ /* data .s : pas de C inline (2026-10-30) */
#include <stddef.h>
#include "port/gba_mem.h"
#endif

/* Sections de données.
 *
 * Le port NE conserve PAS de sections dédiées EWRAM_DATA / IWRAM_DATA.
 * En effet, le port n'a pas de script de liaison GBA : les variables
 * restent dans le .bss classique, et l'adaptateur mémoire (gba_mem.c)
 * les rend accessibles par leur symbole C.
 *
 * Une tentative de section commune "ewram_data" a été faite pour
 * résoudre un problème de fusion de déclarations (voir §Problème
 * ci-dessous), mais GCC refuse la syntaxe multi-sections avec un
 * attribut "used" :
 *
 *   error: wrong number of arguments specified for 'section' attribute
 *
 * La solution retenue est donc la plus simple : des no-ops. Le problème
 * de fusion const/non-const est resolu DANS LE CODE DU JEU, par un patch
 * explicite (voir platform/common/port/patches.json, entrée
 * src/main_board_to_be_split.c) : on retire `const` de la déclaration.
 * C'est mieux, car le buffer est réellement modifié via DmaCopy16.
 *
 * Ces deux macros restent définies parce que le code du jeu les utilise
 * partout : les rendre no-ops suffit à ce qu'il compile tel quel. */
#define IWRAM_DATA
#define EWRAM_DATA

#define ALIGNED(n) __attribute__((aligned(n)))

/* Zone de l'IWRAM GBA (0x03007FF0..0x03007FFF) : le port y réserve
 * l'équivalent du vecteur d'interruption et du contrôle d'interruption,
 * pour que le code décompilé reste compilable tel quel. */
#define SOUND_INFO_PTR (*(struct SoundInfo **)port_IwramPtr(0x7FF0))
#define INTR_CHECK (*(u16 *)port_IwramPtr(0x7FF8))
#define INTR_VECTOR (*(void **)port_IwramPtr(0x7FFC))

#endif
