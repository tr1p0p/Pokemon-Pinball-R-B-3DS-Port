/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Test hôte de la politique de présentation.
 *
 * Vérifie les propriétés qui comptent pour le gameplay :
 *   - en FIT et PIXEL_1X, toute la bande doit être visible ;
 *   - en XBRZ2_CROP, la fenêtre doit être plus petite que la bande et
 *     le recadrage doit rester dans les bornes ;
 *   - la destination doit toujours être centrée et contenue dans l'écran ;
 *   - les dimensions doivent être cohérentes (pas de rectangle inversé).
 *
 * Aucun SDK requis : la politique est une fonction pure.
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
            fprintf(stderr, "  ECHEC %s:%d : ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                      \
            fprintf(stderr, "\n");                             \
            gFailures++;                                       \
        }                                                      \
    } while (0)

/* Rectangle valide et contenu dans la cible. */
static void check_plan_sane(const char* label, const PinballViewRequest* req,
                            const PinballViewPlan* p) {
    CHECK(p->source.w > 0 && p->source.h > 0,
          "%s : source degenerate (%d x %d)", label, p->source.w, p->source.h);
    CHECK(p->dest.w > 0 && p->dest.h > 0,
          "%s : dest degenerate (%d x %d)", label, p->dest.w, p->dest.h);
    CHECK(p->source.x >= 0 && p->source.y >= 0,
          "%s : source negative (%d, %d)", label, p->source.x, p->source.y);
    CHECK(p->source.x + p->source.w <= req->srcWidth,
          "%s : source deborde en X (%d + %d > %d)",
          label, p->source.x, p->source.w, req->srcWidth);
    CHECK(p->source.y + p->source.h <= req->srcHeight,
          "%s : source deborde en Y (%d + %d > %d)",
          label, p->source.y, p->source.h, req->srcHeight);
    CHECK(p->dest.x >= 0 && p->dest.y >= 0,
          "%s : dest negative (%d, %d)", label, p->dest.x, p->dest.y);
    CHECK(p->dest.x + p->dest.w <= req->dstWidth,
          "%s : dest deborde en X (%d + %d > %d)",
          label, p->dest.x, p->dest.w, req->dstWidth);
    CHECK(p->dest.y + p->dest.h <= req->dstHeight,
          "%s : dest deborde en Y (%d + %d > %d)",
          label, p->dest.x, p->dest.h, req->dstHeight);
}

/* --- FIT : toute la bande visible, ratio d'aspect conserve --------- */
static void test_fit(void) {
    /* Les deux cibles 3DS, pour les deux bandes. */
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

        CHECK(PinballView_BuildPlan(&req, &plan) == 1, "FIT : BuildPlan a echoue");
        check_plan_sane("FIT", &req, &plan);
        CHECK(plan.showsWholeBand == 1,
              "FIT bande %d : devrait montrer toute la bande", i);
        CHECK(plan.source.w == BOARD_WIDTH && plan.source.h == bandH[i],
              "FIT bande %d : source (%d x %d) au lieu de (%d x %d)",
              i, plan.source.w, plan.source.h, BOARD_WIDTH, bandH[i]);
        /* Ratio d'aspect conserve a +/- 1 px. */
        const long lhs = (long)plan.dest.w * bandH[i];
        const long rhs = (long)plan.dest.h * BOARD_WIDTH;
        const long diff = lhs > rhs ? lhs - rhs : rhs - lhs;
        CHECK(diff <= (long)bandH[i],
              "FIT bande %d : ratio daspect non conserve (%d x %d pour %d x %d)",
              i, plan.dest.w, plan.dest.h, BOARD_WIDTH, bandH[i]);
    }
}

/* --- PIXEL_1X : pixels nets, toute la bande visible ----------------- */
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
              "PIXEL_1X : BuildPlan a echoue");
        check_plan_sane("PIXEL_1X", &req, &plan);
        CHECK(plan.showsWholeBand == 1,
              "PIXEL_1X bande %d : devrait montrer toute la bande", i);
        CHECK(plan.scaleNum == 1 && plan.scaleDen == 1,
              "PIXEL_1X bande %d : echelle %d/%d au lieu de 1/1",
              i, plan.scaleNum, plan.scaleDen);
        CHECK(plan.source.w == BOARD_WIDTH,
              "PIXEL_1X bande %d : source %d au lieu de %d",
              i, plan.source.w, BOARD_WIDTH);
        /* La bande de 232 tient dans 240 : rien ne doit etre rogne. */
        CHECK(plan.source.h == bandH[i],
              "PIXEL_1X bande %d : source.h %d au lieu de %d",
              i, plan.source.h, bandH[i]);
        /* Centrage horizontal (bandes noires). */
        CHECK(plan.dest.x == (dsts[i][0] - BOARD_WIDTH) / 2,
              "PIXEL_1X bande %d : dest.x %d au lieu de %d",
              i, plan.dest.x, (dsts[i][0] - BOARD_WIDTH) / 2);
    }
}

/* --- XBRZ2_CROP : fenetre recadree, scroll borne ------------------- */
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
                  "XBRZ2_CROP : BuildPlan a echoue");
            check_plan_sane("XBRZ2_CROP", &req, &plan);
            CHECK(plan.needsXbrz2 == 1, "XBRZ2_CROP : needsXbrz2 non pose");
            CHECK(plan.scaleNum == 2 && plan.scaleDen == 1,
                  "XBRZ2_CROP : echelle %d/%d au lieu de 2/1",
                  plan.scaleNum, plan.scaleDen);
            /* La destination fait exactement 2x la fenetre source. */
            CHECK(plan.dest.w == plan.source.w * 2 &&
                  plan.dest.h == plan.source.h * 2,
                  "XBRZ2_CROP : dest (%d x %d) n'est pas 2x source (%d x %d)",
                  plan.dest.w, plan.dest.h, plan.source.w, plan.source.h);
            /* La fenetre est plus petite que la bande (c'est un zoom). */
            CHECK(plan.source.h < bandH[i],
                  "XBRZ2_CROP bande %d : fenetre %d >= bande %d",
                  i, plan.source.h, bandH[i]);
            /* Le scroll est borne dans la source. */
            CHECK(plan.source.y >= 0 &&
                  plan.source.y + plan.source.h <= bandH[i],
                  "XBRZ2_CROP bande %d : scroll %d hors bornes",
                  i, plan.source.y);
        }
    }

    /* Le scroll doit suivre la bille : extremes verifies. */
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
    CHECK(plan.source.y == 0, "XBRZ2_CROP : scroll 0 devrait donner source.y 0");

    req.cropScrollY = 100000;
    PinballView_BuildPlan(&req, &plan);
    CHECK(plan.source.y + plan.source.h == BOARD_BAND_TOP_HEIGHT,
          "XBRZ2_CROP : scroll borne en fin de bande (y=%d h=%d)",
          plan.source.y, plan.source.h);
}

/* --- Cas invalides -------------------------------------------------- */
static void test_invalid(void) {
    PinballViewRequest req;
    PinballViewPlan plan;
    memset(&req, 0, sizeof(req));

    CHECK(PinballView_BuildPlan(NULL, &plan) == 0, "NULL : devrait echouer");
    CHECK(PinballView_BuildPlan(&req, NULL) == 0, "NULL plan : devrait echouer");

    req.srcWidth = 0;
    req.srcHeight = 100;
    req.dstWidth = 400;
    req.dstHeight = 240;
    CHECK(PinballView_BuildPlan(&req, &plan) == 0,
          "srcWidth 0 : devrait echouer");

    req.srcWidth = 240;
    req.srcHeight = 232;
    req.dstWidth = 400;
    req.dstHeight = 240;
    req.mode = (PinballViewMode)99;
    CHECK(PinballView_BuildPlan(&req, &plan) == 0,
          "mode invalide : devrait echouer");
}

/* --- Geometrie du split --------------------------------------------- */
static void test_board_split(void) {
    CHECK(BOARD_HEIGHT == 448, "hauteur de board %d au lieu de 448", BOARD_HEIGHT);
    CHECK(BOARD_WIDTH == 240, "largeur de board %d au lieu de 240", BOARD_WIDTH);
    CHECK(BOARD_SPLIT_Y == 232, "frontiere %d au lieu de 232", BOARD_SPLIT_Y);
    CHECK(BOARD_SPLIT_Y % 8 == 0, "la frontiere doit etre alignee tuile");
    CHECK(BOARD_BAND_TOP_HEIGHT + BOARD_BAND_BOTTOM_HEIGHT == BOARD_HEIGHT,
          "les bandes ne couvrent pas toute la board");
    CHECK(BOARD_BAND_OF_Y(0) == BOARD_BAND_TOP, "Y 0 doit etre en bande haute");
    CHECK(BOARD_BAND_OF_Y(231) == BOARD_BAND_TOP, "Y 231 doit etre en bande haute");
    CHECK(BOARD_BAND_OF_Y(232) == BOARD_BAND_BOTTOM, "Y 232 doit etre en bande basse");
    CHECK(BOARD_BAND_OF_Y(447) == BOARD_BAND_BOTTOM, "Y 447 doit etre en bande basse");
    /* Les flippers et le drain sont dans la bande basse. */
    CHECK(BOARD_BAND_OF_Y(BOARD_Y_FLIPPER_PIVOT) == BOARD_BAND_BOTTOM,
          "les flippers doivent etre en bande basse");
    CHECK(BOARD_BAND_OF_Y(BOARD_Y_DRAIN) == BOARD_BAND_BOTTOM,
          "le drain doit etre en bande basse");
}

int main(void) {
    printf("=== Politique de presentation ===\n");
    test_fit();
    test_pixel_1x();
    test_xbrz2_crop();
    test_invalid();
    test_board_split();

    if (gFailures == 0) {
        printf("TOUS LES TESTS PASSENT\n");
        return 0;
    }
    printf("%d ECHEC(S)\n", gFailures);
    return 1;
}
