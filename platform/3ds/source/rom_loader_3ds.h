/* PLAYER lane: refill the zero-filled ROM stubs from the player's own GBA ROM.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ROM_LOADER_3DS_H
#define ROM_LOADER_3DS_H

/* 0 = stubs refilled, nonzero = refused (Port_RomLoaderError() says why). */
int Port_RomLoaderInit(void);

/* NULL on success, otherwise an actionable message for the bottom screen. */
const char *Port_RomLoaderError(void);

/* NULL, "mod detected: PLUS", "mod detected: DX" or "unknown patch accepted". */
const char *Port_RomLoaderNote(void);

#endif /* ROM_LOADER_3DS_H */
