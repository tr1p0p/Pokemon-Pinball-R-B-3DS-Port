/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * bonus_layout_3ds.c — lane R3a livrable 3 : présentation des boards BONUS.
 *
 * Le jeu rend déjà la scène GBA du bonus lui-même (registres + VRAM du
 * champ bonus, port_BoardSplit_Set(0) hors RUBY/SAPPHIRE → fenêtre GBA
 * 240×160 normale, chemin legacy). Ce module ne fait que la POSER :
 *   - écran BAS  : la scène GBA agrandie, centrée, cadre 2 px 0xFFE6E6E6 ;
 *   - écran HAUT : la photo gelée de la table (table_photo_3ds, livrable 4)
 *     atténuée à 77/256 ; sans photo = aplat sombre BONUS_TABLE_COL.
 * Rien ici ne touche les registres jeu ni le PPU : le buffer sFrame reste
 * pixel-identique (invariant A3), seule la projection change.
 *
 * La scène est appelée comme le chemin « scènes classiques » du
 * présentateur : GpuRender_DrawScene(-1, ...) = fenêtre GBA + OAM legacy
 * (gIoMem/gVram/gOamMem à jour puisqu'aucun fill split n'est nécessaire
 * hors transition).
 */

#include <3ds.h>
#include <citro2d.h>

#include "main.h"             /* gMain.mainState / selectedField */
#include "gpu_render_3ds.h"   /* GpuRender_DrawScene — scène GBA déjà rendue */
#include "table_photo_3ds.h"  /* photo gelée de la table (Get/GetImage) */

#include "bonus_layout_3ds.h"

/* --- Géométrie — CHIFFRES PROVISOIRES, À VALIDER LES YEUX DANS LA GLACE
 *
 * Réf PC (layouts.c L1034-1037) : canvas 256×448, stage = écran GBA
 * 240×160 posé en (BONUS_X 8, BONUS_Y 254), soit 240/256 = 94 % de la
 * largeur (« quasi pleine largeur »), cadre 2 px autour, table peinte
 * derrière tout le canvas à BONUS_DIM 77/256.
 *
 * Adaptation 2 écrans :
 *  - BAS (canvas 320×240) : même intention « quasi pleine largeur » →
 *      échelle uniforme 1.3  →  image 312×208 (97.5 % de 320) ;
 *      centrée horizontalement : x = (320−312)/2 = 4  (et non x = 8) ;
 *      y = (240−208)/2 = 16 ;
 *      cadre 2 px → rect extérieur (2, 14) size 316×212, tiré en 4 barres
 *      APRÈS la scène (une rect derrière laisserait le cadre gris
 *      transparaître dans d'éventuels trous de la scène).
 *  - HAUT (canvas 400×240) : la table atténuée — photo gelée de
 *      table_photo_3ds affichée 1:1 (400×240) et mélangée à 0.70 vers
 *      le noir = image à 30 % ≈ BONUS_DIM 77/256 ; sans photo, repli
 *      aplat BONUS_TABLE_COL.
 * Le cadre 2 px reste en pixels écran (non ×1.3) — comme la réf le compte
 * en pixels canvas à l'échelle 1. */
#define BONUS_GBA_W 240.0f
#define BONUS_GBA_H 160.0f
#define BONUS_SCALE 1.3f
#define BONUS_STAGE_W (BONUS_GBA_W * BONUS_SCALE)          /* 312 */
#define BONUS_STAGE_H (BONUS_GBA_H * BONUS_SCALE)          /* 208 */
#define BONUS_STAGE_X ((320.0f - BONUS_STAGE_W) * 0.5f)    /* 4 */
#define BONUS_STAGE_Y ((240.0f - BONUS_STAGE_H) * 0.5f)    /* 16 */
#define BONUS_FRAME_PX 2.0f

/* Réf BONUS_FRAME 0xFFE6E6E6 (gris symétrique = insensible à l'ordre
 * des canaux). Repli table : le bleu nuit du panneau bonus R2
 * (bonusPanelDraw 0x101B2E) — aplat à remplacer par la photo atténuée. */
#define BONUS_FRAME_COL C2D_Color32(0xE6, 0xE6, 0xE6, 255)
#define BONUS_TABLE_COL C2D_Color32(0x10, 0x1B, 0x2E, 255)

int BonusLayout_Active(void)
{
    return (gMain.mainState == STATE_GAME_MAIN
            || gMain.mainState == STATE_GAME_IDLE)
           && gMain.selectedField >= FIELD_BONUS_START;
}

void BonusLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    const float fx = BONUS_STAGE_X - BONUS_FRAME_PX;   /* 2  */
    const float fy = BONUS_STAGE_Y - BONUS_FRAME_PX;   /* 14 */
    const float fw = BONUS_STAGE_W + 2.0f * BONUS_FRAME_PX; /* 316 */
    const float fh = BONUS_STAGE_H + 2.0f * BONUS_FRAME_PX; /* 212 */

    /* HAUT : la photo gelée de la table (livrable 4), atténuée à
     * 77/256 par mélange 0.70 vers le noir (= image conservée à 30 %,
     * 0.3008 ≈ 77/256). La photo n'est JAMAIS rafraîchie pendant le
     * bonus : capture gardée par !BonusLayout_Active() côté
     * présentateur ET champ >= 2 rejeté par TablePhoto_Capture — même
     * prédicat des deux côtés. Sans photo (warp debug en bonus, aucun
     * board split joué) : aplat BONUS_TABLE_COL. */
    C2D_TargetClear(top, BONUS_TABLE_COL);
    C2D_SceneBegin(top);
    {
        C3D_RenderTarget *photo = NULL;
        C2D_Image img;

        if (TablePhoto_Get(TablePhoto_LastMainField(), &photo)
            && TablePhoto_ImageOf(photo, &img)) {
            C2D_ImageTint tint;
            const C2D_DrawParams p = {
                .pos = { .x = 0.0f, .y = 0.0f, .w = 400.0f, .h = 240.0f },
                .center = { 0.0f, 0.0f },
                .depth = 0.5f,
                .angle = 0.0f,
            };
            /* (Cette version de citro2d n'a pas de C2D_DrawImageWithTint :
             * l'équivalent exact est C2D_DrawImage(img, params, tint).)
             * Coût : 1 quad 400×240 + blend TEV — négligeable face au
             * rendu scène. Alternative si besoin de CPU : TexEnv
             * modulation à la volée (GPU_MULTIPLY, couleur 0.70) — non
             * retenue, le tint C2D fait le même calcul. */
            C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255), 0.70f);
            C2D_DrawImage(img, &p, &tint);
        }
    }

    /* BAS : fond, la scène GBA que le jeu rend déjà, puis le cadre
     * par-dessus (la 2D compose en ordre de soumission : depth test
     * inactif, GPU_ALWAYS — cf. présentateur branche native). */
    C2D_TargetClear(bot, BONUS_TABLE_COL);
    C2D_SceneBegin(bot);
    GpuRender_DrawScene(-1, (int)BONUS_GBA_H, (int)BONUS_GBA_W,
                        BONUS_SCALE, BONUS_SCALE,
                        BONUS_STAGE_X, BONUS_STAGE_Y, 0);
    C2D_DrawRectSolid(fx, fy, 0.5f, fw, BONUS_FRAME_PX, BONUS_FRAME_COL);
    C2D_DrawRectSolid(fx, fy + fh - BONUS_FRAME_PX, 0.5f, fw,
                      BONUS_FRAME_PX, BONUS_FRAME_COL);
    C2D_DrawRectSolid(fx, fy, 0.5f, BONUS_FRAME_PX, fh, BONUS_FRAME_COL);
    C2D_DrawRectSolid(fx + fw - BONUS_FRAME_PX, fy, 0.5f, BONUS_FRAME_PX,
                      fh, BONUS_FRAME_COL);
}
