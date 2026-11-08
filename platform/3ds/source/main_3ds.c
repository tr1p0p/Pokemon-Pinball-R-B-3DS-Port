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
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "main.h" /* struct SaveData (offsets de validation .sav) */

#include "port/platform.h"
#include "port/frame_sync.h"
#include "port/lang_data.h"
#include "lang_select.h"

/* SRAM émulé (platform/common/port/gba_ram.c) ; le jeu y accède via le
 * patch SRAM -> gPortSram. Taille explicite = celle de gba_ram.c. */
extern u8 gPortSram[0x10000];

/* Signature de sauvegarde du jeu ("POKEPINAGB", data/rom_2.s). */
extern const u8 gSaveFileSignature[10];

/* Une copie de sauvegarde est-elle valide ? Miroir exact de
 * LoadSaveDataFromSram (save.c) : signature + checksum 16 bits (somme des
 * u16 de la struct, checksum inclus) qui plie à 0xFFFF. */
static bool16 savCopyIsValid(const u8 *copy) {
    if (memcmp(copy + offsetof(struct SaveData, signature),
               gSaveFileSignature, sizeof(gSaveFileSignature)) != 0)
        return FALSE;
    u32 checksum = 0;
    for (size_t off = 0; off < sizeof(struct SaveData); off += 2) {
        u16 word;
        memcpy(&word, copy + off, sizeof(word)); /* lecture sûre non alignée */
        checksum += word;
    }
    checksum = (checksum & 0xFFFF) + (checksum >> 16);
    return checksum == 0xFFFF;
}

/* Charge une sauvegarde utilisateur dans le SRAM émulé AVANT AgbMain.
 * Valide AVANT injection (handoff §3 : jamais d'injection muette) — format
 * US SEULEMENT : une .sav EU a struct SaveData décalée de 4 o (signature
 * @0x26C au lieu de 0x268) ; injectée telle quelle, elle décalerait high
 * scores, boutons et l'état de partie (board corrompue). Fichier invalide
 * ou EU = log + boot normal, SRAM remis à zéro. Le jeu re-valide ensuite
 * lui-même (save.c) et rejette ce qui reste.
 * Emplacement : sdmc:/3ds/pinball.sav (côté émulateur :
 * ~/.local/share/azahar-emu/sdmc/3ds/pinball.sav).
 * shortcut: copie à froid à chaque boot, la persistance réelle des
 * écritures du jeu (gPortSram = RAM seule) reste à faire (P1). */
static void loadUserSav(void) {
    archiveMountSdmc(); /* monte sdmc: (ignoré si déjà monté) */
    FILE *f = fopen("sdmc:/3ds/pinball.sav", "rb");
    if (f == NULL)
        return;
    size_t n = fread(gPortSram, 1, sizeof(gPortSram), f);
    fclose(f);

    /* Le jeu accepte l'une OU l'autre des 2 copies (save.c, stride 0x2A0) :
     * même règle ici. */
    int validCopy = -1;
    for (int copyNum = 0; copyNum < 2; copyNum++) {
        if (savCopyIsValid(gPortSram + 0x4 + copyNum * 0x2A0)) {
            validCopy = copyNum;
            break;
        }
    }
    if (validCopy < 0) {
        /* Refus propre : SRAM à zéro = boot normal (menu « no save »). */
        int isEu = memcmp(gPortSram + 0x26C, gSaveFileSignature,
                          sizeof(gSaveFileSignature)) == 0;
        printf("sav: %u octets REJETES (%s) — boot sans injection\n",
               (unsigned)n, isEu ? "format EU" : "signature ou checksum");
        memset(gPortSram, 0, sizeof(gPortSram));
        return;
    }
    printf("sav: %u octets charges (format US valide, copie %d)\n",
           (unsigned)n, validCopy + 1);
}

/* SRAM émulé (platform/common/port/gba_ram.c) ; le jeu y accède via le
 * patch SRAM -> gPortSram. Taille explicite = celle de gba_ram.c. */
extern u8 gPortSram[0x10000];

/* Signature de sauvegarde du jeu ("POKEPINAGB", data/rom_2.s). */
extern const u8 gSaveFileSignature[10];

/* Une copie de sauvegarde est-elle valide ? Miroir exact de
 * LoadSaveDataFromSram (save.c) : signature + checksum 16 bits (somme des
 * u16 de la struct, checksum inclus) qui plie à 0xFFFF. */
static bool16 savCopyIsValid(const u8 *copy) {
    if (memcmp(copy + offsetof(struct SaveData, signature),
               gSaveFileSignature, sizeof(gSaveFileSignature)) != 0)
        return FALSE;
    u32 checksum = 0;
    for (size_t off = 0; off < sizeof(struct SaveData); off += 2) {
        u16 word;
        memcpy(&word, copy + off, sizeof(word)); /* lecture sûre non alignée */
        checksum += word;
    }
    checksum = (checksum & 0xFFFF) + (checksum >> 16);
    return checksum == 0xFFFF;
}

/* Charge une sauvegarde utilisateur dans le SRAM émulé AVANT AgbMain.
 * Valide AVANT injection (handoff §3 : jamais d'injection muette) — format
 * US SEULEMENT : une .sav EU a struct SaveData décalée de 4 o (signature
 * @0x26C au lieu de 0x268) ; injectée telle quelle, elle décalerait high
 * scores, boutons et l'état de partie (board corrompue). Fichier invalide
 * ou EU = log + boot normal, SRAM remis à zéro. Le jeu re-valide ensuite
 * lui-même (save.c) et rejette ce qui reste.
 * Emplacement : sdmc:/3ds/pinball.sav (côté émulateur :
 * ~/.local/share/azahar-emu/sdmc/3ds/pinball.sav).
 * shortcut: copie à froid à chaque boot, la persistance réelle des
 * écritures du jeu (gPortSram = RAM seule) reste à faire (P1). */
static void loadUserSav(void) {
    archiveMountSdmc(); /* monte sdmc: (ignoré si déjà monté) */
    FILE *f = fopen("sdmc:/3ds/pinball.sav", "rb");
    if (f == NULL)
        return;
    size_t n = fread(gPortSram, 1, sizeof(gPortSram), f);
    fclose(f);

    /* Le jeu accepte l'une OU l'autre des 2 copies (save.c, stride 0x2A0) :
     * même règle ici. */
    int validCopy = -1;
    for (int copyNum = 0; copyNum < 2; copyNum++) {
        if (savCopyIsValid(gPortSram + 0x4 + copyNum * 0x2A0)) {
            validCopy = copyNum;
            break;
        }
    }
    if (validCopy < 0) {
        /* Refus propre : SRAM à zéro = boot normal (menu « no save »). */
        int isEu = memcmp(gPortSram + 0x26C, gSaveFileSignature,
                          sizeof(gSaveFileSignature)) == 0;
        printf("sav: %u octets REJETES (%s) — boot sans injection\n",
               (unsigned)n, isEu ? "format EU" : "signature ou checksum");
        memset(gPortSram, 0, sizeof(gPortSram));
        return;
    }
    printf("sav: %u octets charges (format US valide, copie %d)\n",
           (unsigned)n, validCopy + 1);
}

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

    /* romfs d'abord : l'écran de sélection et le chargeur lisent les packs.
     * romfsInit peut échouer (build sans packs) : le chargeur le signale
     * et garde l'anglais embarqué. */
    romfsInit();

    /* Choix de langue (avant intro/jeu, à chaque boot) : curseur initial =
     * langue système ; EN = repli US natif (la décompilation US prime,
     * aucun pack lu). */
    u8 sysLang = CFG_LANGUAGE_EN;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemLanguage(&sysLang);
        cfguExit();
    }
    Port_LangDataLoad(LangSelect_Run(Port_LangIndexFromSystem(sysLang)));

238
    /* Sauvegarde utilisateur (optionnelle) : sdmc:/3ds/pinball.sav —
     * dex complet, high scores, etc. voir loadUserSav() ci-dessus. */
    loadUserSav();

    Platform_Init();
    mainLoop();

    Platform_Shutdown();
    gfxExit();
    return 0;
}
