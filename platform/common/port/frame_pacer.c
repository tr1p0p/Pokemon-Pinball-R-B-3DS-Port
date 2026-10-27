/* frame_pacer.c — voir frame_pacer.h.
 *
 * Logique identique (simplifiée) à TMC old3ds_frame_pacer.c :
 *  - dette += écoulé − période ; clampée à +4 périodes (sinon un gros
 *    retard se transformerait en rafale de sauts) et à −1 période
 *    (un tick trop rapide ne crée pas de crédit de vitesse) ;
 *  - saut si dette ≥ 90% d'une période, plafonné à 3 sauts
 *    consécutifs (sinon l'écran devient un strobo) ;
 *  - sur un saut partiellement en dessous de la période, on renvoie un
 *    sommeil pour compléter le reste du tick (borné ≤10% de période). */

#include "frame_pacer.h"

#include <limits.h>
#include <string.h>

enum {
    /* 280896 cycles / 16,777216 MHz = 59,7275 Hz — rythme GBA. */
    FRAME_PACER_GBA_FRAME_CYCLES = 280896,
    FRAME_PACER_GBA_CLOCK_HZ = 16777216,
    FRAME_PACER_MAX_CONSECUTIVE_SKIPS = 3,
    FRAME_PACER_MAX_DEBT_PERIODS = 4,
};

static void IncrementSaturating(uint32_t* value)
{
    if (*value != UINT32_MAX)
        ++*value;
}

void Port_FramePacer_Init(FramePacer* pacer, uint64_t ticksPerSecond)
{
    if (!pacer)
        return;
    memset(pacer, 0, sizeof(*pacer));
    pacer->framePeriodTicks =
        ticksPerSecond * (uint64_t)FRAME_PACER_GBA_FRAME_CYCLES
        / (uint64_t)FRAME_PACER_GBA_CLOCK_HZ;
    if (pacer->framePeriodTicks == 0)
        pacer->framePeriodTicks = 1;
    /* Sauter seulement à partir de 90% de période de retard : une
     * micro-lateur de phase VBlank ne doit pas déclencher un saut. */
    pacer->skipThresholdTicks =
        pacer->framePeriodTicks - pacer->framePeriodTicks / 10u;
}

int Port_FramePacer_BeginTick(FramePacer* pacer, uint64_t nowTick,
                              uint64_t* outSleepTicks)
{
    if (outSleepTicks)
        *outSleepTicks = 0;
    if (!pacer || pacer->framePeriodTicks == 0)
        return 1;

    if (!pacer->initialized) {
        pacer->initialized = 1;
        pacer->lastBoundaryTick = nowTick;
        pacer->presentNextFrame = 1;
        return 1;
    }

    const uint64_t elapsed = nowTick - pacer->lastBoundaryTick;
    pacer->lastBoundaryTick = nowTick;

    /* Dette : combien ce tick a dépassé (ou non) la période voulue. */
    int64_t delta;
    if (elapsed >= pacer->framePeriodTicks) {
        const uint64_t positive = elapsed - pacer->framePeriodTicks;
        delta = positive > (uint64_t)INT64_MAX ? INT64_MAX : (int64_t)positive;
    } else {
        delta = -(int64_t)(pacer->framePeriodTicks - elapsed);
    }
    const int64_t maximumDebt =
        (int64_t)(pacer->framePeriodTicks * FRAME_PACER_MAX_DEBT_PERIODS);
    if (delta > 0 && delta > maximumDebt - pacer->presentationDebtTicks) {
        pacer->presentationDebtTicks = maximumDebt;
        IncrementSaturating(&pacer->debtClampEvents);
    } else {
        pacer->presentationDebtTicks += delta;
    }
    const int64_t minimumDebt = -(int64_t)pacer->framePeriodTicks;
    if (pacer->presentationDebtTicks < minimumDebt)
        pacer->presentationDebtTicks = minimumDebt;

    /* Dette insuffisante → présenter ; sinon plafonner les sauts. */
    if (pacer->presentationDebtTicks < (int64_t)pacer->skipThresholdTicks ||
        pacer->consecutiveSkips >= FRAME_PACER_MAX_CONSECUTIVE_SKIPS) {
        pacer->consecutiveSkips = 0;
        pacer->presentNextFrame = 1;
        return 1;
    }

    ++pacer->consecutiveSkips;
    IncrementSaturating(&pacer->skippedPresentations);
    if (pacer->consecutiveSkips > pacer->maxConsecutiveSkipsSeen)
        pacer->maxConsecutiveSkipsSeen = pacer->consecutiveSkips;

    /* Un saut ne doit jamais rendre la sim plus rapide que le rythme
     * GBA : si la dette est encore sous une période, dormir le reste. */
    pacer->presentNextFrame = 0;
    if (pacer->presentationDebtTicks < (int64_t)pacer->framePeriodTicks) {
        const uint64_t sleepTicks =
            pacer->framePeriodTicks - (uint64_t)pacer->presentationDebtTicks;
        if (outSleepTicks)
            *outSleepTicks = sleepTicks;
        if (sleepTicks != 0)
            IncrementSaturating(&pacer->sleepRequests);
    }
    return 0;
}
