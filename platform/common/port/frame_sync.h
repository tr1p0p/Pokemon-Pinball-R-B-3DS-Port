/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Synchronisation de frame.
 *
 * COMMENT ÇA MARCHE
 * -----------------
 * Le jeu décompilé cadence ses frames sur l'interruption VBLANK de la
 * GBA. Le point d'appel est DefaultMainCallback() (src/main.c) :
 *
 *     void DefaultMainCallback(void) {
 *         if (REG_DISPSTAT & DISPSTAT_VBLANK_INTR) {
 *             VBlankIntrWait();      // <- attend la fin de frame
 *             DmaCopy32(3, gOamBuffer, OAM, OAM_SIZE);
 *             REG_DISPCNT = ...;     // <- ecrit les registres d'affichage
 *             ...
 *             m4aSoundMain();
 *         }
 *     }
 *
 * Sur le port, VBlankIntrWait() est reimplementee en C
 * (platform/common/port/gba_bios.c). C'est donc ELLE qui est le point
 * de synchronisation temporelle, et Port_FrameHook() (patch sur
 * AgbMain) est le point de suspension du jeu.
 *
 * ORDRE REEL DANS LA BOUCLE
 * -------------------------
 * Une iteration de la boucle du jeu se decoupe ainsi :
 *
 *   1. ReadKeys()
 *   2. gMainFuncs[gMain.mainState]()   ->  DefaultMainCallback()
 *        -> VBlankIntrWait()           :  attend ~16,7 ms
 *        -> ecrit les registres d'affichage (VRAM/OAM deja copies)
 *   3. MainLoopIter()
 *   4. Port_FrameHook()                :  travail de plateforme
 *                                          (presentation, horloge,
 *                                          entrees, interruptions GBA),
 *                                          puis retour normal dans la
 *                                          boucle du jeu
 *
 *   PLATEFORME (executee DANS Port_FrameHook)      JEU
 *   -------------------------------------          ---
 *                                        ReadKeys()
 *                                        gMainFuncs[]()
 *                                          VBlankIntrWait()  [attend]
 *                                        ecrit registres
 *                                        Port_FrameHook()
 *                                          Platform_PresentFrame()
 *                                          Platform_IncrementFrameCounter()
 *                                          Platform_PumpServices()
 *                                            [VBlank 3DS + entrees + APT]
 *                                          Port_IntrMain_BeginFrame()
 *                                          Port_IntrMain_CallVBlank()
 *                                          Port_IntrMain_CallVCount()
 *                                        (retour dans la boucle)
 *
 * PORTEE DE LA PRESENTATION
 * --------------------------
 * La présentation se fait dans Port_FrameHook() — ou, plus exactement,
 * juste apres que le jeu a rendu la main. A ce moment, le jeu a ECRIT
 * tous ses registres d'affichage pour la frame courante : l'image
 * presentee est donc bien celle de la frame en cours.
 *
 * VBlankIntrWait() n'est donc PAS un rendez-vous avec la plateforme :
 * c'est une simple attente temporelle de 16,7 ms (60 Hz). C'est
 * indispensable, sinon la simulation tournerait aussi vite que la
 * machine le permet et le jeu serait injouable (la physique du
 * billard depend du temps).
 *
 * AUCUNE MODIFICATION STRUCTURELLE DU CODE DU JEU n'est necessaire :
 * une seule ligne est ajoutee (Port_FrameHook), et le reste est une
 * reimplementation de la couche materiel.
 */

#ifndef PINBALL_PORT_FRAME_SYNC_H
#define PINBALL_PORT_FRAME_SYNC_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* Compteur de frame de la plateforme.
 *
 * Incremente une fois par frame presentee. C'est l'horloge du jeu :
 * VBlankIntrWait() attend que ce compteur change.
 *
 * Volatile : le compteur est ecrit par la plateforme et lu par le jeu
 * (donc par le code compile dans une autre unite de compilation, et
 * potentiellement par un coeur different sur N3DS). */
extern volatile uint32_t gPortFrameCounter;

/* Duree cible d'une frame GBA, en nanosecondes.
 *
 * La GBA tourne a 16,78 MHz et une frame compte 280 896 cycles, soit
 * 16,742 ms (59,73 Hz). On vise 60 Hz : 16 666 667 ns. */
#define PORT_FRAME_PERIOD_NS 16666667u

/* Attend la frame suivante. Implémente par la plateforme.
 *
 * DOIT etre appelable depuis le jeu (donc ne doit jamais faire
 * longjmp/suspendre la pile du jeu).
 *
 * DOIT bloquer environ 16,7 ms : c'est l'horloge de la simulation. */
uint32_t port_WaitForNextFrame(void);

/* Attente active courte : sert au rejeu des catch-ups (quand la
 * simulation a du retard, on ne veut pas rendre la main au systeme
 * immediatement). */
void port_DelayFrame(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_FRAME_SYNC_H */
