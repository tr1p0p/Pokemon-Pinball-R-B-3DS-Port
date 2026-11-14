/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * bonus_layout_3ds.h — lane R3a livrable 3 : présentation des boards BONUS.
 *
 * Modèle : JVPPBPort Refs/jvppbport/JVPPBPort/src/layouts.c L1031-1090
 * (BONUS_X/Y, BONUS_DIM 77/256, BONUS_FRAME 0xFFE6E6E6, MakeBonusImage)
 * + dispatch L1123-1127 (STATE_GAME_MAIN/IDLE + selectedField >=
 * FIELD_BONUS_START → sBonusLayout).
 *
 * Adaptation 2 écrans (la référence compose sur UN canvas) :
 *   écran HAUT = la table atténuée : la photo gelée de table_photo_3ds
 *                (livrable 4), dim 77/256 ; sans photo = aplat sombre ;
 *   écran BAS  = la scène GBA du bonus (déjà rendue par le jeu) + cadre.
 *
 * Module CONSOMMATEUR PUR de la photo : ni target ni capture ici —
 * TablePhoto_Get(TablePhoto_LastMainField(), …) côté table_photo_3ds.c
 * (les miniatures du field select, R3b, consommeront la même API).
 *
 * Contrairement à title_layout_3ds (hooks côté jeu → état consommé par le
 * présentateur), tout se passe DANS la frame C3D : le présentateur appelle
 * BonusLayout_Active() puis BonusLayout_Draw() dans la chaîne native.
 */
#ifndef BONUS_LAYOUT_3DS_H
#define BONUS_LAYOUT_3DS_H

#include <citro3d.h>

/* 1 = frame bonus : (STATE_GAME_MAIN || STATE_GAME_IDLE) &&
 * selectedField >= FIELD_BONUS_START — même gate que le dispatch
 * jvppbport L1125. Sert aussi de garde à la capture photo (jamais de
 * rafraîchissement pendant le bonus). */
int BonusLayout_Active(void);

/* Compose haut (photo atténuée de la table) + bas (scène GBA + cadre).
 * À appeler dans la frame C3D, après GpuRender_BeginFrame()/C2D_Prepare(). */
void BonusLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* BONUS_LAYOUT_3DS_H */
