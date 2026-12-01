/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * title_layout_3ds.c — the whole title screen expressed as ONE table of
 * the layout engine (modeled on field_select_layout_3ds.c).
 *
 * Source of truth: upstream/jvppbport/JVPPBPort/src/layouts.c L119-137
 * (sTitlePieces / sTitleLayout). As in PortRenderBegin (ppu.c L1113),
 * this layout replaces the vanilla title scene: the presenter does NOT
 * compose the canvas beforehand.
 * COORDINATES: 256×448 verbatim (layout_engine_3ds.h), no recalculation.
 */

#include <3ds.h>    /* GPU types: citro3d.h (via the header) requires them */

#include "global.h"
#include "title_layout_3ds.h"
#include "layout_engine_3ds.h"

/* --- Constants verbatim layouts.c L119-121 ------------------------------ */
#define TITLE_LOGO_Y        48
#define TITLE_PRESS_START_Y 368
#define TITLE_MENU_Y        256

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
    .fillFull = 1, /* stripes cover both 3DS screens, 1:1 (no black bands) */
    .image = NULL,
    .screenLayers = 0,
    .pieceCount = 3, .pieces = sTitlePieces,
    .imageCount = 0, .images = NULL,
    .tileCount = 0, .tiles = NULL,
};

bool TitleLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    return LvDraw(&sTitleLayout, top, bot);
}
