/*
 * high_scores_layout_3ds.h — High Scores screen, two stacked lists
 * (lane R3c, arch/11 §3, milestone 0.7).
 *
 * Source of truth : JVPPBPort `src/layouts.c` L384-726 (ScoreLayout,
 * ScoreListPieces, ScoreSourceLine, ScoreBackdrop). On GBA-port, the game
 * keeps the two lists side by side on 512 px backgrounds (Ruby at map x 0,
 * Sapphire at x 240) and scrolls between them ; here both are
 * displayed at the same time, **Ruby above Sapphire**, each on its own
 * redrawn BG3 background, the game's scrolling being ignored.
 *
 * API in the spirit of the field select (field_select_layout_3ds.h) : the
 * module expresses the screen as ONE layout table of the JVPPBPort engine
 * (layout_engine_3ds.h) on the 256×448 canvas — it no longer composes
 * screen geometry screen by screen (two Compute + two Draw) and does not paint
 * over the presenter : the engine composes, on the two
 * targets the caller hands it. The OBJ layer (dialogs, entry
 * arrows) remains the presenter's (presenter_3ds.c, branch
 * STATE_SCORES_*).
 */
/*
 * PATCHES.JSON SEAM (dual-tree EU/US) — step 8, lane R3c.
 *
 * This module declares extern (high_scores_layout_3ds.c L82-83) two
 * symbols that THE GAME must provide : PortCaptureBgMap and
 * PortHighScoreNameEntryRow. They do not exist in EITHER of the two
 * decompilation trees (pokepinballrsEU / pokepinballrs) : the dual-tree
 * member must add the entry below to the EXISTING
 * "src/high_scores.c" list of platform/common/port/patches.json (after the
 * two fixes already present : s32 signature of GetNewHighScoreIndex
 * + include lang_data_redirect.h marked "eu": "skip"). No "eu"
 * variant : the anchor (definition of CheckAllPokemonCaught, end of
 * file) is identical in both trees, unique occurrence.
 *
 * PortCaptureBgMap(int bg, int mapX, int w, int h, uint32_t *out) :
 * capture of a BG background (bg 3 = stripes + ball, bg 2 = text of one
 * list) as u32 0xAARRGGBB (0 = no pixel), lines 0..h-1 from the
 * map column mapX, vertical scroll included, horizontal scroll
 * ignored — the module now captures ONLY bg 3 (stripes + ball),
 * at HS_LIST_MAP_X(0/240) (high_scores_layout_3ds.c L111 definition /
 * L391 call) : the bg 2 text arrives via the engine's pieces (GBA
 * screen rendered with masked layers), so the game function's bg 2
 * capability remains usable but is no longer called from here.
 * PortHighScoreNameEntryRow(void)
 * : slot (0-7) in name entry, -1 outside name entry — realigns the entry
 * window (Compute, high_scores_layout_3ds.c L254). Signatures : the game
 * writes u32 (gba/types.h), the module uint32_t (<stdint.h>) — same type,
 * interop proven by partial link editing (step 8).
 *
 * Exact fragment to copy verbatim into patches.json (verified in step 8 :
 * apply_port_patches.py --base eu THEN --base us → 0 failure ; both
 * patched high_scores.c compile with the build flags ; both
 * symbols are defined and resolve this module's externs) :
 */

// {
//   "src/high_scores.c": [
//     {
//       "note": "R3c (step 8) : the 3DS relayout of the High Scores screen (platform/3ds/source/high_scores_layout_3ds.c, two stacked lists) depends on two symbols provided BY THE GAME, defined here in EACH tree (pokepinballrsEU + pokepinballrs — identical anchor, no \"eu\" variant) : PortCaptureBgMap — capture of a BG background (bg 3 = stripes/ball, bg 2 = text of one list) as u32 0xAARRGGBB (0 = no pixel), lines 0..h-1 from the map column mapX, vertical scroll included, horizontal scroll ignored — and PortHighScoreNameEntryRow — row (slot 0-7) in name entry, -1 outside name entry. Signatures from JVPPBPort/include/jvppbport.h L153 and JVPPBPort/src/layouts.c L642 (CC0) ; the 3DS module already declares them extern (high_scores_layout_3ds.c L39-40, with uint32_t * = u32, gba/types.h). Anchor point : the definition of CheckAllPokemonCaught, at end of file, present identically in both trees (unique occurrence verified). Body = transcription of the CC0 model (JVPPBPort/src/ppu.c PortCaptureBgMap, JVPPBPort/src/high_scores.c PortHighScoreNameEntryRow) to the port's accesses : REG_* layer over io_reg.h (gIoMem), VRAM gVram (board_split routes the original areas : sOrig3/sOrig1/sBg1Src), mirror palette GpuRender_TexPal (gpu_render_3ds.c), map/flip/tile decode = cookRow (bg_cook_3ds.c L152).",
//       "old": "s8 CheckAllPokemonCaught(void)\n{\n    int i;\n    s16 sp0[NUM_SPECIES];\n\n    for(i = 0; i < NUM_SPECIES; i++)\n        sp0[i] = gMain_saveData.pokedexFlags[i];\n\n    for(i = 0; i < BONUS_SPECIES_START; i++) // TODO: add a proper count for non bonus\n    {\n        if(sp0[i] != 4)\n            return 0;\n    }\n    return 1;\n}\n",
//       "new": "/* PORT (R3c, 3DS platform, module high_scores_layout_3ds.c) :\n * signatures that the 3DS module depends on to relayout the\n * High Scores screen (two stacked lists, lane R3c) — declarations\n * copied from JVPPBPort/include/jvppbport.h L153 (PortCaptureBgMap,\n * CC0) and from JVPPBPort/src/layouts.c L642 (PortHighScoreNameEntryRow).\n */\nvoid PortCaptureBgMap(int bg, int mapX, int w, int h, u32 *out);\nint PortHighScoreNameEntryRow(void);\nextern const uint16_t *GpuRender_TexPal(void); /* BG RGBA5551 mirror palette (gpu_render_3ds.c) */\n\n/* PORT (R3c) : background capture — lines 0..h-1 of background `bg`\n * from the map column `mapX` (game's horizontal scroll IGNORED :\n * each 240 px list of the TXT512x256 background is brought back to\n * the origin), the bg's vertical scroll INCLUDED. Output : u32\n * 0xAARRGGBB, 0 = no pixel (alpha 0, the caller sees through). Decode\n * map + tiles of gVram with the game's registers read in gIoMem\n * (mirror of REG_BG*CNT / REG_BG*VOFS of io_reg.h) ; palette = RGBA5551\n * mirror of GpuRender_TexPal (same keys as the compositor,\n * gpu_render_3ds.c), a tile's index-0 pixel stays\n * transparent as on GBA. VRAM is read via\n * gVram : board_split routes the original maps/arts to the stores\n * (sOrig3/sOrig1/sBg1Src, gba_ResolveCopySrc) — Scores screen, the\n * board split is inactive (port_BoardSplit_Active() = 0).\n */\nvoid PortCaptureBgMap(int bg, int mapX, int w, int h, u32 *out)\n{\n    u16 cnt = *(const u16 *)(((const u8 *)gIoMem) + 0x08 + (unsigned)bg * 2);\n    int vofs = *(const u16 *)(((const u8 *)gIoMem) + 0x12 + (unsigned)bg * 4) & 511;\n    u16 dispcnt = *(const u16 *)(((const u8 *)gIoMem) + 0x0);\n    unsigned size = cnt >> 14;\n    unsigned charBlock = (cnt >> 2) & 3u;\n    unsigned screenBase = (cnt >> 8) & 31u;\n    int bpp8 = (cnt >> 7) & 1;\n    unsigned mapWpx = (size & 1) ? 512u : 256u;\n    unsigned mapHpx = (size & 2) ? 512u : 256u;\n    const uint16_t *pal = GpuRender_TexPal();\n    int y, x;\n\n    if (!(dispcnt & (0x0100u << bg)))\n    {\n        memset(out, 0, (size_t)w * (size_t)h * sizeof(u32));\n        return;\n    }\n    for (y = 0; y < h; y++)\n    {\n        u32 *line = out + (size_t)y * (size_t)w;\n        int yy = (y + vofs) & (int)(mapHpx - 1);\n        memset(line, 0, (size_t)w * sizeof(u32));\n        for (x = 0; x < w; x++)\n        {\n            int xx = (x + (mapX & 0x1FF)) & (int)(mapWpx - 1);\n            unsigned tx32 = (unsigned)xx >> 3;\n            unsigned ty32 = (unsigned)yy >> 3;\n            unsigned block = ((ty32 >> 5) * (mapWpx >> 8) + (tx32 >> 5)) * 1024u\n                    + (ty32 & 31u) * 32u + (tx32 & 31u);\n            u16 entry = *(const u16 *)(gVram\n                    + (((screenBase * 0x800u) + block * 2u) & 0xFFFFu));\n            unsigned tile = entry & 0x3FFu;\n            unsigned tx = (unsigned)xx & 7u, ty = (unsigned)yy & 7u;\n            unsigned addr, pair, idx = 0, p;\n            if (entry & 0x400u)\n                tx = 7u - tx;\n            if (entry & 0x800u)\n                ty = 7u - ty;\n            if (bpp8)\n                addr = charBlock * 0x4000u + tile * 64u + ty * 8u + tx;\n            else\n                addr = charBlock * 0x4000u + tile * 32u + ty * 4u + (tx >> 1);\n            if (bpp8)\n                idx = gVram[addr & 0xFFFFu];\n            else\n            {\n                pair = gVram[addr & 0xFFFFu];\n                idx = (tx & 1u) ? (pair >> 4) : (pair & 0xFu);\n                if (idx)\n                    idx += (entry >> 12) * 16u;\n            }\n            p = pal[idx];\n            /* RGBA5551 PICA : R = bits 11-15, G = 6-10, B = 1-5\n             * (toRGBA5551, gpu_render_3ds.c) -> ARGB, 5 -> 8 bits\n             * (x << 3 | x >> 2, compositor mirror). */\n            line[x] = idx ? (0xFF000000u\n                    | (u32)((((p >> 11) & 31u) << 3 | ((p >> 11) & 31u) >> 2)) << 16\n                    | (u32)((((p >> 6) & 31u) << 3 | ((p >> 6) & 31u) >> 2)) << 8\n                    | (u32)((((p >> 1) & 31u) << 3 | ((p >> 1) & 31u) >> 2))) : 0u;\n        }\n    }\n}\n\n/* PORT (R3c) : the list (slot 0-7) whose name is being entered, or -1\n * outside entry (keeps the CC0 model's mainState/subState —\n * mainField is NOT filtered : both lists live on the same\n * canvas, JVPPBPort/layouts.c L642-648 does the same). The 3DS module\n * realigns list 0/1 ↔ mainField itself (0=Ruby, 1=Sapphire).\n */\nint PortHighScoreNameEntryRow(void)\n{\n    if (gMain.mainState != STATE_SCORES_MAIN\n            || gMain.subState != HIGH_SCORE_STATE_NAME_ENTRY)\n        return -1;\n    return gHighScoreScreenState.highScoreIndex;\n}\n\ns8 CheckAllPokemonCaught(void)\n{\n    int i;\n    s16 sp0[NUM_SPECIES];\n\n    for(i = 0; i < NUM_SPECIES; i++)\n        sp0[i] = gMain_saveData.pokedexFlags[i];\n\n    for(i = 0; i < BONUS_SPECIES_START; i++) // TODO: add a proper count for non bonus\n    {\n        if(sp0[i] != 4)\n            return 0;\n    }\n    return 1;\n}\n"
//     }
//   ]
// }

#ifndef HIGH_SCORES_LAYOUT_3DS_H
#define HIGH_SCORES_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>
#include <stdint.h>

/* --- Mirror constants of JVPPBPort layouts.c (L386-395) --------------- */

#define HS_LIST_H      150  /* header + 8 lines ; below : the footer (omitted here, no link cable) */
#define HS_PANEL_GAP   14   /* the two bars + 6 lines between the lists */
#define HS_BAR_H       4    /* side frame thickness */
#define HS_BAR_INNER   2    /* its black line on the right */
#define HS_MARGIN      8    /* canvas top/bottom margin */
#define HS_TOUCH_TOP   40   /* touch screens : room for the BACK button */
#define HS_MAX_GAP     24   /* max stretch of a separator (even) */

#define HS_BALL_CX     185  /* centre of the Poké Ball watermark (measured on the GBA screen) */
#define HS_BALL_X0     100  /* ball columns ; from BALL_X1 on : frame */
#define HS_BALL_X1     235
#define HS_BALL_PLAIN_X 50  /* a column without the ball (the line's "flat" color) */
#define HS_BALL_MAX_SCALE 1.5f /* max scale of the redrawn ball */

/* Lines where a separator is stretched : under the 1st place row, then in
 * each separator between the other rows (2 lines = 1 pair of
 * stripes, at each spot). */
#define HS_SCORE_GAPS_COUNT 7
extern const uint8_t hsScoreGaps[HS_SCORE_GAPS_COUNT];

#define HS_MAX_LIST_H  (HS_LIST_H + HS_MAX_GAP * HS_SCORE_GAPS_COUNT)

#define HS_LIST_W      240  /* width of a list, centered on the canvas */

/* --- State computed by HighScoresLayout_Compute ------------------------- */

typedef struct HighScoresLayout3ds
{
    int canvasW, canvasH;   /* current canvas (PortCanvasWidth/Height) */
    int x;                  /* (canvasW - HS_LIST_W) / 2 : column of the lists */
    int top;                /* y of list 0 on the canvas (centered) */
    int listH;              /* height of a list (HS_LIST_H + stretched gaps) */
    int gap;                /* lines added to each separator — always EVEN (pairs of whole stripes) */
    int listTop[2];         /* y of each list : [0]=Ruby, [1]=Sapphire */
    bool touch;             /* touch screen : top starts at HS_TOUCH_TOP */
    int nameEntryList;      /* -1 = none ; 0/1 = list in name entry (zero-stretched OBJ piece, cursor moved) */
    int nameEntryFrom, nameEntryTo; /* GBA window (±16 lines) around the row in entry */
    int nameEntryShift;     /* shift = row * gap (each separator above is `gap` lines higher) */
} HighScoresLayout3ds;

/* --- Main entry point ------------------------------------------ */

/*
 * Computes the geometry for a w×h canvas and a name entry mode :
 *   nameEntryList = -1 : dialogs (sprites) centered, (h - 160) / 2 ;
 *   nameEntryList = 0/1 : the corresponding list, ±16-line window around
 *   the PortHighScoreNameEntryRow() row, cursors (sprites) above.
 * The gap is forced even [0, HS_MAX_GAP] : the separators repeat
 * pairs of whole stripes, no half-stripe.
 * Returns false if the geometry is impossible (h too small —
 * 2 × HS_LIST_H + HS_PANEL_GAP does not fit even at gap 0) ; the struct
 * is then filled as best it can (gap 0) for degraded rendering.
 * Draw calls it itself with the engine's canvas (256 × 448) ; it
 * stays exported for whoever wants to read the geometry.
 */
bool HighScoresLayout_Compute(HighScoresLayout3ds *out, int w, int h, int nameEntryList);

/*
 * GBA line (in the original 240×HS_LIST_H list) shown on line
 * `y` of a stretched list — exact mirror of ScoreSourceLine() : in each
 * segment we roll through the block's lines, then the `2 + gap` lines of
 * the separator (alternating repetition of the 2 source lines, via y & 1).
 * `gap` = that of the last Compute() ; static helper of the module,
 * called by the background cooker (hsBackdropBuild, .c) to spread the
 * BG3 stripes like the text.
 */
int HighScoresLayout_SourceLine(int y, int gap);

/* Number of text "pieces" that a stretched list produces (mirror of
 * ScoreListPieces) : 8 line blocks + 7 interleaved separators, i.e.
 * 2 × HS_SCORE_GAPS_COUNT + 1 segments. */
#define HS_PIECES_PER_LIST (HS_SCORE_GAPS_COUNT * 2 + 1)

typedef struct HsPiece3ds
{
    int srcY; /* first GBA line of the segment */
    int h;    /* GBA lines of the segment */
    int dh;   /* screen lines (h ; or 2 + gap for a separator) */
    int dstY; /* starting screen y */
} HsPiece3ds;

/*
 * Slices a stretched list into consecutive vertical segments (mirror of
 * ScoreListPieces) : for i in [0, HS_SCORE_GAPS_COUNT], a segment
 * [from, hsScoreGaps[i]) then a segment of 2 repeated lines with
 * dh = 2 + gap. `y` advances top to bottom from `top`.
 * Fills `pieces[]` (at least HS_PIECES_PER_LIST entries).
 * Returns the number of segments written (HS_PIECES_PER_LIST).
 */
int HighScoresLayout_ListPieces(const HighScoresLayout3ds *l, int list,
                                int srcX, int layers, HsPiece3ds *pieces);

/* --- Rendering (implemented in high_scores_layout_3ds.c) ------------------- */

/*
 * Allocates the 2 background textures (256×256 RGBA8, on the linear heap —
 * C3D_TexInit requires pow2, the old 240×318 returned false). false =
 * OOM → the caller keeps the presenter's per-tile rendering, without
 * blocking.
 */
bool HighScoresLayout_Init(void);
void HighScoresLayout_Exit(void);

/*
 * Draws the full screen as ONE layout table (mirror ScoreLayout
 * L646-724) on the engine's 256×448 canvas, then calls LvDraw :
 *   1. images[0] : the dark grey of the full-canvas frame, read from Ruby's
 *      background (L722), instead of each list's stripes ;
 *   2. images[1..2] : the 2 ScoreBackdrop images (240 × listH, at
 *      x/listTop[i], as texture) : the game's BG3 stripes spread like the
 *      text, ball resampled bilinearly (scale capped at
 *      HS_BALL_MAX_SCALE, line 150 placed at the end of the image so the bottom cut
 *      of the ball stays under the list) ;
 *   3. tint correction : Sapphire's grey (0x4A424A, slightly
 *      purplish) is brought back to Ruby's grey so it does not clash next
 *      to it (L673-682), then images[3..8] : four bars (top like the left
 *      flank : grey ; bottom : black framed by grey, width
 *      240 - HS_BAR_H - HS_BAR_INNER) that close each frame ;
 *   4. pieces : the BG2 text on top (15 segments per list via
 *      HighScoresLayout_ListPieces, BG2 layers masked + bgX = mapX + 1 :
 *      the engine renders the GBA screen, the module no longer decodes pixels).
 * false = OOM (textures here or engine targets) → the presenter
 * falls back to its vanilla scene. The BG3 capture goes through PortCaptureBgMap
 * ; the OBJ layer stays with the presenter — cf. the module's header.
 */
bool HighScoresLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* HIGH_SCORES_LAYOUT_3DS_H */
