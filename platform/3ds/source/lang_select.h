/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * lang_select.h — écran de sélection de langue pré-jeu.
 */
#ifndef PORT_LANG_SELECT_H
#define PORT_LANG_SELECT_H

/* Boucle l'écran de sélection (bloquante, citro2d autonome) et renvoie
 * l'index de pack choisi (LANG_* de port/lang_data.h).
 * `initial` = curseur de départ (langue système). */
int LangSelect_Run(int initial);

#endif /* PORT_LANG_SELECT_H */
