/*
 * pokedex_layout_3ds.h — full-height Pokédex (lane R3d, arch/11 §3,
 * milestone 0.7).
 *
 * Source of truth: JVPPBPort `src/pokedex.c` L2575-2793 (captures:
 * PortCaptureSecondPage / PortCaptureDrawer / PortCaptureDrawerText /
 * PortDexPortrait) + `JVPPBPort/src/layouts.c` L729-1029 (DexLayout,
 * slicing the GBA page onto a continuous canvas) + `JVPPBPort/include/
 * jvppbport.h` L161-197 (constants).
 *
 * Two-screen adaptation: the reference composes on ONE 256×448 canvas; here
 * the canvas is 240×447 lines, continuous through the hinge (top =
 * lines 0..239, bottom = 240..447 — same convention as SCORES_CANVAS_H,
 * presenter_3ds.c L87), centered horizontally per screen (ox 80/40, like
 * GBA_VIEW_OX / GBA_CONT_OX).
 *
 * Two entry points:
 *   - Port_DexCapturePages(int backdrop): called BY THE GAME at dex init
 *     (hook patches.json, gate PORT_R3_TITLE_EXIT) — outside the C3D frame:
 *     NO C3D/C2D calls. It only pushes the game's maps and
 *     REPLAYS the printing of the pages (PortCaptureSecondPage), while
 *     save/restoring VRAM and the buffers — the rendering of the pages is
 *     deferred to PokedexLayout_Draw, the only place where the GPU runs.
 *   - PokedexLayout_Active/Draw: called by the presenter INSIDE the
 *     C3D frame (pattern bonus_layout_3ds / high_scores_layout_3ds).
 *     Draw RENDERS first the required GBA regions into off-screen
 *     targets (C3D_TexInitVRAM pow2 + C3D_RenderTargetCreateFromTex, recipe
 *     table_photo_3ds / layout_engine_3ds), with the wanted layers masked
 *     in DISPCNT, then composes the backdrop of the two screens + decoded
 *     portraits; the game's OBJ layer is repainted by the presenter
 *     on top (snippet HOOKS_R3D.md: gPortSceneBackdrop + io[0] &=
 *     ~0x0F00).
 *
 * EU base: the captures go through the EU game's printing functions
 * exactly as they are (PrintDexNumbersFromListPosition, PrintString,
 * PrintDexDescription) — extended glyph sheet and 5 languages not
 * duplicated here.
 */
#ifndef POKEDEX_LAYOUT_3DS_H
#define POKEDEX_LAYOUT_3DS_H

#include <citro3d.h>

/* --- Geometry (jvppbport.h L161-197 + layouts.c L750-763) --------------- */

#define DEX_CANVAS_W    240     /* GBA width = canvas width */
#define DEX_CANVAS_H    447     /* top 0..239 + bottom 240..447 (hinge) */
#define DEX_HEADER_H    80      /* header: GBA lines 0..79 */
#define DEX_FOOTER      28      /* margin below the last row */
#define DEX_ROW_H       36      /* row with portrait (DEX_ROW_H layouts.c) */
#define DEX_TEXT_Y      10      /* text 16 lines from the top of the row */
#define DEX_LINE_H      16      /* one GBA list row */
#define DEX_PORTRAIT_X  178
#define DEX_PORTRAIT_Y  2
#define DEX_SHADOW      2       /* drop shadow: portrait x/y offset */
#define DEX_TOTALS_H    22      /* Seen/Own: GBA lines 120..141 */
#define DEX_TOTALS_SRC_Y 40     /* Seen/Own in the list capture (120 - 80) */
#define DEX_TOTALS_DST_Y (DEX_CANVAS_H - 4 - DEX_TOTALS_H) /* 421 */
#define DEX_PAGE_W      160     /* text page: GBA columns 0..159 */
#define DEX_PAGE_H      80      /* GBA lines 80..159 */
#define DEX_ROWS        ((DEX_CANVAS_H - DEX_HEADER_H - DEX_FOOTER) / DEX_ROW_H) /* 9 */
#define DEX_PAGES       ((DEX_ROWS + 4) / 5)                                  /* 2 */
#define DEX_BAR_X       12      /* GBA bar: columns 12..15 (jvppbport) */
#define DEX_BAR_W       4
#define DEX_BAR_TOP     5       /* from the top of the list (line 80) */
#define DEX_BAR_H       71      /* GBA lines 85..155 */
#define DEX_DRAWER_TEXT_H 48    /* one description page */
#define DEX_DRAWER_END  16      /* last lines of the drawer (bottom band) */
#define DEX_DRAWER_MAX_H (2 * DEX_DRAWER_TEXT_H + DEX_DRAWER_END) /* 112 */
#define DEX_PORTRAIT_W  48
#define DEX_PORTRAIT_H  32

/*
 * 1 = Pokédex frame (gMain.mainState == STATE_POKEDEX). Attempts the lazy
 * init of the textures: OOM → 0, the presenter keeps the classic
 * scenes (pattern sHsInit, presenter_3ds.c L826-828).
 */
int PokedexLayout_Active(void);

/*
 * Composes the backdrop of the two screens (clear + C2D scene included): live
 * header, list pages, portraits, Seen/Own, long bar + knob,
 * cursor, drawer. Before that, RENDERS the required regions into off-screen
 * targets — DISPCNT and gPortSceneBackdrop are filtered then RESTORED
 * at once, the replay save/restores VRAM, OAM is touched only to
 * park the game's cursor/knob (see .c). To be called in the C3D frame
 * after GpuRender_BeginFrame()/C2D_Prepare().
 */
void PokedexLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

/*
 * Hook called BY THE GAME at dex init (patches.json "src/pokedex.c",
 * gate PORT_R3_TITLE_EXIT) — OUTSIDE the C3D frame: replay + RAM/VRAM
 * pushes only, no C3D/C2D calls. backdrop != 0: invalidates the capture of the
 * backdrop (it is redone at the next Draw).
 */
void Port_DexCapturePages(int backdrop);

#endif /* POKEDEX_LAYOUT_3DS_H */
