/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Point d'entrée 3DS.
 *
 * Rôle : initialiser la plateforme, puis lancer le jeu. La boucle
 * principale du jeu (AgbMain) est infinie : chaque itération passe par
 * Port_FrameHook(), qui fait tout le travail de plateforme — présentation,
 * horloge, entrées, interruptions GBA simulées (cf. game_loop.c).
 *
 * POURQUOI UN SEUL APPEL
 * ----------------------
 * AgbMain() (code décompilé) a une boucle infinie bornée par
 * Port_FrameHook(), inséré en fin d'itération (patch dans
 * platform/common/port/patches.json). Ce point est atteint APRÈS que le
 * jeu a écrit ses registres d'affichage : c'est donc le bon moment pour
 * présenter l'image — et c'est Port_FrameHook() qui le fait, sous la
 * pile du jeu. main() ne reprend la main que sur demande de sortie
 * (menu HOME), par longjmp depuis Port_FrameHook().
 *
 * VBlankIntrWait() est une ATTENTE TEMPORELLE (gspWaitForVBlank côté
 * 3DS), pas un rendez-vous avec la présentation. Voir
 * platform/common/port/frame_sync.h pour le raisonnement.
 *
 * ORDRE D'UNE FRAME (tout dans Port_FrameHook, fin de frame de jeu)
 *   1. Platform_PresentFrame()     — rasterisation du PPU + affichage
 *   2. Platform_IncrementFrameCounter() — avance l'horloge du jeu
 *   3. Platform_PumpServices()     — VBlank 3DS + touches + APT
 *   4. Port_IntrMain_*             — interruptions GBA de la frame
 *                                     suivante (BeginFrame/VBlank/VCount)
 */

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>

#include "port/platform.h"
#include "port/frame_sync.h"

/* gPortFrameCounter (l'horloge du jeu) est défini dans platform_3ds.c,
 * qui gère aussi l'attente VBlankIntrWait() et les services APT. */

/* --- Initialisation --------------------------------------------------- */
static void initSystem(void) {
    /* gfxInitDefault() initialise à la fois le service GSP (affichage) et
     * la console. L'ordre importe : les bibliothèques doivent être
     * initialisées AVANT toute allocation de ressource (cf. PRATIQUES.md,
     * règle P2). */
    gfxInitDefault();

    /* Service APT : indispensable pour que le jeu puisse être mis en
     * veille et que le menu HOME fonctionne. aptMainLoop() renvoie faux
     * quand l'application doit se terminer. */
    aptInit();

    /* Le tactile n'est PAS utilisé (décision D9 : le jeu se joue avec
     * deux touches, et le tactile de l'écran bas est réservé au
     * comportement "par défaut" de la 3DS). On n'initialise donc pas le
     * service de toucher, et on n'active pas non plus l'accéléromètre
     * ni le gyroscope : le gyroscope est une option (Axe 6) que le
     * joueur active explicitement. */
}

/* --- Boucle principale ------------------------------------------------ */
static void mainLoop(void) {
    /* Un SEUL appel : AgbMain() démarre la boucle infinie du jeu.
     * Chaque itération de SA boucle passe par Port_FrameHook()
     * (platform/common/port/game_loop.c) qui présente l'image,
     * synchronise l'horloge, lit les entrées et simule les
     * interruptions GBA — sous la pile du jeu, donc sans suspension
     * ni restauration de contexte (l'ancien relais setjmp/longjmp
     * écrasait la pile du jeu et plantait en PC=0 — voir game_loop.c).
     *
     * Ce appel ne retourne que sur demande de sortie (menu HOME),
     * par longjmp depuis Port_FrameHook. */
    Platform_RunGameFrame();
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    initSystem();
    Platform_Init();

    mainLoop();

    Platform_Shutdown();
    gfxExit();
    return 0;
}
