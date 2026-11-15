/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Game/platform boundary — interface.
 *
 * See game_loop.c for the full description of the mechanism.
 */

#ifndef PINBALL_PORT_GAME_LOOP_H
#define PINBALL_PORT_GAME_LOOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Port_FrameHook — called by the game loop (AgbMain), at the end
 * of each frame, after the game has written its registers.
 *
 * Runs the platform work (presentation, clock, inputs,
 * simulated GBA interrupts) THEN returns normally into the game:
 * no stack suspension.
 *
 * Declared here so the port does not have to include platform.h (which
 * would depend on the runtime) from the game code.
 */
void Port_FrameHook(void);

/* Has the game already started? */
int Port_GameLoop_HasStarted(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_GAME_LOOP_H */
