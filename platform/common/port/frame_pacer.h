/* frame_pacer.h — frameskip pacer: the simulation stays anchored to the
 * GBA rate (59.7275 Hz) even when rendering costs more than one period.
 *
 * Port of the TMC model (upstream/zelda-tmc-3ds/platform/3ds/source/
 * old3ds_frame_pacer.c, line 92 "BeginTick"): each game tick
 * measures the time elapsed since the previous one, accumulates a
 * presentation debt and decides PRESENT or SKIP. Skipped tick = no rendering and no
 * VBlank block (pump only + compensating sleep) -> the rendering
 * cost is spread over several logical ticks.
 *
 * Why one GBA period (280896 cycles @ 16.777216 MHz =
 * 16.7427 ms) and not 60 Hz: it is the rate the original
 * game produces ; targeting exactly 60 Hz creates a systematic
 * lateness bias (3DS LCD ≈ 16.715 ms) that triggers skips for nothing (TMC observation).
 *
 * PURE: no 3DS dependency — ticks arrive as a parameter,
 * host-testable (platform/tests/test_frame_pacer.c). */

#ifndef PORT_FRAME_PACER_H
#define PORT_FRAME_PACER_H

#include <stdint.h>

/* TMC discontinuities (APT/dump) removed: no pause hooks here. */
typedef struct FramePacer {
    uint64_t framePeriodTicks;   /* GBA period in ticks */
    uint64_t skipThresholdTicks; /* 90% of the period */
    uint64_t lastBoundaryTick;
    int64_t presentationDebtTicks;
    uint32_t consecutiveSkips;
    uint32_t maxConsecutiveSkipsSeen;
    uint32_t skippedPresentations;
    uint32_t debtClampEvents;
    uint32_t sleepRequests;
    uint8_t initialized;
    uint8_t presentNextFrame; /* last BeginTick verdict (1=present) */
} FramePacer;

/* ticksPerSecond = frequency of svcGetSystemTick (268 MHz on 3DS). */
void Port_FramePacer_Init(FramePacer* pacer, uint64_t ticksPerSecond);

/* Tick boundary (called at the game's VBlankIntrWait, TMC mirror).
 * Updates the debt then decides: returns 1 = present this tick,
 * 0 = skip (render + vsync) ; *outSleepTicks = compensating sleep
 * (so that a skip does not accelerate the simulation beyond the GBA rate). */
int Port_FramePacer_BeginTick(FramePacer* pacer, uint64_t nowTick,
                              uint64_t* outSleepTicks);

#endif
