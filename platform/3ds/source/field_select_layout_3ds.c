/*
 * field_select_layout_3ds.c — R3b: field select, 2 thumbnails side by
 * side, expressed as ONE layout table (modeled on JVPPBPort).
 *
 * SOURCE OF TRUTH: upstream/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout) — constants, pieces, border, frames, dim.
 * The composing engine is platform/3ds/source/layout_engine_3ds.c.
 *
 * The vanilla canvas content is NOT rendered beforehand: as in
 * PortRenderBegin (ppu.c L1145), a layout REPLACES the whole scene.
 *
 * COORDINATES: canvas 256×448 verbatim (see layout_engine_3ds.h) —
 * their numbers are not recalculated, only recentered on our 2
 * screens by the engine (ox 72 / 32).
 */

#include <3ds.h>
#include <citro2d.h>

#include "main.h"               /* gMain.selectedField */
#include "constants/fields.h"   /* FIELD_RUBY, MAIN_FIELD_COUNT */
#include "layout_engine_3ds.h"

/* --- Constants verbatim layouts.c L262-276 ----------------------------- */
#define FS_MARGIN 8
#define FS_PREVIEW_W ((LV_CANVAS_W - 3 * FS_MARGIN) / 2)                    /* 116 */
#define FS_PREVIEW_H (LV_CANVAS_H * FS_PREVIEW_W / LV_CANVAS_W)            /* 203 */
#define FS_PREVIEW_X(field) (FS_MARGIN + (field) * (FS_PREVIEW_W + FS_MARGIN)) /* 8 / 132 */
#define FS_PREVIEW_Y 48
#define FS_TAB_X 44   /* the tab tile on the GBA map (offset by 104 for Sapphire) */
#define FS_TAB_Y 27
#define FS_TAB_W 50
#define FS_TAB_H 12
#define FS_TAB_DX(field) (FS_PREVIEW_X(field) + (FS_PREVIEW_W - FS_TAB_W) / 2)
#define FS_SPEED_Y (FS_PREVIEW_Y + FS_PREVIEW_H + 24)
#define FS_SPEED_W 88
#define FS_SPEED_H 36
#define FS_ORANGE 0xFFE89028u
#define FS_DARK   0xFF282830u
#define FS_DIM    110   /* brightness of the unchosen table, out of 256 */
#define FS_DIM_EVY 9    /* roughly the same, GBA-style fade */

static const uint32_t sFieldBorder[3][2] = {
    { 0xFF5A5A5Au, 4 }, { 0xFFADFFC6u, 1 }, { 0xFF42E773u, 5 },
};

static LvPiece sPieces[4];
/* 12 border + per field (flat fill + vanilla illustration + 4 frame
 * bars) = 6, ×2 fields, + 2 panels of the Ball Speed box. */
static LvImage sImages[12 + 2 * 6 + 2];

/* Illustration of a board in the vanilla GBA screen — decoded from
 * gFieldSelectWindowTilemap (BG2, charblock 2 = gFieldSelectMiniFields
 * gfx): the map occupies x 32..104 / 136..208; its illustrated INTERIOR
 * goes from y 40 to 144 (the top 32..40 carries the game's RUBY/SAPPHIRE
 * label — excluded here, it is already drawn by the tab piece, otherwise
 * duplicate layers).
 *
 * WE REFRAME TO 60×105: the FS_PREVIEW frame is 116×203 = exactly the
 * 4/7 ratio, and 60/105 = 4/7 too → full fill with a SINGLE scale
 * (×1.933) on both axes, hence no distortion.
 * Stretching to 72×112 would give +12.5 % vertical distortion. */
#define FS_BOARD_W 60
#define FS_BOARD_H 105
#define FS_BOARD_X(f) (38 + (f) * 104)
#define FS_BOARD_Y 40

/* --- Helpers transposed from layouts.c ------------------------------------ */
static void SetRect(LvImage *im, int x, int y, int w, int h, uint32_t color)
{
    *im = (LvImage){ .pixels = NULL, .color = color, .w = (int16_t)w,
                     .h = (int16_t)h, .dx = (int16_t)x, .dy = (int16_t)y,
                     .brightness = 256 };
}

/* 2 px frame around the thumbnail: 4 bars (L314-320). */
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

/* --- The table ----------------------------------------------------------- */
bool FieldSelectLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    const int w = LV_CANVAS_W, h = LV_CANVAS_H;
    const int chosen = (int)gMain.selectedField;
    LvLayout l;
    int n = 0, i, field, edge = 0;

    /* Pieces — layouts.c L305-311: header, 2 name tabs, Ball Speed
     * box. `darken` and the box's `sx` depend on the choice (L341-365). */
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

    /* Border of 3 × 4 bars, at the canvas edge (L331-340). */
    for (i = 0; i < 3; i++) {
        int t = (int)sFieldBorder[i][1];
        uint32_t c = sFieldBorder[i][0];
        SetRect(&sImages[n++], edge, edge, w - 2 * edge, t, c);
        SetRect(&sImages[n++], edge, h - edge - t, w - 2 * edge, t, c);
        SetRect(&sImages[n++], edge, edge, t, h - 2 * edge, c);
        SetRect(&sImages[n++], w - edge - t, edge, t, h - 2 * edge, c);
        edge += t;
    }

    /* The 2 thumbnails: flat fill + the VANILLA board illustration
     * (mandatory fallback: the table_photo_3ds photos only fill after
     * a game, and the stretched result is ugly) + orange frame. */
    for (field = 0; field < 2; field++) {
        /* 72×112 → contain in 116×203: proportion kept, centered. */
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

    /* Panel of the Ball Speed box, as soon as it is shown (L356-362). */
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
        /* BG1 = the FrameShadow, which the game blends at 50 % over BG2
         * (RenderFieldSelectSprites: BLDCNT BLEND 8/8). Our native
         * compositor does not do that blend → painted opaque →
         * it covers the illustration. Skipped here. */
        .screenLayers = LV_LAYER_BG(0) | LV_LAYER_BG(2) | LV_LAYER_OBJ,
        .pieceCount = 4, .pieces = sPieces,
        .imageCount = n, .images = sImages,
        .tileCount = 0, .tiles = NULL,
    };
    return LvDraw(&l, top, bot);
}
