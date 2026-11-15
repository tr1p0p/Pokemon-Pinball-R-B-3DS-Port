/* test_frame_pacer.c — host: checks the presentation skip model
 * (see frame_pacer.c) without hardware.
 *   gcc -O2 -std=gnu11 -o /tmp/test_frame_pacer \
 *       platform/common/port/frame_pacer.c platform/tests/test_frame_pacer.c
 */
#include <stdio.h>

#include "frame_pacer.h"

static int failures;
#define CHECK(cond) do { \
    if (!(cond)) { printf("ERROR %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } \
} while (0)

int main(void)
{
    FramePacer p;
    uint64_t sleep = 0;

    /* 268 MHz → period ≈ 16.74 ms (tolerance: avoids hardcoding the
     * exact value, which depends on rounding). */
    Port_FramePacer_Init(&p, 268000000ull);
    CHECK(p.framePeriodTicks > 4480000 && p.framePeriodTicks < 4490000);
    CHECK(p.skipThresholdTicks == p.framePeriodTicks - p.framePeriodTicks / 10);

    uint64_t t = 1000;
    CHECK(Port_FramePacer_BeginTick(&p, t, &sleep) == 1); /* init → present */

    /* Slow 58 ms stream: expected P,S,S,S (3-skip cap), then P… */
    const uint64_t slow = 15544000ull; /* 58 ms in 268 MHz ticks */
    int pattern[8];
    for (int i = 0; i < 8; i++) {
        t += slow;
        pattern[i] = Port_FramePacer_BeginTick(&p, t, &sleep);
    }
    CHECK(pattern[0] == 0);                 /* debt ≥ 90% → skip */
    CHECK(pattern[1] == 0 && pattern[2] == 0);
    CHECK(pattern[3] == 1);                 /* 3-skip cap → present */
    CHECK(p.maxConsecutiveSkipsSeen == 3);
    CHECK(p.presentationDebtTicks <= (int64_t)(p.framePeriodTicks * 4)); /* clamp */
    CHECK(p.debtClampEvents > 0);

    /* Fast ticks → debt goes down, never credit below −1 period. */
    for (int i = 0; i < 40; i++) {
        t += 1000000; /* ~1 ms */
        Port_FramePacer_BeginTick(&p, t, &sleep);
    }
    CHECK(p.presentationDebtTicks >= -(int64_t)p.framePeriodTicks);
    CHECK(p.presentationDebtTicks < (int64_t)p.skipThresholdTicks);

    /* Debt just under a period (90–100% region) → skip WITH
     * compensatory sleep (bounded ≤10% of a period). */
    p.presentationDebtTicks = 0;
    p.consecutiveSkips = 0;
    t += p.framePeriodTicks + p.framePeriodTicks * 95 / 100; /* +165% */
    CHECK(Port_FramePacer_BeginTick(&p, t, &sleep) == 0);
    CHECK(sleep > 0 && sleep <= p.framePeriodTicks / 10 + 1);

    if (failures) {
        printf("test_frame_pacer : %d failure(s)\n", failures);
        return 1;
    }
    printf("test_frame_pacer : OK\n");
    return 0;
}
