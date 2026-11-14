/*
 * field_select_layout_3ds.c — R3b : field select, 2 miniatures côte à
 * côte, exprimé comme UNE TABLE de layout (modèle JVPPBPort).
 *
 * SOURCE DE VÉRITÉ : Refs/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout) — constantes, pièces, bordure, cadres, dim.
 * Le moteur qui compose est platform/3ds/source/layout_engine_3ds.c.
 *
 * Le contenu vanilla du canvas n'est PAS rendu avant : comme dans
 * PortRenderBegin (ppu.c L1145), un layout REMPLACE la scène entière.
 *
 * COORDONNÉES : canvas 256×448 verbatim (voir layout_engine_3ds.h) —
 * leurs nombres ne sont pas recalculés, seulement recentrés sur nos 2
 * écrans par le moteur (ox 72 / 32).
 */

#include <3ds.h>
#include <citro2d.h>

#include "main.h"               /* gMain.selectedField */
#include "constants/fields.h"   /* FIELD_RUBY, MAIN_FIELD_COUNT */
#include "layout_engine_3ds.h"

/* --- Constantes verbatim layouts.c L262-276 ----------------------------- */
#define FS_MARGIN 8
#define FS_PREVIEW_W ((LV_CANVAS_W - 3 * FS_MARGIN) / 2)                    /* 116 */
#define FS_PREVIEW_H (LV_CANVAS_H * FS_PREVIEW_W / LV_CANVAS_W)            /* 203 */
#define FS_PREVIEW_X(field) (FS_MARGIN + (field) * (FS_PREVIEW_W + FS_MARGIN)) /* 8 / 132 */
#define FS_PREVIEW_Y 48
#define FS_TAB_X 44   /* la tuile de l'onglet sur la carte GBA (décalée de 104 pour Sapphire) */
#define FS_TAB_Y 27
#define FS_TAB_W 50
#define FS_TAB_H 12
#define FS_TAB_DX(field) (FS_PREVIEW_X(field) + (FS_PREVIEW_W - FS_TAB_W) / 2)
#define FS_SPEED_Y (FS_PREVIEW_Y + FS_PREVIEW_H + 24)
#define FS_SPEED_W 88
#define FS_SPEED_H 36
#define FS_ORANGE 0xFFE89028u
#define FS_DARK   0xFF282830u
#define FS_DIM    110   /* luminosité de la table non choisie, sur 256 */
#define FS_DIM_EVY 9    /* à peu près la même, fondu façon GBA */

static const uint32_t sFieldBorder[3][2] = {
    { 0xFF5A5A5Au, 4 }, { 0xFFADFFC6u, 1 }, { 0xFF42E773u, 5 },
};

static LvPiece sPieces[4];
/* 12 bordure + par champ (aplat + illustration vanilla + 4 barres de
 * cadre) = 6, ×2 champs, + 2 panneau de la box Ball Speed. */
static LvImage sImages[12 + 2 * 6 + 2];

/* Illustration d'un board dans l'écran GBA vanilla — décodée depuis
 * gFieldSelectWindowTilemap (BG2, charblock 2 = gFieldSelectMiniFields
 * gfx) : la carte occupe x 32..104 / 136..208 ; son INTÉRIEUR illustré
 * va de y 40 à 144 (le dessus 32..40 porte l'étiquette RUBIS/SAPHIR du
 * jeu — exclue ici, elle est déjà dessinée par la pièce languette, sinon
 * doublon de calques).
 *
 * ON RECADRE EN 60×105 : le cadre FS_PREVIEW fait 116×203 = ratio 4/7
 * exact, et 60/105 = 4/7 aussi → remplissage total avec UNE SEULE
 * échelle (×1,933) dans les deux axes, donc aucune déformation.
 * Étirer 72×112 donnerait +12,5 % de distorsion verticale. */
#define FS_BOARD_W 60
#define FS_BOARD_H 105
#define FS_BOARD_X(f) (38 + (f) * 104)
#define FS_BOARD_Y 40

/* --- Helpers transposés de layouts.c ------------------------------------ */
static void SetRect(LvImage *im, int x, int y, int w, int h, uint32_t color)
{
    *im = (LvImage){ .pixels = NULL, .color = color, .w = (int16_t)w,
                     .h = (int16_t)h, .dx = (int16_t)x, .dy = (int16_t)y,
                     .brightness = 256 };
}

/* Cadre de 2 px autour de la miniature : 4 barres (L314-320). */
static int SetFrame(LvImage *im, int x, int y, int w, int h, uint32_t color,
                    int brightness)
{
    SetRect(&im[0], x - 2, y - 2, w + 4, 2, color);
    SetRect(&im[1], x - 2, y + h, w + 4, 2, color);
    SetRect(&im[2], x - 2, y, 2, h, color);
    SetRect(&im[3], x + w, y, 2, h, color);
    im[0].brightness = im[1].brightness = im[2].brightness = im[3].brightness =
        (uint16_t)brightness;
    return 4;
}

/* --- La table ----------------------------------------------------------- */
bool FieldSelectLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    const int w = LV_CANVAS_W, h = LV_CANVAS_H;
    const int chosen = (int)gMain.selectedField;
    LvLayout l;
    int n = 0, i, field, edge = 0;

    /* Pièces — layouts.c L305-311 : header, 2 onglets de nom, box Ball
     * Speed. `darken` et le `sx` de la box dépendent du choix (L341-365). */
    sPieces[0] = (LvPiece){ 0, 0, 240, 14, 8, 16,
                            (uint8_t)(LV_LAYER_BG(0) | LV_LAYER_BG(1) | LV_LAYER_BG(2)),
                            0, 0, 0, 0, 0 };
    sPieces[1] = (LvPiece){ FS_TAB_X, FS_TAB_Y, FS_TAB_W, FS_TAB_H,
                            FS_TAB_DX(0), FS_PREVIEW_Y - 2, LV_LAYER_BG(0),
                            1, 0, 0, 0, 0 };
    sPieces[2] = (LvPiece){ FS_TAB_X + 104, FS_TAB_Y, FS_TAB_W, FS_TAB_H,
                            FS_TAB_DX(1), FS_PREVIEW_Y - 2, LV_LAYER_BG(0),
                            1, 0, 0, 0, 0 };
    sPieces[3] = (LvPiece){ 0, 70, FS_SPEED_W, FS_SPEED_H,
                            (LV_CANVAS_W - FS_SPEED_W) / 2, FS_SPEED_Y,
                            LV_LAYER_OBJ, 1, 1, 0, 0, 0 };
    sPieces[1].darken = (chosen == 0) ? 0 : FS_DIM_EVY;
    sPieces[2].darken = (chosen == 1) ? 0 : FS_DIM_EVY;
    sPieces[3].sx = (chosen == FIELD_RUBY) ? 24 : 128;

    /* Bordure 3 × 4 barres, au bord du canvas (L331-340). */
    for (i = 0; i < 3; i++) {
        int t = (int)sFieldBorder[i][1];
        uint32_t c = sFieldBorder[i][0];
        SetRect(&sImages[n++], edge, edge, w - 2 * edge, t, c);
        SetRect(&sImages[n++], edge, h - edge - t, w - 2 * edge, t, c);
        SetRect(&sImages[n++], edge, edge, t, h - 2 * edge, c);
        SetRect(&sImages[n++], w - edge - t, edge, t, h - 2 * edge, c);
        edge += t;
    }

    /* Les 2 miniatures : aplat + l'illustration VANILLA du board (repli
     * obligatoire : les photos table_photo_3ds ne se remplissent qu'après
     * une partie, et le résultat étiré est moche) + cadre orange. */
    for (field = 0; field < 2; field++) {
        /* 72×112 → contain dans 116×203 : proportion gardée, centrée. */
        const int ah = FS_PREVIEW_W * FS_BOARD_H / FS_BOARD_W;
        const int ay = FS_PREVIEW_Y + (FS_PREVIEW_H - ah) / 2;
        int brightness = (field == chosen) ? 256 : FS_DIM;

        sImages[n] = (LvImage){
            .color = FS_DARK,
            .w = FS_PREVIEW_W, .h = FS_PREVIEW_H,
            .dx = FS_PREVIEW_X(field), .dy = FS_PREVIEW_Y,
            .dw = FS_PREVIEW_W, .dh = FS_PREVIEW_H,
            .brightness = 256,
        };
        n++;
        sImages[n] = (LvImage){
            .fromScreen = 1,
            .srcX = (int16_t)FS_BOARD_X(field), .srcY = FS_BOARD_Y,
            .srcW = FS_BOARD_W, .srcH = FS_BOARD_H,
            .w = FS_PREVIEW_W, .h = (int16_t)ah,
            .dx = FS_PREVIEW_X(field), .dy = (int16_t)ay,
            .dw = FS_PREVIEW_W, .dh = (int16_t)ah,
            .brightness = (uint16_t)brightness,
        };
        n++;
        n += SetFrame(&sImages[n], FS_PREVIEW_X(field), FS_PREVIEW_Y,
                      FS_PREVIEW_W, FS_PREVIEW_H, FS_ORANGE, brightness);
    }

    /* Panneau de la box Ball Speed, dès qu'elle est montrée (L356-362). */
    {
        int x = (LV_CANVAS_W - FS_SPEED_W) / 2 - 4;
        SetRect(&sImages[n++], x, FS_SPEED_Y - 4, FS_SPEED_W + 8,
                FS_SPEED_H + 8, FS_ORANGE);
        SetRect(&sImages[n++], x + 2, FS_SPEED_Y - 2, FS_SPEED_W + 4,
                FS_SPEED_H + 4, FS_DARK);
    }

    l = (LvLayout){
        .fillBg = 0, .fillX = 16, .fillY = 56, .fillW = 8, .fillH = 8,
        .image = NULL,
        /* BG1 = le FrameShadow, que le jeu mélange à 50 % sur BG2
         * (RenderFieldSelectSprites : BLDCNT BLEND 8/8). Notre
         * compositeur natif ne fait pas ce blend → peint opaque →
         * il recouvre l'illustration. Écarté ici. */
        .screenLayers = LV_LAYER_BG(0) | LV_LAYER_BG(2) | LV_LAYER_OBJ,
        .pieceCount = 4, .pieces = sPieces,
        .imageCount = n, .images = sImages,
        .tileCount = 0, .tiles = NULL,
    };
    return LvDraw(&l, top, bot);
}
