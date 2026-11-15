/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * lang_select.h — pre-game language selection screen.
 */
#ifndef PORT_LANG_SELECT_H
#define PORT_LANG_SELECT_H

/* Runs the selection screen (blocking, self-contained citro2d) and returns
 * the chosen pack index (LANG_* of port/lang_data.h).
 * `initial` = starting cursor (system language). */
int LangSelect_Run(int initial);

#endif /* PORT_LANG_SELECT_H */
