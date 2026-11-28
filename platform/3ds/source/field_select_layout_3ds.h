/*
 * field_select_layout_3ds.h — R3b: field select, 2 thumbnails side by
 * side, expressed as ONE layout table (modeled on JVPPBPort).
 *
 * SOURCE OF TRUTH: upstream/jvppbport/JVPPBPort/src/layouts.c L254-382
 * (MakeFieldSelectLayout): FS_MARGIN 8, 2 photos laid side by side,
 * orange frame FS_ORANGE 2 px, unchosen map dimmed FS_DIM 110/256,
 * game name tabs, Ball Speed box, border of 3 × 4 bars.
 *
 * As in PortRenderBegin (ppu.c L1145), this layout REPLACES the whole
 * scene: the presenter does NOT draw the vanilla canvas beforehand.
 * All placement lives in the table (field_select_layout_3ds.c) and the
 * composition in layout_engine_3ds.c — the module knows nothing about
 * the physical screens.
 *
 * Thumbnails: the VANILLA board illustration, taken from the GBA screen
 * rendered by the engine (`fromScreen`) — `gFieldSelectMiniFields_Gfx` is
 * loaded by the game itself (charblock 2 = BG2), cut at (32,32) and
 * (136,32) into 72×112 according to `gFieldSelectWindowTilemap`. Preferred
 * fallback: table_photo_3ds (photo taken during a game) only fills after
 * a game and its stretched rendering is bad — the photo path stays used
 * by the dimmed bonus background.
 */
#ifndef FIELD_SELECT_LAYOUT_3DS_H
#define FIELD_SELECT_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>

/*
 * Composes the full screen on both targets. To be called inside the C3D
 * frame, after GpuRender_BeginFrame()/C2D_Prepare(), instead of the
 * classic scene. false = OOM → the presenter falls back to the vanilla scene.
 */
bool FieldSelectLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* FIELD_SELECT_LAYOUT_3DS_H */
