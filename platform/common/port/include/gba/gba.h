/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Surcouche d'en-têtes GBA pour le port natif.
 *
 * Ce fichier remplace include/gba/gba.h du décomp (via l'ordre -I du
 * build). Il reprend les mêmes inclusions, mais fournit les versions
 * « port » de io_reg.h, macro.h et gba_c_defines.h, qui redirigent :
 *   - les registres REG_* vers la mémoire I/O logicielle (gIoMem) ;
 *   - les sections EWRAM_DATA / IWRAM_DATA vers le .bss classique ;
 *   - les macros DMA vers l'adaptateur logiciel.
 */

#ifndef PINBALL_PORT_GBA_GBA_H
#define PINBALL_PORT_GBA_GBA_H

#include "gba/gba_c_defines.h"
#include "gba/defines.h"
#include "gba/io_reg.h"
#include "gba/types.h"
#include "gba/multiboot.h"
#include "gba/syscall.h"
#include "gba/macro.h"
#include "gba/isagbprint.h"

/* Port_FrameHook — point de suspension de la boucle du jeu.
 *
 * Le jeu décompilé a une boucle infinie (AgbMain). Sur le port, cette
 * boucle doit rendre la main à la plateforme entre deux frames, pour
 * que celle-ci puisse rasteriser et présenter l'image.
 *
 * Port_FrameHook() est inséré en fin d'itération de la boucle du jeu
 * (patch voir platform/common/port/patches.json). C'est le SEUL point
 * de sortie, et il se trouve après que le jeu a écrit tous ses
 * registres d'affichage : la présentation peut donc se faire sans
 * danger.
 *
 * Implémentation : platform/common/port/game_loop.c
 *
 * Ce prototype est déclaré ici parce que gba/gba.h est inclus par
 * tous les fichiers du jeu (via global.h) : c'est le point d'accroche
 * le plus sûr, sans toucher aux headers du décomp.
 */
void Port_FrameHook(void);

/* PortOptionsPanel_Frame — lane R2 step 3 : panneau d'options port
 * intégré à l'écran Options du jeu (écran FIXE en canvas 2 écrans,
 * R2 §1.2). Appelé en tête du case OPTIONS_STATE_MAIN de
 * Options_HandleInput() (patch platform/common/port/patches.json).
 * Retourne 1 si la touche a été consommée par le panneau (flux vanilla
 * court-circuité), 0 sinon.
 *
 * Implémentation : platform/3ds/source/options_panel_3ds.c
 */
int PortOptionsPanel_Frame(void);

/* Port_RumblePattern — lane R2 step 5 : hook sur PlayRumble() (patch
 * patches.json → src/gbplayer.c). Traduit le pattern GBP en secousse
 * VISUELLE brève (le 3DS n'a pas de moteur ; table du modèle pc/input.c).
 * No-op quand l'option SECOUSSE est OFF (défaut).
 *
 * Implémentation : platform/3ds/source/presenter_3ds.c
 */
void Port_RumblePattern(int pattern);

#endif /* PINBALL_PORT_GBA_GBA_H */
