/*
 * layout_engine_3ds.h — moteur de layout, porté de JVPPBPort sur le
 * rendu natif Pica200 (lane R3).
 *
 * SOURCE DE VÉRITÉ : Refs/jvppbport/JVPPBPort/include/jvppbport.h L88-140
 * + src/ppu.c PortRenderBegin (L1113) / LayoutBegin (L700) /
 * LayoutScanline (L744) + src/layouts.c (les tables).
 *
 * Leur modèle : un écran court est « rearranged piece by piece » —
 * `struct PortLayout` = un fond (motif répété `fill`, ou image pleine
 * taille) + `tiles` + `images` (photos/rects) + `pieces` (rectangle de
 * l'écran GBA, sous-ensemble de calques, collé en dx,dy). Chaque écran
 * n'est qu'UNE TABLE ; PortScreenLayout() fait le dispatch.
 *
 * Adaptation au GPU (on ne composite pas par pixel) :
 *   - canvas 256×448 RÉPERTOIRE — leurs nombres restent valables ;
 *     centré sur nos 2 écrans → ox 72 (haut, 400) / 32 (bas, 320),
 *     lignes canvas 0..239 en haut, 240..447 en bas. Vérification :
 *     une pièce à sx=0, dx=8 (leur fenêtre GBA centrée) tombe à
 *     72+8 = 80 = GBA_VIEW_OX du présentateur.
 *   - un `piece` = rendu de l'écran GBA dans une cible hors écran
 *     240×160 (calques masqués via DISPCNT, sans le rect backdrop) puis
 *     blit du sous-rect (sx,sy,w,h) → (dx,dy), avec échelle y = dh (la
 *     répétition `r += h` de LayoutScanline) et tint pour `darken`.
 *     La cible est effacée en alpha 0 → les pixels vides laissent voir
 *     le fond (`fillUnder`), comme leur Composite().
 *   - le `fill` = même cible, masquée à `fillBg` seul, dont le sous-rect
 *     (fillX,fillY,fw,fh) est tuilé en WRAP REPEAT (truc de la grille
 *     LCD : subtex width=W, right=W/fw + GPU_REPEAT).
 *   - `images` = blit sous-rect avec `brightness` (tint vers le noir,
 *     256 = inchangé) — la photo arrive de table_photo_3ds.
 *
 * Ordre de composition, EXACT comme LayoutBegin :
 *     base (image pleine taille OU noir) → fill → tiles → images → pieces.
 *
 * Tant que le layout existe, la scène vanilla N'EST PAS rendue par le
 * présentateur : LayoutBegin la remplace intégralement (leur PortRenderBegin
 * fait pareil).
 */
#ifndef LAYOUT_ENGINE_3DS_H
#define LAYOUT_ENGINE_3DS_H

#include <citro3d.h>
#include <stdbool.h>
#include <stdint.h>

/* --- Canvas (verbatim jvppbport.h) ------------------------------------- */
#define LV_CANVAS_W 256
#define LV_CANVAS_H 448
#define LV_SCREEN_W 240   /* écran GBA = source des `pieces` */
#define LV_SCREEN_H 160
#define LV_SPLIT_Y  240   /* ligne canvas où passe la charnière */

/* Placement du canvas sur nos 2 écrans (centrage device, cf. R2). */
#define LV_TOP_OX  ((400 - LV_CANVAS_W) / 2)   /* 72 */
#define LV_BOT_OX  ((320 - LV_CANVAS_W) / 2)   /* 32 */

/* --- Types (champs et ordre verbatim PortLayout*) ----------------------- */

#define LV_LAYER_BG(n) (1 << (n))
#define LV_LAYER_OBJ   (1 << 4)
#define LV_LAYER_ALL   0x1F

typedef struct LvPiece
{
    int16_t sx, sy, w, h;  /* rectangle source sur l'écran GBA */
    int16_t dx, dy;        /* sa place sur le canvas */
    uint8_t layers;        /* LV_LAYER_* à prendre dans le rectangle */
    uint8_t fillUnder;     /* le fond transparaît dessous (sinon noir) */
    uint8_t opaqueObjOnly; /* OBJ : seuls les sprites opaques */
    int16_t bgX;           /* ≠0 : scroll propre des BG (map x = bgX-1) */
    uint8_t darken;        /* assombri 0-16 (fondu GBA), 0 = non */
    int16_t dh;            /* dessiné sur dh lignes (lignes source
                            * répétées) ; 0 = h */
} LvPiece;

typedef struct LvTile
{
    int8_t bg;
    int16_t mapX, mapY, w, h;  /* le motif, en pixels de map (≤64) */
    int16_t dx, dy, dw, dh;    /* le rectangle canvas qu'il couvre */
} LvTile;

typedef struct LvImage
{
    const uint32_t *pixels; /* 0xAARRGGBB w×h ; NULL = rectangle `color`
                             * ou photo (voir `src`) */
    uint32_t color;
    int16_t w, h;           /* taille source */
    int16_t dx, dy;
    int16_t dw, dh;         /* dessiné à cette taille ; 0 = w,h */
    uint16_t brightness;    /* 256 = tel quel */
    /* --- extension 3DS (leur modèle lit un tampon CPU `pixels`, nous une
     * texture GPU : table_photo_3ds). Ignoré si NULL. Le sous-rect est en
     * texels dans la texture. */
    C3D_Tex *srcTex;
    int16_t srcX, srcY, srcW, srcH;
    /* 1 = source = l'écran GBA VANILLA rendu dans la cible hors écran
     * (srcX..srcH en coordonnées écran) — le repli des miniatures de
     * field select : l'art des boards est dans le jeu lui-même
     * (gFieldSelectMiniFields_Gfx, charblock 2 = BG2). */
    uint8_t fromScreen;
} LvImage;

typedef struct LvLayout
{
    int8_t fillBg;               /* <0 : pas de motif */
    int16_t fillX, fillY, fillW, fillH;
    const uint32_t *image;       /* image pleine canvas, ou NULL */
    /* Calques rendus pour les images `fromScreen` (0 = tous). Permet
     * d'écarter une couche que le jeu mélange par alpha (BLDCNT) et que
     * notre compositeur natif peindrait opaque — ex. le FrameShadow BG1
     * du field select, mélangé 50 % sur les mini-fields (field_select.c
     * RenderFieldSelectSprites). */
    uint8_t screenLayers;
    int pieceCount;
    const LvPiece *pieces;
    int imageCount;
    const LvImage *images;
    int tileCount;
    const LvTile *tiles;
} LvLayout;

/*
 * Compose le layout sur les deux cibles. À appeler dans la frame C3D,
 * après GpuRender_BeginFrame()/C2D_Prepare(), AVEC la scène vanilla non
 * rendue. Rend false si une texture n'a pas pu être allouée (l'appelant
 * retombe sur la scène classique).
 */
bool LvDraw(const LvLayout *l, C3D_RenderTarget *top, C3D_RenderTarget *bot);

/* Libère les cibles hors écran (fin de frame/logiciel). */
void LvShutdown(void);

#endif /* LAYOUT_ENGINE_3DS_H */
