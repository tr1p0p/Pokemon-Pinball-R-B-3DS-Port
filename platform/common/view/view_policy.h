/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Politique de présentation : comment une bande de board (240 x 232 px)
 * est affichée sur un écran 3DS (400x240 en haut, 320x240 en bas).
 *
 * Cette politique est une FONCTION PURE : mêmes entrées ⇒ même sortie,
 * sans dépendance au SDK. Elle est donc testable sur l'hôte, exactement
 * comme `top_view_3ds.c` chez zelda-tmc-3ds.
 *
 * CONTEXTE — la tension à trancher
 * --------------------------------
 * Une bande fait 232 px de haut ; les écrans 3DS en font 240. On peut donc
 * theoretically afficher une bande entière à l'échelle 1, mais pas à ×2
 * (464 px). Le mode ×2 est un ZOOM : il montre une sous-partie de la
 * bande.
 *
 * Ce n'est pas un défaut mais un choix de gameplay :
 *   - FIT / PIXEL_1X : le joueur voit TOUTE la bande ; c'est le mode par
 *     défaut, le plus proche du comportement lisible.
 *   - XBRZ2_CROP : rendu pixel-art net, mais on ne voit qu'une fenêtre
 *     (120 px sources de haut). Le recadrage peut suivre la bille.
 */

#ifndef PINBALL_PORT_VIEW_POLICY_H
#define PINBALL_PORT_VIEW_POLICY_H

#ifdef __cplusplus
extern "C" {
#endif

/* Modes de présentation. */
typedef enum {
    /* La bande est mise à l'échelle (non entier) pour remplir l'écran.
     * Toute la bande est visible. */
    PINBALL_VIEW_FIT = 0,

    /* 1:1 centré, bandes noires autour. Toute la bande est visible,
     * pixels nets. */
    PINBALL_VIEW_PIXEL_1X = 1,

    /* ×2 pixel-art (xBRZ) puis recadrage : rendu net, mais seule une
     * fenêtre de la bande est visible. */
    PINBALL_VIEW_XBRZ2_CROP = 2,

    PINBALL_VIEW_MODE_COUNT
} PinballViewMode;

/* Filtre de l'agrandissement. */
typedef enum {
    PINBALL_FILTER_NEAREST = 0,
    PINBALL_FILTER_LINEAR = 1,
    PINBALL_FILTER_MODE_COUNT
} PinballFilterMode;

/* Rectangles en pixels sources et en pixels de destination. */
typedef struct {
    int x;
    int y;
    int w;
    int h;
} PinballRect;

/* Le plan de présentation complet. */
typedef struct {
    /* Zone de la source (framebuffer PPU) à prélever. */
    PinballRect source;

    /* Zone de la destination (écran) où la poser. */
    PinballRect dest;

    /* Facteur d'agrandissement effectif (source -> dest). */
    int scaleNum;
    int scaleDen;

    /* Filtre à appliquer. */
    PinballFilterMode filter;

    /* Vrai si le mode demande un upscale xBRZ ×2 préalable. */
    int needsXbrz2;

    /* Vrai si la source est entièrement visible (donc pas de recadrage
     * vertical nécessaire). */
    int showsWholeBand;
} PinballViewPlan;

/* Dimensions de la source (la bande) et de la cible (l'écran). */
typedef struct {
    int srcWidth;
    int srcHeight;
    int dstWidth;
    int dstHeight;
    PinballViewMode mode;
    PinballFilterMode filter;
    /* Pour XBRZ2_CROP : position de la fenêtre dans la source, en pixels
     * sources. Si srcHeight est 232 et que la fenêtre fait 120, ce
     * scrollY ∈ [0, 112]. */
    int cropScrollY;
} PinballViewRequest;

/* Construit le plan de présentation. Renvoie 0 en cas de paramètres
 * invalides (et remplit `out` avec un plan neutre). */
int PinballView_BuildPlan(const PinballViewRequest* req, PinballViewPlan* out);

/* Nom lisible du mode (pour le menu d'options et les logs). */
const char* PinballView_ModeName(PinballViewMode mode);

/* Est-ce que ce mode autorise un recadrage vertical piloté (par la
 * position de la bille) ? */
int PinballView_ModeAllowsScroll(PinballViewMode mode);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_VIEW_POLICY_H */
