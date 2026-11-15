/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA headers overlay for the native port.
 *
 * This file replaces include/gba/gba.h from the decomp (via the -I
 * order of the build). It keeps the same includes, but provides the
 * "port" versions of io_reg.h, macro.h and gba_c_defines.h, which
 * redirect:
 *   - the REG_* registers to the software I/O memory (gIoMem);
 *   - the EWRAM_DATA / IWRAM_DATA sections to the regular .bss;
 *   - the DMA macros to the software adapter.
 */

#ifndef PINBALL_PORT_GBA_GBA_H
#define PINBALL_PORT_GBA_GBA_H

#include "gba/gba_c_defines.h"
#include "gba/defines.h"
#include "gba/io_reg.h"
#include "gba/types.h"
#include "gba/multiboot.h"
#include "gba/syscall.h"
#include "gba/macro.h"
#include "gba/isagbprint.h"

/* Port_FrameHook — suspension point of the game loop.
 *
 * The decompiled game has an infinite loop (AgbMain). On the port, this
 * loop must hand control back to the platform between two frames, so
 * that the platform can rasterize and present the frame.
 *
 * Port_FrameHook() is inserted at the end of the game loop iteration
 * (patch see platform/common/port/patches.json). It is the ONLY exit
 * point, and it sits after the game has written all of its
 * display registers: presentation can therefore happen without
 * danger.
 *
 * Implementation: platform/common/port/game_loop.c
 *
 * This prototype is declared here because gba/gba.h is included by
 * every game file (via global.h): it is the safest hook point,
 * without touching the decomp headers.
 */
void Port_FrameHook(void);

/* PortOptionsPanel_Frame — lane R2 step 3: port options panel
 * built into the game's Options screen (FIXED screen in the 2-screen
 * canvas, R2 §1.2). Called at the top of the OPTIONS_STATE_MAIN case of
 * Options_HandleInput() (patch platform/common/port/patches.json).
 * Returns 1 if the key was consumed by the panel (vanilla flow
 * short-circuited), 0 otherwise.
 *
 * Implementation: platform/3ds/source/options_panel_3ds.c
 */
int PortOptionsPanel_Frame(void);

/* Port_RumblePattern — lane R2 step 5: hook on PlayRumble() (patch
 * patches.json → src/gbplayer.c). Translates the GBP pattern into a brief
 * VISUAL shake (the 3DS has no rumble motor; table from pc/input.c).
 * No-op when the SECOUSSE (shake) option is OFF (default).
 *
 * Implementation: platform/3ds/source/presenter_3ds.c
 */
void Port_RumblePattern(int pattern);

#endif /* PINBALL_PORT_GBA_GBA_H */
