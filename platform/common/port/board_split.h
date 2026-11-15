/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Pinball table geometry and split into two bands.
 *
 * These constants describe the board as it exists in the game
 * data (hence in the ROM), not the way it is displayed. The
 * separation between the two lets the display evolve without
 * touching the game.
 *
 * Origin of the values (verified by dumping the USA ROM):
 *   - graphics/stage/ruby/ruby_board_bg3_tilemap.bin is 4096 bytes =
 *     32 columns x 64 tile rows; only rows 0..55 are
 *     non-empty ⇒ 56 x 8 = 448 px tall.
 *   - ballDrainY = 448 (data/rom_2.s, gFieldBoardConfigs): consistent.
 *   - the capture holes are encoded in the collision
 *     data (typeData), not in a table.
 */

#ifndef PINBALL_PORT_BOARD_SPLIT_H
#define PINBALL_PORT_BOARD_SPLIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Table dimensions, in pixels (the game's world space). */
#define BOARD_WIDTH 240
#define BOARD_HEIGHT 448

/* Frontier between the two displayed bands.
 *
 * 232 px is a multiple of 8 (tile-aligned) and:
 *   - keeps the Ruby B capture hole (Y 214..226) whole in the top band;
 *   - places the center hole (Y 279) and the flippers (Y 384) in the bottom band;
 *   - matches the game's `ballInLowerHalf` threshold, Originally 244.
 *
 * The game's value 244 corresponded to half of the scrolling GBA screen
 * (160 px window) and not to a board frontier. We shift it to 232
 * so that the threshold coincides with the render frontier.
 */
#define BOARD_SPLIT_Y 232

/* Height of each band. */
#define BOARD_BAND_TOP_HEIGHT BOARD_SPLIT_Y                /* 232 */
#define BOARD_BAND_BOTTOM_HEIGHT (BOARD_HEIGHT - BOARD_SPLIT_Y) /* 216 */

/* Band indices. */
#define BOARD_BAND_TOP 0
#define BOARD_BAND_BOTTOM 1
#define BOARD_BAND_COUNT 2

/* Per-entry OAM anchors — multi-part groups whose pieces write
 * a DIFFERENT base (pond bumpers: baseY per bumper; the group's final
 * base = the last parked value → the visible sprite was
 * rebuilt 256 px outside the band and culled, collision zones active).
 * Set by the game's draw loops (patches.json), erased on every
 * LoadSpriteSets (1 frame of validity). Sentinel 0x7F7F = memset 0x7F. */
#define PORT_ANCHOR_NONE 0x7F7F
extern int16_t gPortEntryBaseX[512];
extern int16_t gPortEntryBaseY[512];
void port_ClearEntryAnchors(void);

/* Characteristic world positions, for placing elements.
 * These values come from gFieldBoardConfigs (ROM) and the collision
 * data; they serve as references for rendering. */
#define BOARD_Y_BOARD_TOP 0
#define BOARD_Y_CATCH_HOLE_CENTER 279  /* center hole, ball ejection */
#define BOARD_Y_FLIPPER_PIVOT 384
#define BOARD_Y_DRAIN 448
#define BOARD_Y_BALL_REST 369

/* Band to which a world Y coordinate belongs. */
#define BOARD_BAND_OF_Y(y) ((y) < BOARD_SPLIT_Y ? BOARD_BAND_TOP : BOARD_BAND_BOTTOM)

/* World Y of the top of the band (for absolute-coordinate rendering). */
#define BOARD_BAND_ORIGIN_Y(band) \
    ((band) == BOARD_BAND_TOP ? BOARD_Y_BOARD_TOP : BOARD_SPLIT_Y)

/* --- A4: 2-band rendering driven by the port (board_split.c) ------------ */

/* Per-field activation: patch SetupDisplayRegistersForField calls
 * port_BoardSplit_Set(1) for Ruby/Sapphire, (0) elsewhere (default). */
void port_BoardSplit_Set(int active);
int port_BoardSplit_Active(void);

/* Dirty set by gba_mem.c when the game writes into the zones we
 * rebuild (board tilemaps, BG1 tiles, ring). */
void port_BoardSplit_MarkPoolsDirty(void);   /* maps rewritten */
void port_BoardSplit_MarkArtDirty(void);     /* BG1/ring tiles rewritten */

/* Dynamic writes (lights...): key 0x06020000 + d*1024 + x*32. */
void port_BoardSplit_NoteShadowWrite(uint32_t key);
int port_BoardSplit_IsShadowKey(uint32_t addr);
uint8_t* port_BoardSplit_ShadowPtr(uint32_t key);
/* Post-capture: redirects a game write/read of a rebuilt zone
 * to the RAM store; NULL = normal gVram path (gba_mem.c). */
uint8_t* port_BoardSplit_RouteVram(uint32_t addr);
/* Precise write marking per row/band — gba_mem.c, Dest side
 * ONLY (a read would only arm useless rebuilds). */
void port_BoardSplit_MarkWriteAt(uint32_t addr);

/* Per render pass (presenter_3ds.c): gVram pools+maps, then OAM. */
void port_BoardSplit_Fill(int band);
void port_BoardSplit_RestageOam(int band);

/* Drain (model jvppbport staticview.c DrainFall): while the ball
 * is at the drain (and not on ball saver), a downward offset added to the
 * display Y of the ball — it slides off the table during the ~80
 * frames of the delay instead of staying frozen at the bottom edge of the screen.
 * Advances once per game frame (systemFrameCount lock), callable
 * from both renderers. */
int port_BoardSplit_DrainFall(void);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_BOARD_SPLIT_H */
