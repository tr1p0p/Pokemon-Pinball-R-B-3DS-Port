/*
 * layout_engine_3ds.c — moteur de layout JVPPBPort sur le rendu natif.
 * Voir layout_engine_3ds.h pour le contrat et la traduction GPU.
 *
 * Référence : jvppbport.h L88-140 (types), ppu.c LayoutBegin (L700) =
 * ordre base → tiles → images, LayoutScanline (L744) = les pieces.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "port/gba_mem.h"   /* gIoMem : DISPCNT + HOFS */
#include "gpu_render_3ds.h" /* GpuRender_DrawScene + gPortSceneBackdrop */
#include "layout_engine_3ds.h"

/* --- Cibles hors écran ---------------------------------------------------
 * sScreenTex = l'écran GBA (256×256 pow2, utile 240×160) : source des
 * `pieces`, effacée en alpha 0 à chaque rendu pour que les pixels vides
 * laissent voir le fond dessous (fillUnder) — le sClear du modèle.
 * sFillTex   = le motif du `fill`, dessiné AU ORIGINE de sa texture pour
 * qu'on puisse le répéter avec le truc de la grille LCD. */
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
        /* Le tuilage REPETE la texture entière : le motif doit donc être
         * exactement la taille de la texture (d'où pow2). */
        if ((l->fillW & (l->fillW - 1)) || (l->fillH & (l->fillH - 1)))
            return true;   /* shortcut: fill non pow2 = sans motif */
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
 * Rend l'écran GBA dans `tgt`, calques filtrés par `mask` (bit 0-3 =
 * BG0..BG3, bit 4 = OBJ) et sans le rect backdrop (sinon il recouvrirait
 * le fond). `bgX` ≠ 0 : scroll propre des BG sélectionnés (pièce dont la
 * map commence à bgX-1, modèle LayoutScanline L789-798). `ox,oy` décalent
 * l'image (le fill prend sa région à l'origine de sa cible).
 */
static void lvRender(C3D_RenderTarget *tgt, unsigned mask, int bgX,
                     float ox, float oy)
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
    /* DISPCNT bits 8-12 = BG0..BG3 + OBJ : on garde tout le reste. */
    io[0] = (u16)((savedDispcnt & ~(u16)0x1F00u) | ((mask & 0x1Fu) << 8));
    gPortSceneBackdrop = 0;
    C2D_TargetClear(tgt, 0);
    C2D_SceneBegin(tgt);
    GpuRender_DrawScene(-1, LV_SCREEN_H, LV_SCREEN_W, 1.0f, 1.0f, ox, oy, 0);
    io[0] = savedDispcnt;
    io[0x14 >> 1] = savedHofs[0];
    io[0x18 >> 1] = savedHofs[1];
    io[0x1c >> 1] = savedHofs[2];
    gPortSceneBackdrop = 1;
}

/* --- Blit d'un sous-rect texel vers un rectangle CANVAS, coupé à la
 * charnière (haut = lignes 0..239, bas = 240..447).
 * `blend` = force vers le noir (darken de pièce, ou 1 - brightness/256). */
static void lvBlitHalf(C3D_RenderTarget *target, float ox,
                       C3D_Tex *tex,
                       float sx0, float sy0, float sx1, float sy1,
                       int dx, int dy, int dw, int dh, float blend)
{
    Tex3DS_SubTexture sub = {
        (u16)dw, (u16)dh,
        /* V inversé (miroir bg_cook_3ds / table_photo_3ds) : la texture
         * 3DS est en bas-haut, donc ligne rendue y ↔ 1 − y/texH. */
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

    /* La source Y se proportionne sur la destination : la case pièce a
     * th == ch (donc équivalent au 1:1 d'origine), mais une IMAGE ne
     * l'a pas (60×105 → 116×203). Payé : en lisant la source 1:1, on
     * prenait ch lignes pour ch lignes → lignes hors carte = vides =
     * aplat sombre sur le bas des miniatures, et les photos cadrées en
     * tranche au lieu d'être entières. */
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

/* Le canvas de la référence est en 0xAARRGGBB (jvppbport.h) ; citro2d
 * attend 0xAABBGGRR (C2D_Color32). Échange R↔B à l'entrée, un seul
 * endroit — payé : FS_ORANGE 0xFFE89028 s'affichait bleu. */
static u32 lvArgb(u32 c)
{
    return (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16)
                             | ((c & 0x000000FFu) << 16);
}

/* Rect plein canvas découpé à la charnière (noir des pieces sans
 * fillUnder, fond des rectangles unis).
 * `z` doit rester DANS [0,1) et croître avec l'ordre de soumission :
 * citro2d convertit la profondeur en attribut borné — un z hors plage
 * (4.0f, 1er essai) rendait les rectangles invisibles alors que le test
 * est désactivé. Payé : images du layout toutes absentes. */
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

/* --- Fond : motif répété du `fill` --------------------------------------- */
static void lvFill(const LvLayout *l, C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    C3D_Tex *tex;
    Tex3DS_SubTexture subA, subB;
    C2D_Image imgA, imgB;

    if (l->fillBg < 0 || l->fillW <= 0 || l->fillH <= 0 || !sFill)
        return;

    /* La région écran (fillX,fillY) est ramenée à l'origine de la cible :
     * le scroll du jeu est déjà dedans (ppu.c L719 compose hofs + fillX). */
    lvRender(sFill, 1u << (l->fillBg & 7), 0,
             -(float)l->fillX, -(float)l->fillY);
    tex = &sFillTex;

    /* Truc de la grille LCD (presenter gridDraw) : une subtex dont les UV
     * dépassent 1 + GPU_REPEAT = tuilage. V inversé : le haut du motif
     * (ligne rendue 0) est en v = 1, et on descend en négatif. */
    subA = (Tex3DS_SubTexture){
        (u16)LV_CANVAS_W, (u16)LV_SPLIT_Y,
        0.0f,
        1.0f,
        (float)LV_CANVAS_W / (float)tex->width,
        1.0f - (float)LV_SPLIT_Y / (float)tex->height,
    };
    subB = (Tex3DS_SubTexture){
        (u16)LV_CANVAS_W, (u16)(LV_CANVAS_H - LV_SPLIT_Y),
        0.0f,
        1.0f,
        (float)LV_CANVAS_W / (float)tex->width,
        1.0f - (float)(LV_CANVAS_H - LV_SPLIT_Y) / (float)tex->height,
    };
    imgA = (C2D_Image){ .tex = tex, .subtex = &subA };
    imgB = (C2D_Image){ .tex = tex, .subtex = &subB };

    C3D_TexSetWrap(tex, GPU_REPEAT, GPU_REPEAT);
    C2D_SceneBegin(top);
    C2D_DrawImageAt(imgA, (float)LV_TOP_OX, 0.0f, 0.3f, NULL, 1.0f, 1.0f);
    C2D_SceneBegin(bot);
    C2D_DrawImageAt(imgB, (float)LV_BOT_OX, 0.0f, 0.3f, NULL, 1.0f, 1.0f);
    C3D_TexSetWrap(tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
}

/* --- Images (photos / rectangles unis) ----------------------------------- */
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
        /* L'écran vanilla a été rendu dans sScreen par LvDraw. */
        lvBlit(top, bot, &sScreenTex,
               im->srcX, im->srcY, im->srcW, im->srcH,
               im->dx, im->dy, w, h, blend);
        return;
    }
    if (im->pixels) {
        /* shortcut: pas de tampon CPU ici — les photos arrivent en cible
         * GPU (`src`). Un jour : upload une fois par changement. */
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

    /* Base : image pleine taille, sinon noir opaque (LayoutBegin). */
    if (l->image) {
        lvBlit(top, bot, NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0.0f);
    } else {
        C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(top);
        C2D_TargetClear(bot, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(bot);
    }

    lvFill(l, top, bot);

    /* shortcut: les `tiles` (motif local sur un sous-rect) ne sont pas
     * encore portés — aucune table R3 de la référence n'en a un (field
     * select = 0, scores = 0) ; ajouter dès qu'une table en réclamera. */
    for (k = 0; k < l->imageCount; k++) {
        if (l->images[k].fromScreen) {
            /* Une image prend sa source dans l'écran vanilla : on le rend
             * une fois (calques du layout) et on le partage avec les
             * pieces (le cache ci-dessous part de ce masque). */
            lvRender(sScreen, l->screenLayers ? l->screenLayers : LV_LAYER_ALL,
                     0, 0.0f, 0.0f);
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
            lvRender(sScreen, pc->layers, pc->bgX, 0.0f, 0.0f);
            lastMask = pc->layers;
            lastBgX = pc->bgX;
        }

        /* `fillUnder` = ce qui est vide dans la source reste visible : la
         * cible est en alpha 0, donc le blit est déjà transparent. Sinon
         * on pose d'abord le noir (sClear du modèle). */
        if (!pc->fillUnder)
            lvRect(top, bot, pc->dx, pc->dy, pc->w, dstH,
                   C2D_Color32(0, 0, 0, 255), 0.45f);

        /* dh ≠ h : les lignes source se répètent (LayoutScanline,
         * `r += pc->h`) → un blit par tranche de h lignes. */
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
