/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Erreurs fatales : la couche port n'a pas d'affichage de debug propre, on
 * centralise donc ici l'abandon du jeu. Chaque plateforme fournit son
 * propre portage via port_SetFatalHandler.
 */

#ifndef PINBALL_PORT_FATAL_H
#define PINBALL_PORT_FATAL_H

#ifdef __cplusplus
extern "C" {
#endif

/* Appelée par la couche port lors d'une erreur irrécupérable
 * (adresse mémoire GBA invalide, assertion, ...). N'est jamais censée
 * revenir. */
void port_FatalError(const char* message);

/* La plateforme installe son propre gestionnaire (affichage à l'écran,
 * journalisation, etc.). Par défaut, le message est écrit sur stderr et
 * le programme s'arrête. */
typedef void (*PortFatalHandler)(const char* message);
void port_SetFatalHandler(PortFatalHandler handler);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_FATAL_H */
