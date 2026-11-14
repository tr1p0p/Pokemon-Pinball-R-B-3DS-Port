/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * config_3ds.h — options 3DS persistantes (lane R2, step 2).
 * Cf. config_3ds.c : sdmc:/3ds/pinball.cfg, absent = vanilla exact,
 * présentation uniquement, jamais le gameplay.
 */

#ifndef CONFIG_3DS_H
#define CONFIG_3DS_H

/* Options 3DS persistantes. Défauts (tout à 0) = comportement vanilla
 * exact. Étendues au fil des steps R2 qui consomment les clés. */
struct PortConfig {
    int view; /* mode ECRAN (R2 §1.1 + partie 3 board) : 0 ACTUEL
               * (menus : 360×240 uniforme = historique, défaut ;
               * board : k jvppbport 240/232), 1 PIXEL-PERFECT (1:1),
               * 2 STRETCHED (menus : 400×240 ; board : remplit la
               * largeur, gouttière rognée sauf en lancement),
               * 3 GBA+ (board : haut caméra GBA + bas écran bonus).
               * Les MENUS sont fixés en canvas 2 écrans (§1.2), hors de
               * cette clé (presenter_3ds.c, STATE_OPTIONS). */
    int filter; /* 0 NEAREST (vanilla), 1 LINEAIRE, 2 LINEAIRE+grille LCD
                 * (sampling GPU — consommé au fil de la lane R2). */
    int gyro; /* tilt console -> nudge du jeu (OFF par défaut, step 4). */
    int rumble; /* patterns GBP -> secousse visuelle brève (OFF, step 4). */
    int showfps; /* affiche FPS + drops GPU en haut de l'écran haut (step 5). */
};

extern struct PortConfig gPortConfig;

/* Lecture au boot (avant Platform_Init). Retour = clés reconnues. */
int Config3DS_Load(void);

/* Écriture atomique .tmp + rename (modèle JVPPBPort sram.c) — appelée
 * quand l'écran Options du jeu applique un changement (step 3). */
void Config3DS_Save(void);

#endif
