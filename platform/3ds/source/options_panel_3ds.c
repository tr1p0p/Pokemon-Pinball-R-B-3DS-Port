/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * options_panel_3ds.c — lane R2 step 3: built-in port options panel
 * attached to the game's Options screen (modeled on JVPPBPort
 * screenmenu.c/ppu.c, CC0).
 *
 * The Options screen is FIXED in the 2-screen canvas (R2 §1.2 — the
 * presenter forces the canvas as soon as mainState == STATE_OPTIONS):
 * the port rows are added UNDER the GBA window, in the continuation
 * (tile lines 20..31 = y160..255), the jvppb model drawing its panel
 * under the GBA screen. The "view 2" gate is therefore gone.
 *
 * ROM proof (pokepinballrs_eu.gba, gOptionsText_Tilemap): BG0 lines
 * 19..31 are entirely blank tile 31 (transparent), and
 * BG1 lines 20+ = tile 0 "off screen" = the pink background of the
 * continuation; line 19 (y152..159) is STILL inside the window and
 * carries the vanilla frame art (BG1 0x25/0x01) → we don't touch it:
 * the window stays vanilla-exact, the box covers 160..255.
 *
 * Mechanism (a single hook in the game, patches.json src/options.c):
 * Options_HandleInput() case OPTIONS_STATE_MAIN calls
 * PortOptionsPanel_Frame() at the top. The panel:
 *   - draws its 6 rows into gBG0TilemapBuffer (tile lines
 *     21,23,25,27,29,31, under the GBA window) + a full-width opaque BOX over
 *     lines 20..31 (y160..255 = the whole visible continuation,
 *     including the 16 px band on the bottom screen) + DMA BG0 — the
 *     same technique as the debug menu (trainer.c); text in port tiles
 *     192+ (beyond the 192 tiles of the screen's baked text, max 148
 *     referenced), palette 0: idx 1 = white, idx 2 = outline,
 *     identical to the game's text;
 *   - repositions entries 7..12 of gOptionsCursorPositionTable (free
 *     slots in OPTIONS_STATE_MAIN: the EDIT subscreen uses them,
 *     they are restored when entering EDIT);
 *   - consumes A/<-> on its rows (next/previous value,
 *     applied + persisted with Config3DS_Save) and DOWN (movement
 *     inside the panel — the vanilla flow is inert on slots 7..11);
 *     UP goes back through vanilla (7-->6), B = vanilla exit. DOWN@6 ->
 *     panel entry intercepted.
 *
 * Rows (cursor slot 7..12, tile y positions 21,23,25,27,29,31) sit in a
 * jvppbport-style box: yellow tab band, orange frame, striped grey middle,
 * bold white labels + '< value >' arrows (all in Options palette 0).
 *   FILTRE   <NET / LINEAIRE / GRILLE>   gPortConfig.filter
 *   ECRAN    <PIXEL-PERFECT / STRETCHED / GBA+>  gPortView (live) + cfg
 *   GYRO     <OFF / ON>                  gPortConfig.gyro (step 5)
 *   SECOUSSE <OFF / ON>                  gPortConfig.rumble (step 5)
 *   SHOWFPS  <OFF / ON>                  gPortConfig.showfps (step 5)
 *   INTERP   <OFF / ON>                  gPortConfig.interpolate (R6)
 *
 * Font: 5×7 string-art glyphs adapted from JVPPBPort src/text.c (CC0),
 * converted to 8×8 4bpp tiles at init (white on grey, black outline).
 * shortcut: rows LIMITED to BG lines 21..31 (visible continuation
 * 168..255 across the hinge, 256px map) — more rows will require the
 * jvppb-style pixel composition (R3+).
 */

#include <3ds.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "m4a.h"
#include "config_3ds.h"
#include "constants/bg_music.h"
#include "constants/mem_layout/options.h"

/* Game: Options screen data — EXACT replica of struct
 * OptionsData (options.c EU L38-64: local definition, no header)
 * for compatible offsets. Only cursorPosition/buttonConfigType/
 * stateMain are used. */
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
/* Cursor table: in the EU base it lives in RAM (the game copies it
 * from the ROM Default according to the language); in the US base it
 * is a ROM CONSTANT and the _Default symbol does not exist → we only
 * touch it under EU (a ROM write would crash, and on US the hand
 * simply keeps the US positions of slots 7..11, harmless). */
extern struct Vector16 gOptionsCursorPositionTable[16];
#ifdef PORT_BASE_EU
extern const struct Vector16 gOptionsCursorPositionTable_Default[16];
#endif

/* Options screen states (options.c, local enum, not exported). */
#define OPT_STATE_MAIN      0
#define OPT_STATE_BTNCFG_SEL 3

/* Cursor slots for the port rows (free in OPTIONS_STATE_MAIN: the
 * EDIT subscreen uses 7..12, we restore when entering EDIT). */
#define PANEL_ROW0 7
#define PANEL_ROWS 6
/* BG0 tile line of each row (y = 8 * line): INSIDE the continuation,
 * under the GBA window (y160..255). Line 20 is the box's yellow tab band;
 * rows sit on the odd lines with a grey separator between them, like the
 * jvppbport SCREEN box (screenmenu.c BOX_HEIGHT / 12px rows). */
static const s16 sRowTileLine[PANEL_ROWS] = { 21, 23, 25, 27, 29, 31 };
/* Main-cursor position (x = vanilla label columns). */
static const struct Vector16 sRowCoords[PANEL_ROWS] = {
    { 24, 168 }, { 24, 184 }, { 24, 200 }, { 24, 216 }, { 24, 232 }, { 24, 248 },
};

/* Box: the whole visible continuation (tile lines 20..31 = y160..255
 * — 80 px below the window on the top screen, plus the 16 px band that
 * crosses the hinge on the bottom screen). Covers the pink background
 * (BG1 tile 0 outside the window) and provides the jvppb banner. */
#define BOX_FIRST_LINE 20
#define BOX_LAST_LINE  31

/* Start of the value column (label = cols 3..11, value = cols 12..31).
 * The value area needs no specific clearing: PanelBox() has just
 * repainted the whole line, stale glyphs disappear with it
 * (bug 3.1 — a clear to tile 31 let the pink show through). */

/* Port tiles: start index (the screen's baked text occupies
 * 0..191 — 6 MEM_SIZE_OF_TILE_ROW DMA; max referenced 148). */
#define FONT_BASE_TILE 192
#define FONT_TILE_COUNT 97 /* ASCII 32..127 (96 slots) + full cell */
/* Palette 0 of the Options screen (background.pal): 1=white, 8=yellow,
 * 9=light grey, 13=black. The port box reuses those game colors. */
#define BORDER_TILE (FONT_BASE_TILE + 93) /* orange frame */
#define BAND_TILE   (FONT_BASE_TILE + 94) /* yellow tab band */
#define TAB_TILE    (FONT_BASE_TILE + 95) /* grey tab, white text */
/* Box interior: OPAQUE light grey, unlike the game's blank tile 31 which
 * lets BG1's pink background show through. */
#define BOX_TILE (FONT_BASE_TILE + 96)

/* VRAM destination: charbase 1 (BG0) beyond the baked text. */
#define FONT_VRAM_DST (BG_VRAM_ADDR_OPTIONS_TEXT_TILES + FONT_BASE_TILE * 32)

/* ---------------------------------------------------------------------
 * Font — string-art glyphs (JVPPBPort src/text.c, CC0) + '<' '>'.
 * 7 rows of 5 px; converted to 8×8 tiles (idx1=white, automatic
 * idx2 outline) on the first frame.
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
static u8 sCharToTile[96]; /* ASCII 32..127 -> relative tile, 0xFF = none */
static int sFontBuilt;

/* Converts glyphs to 4bpp 8×8 tiles + outline (idx2 around the
 * idx1 pixels), and fills the char->tile table. */
static void BuildFont(void) {
    int i, x, y;
    u8 px[FONT_TILE_COUNT][8][8]; /* per-pixel index, 0 = transparent */

    memset(sCharToTile, 0xFF, sizeof(sCharToTile));
    memset(px, 0, sizeof(px));
    for (i = 0; i < (int)(sizeof(sGlyphs) / sizeof(sGlyphs[0])); i++) {
        const struct Glyph *g = &sGlyphs[i];
        int tile = i; /* relative tile = index in the table */

        if (g->c >= 'a' && g->c <= 'z')
            sCharToTile[g->c - 'a' + 'A' - 32] = tile; /* forced uppercase */
        else if ((unsigned)(g->c - 32) < 96)
            sCharToTile[g->c - 32] = tile;
        for (y = 0; y < 7; y++) {
            for (x = 0; g->rows[y][x]; x++) {
                if (g->rows[y][x] == '#' && x < 8)
                    px[tile][y + 1][x + 1] = 1; /* 1px margin for the outline */
            }
        }
    }
    /* Outline, then OPAQUE BACKGROUND: a text tile must never stay
     * transparent — otherwise, on the flat box, the pink backdrop
     * (palette0 idx0) shows through between the glyphs. So we fill
     * everything else with idx2 (the box color): the outline becomes
     * invisible, but the text stays crisp white. */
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
                        px[i][y][x] = 13; /* black outline: bold white on grey */
                        break;
                    }
                }
                if (px[i][y][x] == 0)
                    px[i][y][x] = 9; /* opaque light grey box interior */
            }
        }
    }
    /* Game-art box tiles: orange frame, yellow band, grey tab, grey interior
     * with a 1px scanline (the reference's striped box middle). */
    memset(px[FONT_TILE_COUNT - 4], 4, sizeof(px[FONT_TILE_COUNT - 4]));
    memset(px[FONT_TILE_COUNT - 3], 8, sizeof(px[FONT_TILE_COUNT - 3]));
    memset(px[FONT_TILE_COUNT - 2], 9, sizeof(px[FONT_TILE_COUNT - 2]));
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            px[FONT_TILE_COUNT - 1][y][x] = (y & 1) ? 12 : 9;

    /* 4bpp packing: two pixels per byte (low nibble = left). */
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

/* Writes a string in port tiles at (col,line) of the BG0 buffer.
 * Unknown character = box cell (never blank tile 31, which would be
 * transparent over the pink backdrop). */
static void PanelText(int col, int line, const char *s) {
    u16 *cell = &gBG0TilemapBuffer[line * 32 + col];
    for (; *s; s++, cell++) {
        u8 t = (*s >= 32 && *s < 128) ? sCharToTile[*s - 32] : 0xFF;
        *cell = (t == 0xFF) ? BOX_TILE : (FONT_BASE_TILE + t);
    }
}

/* Displayed values. */
static const char *const sFilterNames[] = { "NET", "LINEAIRE", "GRILLE" };
/* ECRAN modes (R2 §1.1 + board part 3): order = the presenter's
 * PORT_VIEW_* values. Slot 0 = internal legacy fallback (PORT_VIEW_UPSCALE),
 * kept for indexing but no longer offered; 1..3 are the selectable modes.
 * 3 = GBA+ (board: top GBA camera, bottom bonus screen). */
static const char *const sViewNames[] = { "", "PIXEL-PERFECT",
                                          "STRETCHED", "GBA+" };
static const char *const sOnOff[] = { "OFF", "ON" };

/* Two jvppbport-style boxes stacked in the continuation: yellow tab bands
 * at lines 20 and 26, orange frame at cols 2/29, striped light-grey middle.
 * Full width opaque (hides BG1 pink); repainted every frame so no stale
 * value survives (bug 3.1). */
static void PanelBox(void) {
    int line, col;
    for (line = BOX_FIRST_LINE; line <= BOX_LAST_LINE; line++) {
        u16 *cell = &gBG0TilemapBuffer[line * 32];
        for (col = 0; col < 32; col++)
            cell[col] = BOX_TILE;
        cell[2] = cell[29] = BORDER_TILE;
    }
    {
        u16 *band;
        for (line = BOX_FIRST_LINE; line <= BOX_LAST_LINE; line += 6) {
            band = &gBG0TilemapBuffer[line * 32];
            for (col = 2; col <= 29; col++)
                band[col] = BAND_TILE;
            for (col = 3; col <= 9; col++)
                band[col] = TAB_TILE; /* name tab */
        }
    }
}

/* Draws the 6 rows + repositions the cursor table; DMA BG0. */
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
    PanelText(3, BOX_FIRST_LINE, "VIDEO");
    PanelText(3, BOX_FIRST_LINE + 6, "SYSTEM");
    {
        static const char *const labels[PANEL_ROWS] = {
            "FILTRE", "ECRAN", "GYRO", "SECOUSSE", "SHOWFPS", "INTERP"
        };
        const char *values[PANEL_ROWS] = {
            sFilterNames[gPortConfig.filter], sViewNames[gPortView],
            sOnOff[gPortConfig.gyro & 1], sOnOff[gPortConfig.rumble & 1],
            sOnOff[gPortConfig.showfps & 1], sOnOff[gPortConfig.interpolate & 1]
        };
        int r;
        for (r = 0; r < PANEL_ROWS; r++) {
            PanelText(3, sRowTileLine[r], labels[r]);
            PanelText(12, sRowTileLine[r], "<");
            PanelText(14, sRowTileLine[r], values[r]);
            PanelText(28, sRowTileLine[r], ">");
        }
    }

    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_OPTIONS_BG0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* Clears the panel text while keeping the box (entering EDIT / BGM-SE
 * subscreens): the continuation never falls back to the pink
 * background. */
static void PanelClear(void) {
    PanelBox();
    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_OPTIONS_BG0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* Changes a value (+1/-1), applies it, persists it. */
static void PanelCycle(int row, int dir) {
    switch (row) {
    case 0:
        gPortConfig.filter = (gPortConfig.filter + dir + 3) % 3;
        break;
    case 1: {
        int v = gPortConfig.view + dir;
        if (v < 1)
            v = 3;
        if (v > 3)
            v = 1;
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
    case 5:
        gPortConfig.interpolate ^= 1;
        break;
    }
    Config3DS_Save();
}

/* ---------------------------------------------------------------------
 * PortOptionsPanel_Frame — hook patches.json (case OPTIONS_STATE_MAIN).
 * 1 = key consumed (vanilla short-circuited), 0 = vanilla continues.
 * --------------------------------------------------------------------- */
int PortOptionsPanel_Frame(void) {
    int cur = gOptionsData.cursorPosition;

    /* 2-screen canvas forced over the whole Options screen (R2 §1.2):
     * the panel is therefore always drawn, no more gate on the view. */
    PanelDraw();

    /* Below the vanilla box: DOWN@6 enters the panel (UP@7 -> 6 is
     * already correct in the vanilla flow). */
    if (cur == 6 && JOY_NEW(DPAD_DOWN)) {
        m4aSongNumStart(SE_MENU_MOVE);
        gOptionsData.cursorPosition = PANEL_ROW0;
        return 1;
    }
    /* Vanilla EDIT (A@6): the subscreen reuses slots 7..12 —
     * restore the table, clear our cells, then the vanilla sequence. */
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
    /* A on the vanilla rows 0..5: a subscreen (BGM/SE) is about to
     * take over (stateMain != MAIN -> hook no longer called) — clear
     * the panel first, then let vanilla handle it. */
    if (cur < PANEL_ROW0 && cur != 6 && JOY_NEW(A_BUTTON))
        PanelClear();
    if (cur < PANEL_ROW0 || cur >= PANEL_ROW0 + PANEL_ROWS)
        return 0; /* vanilla rows: vanilla flow */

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
            /* The vanilla flow is inert on slots 7..10 in STATE_MAIN
             * (cursorPosition++ capped at <6): DOWN is moved here.
             * UP does go back through vanilla (7-->6), B exits through
             * vanilla. */
            if (row < PANEL_ROWS - 1) {
                m4aSongNumStart(SE_MENU_MOVE);
                gOptionsData.cursorPosition++;
            }
            return 1;
        }
    }
    return 0; /* UP/B: vanilla flow (UP 7->6 OK, B leaves the screen) */
}
