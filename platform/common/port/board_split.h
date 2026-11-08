/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Géométrie de la table de pinball et découpage en deux bandes.
 *
 * Ces constantes décrivent la board telle qu'elle existe dans les données
 * du jeu (donc dans la ROM), pas la façon dont on l'affiche. La
 * séparation entre les deux permet de faire évoluer l'affichage sans
 * toucher au jeu.
 *
 * Origine des valeurs (vérifiées par dump de la ROM USA) :
 *   - graphics/stage/ruby/ruby_board_bg3_tilemap.bin fait 4096 octets =
 *     32 colonnes x 64 rangées de tuiles ; seules les rangées 0..55 sont
 *     non vides ⇒ 56 x 8 = 448 px de haut.
 *   - ballDrainY = 448 (data/rom_2.s, gFieldBoardConfigs) : cohérent.
 *   - les trous de capture sont encodés dans les données de collision
 *     (typeData), pas dans une table.
 */

#ifndef PINBALL_PORT_BOARD_SPLIT_H
#define PINBALL_PORT_BOARD_SPLIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Dimensions de la table, en pixels (univers monde du jeu). */
#define BOARD_WIDTH 240
#define BOARD_HEIGHT 448

/* Frontière entre les deux bandes affichées.
 *
 * 232 px est un multiple de 8 (aligné tuile) et :
 *   - garde le trou de capture Ruby B (Y 214..226) entier en bande haute ;
 *   - place le trou central (Y 279) et les flippers (Y 384) en bande basse ;
 *   - correspond au seuil `ballInLowerHalf` du jeu, Originally 244.
 *
 * La valeur 244 du jeu correspondait à la moitié de l'écran GBA scrolling
 * (160 px de fenêtre) et non à une frontière de board. On le décale à 232
 * pour que le seuil coïncide avec la frontière de rendu.
 */
#define BOARD_SPLIT_Y 232

/* Hauteur de chaque bande. */
#define BOARD_BAND_TOP_HEIGHT BOARD_SPLIT_Y                /* 232 */
#define BOARD_BAND_BOTTOM_HEIGHT (BOARD_HEIGHT - BOARD_SPLIT_Y) /* 216 */

/* Index des bandes. */
#define BOARD_BAND_TOP 0
#define BOARD_BAND_BOTTOM 1
#define BOARD_BAND_COUNT 2

/* Ancres OAM par entree — groupes multi-parties dont les pieces ecrivent
 * une base DIFFERENTE (bumpers étang : baseY par bumper ; la base finale
 * du groupe = la valeur parkée du dernier → le sprite visible etait
 * reconstruit 256 px hors bande et cullé, zones de collision actives).
 * Poses par les loops de draw du jeu (patches.json), effacees a chaque
 * LoadSpriteSets (1 frame de validite). Sentinelle 0x7F7F = memset 0x7F. */
#define PORT_ANCHOR_NONE 0x7F7F
extern int16_t gPortEntryBaseX[512];
extern int16_t gPortEntryBaseY[512];
void port_ClearEntryAnchors(void);

/* Positions monde caractéristiques, pour le placement des éléments.
 * Ces valeurs viennent de gFieldBoardConfigs (ROM) et des données de
 * collision ; elles servent de repères pour le rendu. */
#define BOARD_Y_BOARD_TOP 0
#define BOARD_Y_CATCH_HOLE_CENTER 279  /* trou central, éjection de la bille */
#define BOARD_Y_FLIPPER_PIVOT 384
#define BOARD_Y_DRAIN 448
#define BOARD_Y_BALL_REST 369

/* Bande à laquelle appartient une coordonnée Y monde. */
#define BOARD_BAND_OF_Y(y) ((y) < BOARD_SPLIT_Y ? BOARD_BAND_TOP : BOARD_BAND_BOTTOM)

/* Y monde du haut de la bande (pour un rendu en coordonnées absolues). */
#define BOARD_BAND_ORIGIN_Y(band) \
    ((band) == BOARD_BAND_TOP ? BOARD_Y_BOARD_TOP : BOARD_SPLIT_Y)

/* --- A4 : rendu 2 bandes piloté par le port (board_split.c) ------------ */

/* Activation par champ : patch SetupDisplayRegistersForField appelle
 * port_BoardSplit_Set(1) pour Ruby/Sapphire, (0) ailleurs (default). */
void port_BoardSplit_Set(int active);
int port_BoardSplit_Active(void);

/* Dirty posé par gba_mem.c quand le jeu écrit dans les zones qu'on
 * reconstruit (tilemaps de board, tuiles BG1, anneau). */
void port_BoardSplit_MarkPoolsDirty(void);   /* maps ré-écrites */
void port_BoardSplit_MarkArtDirty(void);     /* tuiles BG1/ring ré-écrites */

/* Écritures dynamiques (lumières...) : clé 0x06020000 + d*1024 + x*32. */
void port_BoardSplit_NoteShadowWrite(uint32_t key);
int port_BoardSplit_IsShadowKey(uint32_t addr);
uint8_t* port_BoardSplit_ShadowPtr(uint32_t key);
/* Post-capture : redirige une écriture/lecture jeu d'une zone reconstruite
 * vers le store RAM ; NULL = chemin normal gVram (gba_mem.c). */
uint8_t* port_BoardSplit_RouteVram(uint32_t addr);
/* Marquage d'écriture précis par rangée/bande — gba_mem.c, côté Dest
 * UNIQUEMENT (une lecture n'armerait que des rebuilds inutiles). */
void port_BoardSplit_MarkWriteAt(uint32_t addr);

/* Par passe de rendu (presenter_3ds.c) : gVram pools+maps, puis OAM. */
void port_BoardSplit_Fill(int band);
void port_BoardSplit_RestageOam(int band);

/* Drain (modèle jvppbport staticview.c DrainFall) : pendant que la bille
 * est au drain (et pas en ball saver), décalage vers le bas ajouté au Y
 * d'affichage de la bille — elle glisse hors de la table pendant les ~80
 * frames du délai au lieu de rester figée sur le bord bas de l'écran.
 * Avance une fois par frame de jeu (verrou systemFrameCount), appelable
 * depuis les 2 renderers. */
int port_BoardSplit_DrainFall(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_BOARD_SPLIT_H */
