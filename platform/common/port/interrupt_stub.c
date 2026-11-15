/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stub of the GBA interrupt dispatcher (IntrMain).
 *
 * ON GBA
 * ------
 * src/crt0.s provides IntrMain, an ARM handler that:
 *   - reads REG_IE / REG_IF,
 *   - finds the highest-priority interrupt bit,
 *   - clears the flag in REG_IF,
 *   - calls gIntrTable[slot] via a Thumb branch.
 *
 * AgbMain() then does:
 *   DmaCopy32(3, IntrMain, IntrMain_Buffer, sizeof(IntrMain_Buffer));
 *   INTR_VECTOR = IntrMain_Buffer;
 * which copies the handler into the interrupt vector at 0x03007FFC.
 *
 * ON 3DS / DS
 * -----------
 * There is no GBA interrupt: the VBlank is simulated by
 * port_WaitForNextFrame() (platform/common/port/frame_sync.h), which waits
 * for the platform's frame counter to advance.
 *
 * Consequences:
 *   - REG_IE / REG_IF / REG_IME have no effect: the game's writes
 *     (EnableVBlankInterrupts, DisableVBlankInterrupts) remain without
 *     side effects, which is correct;
 *   - the handlers in the gIntrTable table (VBlankIntr, VCountIntr,
 *     SerialIntr, Timer3Intr) are never called by the hardware.
 *
 * The game needs two of them:
 *   - VBlankIntr   : calls m4aSoundVSync() and sets INTR_CHECK.
 *     Without it, INTR_CHECK would never be armed — but INTR_CHECK is
 *     only read by src/link.c (link cable), inactive in solo mode;
 *   - VCountIntr   : handles the shop panel and arms
 *     REG_DISPSTAT for VCOUNT synchronization.
 *
 * So we call them DIRECTLY at the right moment of the cycle, from the
 * port layer:
 *   - VBlankIntr  : immediately after port_WaitForNextFrame() returns
 *     control, i.e. just after the simulated VBlank;
 *   - VCountIntr  : it waits `while (!(REG_DISPSTAT & DISPSTAT_HBLANK))`,
 *     a position wait within the GBA frame. On the port we neutralize
 *     this wait and call it once per frame.
 *
 * The gIntrTable array itself remains the game's one (data/rom_2.s provides
 * gIntrTableTemplate, copied into gIntrTable by InitIntrHandlers).
 *
 * INTR_MAIN_STUB_SIZE
 * -------------------
 * AgbMain() copies sizeof(IntrMain_Buffer) = 0x800 bytes from IntrMain.
 * So the array must be at least that big, otherwise the copy
 * reads past the symbol (the stub must therefore be correctly sized).
 * We fill it with zeros: the content is never executed.
 */

#include "port/gba_mem.h"
#include "port/interrupt_stub.h"

#include <string.h>

/* Game's interrupt table (main.h). Filled by InitIntrHandlers(). */
typedef void (*IntrFunc)(void);
extern IntrFunc gIntrTable[14];

/* Table of 0x800 words, like IntrMain_Buffer. */
uint32_t IntrMain[INTR_MAIN_STUB_SIZE / sizeof(uint32_t)];

/* Flag armed by the VBlank handler (equivalent of INTR_CHECK). */
volatile uint16_t gPortVBlankFlag;

void Port_IntrMain_Reset(void)
{
    memset(IntrMain, 0, sizeof(IntrMain));
    gPortVBlankFlag = 0;
}

/*
 * Puts the port into the VBlank phase of the simulated frame.
 *
 * REG_DISPSTAT: HBLANK bit set (VCountIntr loops on it) and
 * VBLANK bit set (tells the game we are in VBlank).
 *
 * REG_VCOUNT: 160 is the start of VBlank on GBA (the frame counts 228
 * lines, the last 68 of them in VBlank). The game uses it to
 * wait for the end of the VBlank.
 */
void Port_IntrMain_BeginFrame(void)
{
    uint16_t *dispstat = &((uint16_t*)gIoMem)[PORT_IO_DISPSTAT >> 1];
    uint16_t *vcount = &((uint16_t*)gIoMem)[PORT_IO_VCOUNT >> 1];

    *dispstat |= (uint16_t)(PORT_DISPSTAT_HBLANK | PORT_DISPSTAT_VBLANK);
    *vcount = 160;
}

/*
 * Calls the game's VBlank handler (gIntrTable[2]).
 *
 * gIntrTable is an EWRAM array of 14 IntrFunc, filled by
 * InitIntrHandlers() from gIntrTableTemplate (data/rom_2.s):
 *   [0] SerialIntr  [1] Timer3Intr  [2] VBlankIntr  [3] IntrDummy
 *   [4] VCountIntr  [5..13] IntrDummy
 *
 * The port calls VBlankIntr() and VCountIntr() directly rather than going
 * through gIntrTable: the game can thus replace these handlers
 * (SetVBlankIntrFunc) and the port keeps following them.
 */
void Port_IntrMain_CallVBlank(void)
{
    void (*handler)(void);
    gPortVBlankFlag = 1;
    handler = gIntrTable[2];
    if (handler != 0) {
        handler();
    }
}

void Port_IntrMain_CallVCount(void)
{
    void (*handler)(void);
    handler = gIntrTable[4];
    if (handler != 0) {
        handler();
    }
}
