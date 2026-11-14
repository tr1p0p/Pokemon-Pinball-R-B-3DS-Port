/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * title_layout_3ds.c — lane R3a livrable 1 : rangée EXIT du menu titre.
 *
 * Mécanisme modèle : JVPPBPort Refs/jvppbport/JVPPBPort/src/titlescreen.c
 * L51-80 (NO_SAVE/SAVED_LAST_ITEM, MENU_EXIT_CHOSEN, MenuPos,
 * DrawExitItem). Ici le jeu fait déjà tout le côté GBA (curseur, bornes,
 * flippers sur TITLE_EXIT_Y) ; il ne manque que ces deux hooks port :
 *
 *   - Port_TitleExitInput() : la touche est consommée par le jeu, on ne
 *     fait QUE poser l'état + loguer. AUCUN écrit SRAM : la sortie propre
 *     (snapshot-save + .tmp/rename) appartient à la lane R7, qui lira
 *     Port_TitleExitRequested() ;
 *   - Port_TitleExitDraw()  : s'exécute pendant la logique du jeu, hors
 *     de la frame C3D → pas de C2D/citro2d ici, seulement {visible, y}.
 *     Le dessin réel (police system citro2d, motif fpsDraw) vit dans
 *     presenter_3ds.c, écran haut.
 */

#include <stdio.h>

#include "global.h"
#include "titlescreen.h" /* struct TitlescreenStruct */

#include "title_layout_3ds.h"

/* Ligne du mot EXIT — même valeur que TITLE_EXIT_Y des inserts R3a
 * (patches.json → src/titlescreen.c ; TITLE_EXIT_LINES 176 du layout PC,
 * Refs/jvppbport/JVPPBPort/src/layouts.c L157). */
#define TITLE_EXIT_Y 176

extern struct TitlescreenStruct gTitlescreen;

static int sExitVisible;    /* 1 = dessiner le mot cette frame */
static int sExitY;          /* ligne canvas du mot */
static int sExitRequested;  /* sortie propre demandée (consommée par R7) */

void Port_TitleExitInput(void)
{
    sExitRequested = 1;
    printf("R3a: title EXIT chosen (state set, clean quit = lane R7)\n");
}

void Port_TitleExitDraw(void)
{
    /* menuVisible = la boîte du menu est ouverte (JVPPBPort DrawExitItem
     * L70 : le mot suit la boîte, pas les sous-états de transition). */
    sExitVisible = gTitlescreen.menuVisible ? 1 : 0;
    sExitY = TITLE_EXIT_Y;
}

int Port_TitleExitTake(int *y)
{
    int visible = sExitVisible;

    /* Acquitte : le jeu repose l'état à chaque frame où la boîte est
     * ouverte, un état périmé ne survit donc pas à la fermeture. */
    sExitVisible = 0;
    if (visible && y)
        *y = sExitY;
    return visible;
}

int Port_TitleExitRequested(void)
{
    return sExitRequested;
}
