/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * table_photo_3ds.c — lane R3a deliverable 4: table photo (option A).
 *
 * One target per field (0/1), created lazily on the first
 * TablePhoto_Capture — TMC pattern upstream/zelda-tmc-3ds/platform/3ds/source/
 * platform_gpu_3ds.c:299-307: C3D_TexInitVRAM (VRAM, pow2) +
 * C3D_RenderTargetCreateFromTex(..., -1) = no depth buffer (the native
 * presenter runs with C3D_DepthTest(false, GPU_ALWAYS,
 * GPU_WRITE_COLOR) → useless) and the target's color then serves as the
 * texture to sample (zero CPU readback).
 *
 * Sampling sub-texture = TMC formula proven on hardware
 * (platform_gpu_3ds.c:487-493, subtex of the intermediate render):
 * top = 1.0, bottom = 1 − h/texH, left = 0, right = w/texW — the content
 * drawn at (0,0,w,h) by C2D occupies the top band of the texture.
 *
 * R3b: the target is 512×512 and RECEIVES THE WHOLE TABLE — 2 captures
 * per tick frame (band 0 after DrawHudBoard(0,…) with clear, then
 * band 1 after DrawHudBoard(BOARD_SPLIT_Y,…) without clear), the 2 bands
 * aligned on TABLE_PHOTO_OX (otherwise a 40 px offset at the seam:
 * VIEW_TOP_OX ≠ VIEW_BOT_OX on purpose, it is a single screen). The
 * ImageOf sub-texture stays the top band 400×240 (the R3a contract of
 * bonus_layout_3ds); the full content is described by TABLE_PHOTO_*
 * in the .h.
 */

#include <3ds.h>
#include <citro2d.h>

#include "table_photo_3ds.h"

#define PHOTO_FIELDS 2   /* FIELD_RUBY 0 / FIELD_SAPPHIRE 1 (FIELD_BONUS_START 2) */
#define PHOTO_W 400      /* useful region = top screen width (TABLE_PHOTO_W) */
#define PHOTO_BAND0_H 240 /* ImageOf sub-texture: BAND 0 alone (R3a) */
#define PHOTO_TEX_W 512  /* pow2 ≥ 400 (C3D_TexInitVRAM requires pow2) */
#define PHOTO_TEX_H 512  /* pow2 ≥ 464: the 2 bands stacked (R3b) */

static C3D_Tex sTex[PHOTO_FIELDS];
static C3D_RenderTarget *sTarget[PHOTO_FIELDS];
static Tex3DS_SubTexture sSub[PHOTO_FIELDS];
static bool sValid[PHOTO_FIELDS];
static int sLastMainField; /* last captured non-bonus field (default 0) */

static bool MakeTarget(int field)
{
    if (!C3D_TexInitVRAM(&sTex[field], PHOTO_TEX_W, PHOTO_TEX_H, GPU_RGBA8))
        return false;
    /* 1:1 at display (band 0 shown 400×240) → NEAREST; CLAMP keeps the
     * edge neighbourhood from pulling texels outside the content. */
    C3D_TexSetFilter(&sTex[field], GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sTex[field], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    sTarget[field] = C3D_RenderTargetCreateFromTex(&sTex[field],
                                                   GPU_TEXFACE_2D, 0, -1);
    if (!sTarget[field]) {
        C3D_TexDelete(&sTex[field]);
        return false;
    }
    sSub[field] = (Tex3DS_SubTexture){
        .width = PHOTO_W,
        .height = PHOTO_BAND0_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)PHOTO_W / (float)PHOTO_TEX_W,
        .bottom = 1.0f - (float)PHOTO_BAND0_H / (float)PHOTO_TEX_H,
    };
    return true;
}

bool TablePhoto_Capture(int field)
{
    if (field < 0 || field >= PHOTO_FIELDS)
        return false; /* guard "never in bonus", same predicate as the dim */
    if (!sTarget[field] && !MakeTarget(field))
        return false; /* VRAM exhausted → flat fallback on the consumer side */
    sLastMainField = field;
    /* Same black clear as the top screen (passing outside the table, side
     * margins): the target is defined even if the pass is skipped. */
    C2D_TargetClear(sTarget[field], C2D_Color32(0, 0, 0, 255));
    /* Here the current target = the photo: the caller draws into it
     * IMMEDIATELY then switches back its own target (contract, .h). */
    C2D_SceneBegin(sTarget[field]);
    sValid[field] = true;
    return true;
}

bool TablePhoto_CaptureBand1(int field)
{
    /* PASS 1 (R3b): band 1 completes the photo in the SAME tick frame —
     * same target, WITHOUT clear (band 0 cleaned at the current
     * tick; a clear here would erase its content). false = pass 0 of this
     * tick did not create a target (VRAM) → the consumer keeps its
     * fallback, the field stays at its previous state. */
    if (field < 0 || field >= PHOTO_FIELDS)
        return false; /* guard "never in bonus", same predicate */
    if (!sTarget[field] || !sValid[field])
        return false;
    /* Same contract as Capture: the current target IS the photo. */
    C2D_SceneBegin(sTarget[field]);
    return true;
}

bool TablePhoto_Get(int field, C3D_RenderTarget **out)
{
    if (field < 0 || field >= PHOTO_FIELDS || !sValid[field] || !out)
        return false;
    *out = sTarget[field];
    return true;
}

int TablePhoto_LastMainField(void)
{
    return sLastMainField;
}

bool TablePhoto_ImageOf(const C3D_RenderTarget *target, C2D_Image *out)
{
    int f;

    if (!target || !out)
        return false;
    for (f = 0; f < PHOTO_FIELDS; f++) {
        if (sValid[f] && sTarget[f] == target) {
            out->tex = &sTex[f];
            out->subtex = &sSub[f];
            return true;
        }
    }
    return false;
}
