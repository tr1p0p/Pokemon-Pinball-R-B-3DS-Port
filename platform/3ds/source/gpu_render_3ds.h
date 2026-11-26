/*
 * gpu_render_3ds.h — native Pica200 render engine (Axe R).
 * See gpu_render_3ds.c : replaces CPU rasterization (VirtuaPPU) with a
 * direct GPU compositor, emerald-3ds model (3ds_video.c).
 */
#ifndef GPU_RENDER_3DS_H
#define GPU_RENDER_3DS_H

#include <stdbool.h>
#include <citro2d.h>

/* Atlas + caches. Call after C2D_Prepare(). false = PPU fallback. */
bool GpuRender_Init(void);
void GpuRender_Exit(void);

/* Called once per frame (after C3D_FrameBegin, before the first
 * DrawScene) : resets the full atlas. SYNCDRAW guarantees the previous
 * GPU frame has been consumed → the slots are reusable. */
void GpuRender_BeginFrame(void);

/*
 * Draws the GBA scene into the current C2D target, in canvas
 * coordinates (width × height), transformed by the scale (sx, sy) then
 * the screen translation (ox, oy). page = 0/1 : namespace for the
 * atlas slots (the split rewrites gVram per band between two
 * DrawScene, same address = different content).
 *
 * worldY0 : world window for OBJ (Axe S). >= 0 = sprites are read
 * directly from game structs (spriteGroups + gOamBuffer) and
 * filtered on [worldY0, worldY0+height) — this is the split board
 * path (0 = top band, BOARD_SPLIT_Y = bottom band). They are shifted
 * by `cameraBaseX` (+ X delta) : their value comes from `world −
 * cameraXOffset` (cameraXOffset includes cameraBaseX = GBA window pan,
 * 0..16), while the table is painted at scroll 0 on the 32 columns
 * → canvas = pure world (jvppbport model). < 0 = legacy GBA OAM
 * (gOamMem, non-split scenes, screen = world, no delta).
 *
 * width 256 = full table (BOARD_WIDTH 240 remains the play world) ;
 * 240 = GBA window (non-split scenes).
 */
void GpuRender_DrawScene(int worldY0, int height, int width, float sx,
                         float sy, float ox, float oy, int page);
/* Native HUD (P1) : score (map BG0 rows 62-63) + timer (rows 11-12)
 * read in the BG0 map and redrawn at their TABLE position (jvppbport
 * TakeHudPixels/DrawHud model, see the block in the .c). Called
 * AFTER each band's DrawScene with its window [worldY0,
 * worldY0+height) and its transform (sx,sy,ox,oy) — the timer lands in
 * the top band, the score in the bottom band. */
void GpuRender_DrawHudBoard(int worldY0, int height, float sx, float sy,
                            float ox, float oy, int page);

/* Roulette popup capture: renders the GBA framed window (240x160, BG0 +
 * reel OBJ, backdrop off) into the caller's RGBA8 texture via a native
 * off-screen render. Returns 1 on success, 0 if the target is not ready. */
int GpuRender_CaptureRoulette(C3D_Tex *tex, C3D_RenderTarget *tgt);

/* BG baking (R1, bg_cook_3ds.c) : RGBA5551 palette mirror already
 * converted by updatePalette() + version of the BG banks (sPalVersion[32]
 * — the palette invalidation for the baking). */
const uint16_t* GpuRender_TexPal(void);
uint32_t GpuRender_BgPalVersion(void);

/* GPU probes (GDB :34567 ; shown by the SHOWFPS option) : the last
 * scene (cells << 16 | visible) and the quads rejected by the
 * citro2d buffer (H2 budget). */
extern volatile uint32_t gPortGpuStats;
extern volatile uint32_t gPortGpuDrops;
/* R3c : 0 = DrawScene does not paint the backdrop background (the
 * presenter already composed its layer and only wants the OBJs).
 * Default 1 = vanilla. */
extern volatile int gPortSceneBackdrop;

#endif /* GPU_RENDER_3DS_H */
