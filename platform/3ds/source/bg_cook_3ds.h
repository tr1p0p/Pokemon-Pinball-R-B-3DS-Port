/*
 * bg_cook_3ds.h — BG baking per band (lane R1, arch/11 §3, milestone 0.6).
 *
 * Replaces the «1 quad per tile» of BG layers (N3DS «grid»
 * artifact : seams of the fractionally scaled 8×8 quads k=240/232) with
 * 1 texture per layer × band composed to the exact GBA semantics,
 * displayed in 1 to 4 quads. See bg_cook_3ds.c for the detail.
 */
#ifndef BG_COOK_3DS_H
#define BG_COOK_3DS_H

#include <stdbool.h>
#include <stdint.h>

/* Toggle probe (GDB stub :34567) : 1 = baked BG layers (default),
 * 0 = per-tile fallback (original Axe R path). */
extern volatile int gPortCooked;
/* Monotonic counters — delta between two GDB reads :
 *   Checked : map lines checked (key) ;
 *   Made    : lines actually baked (Q6 guard : BG3 per frame) ;
 *   Quads   : baked quads submitted (expected ~6-24/band) ;
 *   Drops   : quads rejected by the C2D budget. */
extern volatile uint32_t gPortCookChecked;
extern volatile uint32_t gPortCookMade;
extern volatile uint32_t gPortCookQuads;
extern volatile uint32_t gPortCookDrops;

/* Textures : 3 views (2 split bands + legacy GBA window) × 4 layers =
 * 12 × 128 KiB = 1.5 MiB linear. false = OOM → silent per-tile fallback
 * (the rest of the renderer is unaffected). */
bool BgCook_Init(void);
void BgCook_Exit(void);

/*
 * Bakes (dirty rows only) then draws layer `bg` :
 *   worldY0 >= 0 = split band (0 = top, BOARD_SPLIT_Y = bottom, VOFS/
 *   HOFS set by the presenter, TABLE_W 256 window) ;
 *   worldY0 < 0  = legacy scene (GBA 240 window, raw game registers).
 *
 * Returns 0 = not cookable → caller keeps the per-tile drawBg() :
 * gPortCooked = 0, 512-wide map (the game has none —
 * SetupDisplayRegistersForField = TXT256x512/256x256), canvas > 256,
 * or texture unavailable (OOM).
 */
int BgCook_Render(int bg, int worldY0, int height, int width,
                  float sx, float sy, float ox, float oy);

#endif /* BG_COOK_3DS_H */