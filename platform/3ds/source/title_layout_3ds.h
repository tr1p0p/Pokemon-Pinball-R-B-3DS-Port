/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * title_layout_3ds.h — lane R3a livrable 1 : rangée EXIT du menu titre.
 *
 * Le jeu (patches.json → src/titlescreen.c, gate PORT_R3_TITLE_EXIT)
 * appelle deux hooks :
 *   - Port_TitleExitInput() : A/START pressé sur la rangée EXIT ;
 *   - Port_TitleExitDraw()  : pendant que la boîte du menu est ouverte.
 *
 * Ces hooks tournent pendant la logique du jeu, HORS de la frame C3D :
 * ils ne touchent donc jamais C2D/citro2d, ils posent seulement l'état
 * {visible, y} que presenter_3ds.c consomme (Port_TitleExitTake).
 */
#ifndef TITLE_LAYOUT_3DS_H
#define TITLE_LAYOUT_3DS_H

/* A/START sur la rangée EXIT (touche déjà consommée par le jeu). */
void Port_TitleExitInput(void);

/* Pose l'état de dessin {visible, y} — appelé par RenderTitleMenu*. */
void Port_TitleExitDraw(void);

/* Présentateur : lecture + acquittance. Renvoie 1 et écrit *y si le mot
 * EXIT doit être dessiné cette frame. */
int Port_TitleExitTake(int *y);

/* Lane R7 : 1 si une sortie propre a été demandée (aucun écrit SRAM ici). */
int Port_TitleExitRequested(void);

#endif /* TITLE_LAYOUT_3DS_H */
