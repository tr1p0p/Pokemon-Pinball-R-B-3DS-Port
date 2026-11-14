/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * table_photo_3ds.c — lane R3a livrable 4 : photo de la table (option A).
 *
 * Une target par champ (0/1), créée paresseusement au premier
 * TablePhoto_Capture — pattern TMC Refs/zelda-tmc-3ds/platform/3ds/source/
 * platform_gpu_3ds.c:299-307 : C3D_TexInitVRAM (VRAM, pow2) +
 * C3D_RenderTargetCreateFromTex(..., -1) = pas de depth buffer (le
 * présentateur natif tourne avec C3D_DepthTest(false, GPU_ALWAYS,
 * GPU_WRITE_COLOR) → inutile) et la color de la target sert ensuite de
 * texture à échantillonner (zéro readback CPU).
 *
 * Sous-texture d'échantillonnage = formule TMC prouvée sur hardware
 * (platform_gpu_3ds.c:487-493, subtex du rendu intermédiaire) :
 * top = 1.0, bottom = 1 − h/texH, left = 0, right = w/texW — le contenu
 * dessiné à (0,0,w,h) par C2D occupe la bande haute de la texture.
 *
 * R3b : la cible fait 512×512 et REÇOIT LA TABLE ENTIÈRE — 2 captures
 * par frame de tick (bande 0 après DrawHudBoard(0,…) avec clear, puis
 * bande 1 après DrawHudBoard(BOARD_SPLIT_Y,…) sans clear), les 2 bandes
 * alignées sur TABLE_PHOTO_OX (sinon décalage de 40 px à la couture :
 * VIEW_TOP_OX ≠ VIEW_BOT_OX volontairement, c'est un écran). La
 * sous-texture ImageOf reste la bande haute 400×240 (contrat R3a de
 * bonus_layout_3ds) ; le contenu complet est décrit par TABLE_PHOTO_*
 * dans le .h.
 */

#include <3ds.h>
#include <citro2d.h>

#include "table_photo_3ds.h"

#define PHOTO_FIELDS 2   /* FIELD_RUBY 0 / FIELD_SAPPHIRE 1 (FIELD_BONUS_START 2) */
#define PHOTO_W 400      /* région utile = largeur écran haut (TABLE_PHOTO_W) */
#define PHOTO_BAND0_H 240 /* sous-texture ImageOf : la BANDE 0 seule (R3a) */
#define PHOTO_TEX_W 512  /* pow2 ≥ 400 (C3D_TexInitVRAM impose du pow2) */
#define PHOTO_TEX_H 512  /* pow2 ≥ 464 : les 2 bandes empilées (R3b) */

static C3D_Tex sTex[PHOTO_FIELDS];
static C3D_RenderTarget *sTarget[PHOTO_FIELDS];
static Tex3DS_SubTexture sSub[PHOTO_FIELDS];
static bool sValid[PHOTO_FIELDS];
static int sLastMainField; /* champ non-bonus dernier capturé (défaut 0) */

static bool MakeTarget(int field)
{
    if (!C3D_TexInitVRAM(&sTex[field], PHOTO_TEX_W, PHOTO_TEX_H, GPU_RGBA8))
        return false;
    /* 1:1 à l'affichage (bande 0 affichée 400×240) → NEAREST ; CLAMP
     * empêche le voisinage du bord d'aspirer les texels hors contenu. */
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
        return false; /* garde « jamais en bonus », même prédicat que le dim */
    if (!sTarget[field] && !MakeTarget(field))
        return false; /* VRAM épuisée → repli aplat côté consommateur */
    sLastMainField = field;
    /* Même clear noir que l'écran haut (passage hors table, marges
     * latérales) : la target est définie même si la passe est sautée. */
    C2D_TargetClear(sTarget[field], C2D_Color32(0, 0, 0, 255));
    /* Ici la cible courante = la photo : l'appelant dessine dedans
     * IMMÉDIATEMENT puis rebascule lui-même sa cible (contrat, .h). */
    C2D_SceneBegin(sTarget[field]);
    sValid[field] = true;
    return true;
}

bool TablePhoto_CaptureBand1(int field)
{
    /* PASSE 1 (R3b) : la bande 1 complète la photo dans la MÊME frame de
     * tick — même cible, SANS clear (la bande 0 a nettoyé au tick
     * courant ; un clear ici effacerait son contenu). false = la passe 0
     * de ce tick n'a pas créé de target (VRAM) → le consommateur garde
     * son repli, le champ reste à son état précédent. */
    if (field < 0 || field >= PHOTO_FIELDS)
        return false; /* garde « jamais en bonus », même prédicat */
    if (!sTarget[field] || !sValid[field])
        return false;
    /* Contrat identique à Capture : la cible courante EST la photo. */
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
