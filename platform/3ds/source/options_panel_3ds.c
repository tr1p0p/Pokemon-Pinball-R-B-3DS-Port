/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * options_panel_3ds.c — lane R2 step 3 : panneau d'options port intégré
 * à l'écran Options du jeu (modèle JVPPBPort screenmenu.c/ppu.c, CC0).
 *
 * Vue 2 (canvas à cheval) seulement : les rangées port s'ajoutent SOUS
 * la box BUTTON CONFIG vanilla (qui reste intacte et utilisable),
 * dans la zone charnière (lignes 152..183 du canvas — le bas de
 * l'écran haut en vue 2 ; le modèle jvppb dessine son panneau sous
 * l'écran GBA, nous c'est pareil). Vue 0/1 : inertie totale
 * (vanilla-exact, règle projet).
 *
 * Mécanisme (un seul hook dans le jeu, patches.json src/options.c) :
 * Options_HandleInput() case OPTIONS_STATE_MAIN appelle
 * PortOptionsPanel_Frame() en tête. Le panneau :
 *   - dessine ses 4 rangées dans gBG0TilemapBuffer (lignes tuiles
 *     19..22, sous la box) + DMA BG0 — même technique que le menu
 *     training (trainer.c) ; texte en tuiles port 192+ (au-delà des
 *     192 tuiles du texte cuit de l'écran, max 148 référencé),
 *     palette 0 : idx 1 = blanc, idx 2 = contour, identique au texte
 *     du jeu ;
 *   - recale les entrées 7..10 de gOptionsCursorPositionTable (slots
 *     libres en OPTIONS_STATE_MAIN : le sous-écran EDIT les utilise,
 *     elles sont restaurées à l'entrée EDIT) ;
 *   - consomme A/<-> sur ses rangées (valeur suivante/précédente,
 *     appliquée + persistée Config3DS_Save) et DOWN (déplacement dans
 *     le panneau — le flux vanilla est inerte sur les slots 7..10) ;
 *     UP remonte via vanilla (7-->6), B = sortie vanilla. DOWN@6 ->
 *     entrée du panneau interceptée.
 *
 * Rangées (slot curseur 7..10, positions y tuiles 19..22) :
 *   FILTRE   <NET / LINEAIRE / GRILLE>   gPortConfig.filter
 *   ECRAN    <FIT / GBA / 2 ECRANS>      gPortView (live) + cfg
 *   GYRO     <OFF / ON>                  gPortConfig.gyro (step 4)
 *   SECOUSSE <OFF / ON>                  gPortConfig.rumble (step 4)
 *
 * Fonte : glyphes 5×7 string-art adaptés de JVPPBPort src/text.c (CC0),
 * convertis en tuiles 4bpp 8×8 à l'init (contour automatique idx2).
 * shortcut: rangées LIMITÉES aux lignes BG 19..22 (carte 256px) —
 * plus de rangées demandera la composition pixel type jvppb (R3+).
 */

#include <3ds.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "m4a.h"
#include "config_3ds.h"
#include "constants/bg_music.h"
#include "constants/mem_layout/options.h"

/* Jeu : données de l'écran Options — réplique EXACTE de struct
 * OptionsData (options.c EU L38-64 : définition locale, pas de header)
 * pour des offsets compatibles. Seuls cursorPosition/buttonConfigType/
 * stateMain sont utilisés. */
struct OptionsData {
    s16 stateMain;
    u16 cursorBlinkToggle;
    s16 soundTestBlinkToggle;
    s16 buttonFlashVisible;
    s16 buttonFlashTimer;
    s16 cursorPosition;
    s16 buttonConfigType;
    s16 selectedBGM;
    s16 selectedSE;
    u8 digitsBGM[3];
    u8 digitsSE[3];
    s16 scollWaitFrames;
    u8 buttonEditFlags[6];
    s16 captureFramesRemaining;
    s16 capturedKeysMask;
    s16 capturedButtonSlots[2];
    s16 capturedButtonCount;
    bool8 rumbleEnabled;
    s8 torchicAnimTimer;
    s8 torchicAnimFrame;
    s8 torchicAnimTileId;
    s8 torchicHeadShakeAnimActive;
    s8 noteSizeBlinkState;
    s8 soundTestActive;
};
extern EWRAM_DATA struct OptionsData gOptionsData;
extern struct Vector16 gOptionsCursorPositionTable[16];
extern const struct Vector16 gOptionsCursorPositionTable_Default[16];

/* États de l'écran Options (options.c, enum local non exporté). */
#define OPT_STATE_MAIN      0
#define OPT_STATE_BTNCFG_SEL 3

/* Cursor slots des rangées port (libres en OPTIONS_STATE_MAIN : le
 * sous-écran EDIT utilise 7..12, on restaure à l'entrée EDIT). */
#define PANEL_ROW0 7
#define PANEL_ROWS 4
/* Ligne tuile BG0 de chaque rangée (y = 8 * ligne) : sous la box
 * BUTTON CONFIG (bas de box ~y148), dans la zone charnière vue 2. */
static const s16 sRowTileLine[PANEL_ROWS] = { 19, 20, 21, 22 };
/* Position main-curseur (x = colonne labels vanilla, sous la box). */
static const struct Vector16 sRowCoords[PANEL_ROWS] = {
    { 24, 152 }, { 24, 160 }, { 24, 168 }, { 24, 176 },
};

/* Cellule vierge = glyphe blank vanilla (tuile 31, pal 0 — celle que
 * la tilemap cuite utilise comme remplissage). */
#define PANEL_BLANK_CELL 31

/* Tuiles port : index de départ (le texte cuit de l'écran occupe
 * 0..191 — 6 MEM_SIZE_OF_TILE_ROW DMA ; max référencé 148). */
#define FONT_BASE_TILE 192
#define FONT_TILE_COUNT 96 /* ASCII 32..127 */

/* Destination VRAM : charbase 1 (BG0) au-delà du texte cuit. */
#define FONT_VRAM_DST (BG_VRAM_ADDR_OPTIONS_TEXT_TILES + FONT_BASE_TILE * 32)

/* ---------------------------------------------------------------------
 * Fonte — glyphes string-art (JVPPBPort src/text.c, CC0) + '<' '>'.
 * 7 lignes de 5 px ; converties en tuiles 8×8 (idx1=blanc, contour
 * idx2 auto) à la première frame.
 * --------------------------------------------------------------------- */
struct Glyph {
    char c;
    const char *rows[7];
};

static const struct Glyph sGlyphs[] = {
    {' ', {"", "", "", "", "", "", ""}},
    {'A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}},
    {'C', {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}},
    {'D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."}},
    {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
    {'F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}},
    {'G', {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}},
    {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'J', {"..###", "...#.", "...#.", "...#.", "#..#.", "#..#.", ".##.."}},
    {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
    {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
    {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
    {'N', {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"}},
    {'O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}},
    {'Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}},
    {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
    {'S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
    {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
    {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}},
    {'X', {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"}},
    {'Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}},
    {'Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}},
    {'0', {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}},
    {'1', {".#.", "##.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}},
    {'3', {"####.", "....#", "....#", ".###.", "....#", "....#", "####."}},
    {'4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}},
    {'5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}},
    {'6', {".###.", "#....", "#....", "####.", "#...#", "#...#", ".###."}},
    {'7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}},
    {'8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}},
    {'9', {".###.", "#...#", "#...#", ".####", "....#", "....#", ".###."}},
    {'<', {"..#.", ".#..", "#...", ".#..", "..#.", "....", "...."}},
    {'>', {".#..", "..#.", "...#", "..#.", ".#..", "....", "...."}},
    {'-', {"", "", "", "####", "", "", ""}},
    {'?', {".###.", "#...#", "....#", "...#.", "..#..", "", "..#.."}},
};

static u8 sFontTiles[FONT_TILE_COUNT * 32];
static u8 sCharToTile[96]; /* ASCII 32..127 -> tuile relative, 0xFF = rien */
static int sFontBuilt;

/* Convertit les glyphes en tuiles 4bpp 8×8 + contour (idx2 autour des
 * pixels idx1), et remplit la table char->tuile. */
static void BuildFont(void) {
    int i, x, y;
    u8 px[FONT_TILE_COUNT][8][8]; /* index par pixel, 0 = transparent */

    memset(sCharToTile, 0xFF, sizeof(sCharToTile));
    memset(px, 0, sizeof(px));
    for (i = 0; i < (int)(sizeof(sGlyphs) / sizeof(sGlyphs[0])); i++) {
        const struct Glyph *g = &sGlyphs[i];
        int tile = i; /* tuile relative = index dans la table */

        if (g->c >= 'a' && g->c <= 'z')
            sCharToTile[g->c - 'a' + 'A' - 32] = tile; /* maj forcée */
        else if ((unsigned)(g->c - 32) < 96)
            sCharToTile[g->c - 32] = tile;
        for (y = 0; y < 7; y++) {
            for (x = 0; g->rows[y][x]; x++) {
                if (g->rows[y][x] == '#' && x < 8)
                    px[tile][y + 1][x + 1] = 1; /* marge 1px pour contour */
            }
        }
    }
    /* Contour : tout pixel 0 voisin (4-connexité) d'un pixel 1 -> 2. */
    for (i = 0; i < (int)(sizeof(sGlyphs) / sizeof(sGlyphs[0])); i++) {
        for (y = 0; y < 8; y++) {
            for (x = 0; x < 8; x++) {
                static const s8 dx[4] = { 1, -1, 0, 0 };
                static const s8 dy[4] = { 0, 0, 1, -1 };
                int k;
                if (px[i][y][x] != 0)
                    continue;
                for (k = 0; k < 4; k++) {
                    int nx = x + dx[k], ny = y + dy[k];
                    if (nx < 0 || nx > 7 || ny < 0 || ny > 7)
                        continue;
                    if (px[i][ny][nx] == 1) {
                        px[i][y][x] = 2;
                        break;
                    }
                }
            }
        }
    }
    /* Paquet 4bpp : deux pixels par octet (nibble bas = gauche). */
    for (i = 0; i < FONT_TILE_COUNT; i++) {
        u8 *dst = &sFontTiles[i * 32];
        int row;
        for (row = 0; row < 8; row++) {
            int col;
            for (col = 0; col < 8; col += 2)
                dst[row * 4 + col / 2] =
                    (u8)(px[i][row][col] | (px[i][row][col + 1] << 4));
        }
    }
    sFontBuilt = 1;
}

/* Écrit une chaîne en tuiles port à (col,line) du buffer BG0. */
static void PanelText(int col, int line, const char *s) {
    u16 *cell = &gBG0TilemapBuffer[line * 32 + col];
    for (; *s; s++, cell++) {
        u8 t = (*s >= 32 && *s < 128) ? sCharToTile[*s - 32] : 0xFF;
        *cell = (t == 0xFF) ? PANEL_BLANK_CELL : (FONT_BASE_TILE + t);
    }
}

/* Valeurs affichées. */
static const char *const sFilterNames[] = { "NET", "LINEAIRE", "GRILLE" };
static const char *const sViewNames[] = { "FIT", "GBA", "2 ECRANS" };
static const char *const sOnOff[] = { "OFF", "ON" };

/* Dessine les 4 rangées + recale la table curseur ; DMA BG0. */
static void PanelDraw(void) {
    int i;
    extern volatile int gPortView; /* presenter_3ds.c */

    if (!sFontBuilt)
        BuildFont();
    DmaCopy16(3, sFontTiles, FONT_VRAM_DST, sizeof(sFontTiles));
    for (i = 0; i < PANEL_ROWS; i++)
        gOptionsCursorPositionTable[PANEL_ROW0 + i] = sRowCoords[i];

    PanelText(3, sRowTileLine[0], "FILTRE");
    PanelText(12, sRowTileLine[0], sFilterNames[gPortConfig.filter]);
    PanelText(3, sRowTileLine[1], "ECRAN");
    PanelText(12, sRowTileLine[1], sViewNames[gPortView]);
    PanelText(3, sRowTileLine[2], "GYRO");
    PanelText(12, sRowTileLine[2], sOnOff[gPortConfig.gyro & 1]);
    PanelText(3, sRowTileLine[3], "SECOUSSE");
    PanelText(12, sRowTileLine[3], sOnOff[gPortConfig.rumble & 1]);

    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_OPTIONS_BG0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* Efface les cellules du panneau (sortie de vue 2 / entrée EDIT). */
static void PanelClear(void) {
    int i;
    for (i = 0; i < PANEL_ROWS; i++) {
        u16 *cell = &gBG0TilemapBuffer[sRowTileLine[i] * 32];
        int col;
        for (col = 0; col < 32; col++)
            cell[col] = PANEL_BLANK_CELL;
    }
    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_OPTIONS_BG0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* Change une valeur (+1/-1), l'applique, la persiste. */
static void PanelCycle(int row, int dir) {
    switch (row) {
    case 0:
        gPortConfig.filter = (gPortConfig.filter + dir + 3) % 3;
        break;
    case 1: {
        int v = gPortConfig.view + dir;
        if (v < 0)
            v = 2;
        if (v > 2)
            v = 0;
        gPortConfig.view = v;
        {
            extern volatile int gPortView; /* presenter_3ds.c, live */
            gPortView = v;
        }
        break;
    }
    case 2:
        gPortConfig.gyro ^= 1;
        break;
    case 3:
        gPortConfig.rumble ^= 1;
        break;
    }
    Config3DS_Save();
}

/* ---------------------------------------------------------------------
 * PortOptionsPanel_Frame — hook patches.json (case OPTIONS_STATE_MAIN).
 * 1 = touche consommée (vanilla court-circuité), 0 = vanilla continue.
 * --------------------------------------------------------------------- */
int PortOptionsPanel_Frame(void) {
    int cur = gOptionsData.cursorPosition;
    /* Source de vérité d'affichage = gPortView (probe presenter, mis à
     * jour par pinball.cfg ET par le knob debug trainer) — pas
     * gPortConfig.view qui n'est que la copie persistée. */
    extern volatile int gPortView; /* presenter_3ds.c */

    if (gPortView != 2)
        return 0; /* vue 0/1 : vanilla-exact */

    PanelDraw();

    /* Sous la box vanilla : DOWN@6 entre dans le panneau (UP@7 -> 6 est
     * déjà correct dans le flux vanilla). */
    if (cur == 6 && JOY_NEW(DPAD_DOWN)) {
        m4aSongNumStart(SE_MENU_MOVE);
        gOptionsData.cursorPosition = PANEL_ROW0;
        return 1;
    }
    /* EDIT vanilla (A@6) : le sous-écran réutilise les slots 7..12 —
     * restaurer la table, effacer nos cellules, puis séquence vanilla. */
    if (cur == 6 && JOY_NEW(A_BUTTON)) {
        int i;
        for (i = 0; i < PANEL_ROWS; i++)
            gOptionsCursorPositionTable[PANEL_ROW0 + i] =
                gOptionsCursorPositionTable_Default[PANEL_ROW0 + i];
        PanelClear();
        m4aSongNumStart(SE_MENU_SELECT);
        gOptionsData.buttonConfigType = 4;
        gMain_saveData.buttonConfigType = 4;
        gOptionsData.cursorPosition = 7;
        gOptionsData.stateMain = OPT_STATE_BTNCFG_SEL;
        return 1;
    }
    /* A sur les rangées vanilla 0..5 : un sous-écran (BGM/SE) va prendre
     * la main (stateMain != MAIN -> hook plus appelé) — vider le
     * panneau avant, puis laisser vanilla traiter. */
    if (cur < PANEL_ROW0 && cur != 6 && JOY_NEW(A_BUTTON))
        PanelClear();
    if (cur < PANEL_ROW0 || cur >= PANEL_ROW0 + PANEL_ROWS)
        return 0; /* rangées vanilla : flux vanilla */

    {
        int row = cur - PANEL_ROW0;
        if (JOY_NEW(A_BUTTON)) {
            PanelCycle(row, 1);
            m4aSongNumStart(SE_MENU_SELECT);
            return 1;
        }
        if (JOY_NEW(DPAD_RIGHT)) {
            PanelCycle(row, 1);
            m4aSongNumStart(SE_MENU_MOVE);
            return 1;
        }
        if (JOY_NEW(DPAD_LEFT)) {
            PanelCycle(row, -1);
            m4aSongNumStart(SE_MENU_MOVE);
            return 1;
        }
        if (JOY_NEW(DPAD_DOWN)) {
            /* Le flux vanilla est inerte sur les slots 7..10 en STATE_MAIN
             * (cursorPosition++ borné à <6) : DOWN y est déplacé ici.
             * UP remonte bien via vanilla (7-->6), B sort via vanilla. */
            if (row < PANEL_ROWS - 1) {
                m4aSongNumStart(SE_MENU_MOVE);
                gOptionsData.cursorPosition++;
            }
            return 1;
        }
    }
    return 0; /* UP/B : flux vanilla (UP 7->6 OK, B sort de l'écran) */
}
