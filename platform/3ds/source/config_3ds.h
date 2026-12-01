/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * config_3ds.h — persistent 3DS options (lane R2, step 2).
 * See config_3ds.c: sdmc:/3ds/pinball.cfg, absent = exact vanilla,
 * presentation only, never gameplay.
 */

#ifndef CONFIG_3DS_H
#define CONFIG_3DS_H

/* Persistent 3DS options. Defaults: view=1 PIXEL-PERFECT, all other
 * fields 0 = exact vanilla behavior. Extended over the R2 steps that
 * consume the keys. */
struct PortConfig {
    int view; /* ECRAN mode (R2 §1.1 + board part 3): 1 PIXEL-PERFECT
               * (1:1), 2 STRETCHED (menus: 400×240; board: fills the
               * width, gutter cropped except at launch),
               * 3 GBA+ (board: top GBA camera + bottom bonus screen).
               * 0 = legacy PORT_VIEW_UPSCALE: internal fallback only
               * (menus: uniform 360×240 = history; board: k jvppbport
               * 240/232), never offered in the panel — a saved view=0
               * (or out-of-range) is migrated to 1 on load and the
               * config rewritten. The MENUS are locked to the 2-screen
               * canvas (§1.2), outside this key (presenter_3ds.c,
               * STATE_OPTIONS). */
    int filter; /* 0 NEAREST (vanilla), 1 LINEAIRE, 2 LINEAIRE+LCD grid
                 * (GPU sampling — consumed along lane R2). */
    int gyro; /* console tilt -> game nudge (OFF by default, step 4). */
    int rumble; /* GBP patterns -> brief visual shake (OFF, step 4). */
    int showfps; /* shows FPS + GPU drops at the top of the top screen
                  * (step 5). */
    int interpolate; /* R6 lane: sub-pixel smoothing of the camera/board
                      * between the two last presented frames (EU
                      * pc/video.c model). 0 = exact reference (default).
                      * See arch/04 §6: on the VBlank-locked 3DS path this
                      * only changes sub-texel positioning, never cadence. */
};

extern struct PortConfig gPortConfig;

/* Load at boot (before Platform_Init). Return = recognized keys. */
int Config3DS_Load(void);

/* Atomic write .tmp + rename (JVPPBPort sram.c model) — called
 * when the game's Options screen applies a change (step 3). */
void Config3DS_Save(void);

#endif
