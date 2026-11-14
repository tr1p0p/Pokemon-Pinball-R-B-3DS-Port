/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * options_panel_3ds.c — lane R2 step 3 : panneau d'options port intégré
 * à l'écran Options du jeu (modèle JVPPBPort screenmenu.c/ppu.c, CC0).
 *
 * L'écran Options est FIXE en canvas 2 écrans (R2 §1.2 — le présentateur
 * force le canvas dès mainState == STATE_OPTIONS) : les rangées port
 * s'ajoutent SOUS la fenêtre GBA, dans la continuation (lignes tuiles
 * 20..23 = y160..191), le modèle jvppb dessinant son panneau sous
 * l'écran GBA. Le gate « vue 2 » a donc disparu.
 *
 * Preuve ROM (pokepinballrs_eu.gba, gOptionsText_Tilemap) : les lignes
 * BG0 19..31 sont intégralement la tuile vierge 31 (transparente) et
 * BG1 lignes 20+ = tuile 0 « hors écran » = le fond rose de la
 * continuation ; la ligne 19 (y152..159) est ENCORE dans la fenêtre et
 * porte l'art du cadre vanilla (BG1 0x25/0x01) → on n'y touche pas :
 * la fenêtre reste vanilla-exact, la box couvre 160..255.
 *
 * Mécanisme (un seul hook dans le jeu, patches.json src/options.c) :
 * Options_HandleInput() case OPTIONS_STATE_MAIN appelle
 * PortOptionsPanel_Frame() en tête. Le panneau :
 *   - dessine ses 5 rangées dans gBG0TilemapBuffer (lignes tuiles
 *     20..23, sous la fenêtre GBA) + une BOX opaque pleine largeur sur
 *     les lignes 20..31 (y160..255 = toute la continuation visible, y
 *     compris la bande de 16 px sur l'écran bas) + DMA BG0 — même
 *     technique que le menu debug (trainer.c) ; texte en tuiles port
 *     192+ (au-delà des 192 tuiles du texte cuit de l'écran, max 148
 *     référencé), palette 0 : idx 1 = blanc, idx 2 = contour, identique
 *     au texte du jeu ;
 *   - recale les entrées 7..11 de gOptionsCursorPositionTable (slots
 *     libres en OPTIONS_STATE_MAIN : le sous-écran EDIT les utilise,
 *     elles sont restaurées à l'entrée EDIT) ;
 *   - consomme A/<-> sur ses rangées (valeur suivante/précédente,
 *     appliquée + persistée Config3DS_Save) et DOWN (déplacement dans
 *     le panneau — le flux vanilla est inerte sur les slots 7..11) ;
 *     UP remonte via vanilla (7-->6), B = sortie vanilla. DOWN@6 ->
 *     entrée du panneau interceptée.
 *
 * Rangées (slot curseur 7..11, positions y tuiles 20..24) :
 *   FILTRE   <NET / LINEAIRE / GRILLE>   gPortConfig.filter
 *   ECRAN    <UPSCALE / PIXEL-PERFECT / STRETCHED>  gPortView (live) + cfg
 *   GYRO     <OFF / ON>                  gPortConfig.gyro (step 5)
 *   SECOUSSE <OFF / ON>                  gPortConfig.rumble (step 5)
 *   SHOWFPS  <OFF / ON>                  gPortConfig.showfps (step 5)
 *
 * Fonte : glyphes 5×7 string-art adaptés de JVPPBPort src/text.c (CC0),
 * convertis en tuiles 4bpp 8×8 à l'init (contour automatique idx2).
 * shortcut: rangées LIMITÉES aux lignes BG 20..29 (continuation visible
 * 160..239 sur l'écran haut, carte 256px) — plus de rangées demandera la
 * composition pixel type jvppb (R3+).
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
/* Table curseur : en base EU elle est en RAM (le jeu la recopie du ROM
 * Default selon la langue) ; en base US elle est un ROM CONSTANT et le
 * symbole _Default n'existe pas → on ne la touche que sous EU (une
 * écriture ROM planterait, et sur US le hand garde simplement les
 * positions US des slots 7..11, inoffensives). */
extern struct Vector16 gOptionsCursorPositionTable[16];
#ifdef PORT_BASE_EU
extern const struct Vector16 gOptionsCursorPositionTable_Default[16];
#endif

/* États de l'écran Options (options.c, enum local non exporté). */
#define OPT_STATE_MAIN      0
#define OPT_STATE_BTNCFG_SEL 3

/* Cursor slots des rangées port (libres en OPTIONS_STATE_MAIN : le
 * sous-écran EDIT utilise 7..12, on restaure à l'entrée EDIT). */
#define PANEL_ROW0 7
#define PANEL_ROWS 5
/* Ligne tuile BG0 de chaque rangée (y = 8 * ligne) : DANS la
 * continuation, sous la fenêtre GBA (y160..199). */
static const s16 sRowTileLine[PANEL_ROWS] = { 20, 21, 22, 23, 24 };
/* Position main-curseur (x = colonne labels vanilla). */
static const struct Vector16 sRowCoords[PANEL_ROWS] = {
    { 24, 160 }, { 24, 168 }, { 24, 176 }, { 24, 184 }, { 24, 192 },
};

/* Box : toute la continuation visible (lignes tuiles 20..31 = y160..255
 * — 80 px sous la fenêtre sur l'écran haut, plus la bande de 16 px qui
 * franchit la charnière sur l'écran bas). Couvre le fond rose (BG1 tile
 * 0 hors fenêtre) et donne le bandeau jvppb. */
#define BOX_FIRST_LINE 20
#define BOX_LAST_LINE  31

/* Début colonne de la valeur (label = cols 3..11, valeur = cols 12..31).
 * La zone valeur n'a pas besoin de vidage spécifique : PanelBox() vient
 * de repeindre toute la ligne, les glyphes obsolètes disparaissent avec
 * (bug 3.1 — un vidage en tuile 31 laissait transparaître le rose). */

/* Tuiles port : index de départ (le texte cuit de l'écran occupe
 * 0..191 — 6 MEM_SIZE_OF_TILE_ROW DMA ; max référencé 148). */
#define FONT_BASE_TILE 192
#define FONT_TILE_COUNT 97 /* ASCII 32..127 (96 slots) + case pleine */
/* Case pleine (idx 2 = couleur du contour du texte) : fond de la box,
 * OPAQUE — contrairement à la tuile vierge 31 du jeu, qui laisse le
 * fond rose de BG1 passer sous la fenêtre. */
#define BOX_TILE (FONT_BASE_TILE + 96)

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
    /* Contour, puis FOND OPAQUE : une tuile de texte ne doit jamais
     * rester transparente — sinon, sur la box unie, c'est le backdrop
     * rose (palette0 idx0) qui transparaît entre les glyphes. On
     * remplit donc tout le reste avec idx2 (couleur de la box) : le
     * contour devient invisible, mais le texte reste blanc net. */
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
                if (px[i][y][x] == 0)
                    px[i][y][x] = 2;
            }
        }
    }
    /* Case pleine de la box (dernière tuile) : idx 2 = couleur du
     * contour du texte, donc lisible sur l'art vanilla. */
    memset(px[FONT_TILE_COUNT - 1], 2, sizeof(px[FONT_TILE_COUNT - 1]));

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

/* Écrit une chaîne en tuiles port à (col,line) du buffer BG0. Caractère
 * inconnu = case de box (jamais la tuile vierge 31, qui serait
 * transparente sur le rose du backdrop). */
static void PanelText(int col, int line, const char *s) {
    u16 *cell = &gBG0TilemapBuffer[line * 32 + col];
    for (; *s; s++, cell++) {
        u8 t = (*s >= 32 && *s < 128) ? sCharToTile[*s - 32] : 0xFF;
        *cell = (t == 0xFF) ? BOX_TILE : (FONT_BASE_TILE + t);
    }
}

/* Valeurs affichées. */
static const char *const sFilterNames[] = { "NET", "LINEAIRE", "GRILLE" };
/* Modes ECRAN (R2 §1.1 + partie 3 board) : ordre = valeurs PORT_VIEW_*
 * du présentateur. 3 = GBA+ (board : haut caméra GBA, bas écran bonus). */
static const char *const sViewNames[] = { "ACTUEL", "PIXEL-PERFECT",
                                          "STRETCHED", "GBA+" };
static const char *const sOnOff[] = { "OFF", "ON" };

/* Fond de la box : lignes 20..31 pleines, pleine largeur — couvre le
 * fond rose (BG1 hors fenêtre) et survit à la sortie du panneau.
 * C'est aussi le vidage des valeurs (bug 3.1) : la ligne est repeinte
 * entière à chaque frame, plus aucun glyphe obsolète. */
static void PanelBox(void) {
    int line, col;
    for (line = BOX_FIRST_LINE; line <= BOX_LAST_LINE; line++) {
        u16 *cell = &gBG0TilemapBuffer[line * 32];
        for (col = 0; col < 32; col++)
            cell[col] = BOX_TILE;
    }
}

/* Dessine les 5 rangées + recale la table curseur ; DMA BG0. */
static void PanelDraw(void) {
#ifdef PORT_BASE_EU
    int i;
#endif
    extern volatile int gPortView; /* presenter_3ds.c */

    if (!sFontBuilt)
        BuildFont();
    DmaCopy16(3, sFontTiles, FONT_VRAM_DST, sizeof(sFontTiles));
#ifdef PORT_BASE_EU
    for (i = 0; i < PANEL_ROWS; i++)
        gOptionsCursorPositionTable[PANEL_ROW0 + i] = sRowCoords[i];
#endif

    PanelBox();
    PanelText(3, sRowTileLine[0], "FILTRE");
    PanelText(12, sRowTileLine[0], sFilterNames[gPortConfig.filter]);
    PanelText(3, sRowTileLine[1], "ECRAN");
    PanelText(12, sRowTileLine[1], sViewNames[gPortView]);
    PanelText(3, sRowTileLine[2], "GYRO");
    PanelText(12, sRowTileLine[2], sOnOff[gPortConfig.gyro & 1]);
    PanelText(3, sRowTileLine[3], "SECOUSSE");
    PanelText(12, sRowTileLine[3], sOnOff[gPortConfig.rumble & 1]);
    PanelText(3, sRowTileLine[4], "SHOWFPS");
    PanelText(12, sRowTileLine[4], sOnOff[gPortConfig.showfps & 1]);

    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_OPTIONS_BG0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* Efface le texte du panneau en gardant la box (entrée EDIT / sous-
 * écrans BGM-SE) : la continuation ne retombe jamais en fond rose. */
static void PanelClear(void) {
    PanelBox();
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
            v = 3;
        if (v > 3)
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
    case 4:
        gPortConfig.showfps ^= 1;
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

    /* Canvas 2 écrans forcé sur tout l'écran Options (R2 §1.2) : le
     * panneau est donc toujours dessiné, plus de gate sur la vue. */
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
#ifdef PORT_BASE_EU
        int i;
        for (i = 0; i < PANEL_ROWS; i++)
            gOptionsCursorPositionTable[PANEL_ROW0 + i] =
                gOptionsCursorPositionTable_Default[PANEL_ROW0 + i];
#endif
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
