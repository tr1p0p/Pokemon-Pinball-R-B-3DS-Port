/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Politique de présentation — implémentation. Voir view_policy.h.
 *
 * Fonction pure, sans dépendance au SDK : testable sur l'hôte.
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
        return "Inconnu";
    }
    return kModeNames[mode];
}

int PinballView_ModeAllowsScroll(PinballViewMode mode) {
    /* Seul le mode xBRZ ×2 recadre : les autres montrent toute la bande,
     * donc il n'y a rien à faire défiler. */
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

    /* La destination est l'écran entier : on centre la source dedans. */
    out->dest.x = 0;
    out->dest.y = 0;
    out->dest.w = req->dstWidth;
    out->dest.h = req->dstHeight;
    out->filter = req->filter;

    switch (req->mode) {
        case PINBALL_VIEW_FIT: {
            /* On met à l'échelle pour REMPLIR l'écran, en conservant le
             * ratio d'aspect. La bande entière reste visible : c'est la
             * propriété importante de ce mode. */
            int srcW = req->srcWidth;
            int srcH = req->srcHeight;
            int dstW = req->dstWidth;
            int dstH = req->dstHeight;

            /* Plus grand facteur tenant dans les deux dimensions. */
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
            /* 1:1, centré. Si la source est plus grande que la cible, on
             * ne peut pas tout montrer : on rogne alors au centre. */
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
            /* On upscale ×2 (xBRZ) puis on recadre pour remplir l'écran.
             * La fenêtre source fait donc dstWidth/2 x dstHeight/2 pixels
             * sources (arrondis). */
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
