/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Interface between the game (decompiled GBA code) and the host platform
 * (3DS or DS).
 *
 * The game does not know it runs on a 3DS: it reads REG_KEYINPUT,
 * waits for VBlankIntrWait(), writes into the simulated GBA memory. This header
 * defines what the platform must provide.
 *
 * The separation is strict:
 *   - platform/common/port/  : portable layer (GBA memory, DMA, BIOS,
 *                              frame sync) — shared by 3DS and DS ;
 *   - platform/3ds/source/   : 3DS implementation of this interface ;
 *   - platform/ds/source/    : DS implementation.
 *
 * ORDER OF A FRAME: everything happens in Port_FrameHook(), called by
 * the game loop (AgbMain) at the end of each frame:
 *
 *   1. Platform_PresentFrame()          — rasterization + display
 *   2. Platform_IncrementFrameCounter() — releases the game's VBlankIntrWait()
 *   3. Platform_PumpServices()          — 3DS VBlank, inputs, APT
 *   4. Port_IntrMain_BeginFrame/CallVBlank/CallVCount — simulated GBA
 *      interrupts for the next frame
 * Then normal return into the game loop. See game_loop.c.
 */

#ifndef PINBALL_PORT_PLATFORM_H
#define PINBALL_PORT_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

/* --- Game loop -------------------------------------------------------- */

/* Port_FrameHook — called by the game loop (AgbMain) at the end of
 * each frame, after the game has written its display registers.
 * This is the ONLY point where the platform works between two frames:
 * it presents the image, advances the clock, reads the inputs and simulates
 * the GBA interrupts, then normally returns into the game.
 *
 * Implementation: platform/common/port/game_loop.c.
 *
 * This prototype is visible to the game code thanks to the wrapper
 * platform/common/port/include/gba/gba.h, included by every .c via
 * global.h. */
void Port_FrameHook(void);

/* Runs the game until it asks to exit.
 *
 * The game loop (AgbMain) is infinite and bounded by
 * Port_FrameHook(), which executes the platform work at each
 * iteration. This call therefore enters AgbMain() only once and
 * returns only on exit request (HOME menu), via longjmp — see
 * game_loop.c.
 *
 * Implementation: platform/common/port/game_loop.c
 */
void Platform_RunGameFrame(void);

/* --- Life cycle ------------------------------------------------------- */

/* Initializes the platform: GBA memory, input reading, PPU.
 * To call once, before starting the game. */
void Platform_Init(void);

/* Releases the resources. */
void Platform_Shutdown(void);

/* Synchronizes the frame and reads the inputs. Called by Port_FrameHook()
 * at the end of each game frame:
 *   1. gspWaitForVBlank()  — synchronization with the screen, unless the
 *      game already waited for this frame via VBlankIntrWait() (one
 *      VBlank block per frame — never both) ;
 *   2. hidScanInput() + Platform_UpdateInput() — buttons for the next
 *      frame ;
 *   3. aptMainLoop()       — system events (HOME menu, sleep).
 *
 * Returns 0 when the application must terminate: Port_FrameHook()
 * then performs a longjmp to Platform_RunGameFrame(), which returns to
 * main(). */
int Platform_PumpServices(void);

/* --- Presentation ----------------------------------------------------- */

/* Rasterizes the current image and displays it.
 *
 * The game has already written its display registers (REG_DISPCNT,
 * REG_BG0CNT..., REG_BG*HOFS/VOFS) into the simulated GBA memory before
 * Port_FrameHook(). This function:
 *   1. asks the software PPU to render the top strip of the board ;
 *   2. asks the software PPU to render the bottom strip ;
 *   3. presents the two strips on the two screens.
 *
 * 3DS implementation: platform/3ds/source/presenter_3ds.c
 */
/* Pacer (P3): returns 0 if the current tick is a skipped tick —
 * Port_FrameHook then skips presentation + counter. See frame_pacer.c */
int Platform_ShouldPresentFrame(void);

void Platform_PresentFrame(void);

/* --- Clock ------------------------------------------------------------ */

/* Advances the platform frame counter. This is what releases the
 * game's VBlankIntrWait() waits. */
void Platform_IncrementFrameCounter(void);

/* --- Inputs ----------------------------------------------------------- */

/* Updates the button state (the game's KEYINPUT functions then read
 * in the simulated GBA memory).
 *
 * The game expects an ACTIVE-LOW convention: 0x03FF = no button
 * pressed (identical to the GBA). */
void Platform_UpdateInput(void);

/* --- Gyroscope (optional) --------------------------------------------- */

/* The port can convert the 3DS gyroscope into the game's tilt axes
 * (PINBALL_INPUT_TILT_LEFT / RIGHT / UP). Disabled by default. */
void Platform_SetGyroEnabled(int enabled);
int Platform_IsGyroEnabled(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_PLATFORM_H */
