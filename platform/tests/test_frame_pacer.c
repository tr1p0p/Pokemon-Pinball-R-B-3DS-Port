/* test_frame_pacer.c — hôte : vérifie le modèle de saut de
 * présentation (voir frame_pacer.c) sans matériel.
 *   gcc -O2 -std=gnu11 -o /tmp/test_frame_pacer \
 *       platform/common/port/frame_pacer.c platform/tests/test_frame_pacer.c
 */
#include <stdio.h>

#include "frame_pacer.h"

static int failures;
#define CHECK(cond) do { \
    if (!(cond)) { printf("ECHEC %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } \
} while (0)

int main(void)
{
    FramePacer p;
    uint64_t sleep = 0;

    /* 268 MHz → période ≈ 16,74 ms (tolérance : évite de figer la
     * valeur exacte dépendante de l'arrondi). */
    Port_FramePacer_Init(&p, 268000000ull);
    CHECK(p.framePeriodTicks > 4480000 && p.framePeriodTicks < 4490000);
    CHECK(p.skipThresholdTicks == p.framePeriodTicks - p.framePeriodTicks / 10);

    uint64_t t = 1000;
    CHECK(Port_FramePacer_BeginTick(&p, t, &sleep) == 1); /* init → présent */

    /* Flux lent 58 ms : attendu P,S,S,S (plafond 3 sauts), puis P… */
    const uint64_t slow = 15544000ull; /* 58 ms en ticks 268 MHz */
    int pattern[8];
    for (int i = 0; i < 8; i++) {
        t += slow;
        pattern[i] = Port_FramePacer_BeginTick(&p, t, &sleep);
    }
    CHECK(pattern[0] == 0);                 /* dette ≥ 90% → saut */
    CHECK(pattern[1] == 0 && pattern[2] == 0);
    CHECK(pattern[3] == 1);                 /* plafond 3 sauts → présent */
    CHECK(p.maxConsecutiveSkipsSeen == 3);
    CHECK(p.presentationDebtTicks <= (int64_t)(p.framePeriodTicks * 4)); /* clamp */
    CHECK(p.debtClampEvents > 0);

    /* Tick rapide → dette descend, jamais de crédit sous −1 période. */
    for (int i = 0; i < 40; i++) {
        t += 1000000; /* ~1 ms */
        Port_FramePacer_BeginTick(&p, t, &sleep);
    }
    CHECK(p.presentationDebtTicks >= -(int64_t)p.framePeriodTicks);
    CHECK(p.presentationDebtTicks < (int64_t)p.skipThresholdTicks);

    /* Dette juste sous une période (région 90–100%) → saut AVEC
     * sommeil compensatoire (bounded ≤10% de période). */
    p.presentationDebtTicks = 0;
    p.consecutiveSkips = 0;
    t += p.framePeriodTicks + p.framePeriodTicks * 95 / 100; /* +165% */
    CHECK(Port_FramePacer_BeginTick(&p, t, &sleep) == 0);
    CHECK(sleep > 0 && sleep <= p.framePeriodTicks / 10 + 1);

    if (failures) {
        printf("test_frame_pacer : %d echec(s)\n", failures);
        return 1;
    }
    printf("test_frame_pacer : OK\n");
    return 0;
}
