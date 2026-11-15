/* frame_pacer.c — see frame_pacer.h.
 *
 * Same (simplified) logic as TMC old3ds_frame_pacer.c:
 *  - debt += elapsed − period ; clamped to +4 periods (otherwise a large
 *    delay would turn into a burst of skips) and to −1 period
 *    (a too-fast tick does not create speed credit) ;
 *  - skip if debt >= 90% of a period, capped at 3
 *    consecutive skips (otherwise the screen becomes a strobe) ;
 *  - on a skip partially below the period, we return a
 *    sleep to complete the rest of the tick (bounded <=10% of period). */

#include "frame_pacer.h"

#include <limits.h>
#include <string.h>

enum {
    /* 280896 cycles / 16.777216 MHz = 59.7275 Hz — GBA rate. */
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
    /* Only skip from 90% of a period of delay: a micro
     * VBlank phase drift must not trigger a skip. */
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

    /* Debt: how much this tick overshot (or undershot) the intended period. */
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

    /* Insufficient debt -> present ; otherwise cap the skips. */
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

    /* A skip must never make the sim faster than the GBA
     * rate: if the debt is still under one period, sleep the rest. */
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
