/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Presentation policy — implementation. See view_policy.h.
 *
 * Pure function, no SDK dependency: testable on the host.
 */

#include "view/view_policy.h"

#include <stdint.h>
#include <string.h>

static const char* const kModeNames[PINBALL_VIEW_MODE_COUNT] = {
    "Fit",
    "Pixel 1:1",
    "xBRZ x2",
};

const char* PinballView_ModeName(PinballViewMode mode) {
    if ((int)mode < 0 || (int)mode >= PINBALL_VIEW_MODE_COUNT) {
        return "Unknown";
    }
    return kModeNames[mode];
}

int PinballView_ModeAllowsScroll(PinballViewMode mode) {
    /* Only the xBRZ ×2 mode crops: the others show the whole band,
     * so there is nothing to scroll. */
    return mode == PINBALL_VIEW_XBRZ2_CROP;
}

int PinballView_BuildPlan(const PinballViewRequest* req, PinballViewPlan* out) {
    if (req == NULL || out == NULL) {
        return 0;
    }

    memset(out, 0, sizeof(*out));

    if (req->srcWidth <= 0 || req->srcHeight <= 0 ||
        req->dstWidth <= 0 || req->dstHeight <= 0) {
        return 0;
    }

    /* The destination is the whole screen: we center the source within it. */
    out->dest.x = 0;
    out->dest.y = 0;
    out->dest.w = req->dstWidth;
    out->dest.h = req->dstHeight;
    out->filter = req->filter;

    switch (req->mode) {
        case PINBALL_VIEW_FIT: {
            /* We scale to FILL the screen while preserving the
             * aspect ratio. The whole band stays visible: that is the
             * important property of this mode. */
            int srcW = req->srcWidth;
            int srcH = req->srcHeight;
            int dstW = req->dstWidth;
            int dstH = req->dstHeight;

            /* Largest factor fitting within both dimensions. */
            int num = dstW;
            int den = srcW;
            if ((int64_t)srcH * num > (int64_t)dstH * den) {
                num = dstH;
                den = srcH;
            }

            int scaledW = (srcW * num) / den;
            int scaledH = (srcH * num) / den;

            out->source.x = 0;
            out->source.y = 0;
            out->source.w = srcW;
            out->source.h = srcH;
            out->dest.w = scaledW;
            out->dest.h = scaledH;
            out->dest.x = (dstW - scaledW) / 2;
            out->dest.y = (dstH - scaledH) / 2;
            out->scaleNum = num;
            out->scaleDen = den;
            out->showsWholeBand = 1;
            break;
        }

        case PINBALL_VIEW_PIXEL_1X: {
            /* 1:1, centered. If the source is larger than the target, we
             * cannot show everything: we then crop at the center. */
            int srcW = req->srcWidth;
            int srcH = req->srcHeight;

            if (srcW <= req->dstWidth && srcH <= req->dstHeight) {
                out->source.x = 0;
                out->source.y = 0;
                out->source.w = srcW;
                out->source.h = srcH;
                out->dest.w = srcW;
                out->dest.h = srcH;
                out->dest.x = (req->dstWidth - srcW) / 2;
                out->dest.y = (req->dstHeight - srcH) / 2;
                out->showsWholeBand = 1;
            } else {
                int w = srcW < req->dstWidth ? srcW : req->dstWidth;
                int h = srcH < req->dstHeight ? srcH : req->dstHeight;
                out->source.x = (srcW - w) / 2;
                out->source.y = (srcH - h) / 2;
                out->source.w = w;
                out->source.h = h;
                out->dest.w = w;
                out->dest.h = h;
                out->dest.x = (req->dstWidth - w) / 2;
                out->dest.y = (req->dstHeight - h) / 2;
                out->showsWholeBand = (srcH <= req->dstHeight);
            }
            out->scaleNum = 1;
            out->scaleDen = 1;
            break;
        }

        case PINBALL_VIEW_XBRZ2_CROP: {
            /* We upscale ×2 (xBRZ) then crop to fill the screen.
             * The source window is therefore dstWidth/2 x dstHeight/2
             * source pixels (rounded). */
            int winW = (req->dstWidth + 1) / 2;
            int winH = (req->dstHeight + 1) / 2;

            if (winW > req->srcWidth) {
                winW = req->srcWidth;
            }
            if (winH > req->srcHeight) {
                winH = req->srcHeight;
            }

            int scrollY = req->cropScrollY;
            if (scrollY < 0) {
                scrollY = 0;
            }
            if (scrollY > req->srcHeight - winH) {
                scrollY = req->srcHeight - winH;
            }
            if (scrollY < 0) {
                scrollY = 0;
            }

            out->source.x = 0;
            out->source.y = scrollY;
            out->source.w = winW;
            out->source.h = winH;
            out->dest.w = winW * 2;
            out->dest.h = winH * 2;
            out->dest.x = (req->dstWidth - out->dest.w) / 2;
            out->dest.y = (req->dstHeight - out->dest.h) / 2;
            out->scaleNum = 2;
            out->scaleDen = 1;
            out->needsXbrz2 = 1;
            out->showsWholeBand = (winH >= req->srcHeight);
            break;
        }

        case PINBALL_VIEW_MODE_COUNT:
        default:
            return 0;
    }

    return 1;
}
