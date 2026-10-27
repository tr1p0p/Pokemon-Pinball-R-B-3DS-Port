/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Frontière jeu/plateforme — interface.
 *
 * Voir game_loop.c pour la description complète du mécanisme.
 */

#ifndef PINBALL_PORT_GAME_LOOP_H
#define PINBALL_PORT_GAME_LOOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Port_FrameHook — appelée par la boucle du jeu (AgbMain), à la fin
 * de chaque frame, après que le jeu a écrit ses registres.
 *
 * Exécute le travail de plateforme (présentation, horloge, entrées,
 * interruptions GBA simulées) PUIS retourne normalement dans le jeu :
 * aucune suspension de pile.
 *
 * Déclarée ici pour que le port n'ait pas à inclure platform.h (qui
 *dependrait du runtime) depuis le code du jeu.
 */
void Port_FrameHook(void);

/* Le jeu a-t-il déjà démarré ? */
int Port_GameLoop_HasStarted(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_GAME_LOOP_H */
