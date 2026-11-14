/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * field_select_layout_3ds.h — lane R3b : field select, 2 miniatures.
 *
 * Modèle : JVPPBPort Refs/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout) : FS_MARGIN 8, 2 photos posées côte à côte,
 * cadre orange FS_ORANGE 2 px, carte non choisie atténuée FS_DIM 110/256.
 *
 * Le module ne compose QUE les 2 miniatures, par-dessus le canvas
 * continu de l'écran haut déjà peint par le présentateur (vanilla
 * dessous : header, onglets de nom, box Ball Speed). La couche OBJ du
 * jeu (curseur / highlight) est repassée AU-DESSUS par le présentateur
 * (technique de la branche scores : DISPCNT BG0..3 coupés avant un
 * DrawScene, voir presenter_3ds.c).
 *
 * Module CONSOMMATEUR PUR de table_photo_3ds (comme bonus_layout_3ds) :
 * ni capture ni cible ici — TablePhoto_Get(0/1) pose la photo du champ,
 * false = repli « pas de photo » documenté (aplat sombre).
 */
#ifndef FIELD_SELECT_LAYOUT_3DS_H
#define FIELD_SELECT_LAYOUT_3DS_H

#include <citro3d.h>

/* Pose les 2 miniatures sur l'écran HAUT. À appeler dans la frame C3D,
 * après GpuRender_BeginFrame()/C2D_Prepare(), le canvas vanilla déjà
 * dessiné (branche canvas continu du présentateur). */
void FieldSelectLayout_Draw(C3D_RenderTarget *top);

#endif /* FIELD_SELECT_LAYOUT_3DS_H */
