/* frame_pacer.h — pacer à frameskip : la simulation reste ancrée à la
 * cadence GBA (59,7275 Hz) même si le rendu coûte plus qu'une période.
 *
 * Port du modèle TMC (Refs/zelda-tmc-3ds/platform/3ds/source/
 * old3ds_frame_pacer.c, ligne 92 « BeginTick ») : chaque tick de jeu
 * mesure l'écoulé depuis le précédent, accumule une dette de
 * présentation et décide PRÉSENTER ou SAUTER. Tick sauté = ni rendu ni
 * blocage VBlank (pump seul + sommeil compensatoire) → le coût de
 * rendu est amorti sur plusieurs ticks logiques.
 *
 * Pourquoi une période GBA (280896 cycles @ 16,777216 MHz =
 * 16,7427 ms) et non 60 Hz : c'est le rythme que le jeu original
 * produit ; viser 60 Hz exact crée un biais systématique de retard
 * (LCD 3DS ≈ 16,715 ms) qui déclenche des sauts pour rien (constat TMC).
 *
 * PURE : aucune dépendance 3DS — les ticks arrivent en paramètre,
 * testable sur hôte (platform/tests/test_frame_pacer.c). */

#ifndef PORT_FRAME_PACER_H
#define PORT_FRAME_PACER_H

#include <stdint.h>

/* discontinuities TMC (APT/dump) retirées : pas de hooks de pause ici. */
typedef struct FramePacer {
    uint64_t framePeriodTicks;   /* période GBA en ticks */
    uint64_t skipThresholdTicks; /* 90% de la période */
    uint64_t lastBoundaryTick;
    int64_t presentationDebtTicks;
    uint32_t consecutiveSkips;
    uint32_t maxConsecutiveSkipsSeen;
    uint32_t skippedPresentations;
    uint32_t debtClampEvents;
    uint32_t sleepRequests;
    uint8_t initialized;
    uint8_t presentNextFrame; /* dernier verdict BeginTick (1=present) */
} FramePacer;

/* ticksPerSecond = fréquence de svcGetSystemTick (268 MHz sur 3DS). */
void Port_FramePacer_Init(FramePacer* pacer, uint64_t ticksPerSecond);

/* Frontière de tick (appelée au VBlankIntrWait du jeu, miroir TMC).
 * Met à jour la dette puis décide : renvoie 1 = présenter ce tick,
 * 0 = sauter (rendu + vsync) ; *outSleepTicks = sommeil compensatoire
 * (pour qu'un saut n'accélère pas la simulation au-delà du rythme GBA). */
int Port_FramePacer_BeginTick(FramePacer* pacer, uint64_t nowTick,
                              uint64_t* outSleepTicks);

#endif
