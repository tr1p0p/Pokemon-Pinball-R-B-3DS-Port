/*
 * high_scores_layout_3ds.h — écran High Scores, deux listes empilées
 * (lane R3c, arch/11 §3, jalon 0.7).
 *
 * Source de vérité : JVPPBPort `src/layouts.c` L384-726 (ScoreLayout,
 * ScoreListPieces, ScoreSourceLine, ScoreBackdrop). Sur GBA-port, le jeu
 * garde les deux listes côte à côte sur des fonds 512 px (Ruby à map x 0,
 * Sapphire à x 240) et fait défiler entre elles ; ici les deux sont
 * affichées en même temps, **Ruby au-dessus de Sapphire**, chacune sur son
 * propre fond BG3 redessiné, le défilement du jeu étant ignoré.
 *
 * API pour la variante 3DS (citro2d), dans l'esprit du présentateur
 * (presenter_3ds.c : textures sFrame/sFrameBand1, bandes 232/216) —
 * mais sans le toucher : ce module dessine par-dessus.
 */
/*
 * COUTURE PATCHES.JSON (dual-tree EU/US) — étape 8, lane R3c.
 *
 * Ce module déclare en extern (high_scores_layout_3ds.c L39-40) deux
 * symboles que LE JEU doit fournir : PortCaptureBgMap et
 * PortHighScoreNameEntryRow. Ils n'existent dans AUCUN des deux arbres
 * de décompilation (pokepinballrsEU / pokepinballrs) : le membre
 * dual-tree doit ajouter l'entrée ci-dessous à la liste EXISTANTE
 * "src/high_scores.c" de platform/common/port/patches.json (après les
 * deux correctifs déjà présents : signature s32 de GetNewHighScoreIndex
 * + include lang_data_redirect.h marqué "eu": "skip"). Aucune variante
 * "eu" : l'ancrage (définition de CheckAllPokemonCaught, fin de
 * fichier) est identique dans les deux arbres, occurrence unique.
 *
 * PortCaptureBgMap(int bg, int mapX, int w, int h, uint32_t *out) :
 * capture d'un fond BG (bg 3 = rayures + ballon, bg 2 = texte d'une
 * liste) en u32 0xAARRGGBB (0 = pas de pixel), lignes 0..h-1 depuis la
 * colonne de map mapX, scroll vertical inclus, scroll horizontal
 * ignoré — le module pose ses captures à HS_LIST_MAP_X(0/240)
 * (high_scores_layout_3ds.c L333/L570). PortHighScoreNameEntryRow(void)
 * : place (0-7) en saisie de nom, -1 hors saisie — recale la fenêtre de
 * saisie (Compute, high_scores_layout_3ds.c L201). Signatures : le jeu
 * écrit u32 (gba/types.h), le module uint32_t (<stdint.h>) — même type,
 * interop prouvée à l'édition de liens partielle (étape 8).
 *
 * Fragment exact à recopier verbatim dans patches.json (vérifié étape 8 :
 * apply_port_patches.py --base eu PUIS --base us → 0 échec ; les deux
 * high_scores.c patchés compilent avec les flags du build ; les deux
 * symboles sont définis et résolvent les externs de ce module) :
 */

// {
//   "src/high_scores.c": [
//     {
//       "note": "R3c (étape 8) : le relayout 3DS de l'écran High Scores (platform/3ds/source/high_scores_layout_3ds.c, deux listes empilées) dépend de deux symboles fournis PAR LE JEU, définis ici dans CHAQUE arbre (pokepinballrsEU + pokepinballrs — ancrage identique, aucune variante \"eu\") : PortCaptureBgMap — capture d'un fond BG (bg 3 = rayures/ballon, bg 2 = texte d'une liste) en u32 0xAARRGGBB (0 = pas de pixel), lignes 0..h-1 depuis la colonne de map mapX, scroll vertical inclus, scroll horizontal ignoré — et PortHighScoreNameEntryRow — rangée (place 0-7) en saisie de nom, -1 hors saisie. Signatures de JVPPBPort/include/jvppbport.h L153 et JVPPBPort/src/layouts.c L642 (CC0) ; le module 3DS les déclare déjà en extern (high_scores_layout_3ds.c L39-40, avec uint32_t * = u32, gba/types.h). Point d'ancrage : la définition de CheckAllPokemonCaught, en fin de fichier, présente à l'identique dans les deux arbres (occurrence unique vérifiée). Corps = transcription du modèle CC0 (JVPPBPort/src/ppu.c PortCaptureBgMap, JVPPBPort/src/high_scores.c PortHighScoreNameEntryRow) aux accès du port : REG_* surcouche io_reg.h (gIoMem), VRAM gVram (board_split route les zones d'origine : sOrig3/sOrig1/sBg1Src), palette miroir GpuRender_TexPal (gpu_render_3ds.c), décode map/flip/tuile = cookRow (bg_cook_3ds.c L152).",
//       "old": "s8 CheckAllPokemonCaught(void)\n{\n    int i;\n    s16 sp0[NUM_SPECIES];\n\n    for(i = 0; i < NUM_SPECIES; i++)\n        sp0[i] = gMain_saveData.pokedexFlags[i];\n\n    for(i = 0; i < BONUS_SPECIES_START; i++) // TODO: add a proper count for non bonus\n    {\n        if(sp0[i] != 4)\n            return 0;\n    }\n    return 1;\n}\n",
//       "new": "/* PORT (R3c, plateforme 3DS, module high_scores_layout_3ds.c) :\n * signatures dont le module 3DS dépend pour relayouter l'écran\n * High Scores (deux listes empilées, lane R3c) — déclarations\n * recopiées de JVPPBPort/include/jvppbport.h L153 (PortCaptureBgMap,\n * CC0) et de JVPPBPort/src/layouts.c L642 (PortHighScoreNameEntryRow).\n */\nvoid PortCaptureBgMap(int bg, int mapX, int w, int h, u32 *out);\nint PortHighScoreNameEntryRow(void);\nextern const uint16_t *GpuRender_TexPal(void); /* miroir palette BG RGBA5551 (gpu_render_3ds.c) */\n\n/* PORT (R3c) : capture de fond — lignes 0..h-1 du background `bg`\n * depuis la colonne de map `mapX` (scroll horizontal du jeu IGNORÉ :\n * chaque liste 240 px du fond TXT512x256 est ramenée à l'origine),\n * scroll vertical du bg INCLUS. Sortie : u32 0xAARRGGBB, 0 = pas de\n * pixel (alpha 0, l'appelant voit à travers). Décode map + tuiles de\n * gVram avec les registres du jeu lus dans gIoMem (miroir des\n * REG_BG*CNT / REG_BG*VOFS de io_reg.h) ; palette = miroir RGBA5551\n * de GpuRender_TexPal (mêmes clés que le compositeur,\n * gpu_render_3ds.c), le pixel d'indice 0 d'une tuile reste\n * transparent comme sur GBA. La VRAM est lue via\n * gVram : board_split route les maps/arts d'origine vers les stores\n * (sOrig3/sOrig1/sBg1Src, gba_ResolveCopySrc) — écran Scores, le\n * split board est inactif (port_BoardSplit_Active() = 0).\n */\nvoid PortCaptureBgMap(int bg, int mapX, int w, int h, u32 *out)\n{\n    u16 cnt = *(const u16 *)(((const u8 *)gIoMem) + 0x08 + (unsigned)bg * 2);\n    int vofs = *(const u16 *)(((const u8 *)gIoMem) + 0x12 + (unsigned)bg * 4) & 511;\n    u16 dispcnt = *(const u16 *)(((const u8 *)gIoMem) + 0x0);\n    unsigned size = cnt >> 14;\n    unsigned charBlock = (cnt >> 2) & 3u;\n    unsigned screenBase = (cnt >> 8) & 31u;\n    int bpp8 = (cnt >> 7) & 1;\n    unsigned mapWpx = (size & 1) ? 512u : 256u;\n    unsigned mapHpx = (size & 2) ? 512u : 256u;\n    const uint16_t *pal = GpuRender_TexPal();\n    int y, x;\n\n    if (!(dispcnt & (0x0100u << bg)))\n    {\n        memset(out, 0, (size_t)w * (size_t)h * sizeof(u32));\n        return;\n    }\n    for (y = 0; y < h; y++)\n    {\n        u32 *line = out + (size_t)y * (size_t)w;\n        int yy = (y + vofs) & (int)(mapHpx - 1);\n        memset(line, 0, (size_t)w * sizeof(u32));\n        for (x = 0; x < w; x++)\n        {\n            int xx = (x + (mapX & 0x1FF)) & (int)(mapWpx - 1);\n            unsigned tx32 = (unsigned)xx >> 3;\n            unsigned ty32 = (unsigned)yy >> 3;\n            unsigned block = ((ty32 >> 5) * (mapWpx >> 8) + (tx32 >> 5)) * 1024u\n                    + (ty32 & 31u) * 32u + (tx32 & 31u);\n            u16 entry = *(const u16 *)(gVram\n                    + (((screenBase * 0x800u) + block * 2u) & 0xFFFFu));\n            unsigned tile = entry & 0x3FFu;\n            unsigned tx = (unsigned)xx & 7u, ty = (unsigned)yy & 7u;\n            unsigned addr, pair, idx = 0, p;\n            if (entry & 0x400u)\n                tx = 7u - tx;\n            if (entry & 0x800u)\n                ty = 7u - ty;\n            if (bpp8)\n                addr = charBlock * 0x4000u + tile * 64u + ty * 8u + tx;\n            else\n                addr = charBlock * 0x4000u + tile * 32u + ty * 4u + (tx >> 1);\n            if (bpp8)\n                idx = gVram[addr & 0xFFFFu];\n            else\n            {\n                pair = gVram[addr & 0xFFFFu];\n                idx = (tx & 1u) ? (pair >> 4) : (pair & 0xFu);\n                if (idx)\n                    idx += (entry >> 12) * 16u;\n            }\n            p = pal[idx];\n            /* RGBA5551 PICA : R = bits 11-15, G = 6-10, B = 1-5\n             * (toRGBA5551, gpu_render_3ds.c) -> ARGB, 5 -> 8 bits\n             * (x << 3 | x >> 2, miroir du compositeur). */\n            line[x] = idx ? (0xFF000000u\n                    | (u32)((((p >> 11) & 31u) << 3 | ((p >> 11) & 31u) >> 2)) << 16\n                    | (u32)((((p >> 6) & 31u) << 3 | ((p >> 6) & 31u) >> 2)) << 8\n                    | (u32)((((p >> 1) & 31u) << 3 | ((p >> 1) & 31u) >> 2))) : 0u;\n        }\n    }\n}\n\n/* PORT (R3c) : la liste (place 0-7) dont le nom est en saisie, ou -1\n * hors de la saisie (garde mainState/subState du modèle CC0 —\n * mainField n'est PAS filtré : les deux listes vivent sur le même\n * canvas, JVPPBPort/layouts.c L642-648 fait pareil). Le module 3DS\n * recale lui-même liste 0/1 ↔ mainField (0=Ruby, 1=Sapphire).\n */\nint PortHighScoreNameEntryRow(void)\n{\n    if (gMain.mainState != STATE_SCORES_MAIN\n            || gMain.subState != HIGH_SCORE_STATE_NAME_ENTRY)\n        return -1;\n    return gHighScoreScreenState.highScoreIndex;\n}\n\ns8 CheckAllPokemonCaught(void)\n{\n    int i;\n    s16 sp0[NUM_SPECIES];\n\n    for(i = 0; i < NUM_SPECIES; i++)\n        sp0[i] = gMain_saveData.pokedexFlags[i];\n\n    for(i = 0; i < BONUS_SPECIES_START; i++) // TODO: add a proper count for non bonus\n    {\n        if(sp0[i] != 4)\n            return 0;\n    }\n    return 1;\n}\n"
//     }
//   ]
// }

#ifndef HIGH_SCORES_LAYOUT_3DS_H
#define HIGH_SCORES_LAYOUT_3DS_H

#include <stdbool.h>
#include <stdint.h>

/* --- Constantes miroir de JVPPBPort layouts.c (L386-395) --------------- */

#define HS_LIST_H      150  /* en-tête + 8 lignes ; en dessous : le footer (omis ici, pas de câble link) */
#define HS_PANEL_GAP   14   /* les deux barres + 6 lignes entre les listes */
#define HS_BAR_H       4    /* épaisseur du cadre latéral */
#define HS_BAR_INNER   2    /* sa ligne noire à droite */
#define HS_MARGIN      8    /* marge haut/bas du canvas */
#define HS_TOUCH_TOP   40   /* écrans tactiles : place pour le bouton RETOUR */
#define HS_MAX_GAP     24   /* étirement max d'un séparateur (pair) */

#define HS_BALL_CX     185  /* centre du filigrane Poké Ball (mesuré sur l'écran GBA) */
#define HS_BALL_X0     100  /* colonnes du ballon ; à partir de BALL_X1 : cadre */
#define HS_BALL_X1     235
#define HS_BALL_PLAIN_X 50  /* une colonne sans ballon (couleur « unie » de la ligne) */
#define HS_BALL_MAX_SCALE 1.5f /* échelle max du ballon redessiné */

/* Lignes où un séparateur est étiré : sous la rangée 1ère place, puis dans
 * chaque séparateur entre les autres rangées (2 lignes = 1 paire de
 * rayures, à chaque endroit). */
#define HS_SCORE_GAPS_COUNT 7
extern const uint8_t hsScoreGaps[HS_SCORE_GAPS_COUNT];

#define HS_MAX_LIST_H  (HS_LIST_H + HS_MAX_GAP * HS_SCORE_GAPS_COUNT)

#define HS_LIST_W      240  /* largeur d'une liste, centrée sur le canvas */

/* --- État calculé par HighScoresLayout_Compute ------------------------- */

typedef struct HighScoresLayout3ds
{
    int canvasW, canvasH;   /* canvas courant (PortCanvasWidth/Height) */
    int x;                  /* (canvasW - HS_LIST_W) / 2 : colonne des listes */
    int top;                /* y de la liste 0 sur le canvas (centrée) */
    int listH;              /* hauteur d'une liste (HS_LIST_H + gaps étirés) */
    int gap;                /* lignes ajoutées à chaque séparateur — toujours PAIRE (paires de rayures entières) */
    int listTop[2];         /* y de chaque liste : [0]=Ruby, [1]=Sapphire */
    bool touch;             /* écran tactile : top démarre à HS_TOUCH_TOP */
    int nameEntryList;      /* -1 = aucun ; 0/1 = liste en saisie de nom (pièce OBJ étirée zéro, curseur déplacé) */
    int nameEntryFrom, nameEntryTo; /* fenêtre GBA (±16 lignes) autour de la rangée en saisie */
    int nameEntryShift;     /* décalage = rangée * gap (chaque séparateur au-dessus est `gap` lignes plus haut) */
} HighScoresLayout3ds;

/* --- Point d'entrée principal ------------------------------------------ */

/*
 * Calcule la géométrie pour un canvas w×h et un mode de saisie de nom :
 *   nameEntryList = -1 : dialogues (sprites) centrés, (h - 160) / 2 ;
 *   nameEntryList = 0/1 : la liste correspondante, fenêtre ±16 lignes autour
 *   de la rangée PortHighScoreNameEntryRow(), curseurs (sprites) au-dessus.
 * Le gap est forcé pair [0, HS_MAX_GAP] : les séparateurs répètent des
 * paires de rayures entières, pas de demi-rayure.
 * Retourne false si la géométrie est impossible (h trop petit —
 * 2 × HS_LIST_H + HS_PANEL_GAP ne tient pas même à gap 0) ; la structure
 * est alors remplie au mieux (gap 0) pour un rendu dégradé.
 */
bool HighScoresLayout_Compute(HighScoresLayout3ds *out, int w, int h, int nameEntryList);

/*
 * Ligne GBA (dans la liste 240×HS_LIST_H d'origine) affichée sur la ligne
 * `y` d'une liste étirée — miroir exact de ScoreSourceLine() : dans chaque
 * segment on déroule les lignes du bloc, puis les `2 + gap` lignes du
 * séparateur (répétition alternée des 2 lignes sources, via y & 1).
 * `gap` = celui de la dernière Compute() ; helper statique, appelé aussi
 * par le cuisinier de fond (bg_cook_3ds.c) pour étaler le BG3.
 */
int HighScoresLayout_SourceLine(int y, int gap);

/* Nombre de « pièces » de texte que produit une liste étirée (miroir de
 * ScoreListPieces) : 8 blocs de lignes + 7 séparateurs intercalés, soit
 * 2 × HS_SCORE_GAPS_COUNT + 1 tronçons. */
#define HS_PIECES_PER_LIST (HS_SCORE_GAPS_COUNT * 2 + 1)

typedef struct HsPiece3ds
{
    int srcY; /* première ligne GBA du tronçon */
    int h;    /* lignes GBA du tronçon */
    int dh;   /* lignes écran (h ; ou 2 + gap pour un séparateur) */
    int dstY; /* y écran de départ */
} HsPiece3ds;

/*
 * Découpe une liste étirée en tronçons verticaux consécutifs (miroir de
 * ScoreListPieces) : pour i dans [0, HS_SCORE_GAPS_COUNT], un tronçon
 * [from, hsScoreGaps[i]) puis un tronçon de 2 lignes répétées avec un
 * dh = 2 + gap. `y` avancee de haut en bas à partir de `top`.
 * Remplit `pieces[]` (au moins HS_PIECES_PER_LIST entrées).
 * Retourne le nombre de tronçons écrits (HS_PIECES_PER_LIST).
 */
int HighScoresLayout_ListPieces(const HighScoresLayout3ds *l, int list,
                                int srcX, int layers, HsPiece3ds *pieces);

/* --- Rendu (implémenté dans high_scores_layout_3ds.c) ------------------- */

/*
 * Alloue les textures tampon (deux images de fond 240 × HS_MAX_LIST_H
 * linéaires pour le ballon redessiné + quads des barres). false = OOM →
 * l'appelant garde le rendu par-tuile du présentateur, sans blocage.
 */
bool HighScoresLayout_Init(void);
void HighScoresLayout_Exit(void);

/*
 * Dessine l'écran complet sur le canvas courant :
 *   1. fond : gris sombre du cadre (backdropPixels[0][HS_BAR_H*240]) plein
 *      canvas, plutôt que les rayures de chaque liste ;
 *   2. deux images de fond ScoreBackdrop (240 × listH, à x/listTop[i]) :
 *      rayures du BG3 du jeu étalées comme le texte, ballon
 *      rééchantillonné bilinéairement (échelle plafonnée à
 *      HS_BALL_MAX_SCALE, ligne 150 posée en fin d'image pour que la coupe
 *      du bas du ballon reste sous la liste) ;
 *   3. correction de teinte : le gris de Sapphire (0x4A424A, un poil
 *      violacé) est ramené au gris de Ruby pour ne pas jurer à côté ;
 *   4. quatre barres (haut comme flanc gauche : gris ; bas : noir encadré
 *      du gris, largeur 240 - HS_BAR_H - HS_BAR_INNER) qui ferment chaque
 *      cadre ;
 *   5. le texte BG2 par-dessus (tronçons de HighScoresLayout_ListPieces).
 * Squelette de l'étape 5 ; la capture BG3 passe par PortCaptureBgMap.
 */
void HighScoresLayout_Draw(const HighScoresLayout3ds *l);

#endif /* HIGH_SCORES_LAYOUT_3DS_H */
