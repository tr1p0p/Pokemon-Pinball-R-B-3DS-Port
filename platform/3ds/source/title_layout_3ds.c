/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * title_layout_3ds.c — lane R3a deliverable 1: EXIT row of the title menu;
 * + the whole title screen expressed as ONE table of the layout engine
 * (modeled on field_select_layout_3ds.c).
 *
 * Reference mechanism: JVPPBPort upstream/jvppbport/JVPPBPort/src/titlescreen.c
 * L51-80 (NO_SAVE/SAVED_LAST_ITEM, MENU_EXIT_CHOSEN, MenuPos,
 * DrawExitItem). Here the game already handles all the GBA side (cursor,
 * bounds, flippers on TITLE_EXIT_Y); only these two port hooks are
 * missing:
 *
 *   - Port_TitleExitInput(): the key is consumed by the game, we only
 *     set the state + log. The clean exit (snapshot-save + .tmp/rename)
 *     is done by lane R7: Port_FrameHook() consumes Port_TitleExitRequested()
 *     and longjmp's to Platform_Shutdown() (which flushes the SRAM window);
 *   - Port_TitleExitDraw()  : runs during the game logic, outside the
 *     C3D frame → no C2D/citro2d here, only {visible, y}
 *     (+ the table geometry, integers). The real drawing (citro2d
 *     system font, fpsDraw pattern) lives in presenter_3ds.c — BOTTOM
 *     SCREEN from now on: the EXIT row falls below the hinge (canvas
 *     line ~320, see titleBuild), hence the presenter diff that picks the
 *     target based on the y.
 *
 * THE WHOLE TITLE SCREEN — SOURCE OF TRUTH upstream/jvppbport/JVPPBPort/src/
 * layouts.c :
 *   L119-121  TITLE_LOGO_Y 48, TITLE_PRESS_START_Y 368, TITLE_MENU_Y 256
 *   L123-130  sTitlePieces : logo (BG1), menu box (OBJ), PRESS START
 *             (OBJ) — transcribed literally in sTitlePieces below
 *   L134-137  sTitleLayout : fill BG1 8×8 (the stripes) + the 3 pieces
 *   L145-146  TITLE_MENU_TOP 24, TITLE_MENU_BOTTOM 138
 *   L157      TITLE_EXIT_LINES 176 = TITLE_EXIT_Y of the R3a inserts
 *   L159-179  TitleItemGap / TitleExitCut / PortTitleExitY
 *   L181-210  TitleExitLayout : the table delivered here — box cut at `cut`
 *             (the empty line under the last item), that line stretched by
 *             `gap` to HOUSE the EXIT row, the word and the cursor.
 * TitleLayout() (L212) renders this table in PortPcMenus mode (screenmenu.c
 * L58-61 : staticView && !touch) — the 3DS port is non-touch and carries
 * the R3a row, hence that path. Spread() (called L1108) does not touch it
 * at canvas 256×448 : sExtraW = sExtraH = 0 → returns `in` (L88-90) ;
 * ShiftY() (L35) and Spread() are therefore NEVER ported, the table stays
 * verbatim on the fixed canvas, centered by the engine (ox 72 top / 32 bottom).
 *
 * As in PortRenderBegin (ppu.c L1113), this layout REPLACES the vanilla
 * title scene: the presenter does NOT compose the canvas beforehand.
 * COORDINATES: 256×448 verbatim (layout_engine_3ds.h), no recalculation.
 */

#include <3ds.h>    /* GPU types: citro3d.h (via the header) requires them */
#include <stdio.h>

#include "global.h"
#include "titlescreen.h" /* struct TitlescreenStruct */

#include "title_layout_3ds.h"
#include "layout_engine_3ds.h"

/* GBA line of the EXIT row — layouts.c L157 TITLE_EXIT_LINES, same
 * value as TITLE_EXIT_Y of the R3a inserts (patches.json →
 * src/titlescreen.c): that is where the game places the flippers, and
 * piece 4 of TitleExitLayout would pick it up (not transcribed, see below). */
#define TITLE_EXIT_Y 176

/* --- Constants verbatim layouts.c L119-121 / L145-146 ------------------ */
#define TITLE_LOGO_Y        48
#define TITLE_PRESS_START_Y 368
#define TITLE_MENU_Y        256
#define TITLE_MENU_TOP      24
#define TITLE_MENU_BOTTOM   138

extern struct TitlescreenStruct gTitlescreen;

/* Item positions, declared as-is by the game:
 * US titlescreen.c L67/L70 = gTitle*SelectorPositions (VectorU16) ;
 * EU does not DEFINE these tables (EU tree: gTitle*FlipperPositionsY, one
 * s16 per item) → gate PORT_BASE_EU (build.sh L68, like main_3ds.c). */
#ifdef PORT_BASE_EU
extern const s16 gTitleNoSaveFlipperPositionsY[]; /* 5 items: EU +LANGUAGE */
extern const s16 gTitleSavedFlipperPositionsY[];  /* 6 items */
#define TITLE_LAST_NO_SAVE 4  /* NUM_NO_SAVE_MENU_ITEMS - 1 (EU L20) */
#define TITLE_LAST_SAVED   5  /* NUM_SAVED_MENU_ITEMS - 1 (EU L21) */
#else
extern const struct VectorU16 gTitleNoSaveSelectorPositions[4];
extern const struct VectorU16 gTitleSavedSelectorPositions[5];
#define TITLE_LAST_NO_SAVE 3  /* EXIT row = index 4 (R3a inserts) */
#define TITLE_LAST_SAVED   4
#endif

/* --- The table (verbatim layouts.c L123-137) ----------------------------- */
static const LvPiece sTitlePieces[] = {
    /* Logo block: mascots, PINBALL, RUBY & SAPPHIRE. — L125
     * fillUnder: the reference lays black under this piece (its vanilla
     * BG band has no index-0 pixels, so nothing shows). PLUS art has
     * white rows via BG index 0 — those render alpha-0 in the piece
     * source (correct GBA layer semantics: index 0 passes to what's
     * behind), so black would flash through as stripes: let the layout
     * fill (the same tile-0 texture) show instead. */
    { 0, 0, 240, 138, 8, TITLE_LOGO_Y, LV_LAYER_BG(1),
#ifdef PORT_MOD_PLUS
      1,
#else
      0,
#endif
      0, 0, 0, 0 },
    /* Menu box (lines 24-137 of the GBA screen), over the stripes.
     * dy = TITLE_MENU_Y - 43 + 24 = 237 : the source starts at line
     * 24, the box edge is line 43 (canvas 256). — L127 */
    { 0, 24, 240, 114, 8, TITLE_MENU_Y - 43 + 24, LV_LAYER_OBJ, 1, 0, 0, 0, 0 },
    /* PRESS START (lines 138-159). — L129 */
    { 0, 138, 240, 22, 8, TITLE_PRESS_START_Y - 5, LV_LAYER_OBJ, 1, 0, 0, 0, 0 },
};

/* fill = the BG1 stripes repeated 8×8 over the WHOLE canvas, no image,
 * no tiles. — L134-137 */
static const LvLayout sTitleLayout = {
    .fillBg = 1, .fillX = 0, .fillY = 0, .fillW = 8, .fillH = 8,
    .image = NULL,
    .screenLayers = 0,
    .pieceCount = 3, .pieces = sTitlePieces,
    .imageCount = 0, .images = NULL,
    .tileCount = 0, .tiles = NULL,
};

static LvPiece sPieces[5];  /* TitleExitLayout without its cursor piece */
static int sExitRowY;       /* canvas line of the EXIT row */
static int sExitVisible;    /* 1 = draw the word this frame */
static int sExitY;          /* canvas line of the word */
static int sExitRequested;  /* clean exit requested (consumed by R7) */

/* Last item of the game (layouts.c L169-171 reads pos[count - 1]). */
static int titleLastY(int saved)
{
#ifdef PORT_BASE_EU
    const s16 *pos = saved ? gTitleSavedFlipperPositionsY
                           : gTitleNoSaveFlipperPositionsY;

    return pos[saved ? TITLE_LAST_SAVED : TITLE_LAST_NO_SAVE];
#else
    const struct VectorU16 *pos = saved ? gTitleSavedSelectorPositions
                                        : gTitleNoSaveSelectorPositions;

    return pos[saved ? TITLE_LAST_SAVED : TITLE_LAST_NO_SAVE].y;
#endif
}

/* Gap between 2 items — TitleItemGap, L159-164. */
static int titleItemGap(int saved)
{
#ifdef PORT_BASE_EU
    const s16 *pos = saved ? gTitleSavedFlipperPositionsY
                           : gTitleNoSaveFlipperPositionsY;

    return pos[1] - pos[0];
#else
    const struct VectorU16 *pos = saved ? gTitleSavedSelectorPositions
                                        : gTitleNoSaveSelectorPositions;

    return pos[1].y - pos[0].y;
#endif
}

/* The line where the box is cut: the empty line under the last item —
 * TitleExitCut, L166-172 (`pos[count-1].y + 10`). */
static int titleExitCut(int saved)
{
    return titleLastY(saved) + 10;
}

/* Builds the table for the MOMENT (game state) and the canvas line of
 * the EXIT row. Integers only: callable by the hooks OUTSIDE the C3D frame. */
static void titleBuild(void)
{
    const int saved = gTitlescreen.hasSavedGame ? 1 : 0;
    const int gap = titleItemGap(saved);
    const int cut = titleExitCut(saved);
    const int dy = sTitlePieces[1].dy - gap / 2;   /* L186: box recentered */
    int exitLine;

    /* TitleExitLayout L188-205: logo, box cut in 3 (top / stretched
     * line / bottom), EXIT row on the stretched line, PRESS START. */
    sPieces[0] = sTitlePieces[0];                       /* L188 */
    sPieces[1] = sTitlePieces[1];                       /* L189: down to the cut */
    sPieces[1].h = (int16_t)(cut - TITLE_MENU_TOP);
    sPieces[1].dy = (int16_t)dy;
    sPieces[2] = sTitlePieces[1];                       /* L192: emptied line,
                                                         * repeated gap times */
    sPieces[2].sy = (int16_t)cut;
    sPieces[2].h = 1;
    sPieces[2].dh = (int16_t)gap;
    sPieces[2].dy = (int16_t)(dy + cut - TITLE_MENU_TOP);
    sPieces[3] = sTitlePieces[1];                       /* L197: the rest */
    sPieces[3].sy = (int16_t)cut;
    sPieces[3].h = (int16_t)(TITLE_MENU_BOTTOM - cut);
    sPieces[3].dy = (int16_t)(sPieces[2].dy + gap);
    sPieces[4] = sTitlePieces[2];                       /* L205: PRESS START */

    /* PortTitleExitY (L174-179) = GBA line of the row, then piece 4
     * remaps it onto the canvas: cy = dy + y - sy with sy = TITLE_EXIT_Y
     * (ppu.c PortScreenToCanvas L1563-1567) → the word falls exactly on
     * the stretched line, where the game would have placed the next item.
     * shortcut: piece 4 (L201-204, cursor at sy = TITLE_EXIT_Y) is NOT
     * transcribed — the engine's source target renders only LV_SCREEN_H
     * 160 lines (layout_engine_3ds.c lvRender) and OAM y=176 wraps to
     * −80 (gpu_render_3ds.c drawObjs): it would pick up only void.
     * Only the word, painted by the presenter, marks the row; to be
     * fleshed out if the engine ever renders 240 source lines. */
    exitLine = TITLE_EXIT_Y + titleLastY(saved) + gap - cut;
    sExitRowY = sPieces[2].dy + exitLine - TITLE_EXIT_Y;
}

void Port_TitleExitInput(void)
{
    sExitRequested = 1;
    printf("R3a: title EXIT chosen (state set, clean quit = lane R7)\n");
}

void Port_TitleExitDraw(void)
{
    /* menuVisible = the menu box is open (JVPPBPort DrawExitItem
     * L70: the word follows the box, not the transition sub-states). */
    titleBuild();
    sExitVisible = gTitlescreen.menuVisible ? 1 : 0;
    sExitY = sExitRowY;
}

int Port_TitleExitTake(int *y)
{
    int visible = sExitVisible;

    /* Acknowledge: the game resets the state on every frame where the
     * box is open, so a stale state does not survive the close. */
    sExitVisible = 0;
    if (visible && y)
        *y = sExitY;
    return visible;
}

int Port_TitleExitRequested(void)
{
    return sExitRequested;
}

bool TitleLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    LvLayout l = sTitleLayout;   /* L206: layout = sTitleLayout; */

    titleBuild();
    l.pieceCount = (int)(sizeof(sPieces) / sizeof(sPieces[0]));
    l.pieces = sPieces;
    return LvDraw(&l, top, bot);
}
