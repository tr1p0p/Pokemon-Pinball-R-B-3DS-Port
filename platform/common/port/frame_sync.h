/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Frame synchronization.
 *
 * HOW IT WORKS
 * ------------
 * The decompiled game paces its frames on the GBA's VBLANK
 * interrupt. The call site is DefaultMainCallback() (src/main.c):
 *
 *     void DefaultMainCallback(void) {
 *         if (REG_DISPSTAT & DISPSTAT_VBLANK_INTR) {
 *             VBlankIntrWait();      // <- waits for end of frame
 *             DmaCopy32(3, gOamBuffer, OAM, OAM_SIZE);
 *             REG_DISPCNT = ...;     // <- writes the display registers
 *             ...
 *             m4aSoundMain();
 *         }
 *     }
 *
 * On the port, VBlankIntrWait() is reimplemented in C
 * (platform/common/port/gba_bios.c). So IT is the
 * temporal synchronization point, and Port_FrameHook() (a patch on
 * AgbMain) is the game's suspension point.
 *
 * REAL ORDER IN THE LOOP
 * ----------------------
 * One iteration of the game loop breaks down like this:
 *
 *   1. ReadKeys()
 *   2. gMainFuncs[gMain.mainState]()   ->  DefaultMainCallback()
 *        -> VBlankIntrWait()           :  waits ~16.7 ms
 *        -> writes the display registers (VRAM/OAM already copied)
 *   3. MainLoopIter()
 *   4. Port_FrameHook()                :  platform work
 *                                          (presentation, clock,
 *                                          inputs, GBA interrupts),
 *                                          then normal return into the
 *                                          game loop
 *
 *   PLATFORM (run INSIDE Port_FrameHook)      GAME
 *   -----------------------------------       ----
 *                                        ReadKeys()
 *                                        gMainFuncs[]()
 *                                          VBlankIntrWait()  [waits]
 *                                        writes registers
 *                                        Port_FrameHook()
 *                                          Platform_PresentFrame()
 *                                          Platform_IncrementFrameCounter()
 *                                          Platform_PumpServices()
 *                                            [3DS VBlank + inputs + APT]
 *                                          Port_IntrMain_BeginFrame()
 *                                          Port_IntrMain_CallVBlank()
 *                                          Port_IntrMain_CallVCount()
 *                                        (return into the loop)
 *
 * SCOPE OF THE PRESENTATION
 * -------------------------
 * The presentation happens in Port_FrameHook() — or, more exactly,
 * just after the game has handed back control. At that moment, the game has WRITTEN
 * all its display registers for the current frame: the image
 * presented is therefore indeed the one of the frame in progress.
 *
 * VBlankIntrWait() is therefore NOT a rendez-vous with the platform:
 * it is a simple 16.7 ms (60 Hz) temporal wait. This is
 * essential, otherwise the simulation would run as fast as the
 * machine allows and the game would be unplayable (the billiard
 * physics depend on time).
 *
 * NO STRUCTURAL MODIFICATION OF THE GAME CODE is necessary:
 * only one line is added (Port_FrameHook), and the rest is a
 * reimplementation of the hardware layer.
 */

#ifndef PINBALL_PORT_FRAME_SYNC_H
#define PINBALL_PORT_FRAME_SYNC_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* Platform frame counter.
 *
 * Incremented once per presented frame. It is the game clock:
 * VBlankIntrWait() waits for this counter to change.
 *
 * Volatile: the counter is written by the platform and read by the game
 * (therefore by code compiled in another translation unit, and
 * potentially by a different core on N3DS). */
extern volatile uint32_t gPortFrameCounter;

/* Target duration of a GBA frame, in nanoseconds.
 *
 * The GBA runs at 16.78 MHz and a frame counts 280 896 cycles, i.e.
 * 16.742 ms (59.73 Hz). We aim for 60 Hz: 16 666 667 ns. */
#define PORT_FRAME_PERIOD_NS 16666667u

/* Waits for the next frame. Implemented by the platform.
 *
 * MUST be callable from the game (therefore must never
 * longjmp/suspend the game's stack).
 *
 * MUST block for about 16.7 ms: it is the simulation clock. */
uint32_t port_WaitForNextFrame(void);

/* Short active wait: used for catch-up re-runs (when the
 * simulation is behind, we do not want to hand control back to the system
 * immediately). */
void port_DelayFrame(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_FRAME_SYNC_H */
