/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * field_select_layout_3ds.c — lane R3b : field select, 2 miniatures.
 *
 * Modèle : JVPPBPort Refs/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout) — 2 photos par champ côte à côte, cadre orange
 * 2 px juste hors du rect (SetFrame), carte non choisie atténuée
 * FS_DIM 110/256 par le même mélange vers le noir que bonus_layout_3ds.
 *
 * La photo = la table ENTIÈRE (les 2 bandes alignées, portrait, cf.
 * table_photo_3ds.h TABLE_PHOTO_*) — comme gPortTablePictures 256×448 de
 * la réf, donc le preview affiche la table, pas une tranche. Correction
 * R3b : le contenu est mis à l'échelle SANS crop (« contain ») dans le
 * cadre ; le fond du cadre (zones non couvertes) = FS_DARK.
 *
 * Deux écarts avec la réf, documentés en chiffres plus bas :
 *   1. la réf a des photos déjà au format miniature ; ici la photo vient
 *      de table_photo_3ds (cible 400×464, contenu 264.83×462.41) →
 *      contain + fond ;
 *   2. la réf repeint header / onglets / box Ball Speed elle-même ; ici
 *      tout le vanilla reste dessous (on ne recouvre que la zone des
 *      cartes), la couche OBJ du jeu est repassée par le présentateur.
 *
 * Repli « pas de photo » : TablePhoto_Get rend false tant qu'aucune table
 * n'a été jouée (0 photo = 0 cible) → aplat FS_DARK dans le même cadre,
 * le cadre orange reste dessiné dans les 2 cas.
 */

#include <3ds.h>
#include <citro2d.h>

#include "main.h"             /* gMain.selectedField, MAIN_FIELD_COUNT */
#include "table_photo_3ds.h"  /* photo de la table (Get/ImageOf) + geom */

#include "field_select_layout_3ds.h"

/* --- Géométrie — CHIFFRES À VALIDER LES YEUX (spec §3) ------------------
 *
 * Réf (layouts.c L261-273) : PORT_CANVAS 256×448, PORT_TABLE 256×448
 * (la table occupe TOUT le canvas) :
 *   FS_MARGIN 8, FS_PREVIEW_W = (256 − 3·8)/2 = 116,
 *   FS_PREVIEW_H = 448·116/256 = 203, FS_PREVIEW_Y = 48 (onglets 27..39).
 *
 * Ici : canvas continu du HAUT = 240 large × 240 lignes (branche
 * OPTIONS/TITLE/FIELD_SELECT du présentateur, GBA_CONT_TOP_H), table
 * port = 240×447 (les 2 écrans empilés). Contrainte durе :
 * FS_PREVIEW_Y + FS_PREVIEW_H <= 240.
 *   FS_PREVIEW_W = (240 − 3·8)/2 = 108   → X(0) = 8, X(1) = 124,
 *                                          bord droit 232 (marge 8 ✓)
 *   FS_PREVIEW_H réf = 447·108/240 = 201 → 48 + 201 = 249 > 240 ✗
 *     ⇒ plafonné : FS_PREVIEW_H = 240 − 48 − 8 = 184
 *     ⇒ 48 + 184 = 232 <= 240 ✓ (8 px sous la miniature, marge basse)
 *   Bas miniature + cadre 2 px = 234 <= 240 ✓ ; cadres x 6..118 / 122..234 ✓
 *   Onglets vanilla (y 27..39) NON couverts : haut miniature 48 ✓ ;
 *   header vanilla (y 0..14) non couvert ✓ ;
 *   box Ball Speed vanilla (OBJ, y ≈ 70..106) : recouverte par la
 *   miniature, mais repassée AU-DESSUS par la couche OBJ du présentateur ✓.
 *
 * Contenu photo (table_photo_3ds.h) : 264.83 × 462.41 (TABLE_W·VIEW_K et
 * (232+216)·VIEW_K), ratio 0.573 ; cadre 108×184, ratio 0.587 →
 * contain : échelle min(108/264.83 = 0.4078 ; 184/462.41 = 0.3979)
 * = 0.3979 → image 105.4×184 affichée, bandes FS_DARK de 1.3 px à gauche
 * et à droite (0 en haut/bas), aucun étirement.
 */
#define FS_CANVAS_W 240
#define FS_CANVAS_H 240
#define FS_MARGIN 8
#define FS_PREVIEW_Y 48
#define FS_PREVIEW_W ((FS_CANVAS_W - 3 * FS_MARGIN) / 2)   /* 108 */
#define FS_PREVIEW_H (FS_CANVAS_H - FS_PREVIEW_Y - FS_MARGIN) /* 184 */
#define FS_PREVIEW_X(field) \
    (FS_MARGIN + (field) * (FS_PREVIEW_W + FS_MARGIN))     /* 8 / 124 */

/* Réf FS_ORANGE 0xFFE89028 / FS_DARK 0xFF282830 (ARGB) → C2D (R,G,B,A). */
#define FS_ORANGE C2D_Color32(0xE8, 0x90, 0x28, 255)
#define FS_DARK C2D_Color32(0x28, 0x28, 0x30, 255)
/* Réf FS_DIM 110/256 de luminosité conservée ; C2D_PlainImageTint prend
 * la part MÉLANGÉE vers le noir (idem bonus_layout_3ds : 0.70 ⇒ 30 %
 * conservés ≈ 77/256) → 1 − 110/256 = 0.5703 conservés 43 %. */
#define FS_DIM 110
#define FS_DIM_BLEND ((256.0f - (float)FS_DIM) / 256.0f)
#define FS_FRAME_PX 2.0f

/* Une miniature : fond du cadre, photo entière en « contain » (ou aplat
 * en repli), puis cadre orange. */
static void DrawPreview(int field, int chosen)
{
    const float x = (float)FS_PREVIEW_X(field);
    const float y = (float)FS_PREVIEW_Y;
    const float w = (float)FS_PREVIEW_W;
    const float h = (float)FS_PREVIEW_H;
    C3D_RenderTarget *photo = NULL;
    C2D_Image img;

    /* Fond du cadre = ce qui ne serait pas couvert par la photo. */
    C2D_DrawRectSolid(x, y, 0.4f, w, h, FS_DARK);

    if (TablePhoto_Get(field, &photo) && TablePhoto_ImageOf(photo, &img)) {
        /* La photo = les 2 bandes alignées : on reconstruit la
         * sous-texture du CONTENU (table entière) sur img.tex —
         * ImageOf ne renvoie que la bande haute 400×240 (contrat R3a du
         * bonus). Coordonnées texture : u = x/512, v = 1 − y/512. */
        const float k = 1.0f / (float)TABLE_PHOTO_TEX_W;
        Tex3DS_SubTexture sub = {
            .width = (u16)(TABLE_PHOTO_CW + 0.5f),   /* 265 */
            .height = (u16)(TABLE_PHOTO_CH + 0.5f),  /* 462 */
            .left = TABLE_PHOTO_OX * k,
            .right = (TABLE_PHOTO_OX + TABLE_PHOTO_CW) * k,
            .top = 1.0f,
            .bottom = 1.0f - TABLE_PHOTO_CH / (float)TABLE_PHOTO_TEX_H,
        };
        /* Contain : échelle uniforme, la photo entière reste visible. */
        const float kx = w / TABLE_PHOTO_CW;
        const float ky = h / TABLE_PHOTO_CH;
        const float s = (kx < ky) ? kx : ky;
        const float dw = TABLE_PHOTO_CW * s;
        const float dh = TABLE_PHOTO_CH * s;
        const C2D_DrawParams p = {
            .pos = { .x = x + (w - dw) * 0.5f,
                     .y = y + (h - dh) * 0.5f,
                     .w = dw,
                     .h = dh },
            .center = { 0.0f, 0.0f },
            .depth = 0.5f,
            .angle = 0.0f,
        };

        img.subtex = &sub;
        if (field == chosen) {
            C2D_DrawImage(img, &p, NULL);
        } else {
            C2D_ImageTint tint;
            C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255),
                               FS_DIM_BLEND);
            C2D_DrawImage(img, &p, &tint);
        }
    }
    /* Repli « pas de photo » : le fond FS_DARK posé au-dessus SUFFIT (même
     * aplat dans le même cadre) ; pas d'atténuation ici — le curseur OBJ
     * vanilla fait le feedback de sélection, il est repassé au-dessus. */

    /* Cadre orange 2 px juste HORS du rect (SetFrame de la réf). */
    C2D_DrawRectSolid(x - FS_FRAME_PX, y - FS_FRAME_PX, 0.6f,
                      w + 2.0f * FS_FRAME_PX, FS_FRAME_PX, FS_ORANGE);
    C2D_DrawRectSolid(x - FS_FRAME_PX, y + h, 0.6f,
                      w + 2.0f * FS_FRAME_PX, FS_FRAME_PX, FS_ORANGE);
    C2D_DrawRectSolid(x - FS_FRAME_PX, y, 0.6f, FS_FRAME_PX, h, FS_ORANGE);
    C2D_DrawRectSolid(x + w, y, 0.6f, FS_FRAME_PX, h, FS_ORANGE);
}

void FieldSelectLayout_Draw(C3D_RenderTarget *top)
{
    int field;
    /* Choix courant : le jeu écrit gMain.selectedField ET gMain.tempField
     * à chaque frame depuis gFieldSelectData.selectedField
     * (field_select.c L334-335), mais seul selectedField est initialisé à
     * l'ouverture de l'écran (L145) → c'est lui. Hors 0/1 : aucune
     * atténuation (le vanilla reste seul juge dans ce cas). */
    int chosen = (gMain.selectedField < MAIN_FIELD_COUNT)
                     ? (int)gMain.selectedField
                     : -1;

    C2D_SceneBegin(top);
    for (field = 0; field < MAIN_FIELD_COUNT; field++)
        DrawPreview(field, chosen);
}
