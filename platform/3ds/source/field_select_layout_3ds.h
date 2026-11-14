/*
 * field_select_layout_3ds.h — R3b : field select, 2 miniatures côte à
 * côte, exprimé comme une TABLE de layout (modèle JVPPBPort).
 *
 * SOURCE DE VÉRITÉ : Refs/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout) : FS_MARGIN 8, 2 photos posées côte à côte,
 * cadre orange FS_ORANGE 2 px, carte non choisie atténuée FS_DIM 110/256,
 * onglets de nom du jeu, box Ball Speed, bordure 3 × 4 barres.
 *
 * Comme dans PortRenderBegin (ppu.c L1145), ce layout REMPLACE la scène
 * entière : le présentateur ne dessine PAS le canvas vanilla avant.
 * Tout le placement vit dans la table (field_select_layout_3ds.c) et la
 * composition dans layout_engine_3ds.c — le module ne connaît pas les
 * écrans physiques.
 *
 * Miniatures : l'illustration VANILLA du board, prise dans l'écran GBA
 * rendu par le moteur (`fromScreen`) — `gFieldSelectMiniFields_Gfx` est
 * chargée par le jeu lui-même (charblock 2 = BG2), découpée à (32,32) et
 * (136,32) en 72×112 d'après `gFieldSelectWindowTilemap`. Repli
 * privilégié : table_photo_3ds (photo prise en partie) ne se remplit
 * qu'après une partie et son rendu étiré est mauvais — le chemin photo
 * reste utilisé par le fond atténué du bonus.
 */
#ifndef FIELD_SELECT_LAYOUT_3DS_H
#define FIELD_SELECT_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>

/*
 * Compose l'écran complet sur les 2 cibles. À appeler dans la frame C3D,
 * après GpuRender_BeginFrame()/C2D_Prepare(), à la place de la scène
 * classique. false = OOM → le présentateur retombe sur la scène vanilla.
 */
bool FieldSelectLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* FIELD_SELECT_LAYOUT_3DS_H */
