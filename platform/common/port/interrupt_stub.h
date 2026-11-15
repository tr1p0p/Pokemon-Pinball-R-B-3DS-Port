/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA interrupt stub (see interrupt_stub.c for details).
 */

#ifndef PINBALL_PORT_INTERRUPT_STUB_H
#define PINBALL_PORT_INTERRUPT_STUB_H

#include <stdint.h>

/*
 * Size of the IntrMain array.
 *
 * AgbMain() copies sizeof(IntrMain_Buffer) = 0x800 bytes from IntrMain
 * to the IWRAM interrupt vector. The stub must therefore be at least
 * as large as the destination, otherwise the copy reads past the symbol.
 */
#define INTR_MAIN_STUB_SIZE 0x800

/* Flag armed at each simulated VBlank (equivalent of INTR_CHECK). */
extern volatile uint16_t gPortVBlankFlag;

/*
 * Mask of the registers of the gba/io_reg.h overlay.
 *
 * The port redirects REG_ADDR_* to gIoMem, so these constants are
 * taken as-is to write into the simulated I/O memory.
 */
#define PORT_IO_DISPSTAT 0x004
#define PORT_IO_VCOUNT  0x006

#define PORT_DISPSTAT_HBLANK      0x0002
#define PORT_DISPSTAT_VBLANK      0x0001
#define PORT_DISPSTAT_VCOUNT      0x0004

/* Resets the stub (called at platform startup). */
void Port_IntrMain_Reset(void);

/*
 * Prepares the simulated I/O memory for a new frame.
 *
 * Two things are done here, which on GBA were done by the
 * hardware:
 *
 * 1. REG_DISPSTAT receives the HBLANK bit. This is INDISPENSABLE:
 *    VCountIntr() (src/main.c) starts with
 *        while (!(REG_DISPSTAT & DISPSTAT_HBLANK));
 *    Without this bit set, that loop never terminates and the game
 *    blocks from the very first VCOUNT.
 *
 * 2. REG_VCOUNT is set to a value in the VBlank zone (>= 160),
 *    i.e. the position where the game can read VCOUNT to know
 *    it is in VBlank. On GBA, VCOUNT is 160..227 during the
 *    VBlank. The game uses it mostly via m4a.c
 *    (`while (*(vu8 *)REG_ADDR_VCOUNT == 159)`).
 */
void Port_IntrMain_BeginFrame(void);

/* Calls gIntrTable[2] (the game's VBlankIntr). */
void Port_IntrMain_CallVBlank(void);

/* Calls gIntrTable[4] (the game's VCountIntr). */
void Port_IntrMain_CallVCount(void);

#endif /* PINBALL_PORT_INTERRUPT_STUB_H */
