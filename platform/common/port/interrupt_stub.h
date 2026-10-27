/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stub des interruptions GBA (voir interrupt_stub.c pour le detail).
 */

#ifndef PINBALL_PORT_INTERRUPT_STUB_H
#define PINBALL_PORT_INTERRUPT_STUB_H

#include <stdint.h>

/*
 * Taille du tableau IntrMain.
 *
 * AgbMain() copie sizeof(IntrMain_Buffer) = 0x800 octets depuis IntrMain
 * vers le vecteur d'interruption IWRAM. Le stub doit donc etre au moins
 * aussi grand que la destination, sinon la copie lit hors du symbole.
 */
#define INTR_MAIN_STUB_SIZE 0x800

/* Drapeau arme a chaque VBlank simule (equivalent de INTR_CHECK). */
extern volatile uint16_t gPortVBlankFlag;

/*
 * Masque des registres de la surcouche gba/io_reg.h.
 *
 * Le port redirige REG_ADDR_* vers gIoMem, donc ces constantes sont
 * reprises telles quelles pour ecrire dans la memoire I/O simulee.
 */
#define PORT_IO_DISPSTAT 0x004
#define PORT_IO_VCOUNT  0x006

#define PORT_DISPSTAT_HBLANK      0x0002
#define PORT_DISPSTAT_VBLANK      0x0001
#define PORT_DISPSTAT_VCOUNT      0x0004

/* Reinitialise le stub (appele au demarrage de la plateforme). */
void Port_IntrMain_Reset(void);

/*
 * Prepare la memoire I/O simulee pour une nouvelle frame.
 *
 * Deux choses sont faites ici, qui sur GBA etaient faites par le
 * hardware :
 *
 * 1. REG_DISPSTAT recoit le bit HBLANK. C'est INDISPENSABLE :
 *    VCountIntr() (src/main.c) commence par
 *        while (!(REG_DISPSTAT & DISPSTAT_HBLANK));
 *    Sans ce bit positionne, cette boucle ne termine jamais et le jeu
 *    se bloque des le premier VCOUNT.
 *
 * 2. REG_VCOUNT est place sur une valeur de la zone VBlank (>= 160),
 *    c'est-a-dire la position ou le jeu peut lire VCOUNT pour savoir
 *    qu'il est en VBlank. Sur GBA, VCOUNT vaut 160..227 pendant le
 *    VBlank. Le jeu l'utilise surtout via m4a.c
 *    (`while (*(vu8 *)REG_ADDR_VCOUNT == 159)`).
 */
void Port_IntrMain_BeginFrame(void);

/* Appelle gIntrTable[2] (VBlankIntr du jeu). */
void Port_IntrMain_CallVBlank(void);

/* Appelle gIntrTable[4] (VCountIntr du jeu). */
void Port_IntrMain_CallVCount(void);

#endif /* PINBALL_PORT_INTERRUPT_STUB_H */
