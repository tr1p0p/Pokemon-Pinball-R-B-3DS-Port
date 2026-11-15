/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Presentation policy: how a board band (240 x 232 px)
 * is displayed on a 3DS screen (400x240 on top, 320x240 on the bottom).
 *
 * This policy is a PURE FUNCTION: same inputs ⇒ same output, with no
 * SDK dependency. It is therefore testable on the host, exactly
 * like `top_view_3ds.c` in zelda-tmc-3ds.
 *
 * CONTEXT — the tension to resolve
 * --------------------------------
 * A band is 232 px tall; 3DS screens are 240. We can therefore display
 * a whole band at scale 1, but not at ×2 (464 px). The ×2 mode is a
 * ZOOM: it shows a sub-part of the band.
 *
 * This is not a defect but a gameplay choice:
 *   - FIT / PIXEL_1X: the player sees THE WHOLE band; it is the default
 *     mode, closest to the readable behavior.
 *   - XBRZ2_CROP: crisp pixel-art rendering, but only a window of the
 *     band is visible (120 source px tall). The cropping can follow
 *     the ball.
 */

#ifndef PINBALL_PORT_VIEW_POLICY_H
#define PINBALL_PORT_VIEW_POLICY_H

#ifdef __cplusplus
extern "C" {
#endif

/* Presentation modes. */
typedef enum {
    /* The band is scaled (non-integer) to fill the screen.
     * The whole band is visible. */
    PINBALL_VIEW_FIT = 0,

    /* 1:1 centered, black bars around. The whole band is visible,
     * crisp pixels. */
    PINBALL_VIEW_PIXEL_1X = 1,

    /* ×2 pixel-art (xBRZ) then cropping: crisp rendering, but only one
     * window of the band is visible. */
    PINBALL_VIEW_XBRZ2_CROP = 2,

    PINBALL_VIEW_MODE_COUNT
} PinballViewMode;

/* Upscaling filter. */
typedef enum {
    PINBALL_FILTER_NEAREST = 0,
    PINBALL_FILTER_LINEAR = 1,
    PINBALL_FILTER_MODE_COUNT
} PinballFilterMode;

/* Rectangles in source pixels and destination pixels. */
typedef struct {
    int x;
    int y;
    int w;
    int h;
} PinballRect;

/* The full presentation plan. */
typedef struct {
    /* Source region (PPU framebuffer) to sample. */
    PinballRect source;

    /* Destination region (screen) to place it into. */
    PinballRect dest;

    /* Effective upscaling factor (source -> dest). */
    int scaleNum;
    int scaleDen;

    /* Filter to apply. */
    PinballFilterMode filter;

    /* True if the mode requires a prior xBRZ ×2 upscale. */
    int needsXbrz2;

    /* True if the source is fully visible (hence no vertical
     * cropping needed). */
    int showsWholeBand;
} PinballViewPlan;

/* Dimensions of the source (the band) and of the target (the screen). */
typedef struct {
    int srcWidth;
    int srcHeight;
    int dstWidth;
    int dstHeight;
    PinballViewMode mode;
    PinballFilterMode filter;
    /* For XBRZ2_CROP: position of the window within the source, in source
     * pixels. If srcHeight is 232 and the window is 120, this
     * scrollY ∈ [0, 112]. */
    int cropScrollY;
} PinballViewRequest;

/* Builds the presentation plan. Returns 0 on invalid parameters
 * (and fills `out` with a neutral plan). */
int PinballView_BuildPlan(const PinballViewRequest* req, PinballViewPlan* out);

/* Readable mode name (for the options menu and the logs). */
const char* PinballView_ModeName(PinballViewMode mode);

/* Does this mode allow a driven vertical crop (by the
 * position of the ball)? */
int PinballView_ModeAllowsScroll(PinballViewMode mode);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_VIEW_POLICY_H */
