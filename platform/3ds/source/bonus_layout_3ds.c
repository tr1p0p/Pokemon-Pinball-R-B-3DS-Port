/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * bonus_layout_3ds.c — lane R3a deliverable 3: presentation of the BONUS
 * boards, re-expressed as ONE layout table (model: field_select_layout_3ds).
 *
 * SOURCE OF TRUTH: upstream/jvppbport/JVPPBPort/src/layouts.c
 *   L1031-1037: comment + BONUS_X 8 / BONUS_Y 254 / BONUS_DIM 77 /
 *                BONUS_FRAME 0xFFE6E6E6
 *   L1041-1043: sBonusPieces — the whole GBA screen placed at (8, 254)
 *   L1045-1048: sBonusLayout — fillBg -1, base = sBonusImage
 *   L1053-1065: BonusTable() — the table the ball comes from
 *   L1067-1090: MakeBonusImage() — dimmed photo then 2 px frame
 *                (frame loops L1084-1088)
 *   L1095-1098: PortWindowBarsFromEdge() → FALSE here = black bars
 *                (platform.c L536)
 *   L1123-1130: dispatch GAME_MAIN/IDLE + selectedField >=
 *                FIELD_BONUS_START
 * + ppu.c LayoutBegin L700 / LayoutScanline L744: order base → images →
 *   piece; fillUnder FALSE → Composite writes r->backdrop (L343) under the
 *   piece. The engine doing the composition is
 *   platform/3ds/source/layout_engine_3ds.c.
 *
 * The game already renders the GBA bonus scene itself (registers + bonus
 * field VRAM, port_BoardSplit_Set(0) outside RUBY/SAPPHIRE → normal
 * 240×160 GBA window, legacy path): this module does not REPROJECT it — the
 * engine renders it into its offscreen target (the layout piece), as
 * GpuRender_DrawScene(-1, …) used to do live. Nothing here touches the game
 * registers or the PPU: the sFrame buffer stays pixel-identical (invariant
 * A3), only the projection changes.
 *
 * As in PortRenderBegin (ppu.c L1145), this layout REPLACES the whole
 * scene: the presenter does NOT compose the vanilla canvas beforehand.
 *
 * COORDINATES: canvas 256×448 verbatim (layout_engine_3ds.h) — their
 * numbers are not recomputed, the engine recenters on our 2 screens
 * (ox 72 top / 32 bottom). The piece (dy 254, height 160) falls entirely
 * BELOW the 240 hinge → bottom screen alone; the photo spans both.
 * The ox bars stay the black of the LvDraw clear, consistent with
 * PortWindowBarsFromEdge (FALSE → 0xFF000000).
 *
 * OOM fallback: LvDraw false = the offscreen 256×256 target (VRAM) could
 * not be allocated — lvTargets is the FIRST step of LvDraw, so no draw has
 * taken place and the presenter can fall back to the vanilla scene.
 */

#include <3ds.h>
#include <citro2d.h>

#include "main.h"             /* gMain.mainState / selectedField */
#include "port/gba_mem.h"     /* gIoMem (live DISPCNT), gBgPltt (backdrop) */
#include "table_photo_3ds.h"  /* frozen table photo (+ TABLE_PHOTO_*) */
#include "layout_engine_3ds.h"

#include "bonus_layout_3ds.h"

/* --- Verbatim constants from layouts.c L1034-1037 ---------------------- */
#define BONUS_X 8
#define BONUS_Y 254
#define BONUS_DIM 77              /* table dimmed to 77/256 (L1036) */
#define BONUS_FRAME 0xFFE6E6E6u   /* symmetric grey: insensitive to the R↔B
                                   * swap that lvArgb does (0xAARRGGBB) */

/* 2 px frame around the piece: MakeBonusImage L1084-1088 repaints the
 * rectangle (BONUS_X−2, BONUS_Y−2, 240+4, 160+4), then its interior is
 * repainted by (3) and the piece (4) → one image + the piece = exactly
 * their 2 px edge, no need for the 4 bars of the field select. */
#define BONUS_FRAME_X (BONUS_X - 2)         /* 6   */
#define BONUS_FRAME_Y (BONUS_Y - 2)         /* 252 */
#define BONUS_FRAME_W (LV_SCREEN_W + 4)     /* 244 */
#define BONUS_FRAME_H (LV_SCREEN_H + 4)     /* 164 */

/* --- The table photo, placed on the 256×448 canvas ----------------------
 * The TABLE_PHOTO_* content of table_photo_3ds.h (OX 67.59, CW 264.83,
 * CH 463.45 texels) IS the 256×448 table scaled 240/232: reading the
 * ENTIRE 264×462 window recentred in it gives the same 256/264 factor on
 * both axes → no distortion, the whole table (their PORT_TABLE 256×448 at
 * (0,0), L1074-1083) fills the canvas.
 * The subtex returned by TablePhoto_ImageOf = BAND 0 alone 400×240:
 * stretching it over 448 lines would multiply Y by 448/240 (the R3a
 * limit). */
#define BONUS_PHOTO_X 68   /* OX 67.59 + (CW−264)/2 = 68.0 → ≥ OX ✓ */
#define BONUS_PHOTO_Y 0    /* the top of the photo is already at texel 0 */
#define BONUS_PHOTO_W 264  /* 4/7 exact = 256/448, as 462 = 7×66 */
#define BONUS_PHOTO_H 462  /* CH 463.45 usable */
/* shortcut: 1.45 texels at the bottom of the table skipped (0.3 %) —
 * recompute from TABLE_PHOTO_* if the capture changes scale or bands. */

static LvPiece sPiece;      /* L1042: the whole GBA screen at (8, 254) */
static LvImage sImages[3];  /* photo (optional) + frame + under the piece */

/* BG palette colour 0 = the GBA backdrop that the reference composes into
 * the EMPTY pixels of the piece (ppu.c L332 r->backdrop =
 * BgPaletteColor(0), written by Composite L339-343). The engine does not
 * do it on its own: without (3) the empty pixels would show the frame grey
 * (or black if fillUnder 0) — so we repaint colour 0 by hand, same 15→8 bit
 * conversion as the backdrop rect of gpu_render_3ds.c L646-651, but in
 * 0xAARRGGBB (lvArgb input). */
static uint32_t BonusBackdrop(void)
{
    const u16 c0 = gBgPltt[0];

    return 0xFF000000u
           | ((uint32_t)(((c0 & 31) << 3) | ((c0 & 31) >> 2)) << 16)
           | ((uint32_t)((((c0 >> 5) & 31) << 3) | (((c0 >> 5) & 31) >> 2)) << 8)
           | ((uint32_t)((((c0 >> 10) & 31) << 3) | (((c0 >> 10) & 31) >> 2)));
}

int BonusLayout_Active(void)
{
    return (gMain.mainState == STATE_GAME_MAIN
            || gMain.mainState == STATE_GAME_IDLE)
           && gMain.selectedField >= FIELD_BONUS_START;
}

bool BonusLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    C3D_RenderTarget *photo = NULL;
    C2D_Image img;
    LvLayout l;
    int n = 0;

    /* (1) The table behind the stage (BonusTable L1053): the main field
     * already played, frozen — capture kept by
     * !BonusLayout_Active() on the presenter side AND field >= 2 rejected by
     * TablePhoto_Capture, same predicate on both sides. Absent (warp
     * debug straight into bonus, no board split played): nothing is placed,
     * the canvas stays black — their sBonusImage is pre-filled 0xFF000000
     * (L1072-1073). `brightness` = BONUS_DIM applies their ×77/256
     * (L1079-1081): blend 1 − 77/256 toward black = image at 77/256. */
    if (TablePhoto_Get(TablePhoto_LastMainField(), &photo)
        && TablePhoto_ImageOf(photo, &img)) {
        sImages[n] = (LvImage){
            .srcTex = img.tex,   /* the 512×512 texture, NOT the subtex */
            .srcX = BONUS_PHOTO_X, .srcY = BONUS_PHOTO_Y,
            .srcW = BONUS_PHOTO_W, .srcH = BONUS_PHOTO_H,
            .dx = 0, .dy = 0,
            .w = LV_CANVAS_W, .h = LV_CANVAS_H,
            .dw = LV_CANVAS_W, .dh = LV_CANVAS_H,
            .brightness = BONUS_DIM,
        };
        n++;
    }

    /* (2) The frame (L1084-1088), repainted BEFORE the piece as in their
     * sBonusImage: its interior is then covered by (3) then (4). */
    sImages[n] = (LvImage){
        .color = BONUS_FRAME,
        .w = BONUS_FRAME_W, .h = BONUS_FRAME_H,
        .dx = BONUS_FRAME_X, .dy = BONUS_FRAME_Y,
        .dw = BONUS_FRAME_W, .dh = BONUS_FRAME_H,
        .brightness = 256,
    };
    n++;

    /* (3) Under the piece = GBA backdrop, opaque (otherwise the empty
     * pixels would show the frame grey). */
    sImages[n] = (LvImage){
        .color = BonusBackdrop(),
        .w = LV_SCREEN_W, .h = LV_SCREEN_H,
        .dx = BONUS_X, .dy = BONUS_Y,
        .dw = LV_SCREEN_W, .dh = LV_SCREEN_H,
        .brightness = 256,
    };
    n++;

    /* (4) sBonusPieces L1042: {0, 0, 240, 160, BONUS_X, BONUS_Y,
     * PORT_LAYER_ALL, FALSE}. PORT_LAYER_ALL is NOT passed through as-is:
     * the reference intersects with dispcnt (ppu.c L771 `regs.dispcnt &
     * (DISPCNT_BG0_ON << bg)`) while lvRender OVERWRITES bits 8-12
     * with `layers` → we give it the LIVE bits of DISPCNT, hence the
     * same rendering as the classic scene before (and BG1 turned off by
     * SetupDisplayRegistersForField on KYOGRE/GROUDON stays off,
     * instead of being woken with a stale BG1CNT).
     * fillUnder = 1: the engine does NOT repaint its fallback black under
     * the piece (their FALSE wrote r->backdrop, ppu.c L343) → the
     * empty pixels of the scene show the backdrop painted in (3),
     * same result as their Composite. */
    sPiece = (LvPiece){ 0, 0, LV_SCREEN_W, LV_SCREEN_H,
                        BONUS_X, BONUS_Y,
                        (uint8_t)((((u16 *)gIoMem)[0] >> 8) & 0x1F),
                        1, 0, 0, 0, 0 };

    l = (LvLayout){
        /* sBonusLayout L1046: no pattern. Their base sBonusImage is
         * carried by the images above; the engine's `.image` stays NULL
         * — this path is not consumed (lvBlit NULL) and a non-NULL
         * would short-circuit the effect of the targets. */
        .fillBg = -1,
        .image = NULL,
        .pieceCount = 1, .pieces = &sPiece,
        .imageCount = n, .images = sImages,
        .tileCount = 0, .tiles = NULL,
    };
    return LvDraw(&l, top, bot);
}
