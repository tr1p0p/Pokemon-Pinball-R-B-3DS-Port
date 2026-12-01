/*
 * layout_engine_3ds.h — layout engine, ported from JVPPBPort onto the
 * native Pica200 rendering (lane R3).
 *
 * SOURCE OF TRUTH: upstream/jvppbport/JVPPBPort/include/jvppbport.h L88-140
 * + src/ppu.c PortRenderBegin (L1113) / LayoutBegin (L700) /
 * LayoutScanline (L744) + src/layouts.c (the tables).
 *
 * Their model: a screen is "rearranged piece by piece" —
 * `struct PortLayout` = a background (repeated `fill` pattern, or a
 * full-size image) + `tiles` + `images` (photos/rects) + `pieces` (a
 * rectangle of the GBA screen, a subset of layers, pasted at dx,dy). Each
 * screen is just ONE TABLE; PortScreenLayout() does the dispatch.
 *
 * Adaptation to the GPU (we do not composite per pixel):
 *   - canvas 256×448 DIRECTORY — their numbers stay valid;
 *     centered on our 2 screens → ox 72 (top, 400) / 32 (bottom, 320),
 *     canvas lines 0..239 on top, 240..447 on the bottom. Check:
 *     a piece at sx=0, dx=8 (their centered GBA window) lands at
 *     72+8 = 80 = the presenter's GBA_VIEW_OX.
 *   - a `piece` = rendering the GBA screen into an offscreen 240×160
 *     target (layers masked via DISPCNT, without the backdrop rect) then
 *     blitting the sub-rect (sx,sy,w,h) → (dx,dy), with y scale = dh (the
 *     `r += h` repetition of LayoutScanline) and tint for `darken`.
 *     The target is cleared to alpha 0 → empty pixels let the background
 *     show through (`fillUnder`), like their Composite().
 *   - the `fill` = same target, masked to `fillBg` only, whose sub-rect
 *     (fillX,fillY,fw,fh) is tiled in WRAP REPEAT (the LCD grid trick:
 *     subtex width=W, right=W/fw + GPU_REPEAT).
 *   - `images` = sub-rect blit with `brightness` (tint toward black,
 *     256 = unchanged) — the photo comes from table_photo_3ds.
 *
 * Composition order, EXACTLY like LayoutBegin:
 *     base (full-size image OR black) → fill → tiles → images → pieces.
 *
 * As long as the layout exists, the vanilla scene is NOT rendered by the
 * presenter: LayoutBegin replaces it entirely (their PortRenderBegin
 * does the same).
 */
#ifndef LAYOUT_ENGINE_3DS_H
#define LAYOUT_ENGINE_3DS_H

#include <citro3d.h>
#include <stdbool.h>
#include <stdint.h>

/* --- Canvas (verbatim jvppbport.h) ------------------------------------- */
#define LV_CANVAS_W 256
#define LV_CANVAS_H 448
#define LV_SCREEN_W 240   /* GBA screen = source of the `pieces` */
#define LV_SCREEN_H 160
#define LV_SPLIT_Y  240   /* canvas line where the hinge sits */

/* Canvas placement on our 2 screens (device centering, see R2). */
#define LV_TOP_OX  ((400 - LV_CANVAS_W) / 2)   /* 72 */
#define LV_BOT_OX  ((320 - LV_CANVAS_W) / 2)   /* 32 */

/* --- Types (fields and order verbatim PortLayout*) ----------------------- */

#define LV_LAYER_BG(n) (1 << (n))
#define LV_LAYER_OBJ   (1 << 4)
#define LV_LAYER_ALL   0x1F

typedef struct LvPiece
{
    int16_t sx, sy, w, h;  /* source rectangle on the GBA screen */
    int16_t dx, dy;        /* its place on the canvas */
    uint8_t layers;        /* LV_LAYER_* to take from the rectangle */
    uint8_t fillUnder;     /* the background shows through below (else black) */
    uint8_t opaqueObjOnly; /* OBJ: only the opaque sprites */
    int16_t bgX;           /* ≠0: clean BG scroll (map x = bgX-1) */
    uint8_t darken;        /* darken 0-16 (GBA fade), 0 = no */
    int16_t dh;            /* drawn over dh lines (source lines
                            * repeated) ; 0 = h */
} LvPiece;

typedef struct LvTile
{
    int8_t bg;
    int16_t mapX, mapY, w, h;  /* the pattern, in map pixels (≤64) */
    int16_t dx, dy, dw, dh;    /* the canvas rectangle it covers */
} LvTile;

typedef struct LvImage
{
    const uint32_t *pixels; /* 0xAARRGGBB w×h ; NULL = rectangle `color`
                             * or photo (see `src`) */
    uint32_t color;
    int16_t w, h;           /* source size */
    int16_t dx, dy;
    int16_t dw, dh;         /* drawn at this size ; 0 = w,h */
    uint16_t brightness;    /* 256 = as-is */
    /* --- 3DS extension (their model reads a CPU `pixels` buffer, ours a
     * GPU texture: table_photo_3ds). Ignored if NULL. The sub-rect is in
     * texels within the texture. */
    C3D_Tex *srcTex;
    int16_t srcX, srcY, srcW, srcH;
    /* 1 = source = the VANILLA GBA screen rendered into the offscreen
     * target (srcX..srcH in screen coordinates) — the fallback for the
     * field select thumbnails: the board art is in the game itself
     * (gFieldSelectMiniFields_Gfx, charblock 2 = BG2). */
    uint8_t fromScreen;
} LvImage;

typedef struct LvLayout
{
    int8_t fillBg;               /* <0: no pattern */
    int16_t fillX, fillY, fillW, fillH;
    uint8_t fillFull;            /* menus: extend the pattern to the whole
                                  * 3DS screen instead of the 256x448 canvas
                                  * (no black side/bottom bands, 1:1 pixels) */
    const uint32_t *image;       /* full-canvas image, or NULL */
    /* Layers rendered for `fromScreen` images (0 = all). Lets us set aside
     * a layer the game blends by alpha (BLDCNT) that our native
     * compositor would paint opaque — e.g. the field select's FrameShadow BG1,
     * blended 50 % over the mini-fields (field_select.c
     * RenderFieldSelectSprites). */
    uint8_t screenLayers;
    int pieceCount;
    const LvPiece *pieces;
    int imageCount;
    const LvImage *images;
    int tileCount;
    const LvTile *tiles;
} LvLayout;

/*
 * Composes the layout on the two targets. To be called within the C3D
 * frame, after GpuRender_BeginFrame()/C2D_Prepare(), WITH the vanilla
 * scene not rendered. Returns false if a texture could not be allocated
 * (the caller falls back to the classic scene).
 */
bool LvDraw(const LvLayout *l, C3D_RenderTarget *top, C3D_RenderTarget *bot);

/* Options screen: capture the GBA canvas (lines 0..255, 1:1), fill both
 * physical screens with the game's orange option background and blit the
 * canvas centred at 1:1. No fractional scaling; only for STATE_OPTIONS. */
bool LvDrawMenuFullscreen(C3D_RenderTarget *top, C3D_RenderTarget *bot);

/* GBA-screen capture into the shared 256x256 offscreen texture. */
bool LvCaptureScreen(int height, unsigned layers);

/* Frees the offscreen targets (end of frame/shutdown). */
void LvShutdown(void);

#endif /* LAYOUT_ENGINE_3DS_H */
