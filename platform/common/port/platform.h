/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Interface entre le jeu (code décompilé GBA) et la plateforme hôte
 * (3DS ou DS).
 *
 * Le jeu ne sait pas qu'il tourne sur une 3DS : il lit REG_KEYINPUT,
 * attend VBlankIntrWait(), ecrit dans la mémoire GBA simulée. Ce header
 * définit ce que la plateforme doit fournir.
 *
 * La séparation est stricte :
 *   - platform/common/port/  : couche portable (mémoire GBA, DMA, BIOS,
 *                              frame sync) — partagée 3DS et DS ;
 *   - platform/3ds/source/   : implémentation 3DS de cette interface ;
 *   - platform/ds/source/    : implémentation DS.
 *
 * ORDRE D'UNE FRAME : tout se joue dans Port_FrameHook(), appelé par
 * la boucle du jeu (AgbMain) à la fin de chaque frame :
 *
 *   1. Platform_PresentFrame()          — rasterisation + affichage
 *   2. Platform_IncrementFrameCounter() — libère VBlankIntrWait() du jeu
 *   3. Platform_PumpServices()          — VBlank 3DS, entrées, APT
 *   4. Port_IntrMain_BeginFrame/CallVBlank/CallVCount — interruptions
 *      GBA simulées pour la frame suivante
 * Puis retour NORMAL dans la boucle du jeu. Cf. game_loop.c.
 */

#ifndef PINBALL_PORT_PLATFORM_H
#define PINBALL_PORT_PLATFORM_H

#ifdef __cplusplus
extern "C" {
#endif

/* --- Boucle de jeu ---------------------------------------------------- */

/* Port_FrameHook — appelée par la boucle du jeu (AgbMain) à la fin de
 * chaque frame, après que le jeu a écrit ses registres d'affichage.
 * C'est le SEUL point où la plateforme travaille entre deux frames :
 * elle présente l'image, avance l'horloge, lit les entrées et simule
 * les interruptions GBA, puis retourne NORMALEMENT dans le jeu.
 *
 * Implémentation : platform/common/port/game_loop.c.
 *
 * Ce prototype est visible du code du jeu grâce à la surcouche
 * platform/common/port/include/gba/gba.h, incluse par tous les .c via
 * global.h. */
void Port_FrameHook(void);

/* Fait tourner le jeu jusqu'à sa demande de sortie.
 *
 * La boucle du jeu (AgbMain) est infinie et bornée par
 * Port_FrameHook(), qui exécute le travail de plateforme à chaque
 * itération. Ce appel entre donc une seule fois dans AgbMain() et ne
 * retourne que sur demande de sortie (menu HOME), par longjmp — voir
 * game_loop.c.
 *
 * Implémentation : platform/common/port/game_loop.c
 */
void Platform_RunGameFrame(void);

/* --- Cycle de vie ---------------------------------------------------- */

/* Initialise la plateforme : mémoire GBA, lecture des entrées, PPU.
 * À appeler une fois, avant le lancement du jeu. */
void Platform_Init(void);

/* Libère les ressources. */
void Platform_Shutdown(void);

/* Synchronise la frame et lit les entrées. Appelé par Port_FrameHook()
 * à la fin de chaque frame de jeu :
 *   1. gspWaitForVBlank()  — synchronisation avec l'écran, sauf si le
 *      jeu a déjà attendu cette frame via VBlankIntrWait() (un seul
 *      blocage VBlank par frame — jamais les deux) ;
 *   2. hidScanInput() + Platform_UpdateInput() — touches de la frame
 *      suivante ;
 *   3. aptMainLoop()       — événements système (menu HOME, veille).
 *
 * Retourne 0 quand l'application doit se terminer : Port_FrameHook()
 * fait alors un longjmp vers Platform_RunGameFrame(), qui retourne à
 * main(). */
int Platform_PumpServices(void);

/* --- Présentation ---------------------------------------------------- */

/* Rasterise l'image courante et l'affiche.
 *
 * Le jeu a deja écrit ses registres d'affichage (REG_DISPCNT,
 * REG_BG0CNT..., REG_BG*HOFS/VOFS) dans la mémoire GBA simulée avant
 * Port_FrameHook(). Cette fonction :
 *   1. demande au PPU logiciel de rendre la bande supérieure du board ;
 *   2. demande au PPU logiciel de rendre la bande inférieure ;
 *   3. présente les deux bandes sur les deux écrans.
 *
 * Implémentation 3DS : platform/3ds/source/presenter_3ds.c
 */
/* Pacer (P3) : renvoie 0 si le tick courant est un tick sauté —
 * Port_FrameHook saute alors présentation + compteur. Voir frame_pacer.c */
int Platform_ShouldPresentFrame(void);

void Platform_PresentFrame(void);

/* --- Horloge --------------------------------------------------------- */

/* Avance le compteur de frame de la plateforme. C'est ce qui libère les
 * attentes VBlankIntrWait() du jeu. */
void Platform_IncrementFrameCounter(void);

/* --- Entrées --------------------------------------------------------- */

/* Met à jour l'état des touches (les fonctions KEYINPUT du jeu lisent
 * ensuite dans la mémoire GBA simulée).
 *
 * Le jeu attend une convention ACTIVE-LOW : 0x03FF = aucune touche
 * pressée (identique à la GBA). */
void Platform_UpdateInput(void);

/* --- Gyroscope (optionnel) ------------------------------------------- */

/* Le port peut convertir le gyroscope 3DS en axes de tilt du jeu
 * (PINBALL_INPUT_TILT_LEFT / RIGHT / UP). Désactivé par défaut. */
void Platform_SetGyroEnabled(int enabled);
int Platform_IsGyroEnabled(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_PLATFORM_H */
