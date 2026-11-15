/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Host test of the presentation policy.
 *
 * Checks the properties that matter for gameplay:
 *   - in FIT and PIXEL_1X, the whole band must be visible;
 *   - in XBRZ2_CROP, the window must be smaller than the band and
 *     the cropping must stay within bounds;
 *   - the destination must always be centered and contained within the screen;
 *   - the dimensions must be consistent (no inverted rectangle).
 *
 * No SDK required: the policy is a pure function.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "view/view_policy.h"
#include "port/board_split.h"

static int gFailures = 0;

#define CHECK(cond, ...)                                       \
    do {                                                       \
        if (!(cond)) {                                         \
            fprintf(stderr, "  ERROR %s:%d : ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                      \
            fprintf(stderr, "\n");                             \
            gFailures++;                                       \
        }                                                      \
    } while (0)

/* Valid rectangle contained within the target. */
static void check_plan_sane(const char* label, const PinballViewRequest* req,
                            const PinballViewPlan* p) {
    CHECK(p->source.w > 0 && p->source.h > 0,
          "%s : source degenerate (%d x %d)", label, p->source.w, p->source.h);
    CHECK(p->dest.w > 0 && p->dest.h > 0,
          "%s : dest degenerate (%d x %d)", label, p->dest.w, p->dest.h);
    CHECK(p->source.x >= 0 && p->source.y >= 0,
          "%s : source negative (%d, %d)", label, p->source.x, p->source.y);
    CHECK(p->source.x + p->source.w <= req->srcWidth,
          "%s : source overflows in X (%d + %d > %d)",
          label, p->source.x, p->source.w, req->srcWidth);
    CHECK(p->source.y + p->source.h <= req->srcHeight,
          "%s : source overflows in Y (%d + %d > %d)",
          label, p->source.y, p->source.h, req->srcHeight);
    CHECK(p->dest.x >= 0 && p->dest.y >= 0,
          "%s : dest negative (%d, %d)", label, p->dest.x, p->dest.y);
    CHECK(p->dest.x + p->dest.w <= req->dstWidth,
          "%s : dest overflows in X (%d + %d > %d)",
          label, p->dest.x, p->dest.w, req->dstWidth);
    CHECK(p->dest.y + p->dest.h <= req->dstHeight,
          "%s : dest overflows in Y (%d + %d > %d)",
          label, p->dest.x, p->dest.h, req->dstHeight);
}

/* --- FIT: whole band visible, aspect ratio preserved --------------- */
static void test_fit(void) {
    /* The two 3DS targets, for both bands. */
    const int dsts[2][2] = { { 400, 240 }, { 320, 240 } };
    const int bandH[2] = { BOARD_BAND_TOP_HEIGHT, BOARD_BAND_BOTTOM_HEIGHT };

    for (int i = 0; i < 2; i++) {
        PinballViewRequest req;
        PinballViewPlan plan;
        memset(&req, 0, sizeof(req));
        req.srcWidth = BOARD_WIDTH;
        req.srcHeight = bandH[i];
        req.dstWidth = dsts[i][0];
        req.dstHeight = dsts[i][1];
        req.mode = PINBALL_VIEW_FIT;
        req.filter = PINBALL_FILTER_LINEAR;

        CHECK(PinballView_BuildPlan(&req, &plan) == 1, "FIT : BuildPlan failed");
        check_plan_sane("FIT", &req, &plan);
        CHECK(plan.showsWholeBand == 1,
              "FIT band %d : should show the whole band", i);
        CHECK(plan.source.w == BOARD_WIDTH && plan.source.h == bandH[i],
              "FIT band %d : source (%d x %d) instead of (%d x %d)",
              i, plan.source.w, plan.source.h, BOARD_WIDTH, bandH[i]);
        /* Aspect ratio preserved within +/- 1 px. */
        const long lhs = (long)plan.dest.w * bandH[i];
        const long rhs = (long)plan.dest.h * BOARD_WIDTH;
        const long diff = lhs > rhs ? lhs - rhs : rhs - lhs;
        CHECK(diff <= (long)bandH[i],
              "FIT band %d : aspect ratio not preserved (%d x %d for %d x %d)",
              i, plan.dest.w, plan.dest.h, BOARD_WIDTH, bandH[i]);
    }
}

/* --- PIXEL_1X: crisp pixels, whole band visible -------------------- */
static void test_pixel_1x(void) {
    const int dsts[2][2] = { { 400, 240 }, { 320, 240 } };
    const int bandH[2] = { BOARD_BAND_TOP_HEIGHT, BOARD_BAND_BOTTOM_HEIGHT };

    for (int i = 0; i < 2; i++) {
        PinballViewRequest req;
        PinballViewPlan plan;
        memset(&req, 0, sizeof(req));
        req.srcWidth = BOARD_WIDTH;
        req.srcHeight = bandH[i];
        req.dstWidth = dsts[i][0];
        req.dstHeight = dsts[i][1];
        req.mode = PINBALL_VIEW_PIXEL_1X;
        req.filter = PINBALL_FILTER_NEAREST;

        CHECK(PinballView_BuildPlan(&req, &plan) == 1,
              "PIXEL_1X : BuildPlan failed");
        check_plan_sane("PIXEL_1X", &req, &plan);
        CHECK(plan.showsWholeBand == 1,
              "PIXEL_1X band %d : should show the whole band", i);
        CHECK(plan.scaleNum == 1 && plan.scaleDen == 1,
              "PIXEL_1X band %d : scale %d/%d instead of 1/1",
              i, plan.scaleNum, plan.scaleDen);
        CHECK(plan.source.w == BOARD_WIDTH,
              "PIXEL_1X band %d : source %d instead of %d",
              i, plan.source.w, BOARD_WIDTH);
        /* The 232-tall band fits in 240: nothing must be clipped. */
        CHECK(plan.source.h == bandH[i],
              "PIXEL_1X band %d : source.h %d instead of %d",
              i, plan.source.h, bandH[i]);
        /* Horizontal centering (black bars). */
        CHECK(plan.dest.x == (dsts[i][0] - BOARD_WIDTH) / 2,
              "PIXEL_1X band %d : dest.x %d instead of %d",
              i, plan.dest.x, (dsts[i][0] - BOARD_WIDTH) / 2);
    }
}

/* --- XBRZ2_CROP: cropped window, bounded scroll -------------------- */
static void test_xbrz2_crop(void) {
    const int dsts[2][2] = { { 400, 240 }, { 320, 240 } };
    const int bandH[2] = { BOARD_BAND_TOP_HEIGHT, BOARD_BAND_BOTTOM_HEIGHT };

    for (int i = 0; i < 2; i++) {
        for (int scroll = -50; scroll <= bandH[i] + 50; scroll += 7) {
            PinballViewRequest req;
            PinballViewPlan plan;
            memset(&req, 0, sizeof(req));
            req.srcWidth = BOARD_WIDTH;
            req.srcHeight = bandH[i];
            req.dstWidth = dsts[i][0];
            req.dstHeight = dsts[i][1];
            req.mode = PINBALL_VIEW_XBRZ2_CROP;
            req.filter = PINBALL_FILTER_NEAREST;
            req.cropScrollY = scroll;

            CHECK(PinballView_BuildPlan(&req, &plan) == 1,
                  "XBRZ2_CROP : BuildPlan failed");
            check_plan_sane("XBRZ2_CROP", &req, &plan);
            CHECK(plan.needsXbrz2 == 1, "XBRZ2_CROP : needsXbrz2 not set");
            CHECK(plan.scaleNum == 2 && plan.scaleDen == 1,
                  "XBRZ2_CROP : scale %d/%d instead of 2/1",
                  plan.scaleNum, plan.scaleDen);
            /* The destination is exactly 2x the source window. */
            CHECK(plan.dest.w == plan.source.w * 2 &&
                  plan.dest.h == plan.source.h * 2,
                  "XBRZ2_CROP : dest (%d x %d) is not 2x source (%d x %d)",
                  plan.dest.w, plan.dest.h, plan.source.w, plan.source.h);
            /* The window is smaller than the band (it is a zoom). */
            CHECK(plan.source.h < bandH[i],
                  "XBRZ2_CROP band %d : window %d >= band %d",
                  i, plan.source.h, bandH[i]);
            /* The scroll is bounded within the source. */
            CHECK(plan.source.y >= 0 &&
                  plan.source.y + plan.source.h <= bandH[i],
                  "XBRZ2_CROP band %d : scroll %d out of bounds",
                  i, plan.source.y);
        }
    }

    /* The scroll must follow the ball: extremes verified. */
    PinballViewRequest req;
    PinballViewPlan plan;
    memset(&req, 0, sizeof(req));
    req.srcWidth = BOARD_WIDTH;
    req.srcHeight = BOARD_BAND_TOP_HEIGHT;
    req.dstWidth = 400;
    req.dstHeight = 240;
    req.mode = PINBALL_VIEW_XBRZ2_CROP;
    req.cropScrollY = 0;
    PinballView_BuildPlan(&req, &plan);
    CHECK(plan.source.y == 0, "XBRZ2_CROP : scroll 0 should give source.y 0");

    req.cropScrollY = 100000;
    PinballView_BuildPlan(&req, &plan);
    CHECK(plan.source.y + plan.source.h == BOARD_BAND_TOP_HEIGHT,
          "XBRZ2_CROP : scroll bounded at end of band (y=%d h=%d)",
          plan.source.y, plan.source.h);
}

/* --- Invalid cases -------------------------------------------------- */
static void test_invalid(void) {
    PinballViewRequest req;
    PinballViewPlan plan;
    memset(&req, 0, sizeof(req));

    CHECK(PinballView_BuildPlan(NULL, &plan) == 0, "NULL : should fail");
    CHECK(PinballView_BuildPlan(&req, NULL) == 0, "NULL plan : should fail");

    req.srcWidth = 0;
    req.srcHeight = 100;
    req.dstWidth = 400;
    req.dstHeight = 240;
    CHECK(PinballView_BuildPlan(&req, &plan) == 0,
          "srcWidth 0 : should fail");

    req.srcWidth = 240;
    req.srcHeight = 232;
    req.dstWidth = 400;
    req.dstHeight = 240;
    req.mode = (PinballViewMode)99;
    CHECK(PinballView_BuildPlan(&req, &plan) == 0,
          "invalid mode : should fail");
}

/* --- Split geometry ------------------------------------------------- */
static void test_board_split(void) {
    CHECK(BOARD_HEIGHT == 448, "board height %d instead of 448", BOARD_HEIGHT);
    CHECK(BOARD_WIDTH == 240, "board width %d instead of 240", BOARD_WIDTH);
    CHECK(BOARD_SPLIT_Y == 232, "boundary %d instead of 232", BOARD_SPLIT_Y);
    CHECK(BOARD_SPLIT_Y % 8 == 0, "the boundary must be tile-aligned");
    CHECK(BOARD_BAND_TOP_HEIGHT + BOARD_BAND_BOTTOM_HEIGHT == BOARD_HEIGHT,
          "the bands do not cover the whole board");
    CHECK(BOARD_BAND_OF_Y(0) == BOARD_BAND_TOP, "Y 0 must be in the top band");
    CHECK(BOARD_BAND_OF_Y(231) == BOARD_BAND_TOP, "Y 231 must be in the top band");
    CHECK(BOARD_BAND_OF_Y(232) == BOARD_BAND_BOTTOM, "Y 232 must be in the bottom band");
    CHECK(BOARD_BAND_OF_Y(447) == BOARD_BAND_BOTTOM, "Y 447 must be in the bottom band");
    /* The flippers and the drain are in the bottom band. */
    CHECK(BOARD_BAND_OF_Y(BOARD_Y_FLIPPER_PIVOT) == BOARD_BAND_BOTTOM,
          "the flippers must be in the bottom band");
    CHECK(BOARD_BAND_OF_Y(BOARD_Y_DRAIN) == BOARD_BAND_BOTTOM,
          "the drain must be in the bottom band");
}

int main(void) {
    printf("=== Presentation Policy ===\n");
    test_fit();
    test_pixel_1x();
    test_xbrz2_crop();
    test_invalid();
    test_board_split();

    if (gFailures == 0) {
        printf("ALL TESTS PASS\n");
        return 0;
    }
    printf("%d ERROR(S)\n", gFailures);
    return 1;
}
