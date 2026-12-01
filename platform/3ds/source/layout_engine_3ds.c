/*
 * layout_engine_3ds.c — JVPPBPort layout engine on native rendering.
 * See layout_engine_3ds.h for the contract and the GPU translation.
 *
 * Reference: jvppbport.h L88-140 (types), ppu.c LayoutBegin (L700) =
 * order base → tiles → images, LayoutScanline (L744) = the pieces.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "port/gba_mem.h"   /* gIoMem : DISPCNT + HOFS */
#include "gpu_render_3ds.h" /* GpuRender_DrawScene + gPortSceneBackdrop */
#include "bg_cook_3ds.h"    /* gPortCooked : no baking for the menu capture */
#include "layout_engine_3ds.h"

/* --- Offscreen targets ---------------------------------------------------
 * sScreenTex = the GBA screen (256×256 pow2, 240×160 used): source of
 * the `pieces`, cleared to alpha 0 on every render so empty pixels let
 * the background below show through (fillUnder) — the model's sClear.
 * sFillTex   = the `fill` pattern, drawn AT THE ORIGIN of its texture so
 * it can be repeated with the LCD grid trick. */
static C3D_Tex sScreenTex;
static C3D_RenderTarget *sScreen;
static C3D_Tex sFillTex;
static C3D_RenderTarget *sFill;
static int sFillW, sFillH;

static bool lvTargets(const LvLayout *l)
{
    if (!sScreen) {
        if (!C3D_TexInitVRAM(&sScreenTex, 256, 256, GPU_RGBA8))
            return false;
        C3D_TexSetFilter(&sScreenTex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sScreenTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        sScreen = C3D_RenderTargetCreateFromTex(&sScreenTex, GPU_TEXFACE_2D, 0, -1);
        if (!sScreen) {
            C3D_TexDelete(&sScreenTex);
            return false;
        }
        C2D_TargetClear(sScreen, 0);
    }
    if (l->fillBg >= 0 && l->fillW > 0 && l->fillH > 0
        && (sFillW != l->fillW || sFillH != l->fillH)) {
        if (sFill) {
            C3D_RenderTargetDelete(sFill);
            sFill = NULL;
            C3D_TexDelete(&sFillTex);
        }
        /* The tiling REPEATs the whole texture: the pattern must be
         * exactly the size of the texture (hence pow2). */
        if ((l->fillW & (l->fillW - 1)) || (l->fillH & (l->fillH - 1)))
            return true;   /* shortcut: non-pow2 fill = no pattern */
        if (!C3D_TexInitVRAM(&sFillTex, (u16)l->fillW, (u16)l->fillH, GPU_RGBA8))
            return true;
        C3D_TexSetFilter(&sFillTex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sFillTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        sFill = C3D_RenderTargetCreateFromTex(&sFillTex, GPU_TEXFACE_2D, 0, -1);
        if (!sFill) {
            C3D_TexDelete(&sFillTex);
            return true;
        }
        C2D_TargetClear(sFill, 0);
        sFillW = l->fillW;
        sFillH = l->fillH;
    }
    return true;
}

/*
 * Renders the GBA screen into `tgt`, layers filtered by `mask` (bit 0-3 =
 * BG0..BG3, bit 4 = OBJ) and without the backdrop rect (otherwise it would
 * cover the background). `bgX` ≠ 0: clean scroll of the selected BGs (the
 * piece whose map starts at bgX-1, LayoutScanline model L789-798). `ox,oy`
 * shift the image (the fill takes its region at the origin of its target).
 */
static void lvRender(C3D_RenderTarget *tgt, unsigned mask, int bgX,
                     float ox, float oy, int backdrop)
{
    u16 *io = (u16 *)gIoMem;
    u16 savedDispcnt = io[0];
    u16 savedHofs[3] = { io[0x14 >> 1], io[0x18 >> 1], io[0x1c >> 1] };
    int bg;

    if (bgX) {
        for (bg = 0; bg < 4; bg++)
            if (mask & (1u << bg))
                io[(0x10 + (unsigned)bg * 4) >> 1] = (u16)((bgX - 1) & 0x1FF);
    }
    /* DISPCNT bits 8-12 = BG0..BG3 + OBJ: we keep everything else. */
    io[0] = (u16)((savedDispcnt & ~(u16)0x1F00u) | ((mask & 0x1Fu) << 8));
    /* backdrop = 1 for the fill capture: the GBA composites BG layers over
     * the backdrop, so BG palette index 0 must come out as pal[0] (opaque),
     * not alpha 0 — the atlas decode zeroes index 0 (OBJ convention), and
     * without the backdrop rect those pixels land transparent over the
     * fill's black target = black stripes (PLUS title: tile 0 is white
     * via index 0). Pieces keep 0: their empty pixels must show the fill
     * below (fillUnder). */
    gPortSceneBackdrop = backdrop ? 1 : 0;
    C2D_TargetClear(tgt, 0);
    C2D_SceneBegin(tgt);
    GpuRender_DrawScene(-1, LV_SCREEN_H, LV_SCREEN_W, 1.0f, 1.0f, ox, oy, 0);
    io[0] = savedDispcnt;
    io[0x14 >> 1] = savedHofs[0];
    io[0x18 >> 1] = savedHofs[1];
    io[0x1c >> 1] = savedHofs[2];
    gPortSceneBackdrop = 1;
}

/* --- Blit of a texel sub-rect into a CANVAS rectangle, cut at the
 * hinge (top = lines 0..239, bottom = 240..447).
 * `blend` = force toward black (piece darken, or 1 - brightness/256). */
static void lvBlitHalf(C3D_RenderTarget *target, float ox,
                       C3D_Tex *tex,
                       float sx0, float sy0, float sx1, float sy1,
                       int dx, int dy, int dw, int dh, float blend)
{
    Tex3DS_SubTexture sub = {
        (u16)dw, (u16)dh,
        /* Inverted V (mirror of bg_cook_3ds / table_photo_3ds): the 3DS
         * texture is bottom-up, so rendered line y ↔ 1 − y/texH. */
        sx0 / (float)tex->width,
        1.0f - sy0 / (float)tex->height,
        sx1 / (float)tex->width,
        1.0f - sy1 / (float)tex->height,
    };
    C2D_Image img = { .tex = tex, .subtex = &sub };
    C2D_ImageTint tint;

    if (dw <= 0 || dh <= 0)
        return;
    C2D_SceneBegin(target);
    if (blend > 0.0f) {
        C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255), blend);
        C2D_DrawImageAt(img, ox + (float)dx, (float)dy, 0.5f, &tint, 1.0f, 1.0f);
    } else {
        C2D_DrawImageAt(img, ox + (float)dx, (float)dy, 0.5f, NULL, 1.0f, 1.0f);
    }
}

static void lvBlit(C3D_RenderTarget *top, C3D_RenderTarget *bot,
                   C3D_Tex *tex,
                   int tx, int ty, int tw, int th,   /* source texels */
                   int cx, int cy, int cw, int ch,   /* destination canvas */
                   float blend)
{
    int y0, y1;

    if (!tex || tw <= 0 || th <= 0 || cw <= 0 || ch <= 0)
        return;

    /* The source Y scales against the destination: the piece cell has
     * th == ch (so equivalent to the original 1:1), but an IMAGE does
     * not (60×105 → 116×203). Paid for: reading the source 1:1, we took
     * ch lines for ch lines → lines off the map = empty = a dark flat
     * area at the bottom of the thumbnails, and photos framed in
     * slices instead of whole. */
    y0 = cy < 0 ? 0 : cy;
    y1 = cy + ch > LV_SPLIT_Y ? LV_SPLIT_Y : cy + ch;
    if (y1 > y0)
        lvBlitHalf(top, (float)LV_TOP_OX, tex,
                   (float)tx,
                   (float)(ty + (y0 - cy) * th / ch),
                   (float)(tx + tw),
                   (float)(ty + (y1 - cy) * th / ch),
                   cx, y0, cw, y1 - y0, blend);

    y0 = cy < LV_SPLIT_Y ? LV_SPLIT_Y : cy;
    y1 = cy + ch > LV_CANVAS_H ? LV_CANVAS_H : cy + ch;
    if (y1 > y0)
        lvBlitHalf(bot, (float)LV_BOT_OX, tex,
                   (float)tx,
                   (float)(ty + (y0 - cy) * th / ch),
                   (float)(tx + tw),
                   (float)(ty + (y1 - cy) * th / ch),
                   cx, y0 - LV_SPLIT_Y, cw, y1 - y0, blend);
}

/* The reference canvas is 0xAARRGGBB (jvppbport.h); citro2d expects
 * 0xAABBGGRR (C2D_Color32). Swap R↔B at the input, single
 * spot — paid for: FS_ORANGE 0xFFE89028 displayed blue. */
static u32 lvArgb(u32 c)
{
    return (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16)
                             | ((c & 0x000000FFu) << 16);
}

/* Full-canvas rect cut at the hinge (black of pieces without
 * fillUnder, background of solid rectangles).
 * `z` must stay WITHIN [0,1) and grow with submission order:
 * citro2d converts depth into a clamped attribute — an out-of-range z
 * (4.0f, first attempt) made the rectangles invisible even though the
 * test is disabled. Paid for: all layout images missing. */
static void lvRect(C3D_RenderTarget *top, C3D_RenderTarget *bot,
                   int cx, int cy, int cw, int ch, u32 color, float depth)
{
    int y0, y1;

    if (cw <= 0 || ch <= 0)
        return;
    y0 = cy < 0 ? 0 : cy;
    y1 = cy + ch > LV_SPLIT_Y ? LV_SPLIT_Y : cy + ch;
    if (y1 > y0) {
        C2D_SceneBegin(top);
        C2D_DrawRectSolid((float)(LV_TOP_OX + cx), (float)y0, (float)depth,
                          (float)cw, (float)(y1 - y0), lvArgb(color));
    }
    y0 = cy < LV_SPLIT_Y ? LV_SPLIT_Y : cy;
    y1 = cy + ch > LV_CANVAS_H ? LV_CANVAS_H : cy + ch;
    if (y1 > y0) {
        C2D_SceneBegin(bot);
        C2D_DrawRectSolid((float)(LV_BOT_OX + cx), (float)(y0 - LV_SPLIT_Y),
                          (float)depth, (float)cw, (float)(y1 - y0),
                          lvArgb(color));
    }
}

/* --- Background: repeated `fill` pattern ---------------------------------- */
static void lvFill(const LvLayout *l, C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    C3D_Tex *tex;
    Tex3DS_SubTexture subA, subB;
    C2D_Image imgA, imgB;

    if (l->fillBg < 0 || l->fillW <= 0 || l->fillH <= 0 || !sFill)
        return;

    /* The screen region (fillX,fillY) is brought to the origin of the
     * target: the game's scroll is already in it (ppu.c L719 composes hofs + fillX). */
    lvRender(sFill, 1u << (l->fillBg & 7), 0,
             -(float)l->fillX, -(float)l->fillY, 1);
    tex = &sFillTex;

    /* LCD grid trick (presenter gridDraw): a subtex whose UVs exceed
     * 1 + GPU_REPEAT = tiling. V inverted: the top of the pattern
     * (rendered line 0) is at v = 1, and we go down into negatives. */
    /* Menus (TITLE/OPTIONS) fill the physical screens: the pattern repeats
     * past the canvas, so no black side/bottom bands and no fractional
     * stretch (the tile stays 1:1). Other layouts keep the canvas contract. */
    {
        float wA = l->fillFull ? 400.0f : (float)LV_CANVAS_W;
        float hA = l->fillFull ? 240.0f : (float)LV_SPLIT_Y;
        float wB = l->fillFull ? 320.0f : (float)LV_CANVAS_W;
        float hB = l->fillFull ? 240.0f : (float)(LV_CANVAS_H - LV_SPLIT_Y);
        float oxA = l->fillFull ? 0.0f : (float)LV_TOP_OX;
        float oxB = l->fillFull ? 0.0f : (float)LV_BOT_OX;
        subA = (Tex3DS_SubTexture){
            (u16)wA, (u16)hA, 0.0f, 1.0f,
            wA / (float)tex->width, 1.0f - hA / (float)tex->height,
        };
        subB = (Tex3DS_SubTexture){
            (u16)wB, (u16)hB, 0.0f, 1.0f,
            wB / (float)tex->width, 1.0f - hB / (float)tex->height,
        };
        imgA = (C2D_Image){ .tex = tex, .subtex = &subA };
        imgB = (C2D_Image){ .tex = tex, .subtex = &subB };

        C3D_TexSetWrap(tex, GPU_REPEAT, GPU_REPEAT);
        C2D_SceneBegin(top);
        C2D_DrawImageAt(imgA, oxA, 0.0f, 0.3f, NULL, 1.0f, 1.0f);
        C2D_SceneBegin(bot);
        C2D_DrawImageAt(imgB, oxB, 0.0f, 0.3f, NULL, 1.0f, 1.0f);
        C3D_TexSetWrap(tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    }
}

/* --- Images (photos / solid rectangles) ----------------------------------- */
static void lvImage(const LvImage *im, C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    int w = im->dw ? im->dw : im->w;
    int h = im->dh ? im->dh : im->h;
    float blend = im->brightness >= 256 ? 0.0f
                : 1.0f - (float)im->brightness / 256.0f;

    if (w <= 0 || h <= 0)
        return;

    if (im->srcTex) {
        lvBlit(top, bot, im->srcTex,
               im->srcX, im->srcY, im->srcW, im->srcH,
               im->dx, im->dy, w, h, blend);
        return;
    }
    if (im->fromScreen) {
        /* The vanilla screen was rendered into sScreen by LvDraw. */
        lvBlit(top, bot, &sScreenTex,
               im->srcX, im->srcY, im->srcW, im->srcH,
               im->dx, im->dy, w, h, blend);
        return;
    }
    if (im->pixels) {
        /* shortcut: no CPU buffer here — photos arrive as a GPU
         * target (`src`). One day: upload once per change. */
        return;
    }
    lvRect(top, bot, im->dx, im->dy, w, h, im->color, 0.40f);
}

bool LvDraw(const LvLayout *l, C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    int k, j;
    unsigned lastMask = 0xFFFFFFFFu;
    int lastBgX = -9999;

    if (!l || !lvTargets(l))
        return false;

    /* Base: full-size image, else opaque black (LayoutBegin). */
    if (l->image) {
        lvBlit(top, bot, NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0.0f);
    } else {
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(top);
        C2D_TargetClear(bot, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(bot);
    }

    lvFill(l, top, bot);

    /* shortcut: the `tiles` (local pattern on a sub-rect) are not
     * ported yet — no R3 table of the reference has one (field
     * select = 0, scores = 0); add as soon as a table needs one. */
    for (k = 0; k < l->imageCount; k++) {
        if (l->images[k].fromScreen) {
            /* An image takes its source from the vanilla screen: we render
             * it once (layout layers) and share it with the
             * pieces (the cache below starts from that mask). */
            lvRender(sScreen, l->screenLayers ? l->screenLayers : LV_LAYER_ALL,
                     0, 0.0f, 0.0f, 0);
            lastMask = l->screenLayers ? l->screenLayers : LV_LAYER_ALL;
            lastBgX = 0;
            break;
        }
    }
    for (k = 0; k < l->imageCount; k++)
        lvImage(&l->images[k], top, bot);

    for (k = 0; k < l->pieceCount; k++) {
        const LvPiece *pc = &l->pieces[k];
        int srcH = pc->h, dstH = pc->dh ? pc->dh : pc->h;

        if (pc->w <= 0 || srcH <= 0)
            continue;

        if (pc->layers != lastMask || pc->bgX != lastBgX) {
            lvRender(sScreen, pc->layers, pc->bgX, 0.0f, 0.0f, 0);
            lastMask = pc->layers;
            lastBgX = pc->bgX;
        }

        /* `fillUnder` = what is empty in the source stays visible: the
         * target is at alpha 0, so the blit is already transparent. Otherwise
         * we lay black down first (the model's sClear). */
        if (!pc->fillUnder)
            lvRect(top, bot, pc->dx, pc->dy, pc->w, dstH,
                   C2D_Color32(0, 0, 0, 255), 0.45f);

        /* dh ≠ h: the source lines repeat (LayoutScanline,
         * `r += pc->h`) → one blit per h-line chunk. */
        for (j = 0; j < dstH; j += srcH) {
            int h = dstH - j < srcH ? dstH - j : srcH;
            float blend = pc->darken ? (float)pc->darken / 16.0f : 0.0f;

            lvBlit(top, bot, &sScreenTex,
                   pc->sx, pc->sy + (j % srcH), pc->w, h,
                   pc->dx, pc->dy + j, pc->w, h, blend);
        }
    }
    return true;
}

/* Options screen: the whole physical screen is filled with the game's own
 * orange option background, then the captured GBA canvas is blitted 1:1 in
 * the centre. No edge replication (it smeared text into black stripes) and
 * no fractional scaling. Top = 240x160 window at (80,40) of 400x240;
 * bottom = the 96 continuation lines at (40,72) of 320x240. */
bool LvCaptureScreen(int height, unsigned layers) {
    u16 *io = (u16 *)gIoMem;
    u16 savedDispcnt = io[0];
    int savedCooked = gPortCooked;

    if (!sScreen) {
        if (!C3D_TexInitVRAM(&sScreenTex, 256, 256, GPU_RGBA8))
            return false;
        C3D_TexSetFilter(&sScreenTex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sScreenTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        sScreen = C3D_RenderTargetCreateFromTex(&sScreenTex, GPU_TEXFACE_2D, 0, -1);
        if (!sScreen) {
            C3D_TexDelete(&sScreenTex);
            return false;
        }
    }
    /* layers: bit0-3 = BG0..3, bit4 = OBJ (DISPCNT bits 8-12). No baking:
     * the cooked path adds overdraw at the band edge. */
    gPortCooked = 0;
    gPortSceneBackdrop = 1;
    io[0] = (u16)((savedDispcnt & ~(u16)0x1F00u) | ((layers & 0x1Fu) << 8));
    C2D_TargetClear(sScreen, 0);
    C2D_SceneBegin(sScreen);
    GpuRender_DrawScene(-1, height, LV_SCREEN_W, 1.0f, 1.0f, 0.0f, 0.0f, 0);
    io[0] = savedDispcnt;
    gPortCooked = savedCooked;
    gPortSceneBackdrop = 1;
    return true;
}

static u32 lvMenuBackdrop(void) {
    u16 c = gBgPltt[3]; /* Options palette 0 index 3 = game orange */
    return C2D_Color32((u8)((c & 31) * 255 / 31),
                       (u8)(((c >> 5) & 31) * 255 / 31),
                       (u8)(((c >> 10) & 31) * 255 / 31), 255);
}

bool LvDrawMenuFullscreen(C3D_RenderTarget *top, C3D_RenderTarget *bot) {
    u32 bg;

    /* BG0 of the 256-line capture carries the port panel (lines 160..255). */
    if (!LvCaptureScreen(256, 0x1Fu))
        return false;
    bg = lvMenuBackdrop();

    C2D_TargetClear(top, bg);
    C2D_SceneBegin(top);
    C2D_TargetClear(bot, bg);
    C2D_SceneBegin(bot);

    /* Game-art surround: the Options frame's darker orange repeats as a
     * scanline pattern, so the margins are part of the menu instead of a
     * flat void. 1px rows at 8px pitch = no fractional scaling. */
    {
        u16 c = gBgPltt[4]; /* Options palette 0 index 4 = darker orange */
        u32 stripe = C2D_Color32((u8)((c & 31) * 255 / 31),
                                 (u8)(((c >> 5) & 31) * 255 / 31),
                                 (u8)(((c >> 10) & 31) * 255 / 31), 255);
        int y;
        C2D_SceneBegin(top);
        for (y = 0; y < 240; y += 8)
            C2D_DrawRectSolid(0.0f, (float)y, 0.1f, 400.0f, 1.0f, stripe);
        C2D_SceneBegin(bot);
        for (y = 0; y < 240; y += 8)
            C2D_DrawRectSolid(0.0f, (float)y, 0.1f, 320.0f, 1.0f, stripe);
    }

    /* Full-height game-art frame around each screen's content: the yellow
     * tab band and orange border of the Options boxes, tiled at 1:1. */
    {
        u16 y = gBgPltt[7], o = gBgPltt[4];
        u32 yellow = C2D_Color32((u8)((y & 31) * 255 / 31),
                                 (u8)(((y >> 5) & 31) * 255 / 31),
                                 (u8)(((y >> 10) & 31) * 255 / 31), 255);
        u32 orange = C2D_Color32((u8)((o & 31) * 255 / 31),
                                 (u8)(((o >> 5) & 31) * 255 / 31),
                                 (u8)(((o >> 10) & 31) * 255 / 31), 255);
        C2D_SceneBegin(top);
        C2D_DrawRectSolid(80.0f, 0.0f, 0.2f, 240.0f, 8.0f, yellow);
        C2D_DrawRectSolid(80.0f, 232.0f, 0.2f, 240.0f, 8.0f, yellow);
        C2D_DrawRectSolid(72.0f, 0.0f, 0.2f, 8.0f, 240.0f, orange);
        C2D_DrawRectSolid(320.0f, 0.0f, 0.2f, 8.0f, 240.0f, orange);
        C2D_SceneBegin(bot);
        C2D_DrawRectSolid(40.0f, 0.0f, 0.2f, 240.0f, 8.0f, yellow);
        C2D_DrawRectSolid(40.0f, 232.0f, 0.2f, 240.0f, 8.0f, yellow);
        C2D_DrawRectSolid(32.0f, 0.0f, 0.2f, 8.0f, 240.0f, orange);
        C2D_DrawRectSolid(280.0f, 0.0f, 0.2f, 8.0f, 240.0f, orange);
    }

    lvBlitHalf(top, 0.0f, &sScreenTex, 0, 0, LV_SCREEN_W, LV_SCREEN_H,
               80, 40, LV_SCREEN_W, LV_SCREEN_H, 0.0f);
    lvBlitHalf(bot, 0.0f, &sScreenTex, 0, LV_SCREEN_H, LV_SCREEN_W, 256,
               40, 72, LV_SCREEN_W, 256 - LV_SCREEN_H, 0.0f);
    return true;
}

void LvShutdown(void)
{
    if (sScreen) {
        C3D_RenderTargetDelete(sScreen);
        sScreen = NULL;
        C3D_TexDelete(&sScreenTex);
    }
    if (sFill) {
        C3D_RenderTargetDelete(sFill);
        sFill = NULL;
        C3D_TexDelete(&sFillTex);
    }
    sFillW = sFillH = 0;
}
