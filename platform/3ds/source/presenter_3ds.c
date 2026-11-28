/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 3DS Presenter — Phase C: citro2d GPU display on the 2 screens.
 *
 * The vendored PPU (VirtuaPPU) composes the GBA window (240×160) into
 * sFrame (ABGR8888). This presenter now projects it onto the 2 screens
 * via citro2d, replacing the provisional A3 CPU blit (23.5 ms/frame):
 *
 *   sFrame ──C3D_SyncDisplayTransfer──► VRAM texture 512×256
 *                                            │
 *                    ┌───────────────────────┴──────────────────┐
 *                    ▼                                          ▼
 *           TOP screen 400×240                    BOTTOM screen 320×240
 *      split: bands 232/216 at UNIFORM scale VIEW_K=240/232, centered
 *      (aspect upstream/img, decision 2026-11-08); non-split: FIT aspect
 *      on top (fill mirror at the bottom).
 *
 * Pattern taken from TMC (upstream/zelda-tmc-3ds/platform/3ds/source/
 * platform_gpu_3ds.c, GPL-3.0-or-later — same code family):
 *   - targets via C2D_CreateScreenTarget (LANDSCAPE coordinates handled
 *     by citro2d's tilted projection — no manual rotation);
 *   - 512×256 transfer INSIDE the active frame (C3D_SyncDisplayTransfer
 *     outside a frame blocks on gspWaitForPPF, cf. TMC renderqueue.c);
 *   - CPU cache cleaned before the GPU DMA (svcStoreProcessDataCache,
 *     local clean without waking core 1);
 *   - 3-stage TEV ConfigureAbgrTextureEnv: the port buffer is ABGR
 *     (red travels in the alpha channel) — otherwise red screen
 *     (PLAN §5.3, trap documented in TMC);
 *   - transfer flags and subtexture formulas identical to TMC
 *     (FLIP_VERT(0), OUT_TILED(1), subtexture top=1 …) — same memory
 *     layout ⇒ same orientation.
 *
 * A3 ACCEPTANCE INVARIANT (docs/PIEGES.md §1 P-f): the PPU buffer
 * (sFrame) stays PIXEL-IDENTICAL to the mGBA capture; only the
 * projection toward the screens changes here.
 *
 * Fallback: if GPU init fails (VRAM texel, citro2d), we fall back to
 * the old CPU blit of the top screen + black bottom (no silent black
 * screen — diag on stdout).
 *
 * A4 (next): runtime geometry 232 + 216 (two bands), the subtexture
 * follows the real rendered height.
 */

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "port/platform.h"
#include "port/board_split.h" /* A4: bands 232/216, fill + restaging */
#include "port/gba_mem.h"     /* gIoMem: saved/restored registers */
#include "global.h"           /* gCurrentPinballGame — wobble tilt */
#include "constants/board/center_screen_states.h" /* PORTRAIT_DISPLAY_MODE_ROULETTE */
#include "main.h"             /* gMain.mainState — forced menus canvas */
#include "config_3ds.h"       /* gPortConfig: filters/gyro/rumble/showfps */
#include "gpu_render_3ds.h"   /* Axis R: native Pica200 render engine */
#include "high_scores_layout_3ds.h" /* R3c: 2 stacked lists */
#include "pokedex_layout_3ds.h" /* R3d: full-height pokédex */
#include "title_layout_3ds.h" /* R3a: state {visible, y} of the EXIT row */
#include "bonus_layout_3ds.h" /* R3a: bonus boards presentation */
#include "table_photo_3ds.h"  /* R3a: table photo (option A) */
#include "field_select_layout_3ds.h" /* R3b: 2 field select thumbnails */
#include "virtuappu.h"     /* virtuappu_registers (geometry + mode) */
#include "cpu/mode1.h"     /* virtuappu_mode1_* */

/* --- PPU output buffer -------------------------------------------------
 *
 * ABGR8888, pitch in PIXELS (= width). 240×160×4 = 153,600 bytes
 * allocated in LINEAR HEAP at init (see below).
 * Geometry: GBA window 240×160 (A4 will write frame_height = 232/216).
 *
 * TRAP (paid — error "Unknown virtual address @ sFrame" in the Azahar
 * log, gpu.cpp VirtualToPhysicalAddress, once per frame): GX cannot
 * translate codebin addresses (.bss at 0x009_XXXX) — the DisplayTransfer
 * fails silently, the texture stays empty and both screens stay black.
 * The buffer must live in linear heap (osConvertVirtToPhys covers it) —
 * that is also what TMC does (linearMemAlign). CPU-written → cache
 * clean before GPU DMA (svcStoreProcessDataCache, in
 * Platform_PresentFrame).
 */
#define FRAME_W 240
#define FRAME_H 160                  /* GBA window (non-split scenes) */
/* 0 = not tried yet, 1 = textures ready, -1 = OOM (classic fallback).
 * shortcut: allocated (~0.5 MB of linear heap: two 256x256 RGBA8
 * backgrounds) for the whole process lifetime — to be released by
 * HighScoresLayout_Exit if memory ever runs short later. */
static int sHsInit;
#define BAND0_H 232                  /* top band (BOARD_BAND_TOP_HEIGHT) */
#define BAND1_H 216                  /* bottom band (BOARD_BAND_BOTTOM_HEIGHT) */
#define TABLE_W 256                  /* table canvas: board BG 32 columns
                                       (art 0..255 — the GBA displayed a
                                       240 window that panned cameraBaseX) */
#define FRAME_BYTES (FRAME_W * FRAME_H * 4)
#define BAND0_BYTES (FRAME_W * BAND0_H * 4)
#define BAND1_BYTES (FRAME_W * BAND1_H * 4)

/* UNIFORM scale for the 2 screens (decision 2026-11-08, aspect = upstream/img):
 * k = 240/232 ⇒ the top band fills its height; the same scale on both
 * sides keeps the seam aligned and the table undistorted
 * (256×448 → 264.8×462.8). Side margins 67.6 (top) / 27.6 (bottom);
 * the bottom band is top-aligned → bottom margin 240−216k ≈ 16.5 px
 * under the drain (DrainFall keeps its own black). pixels: NEAREST
 * filter (atlas). */
#define VIEW_K (240.0f / (float)BAND0_H)
#define VIEW_TOP_OX ((400.0f - (float)TABLE_W * VIEW_K) * 0.5f)
#define VIEW_BOT_OX ((320.0f - (float)TABLE_W * VIEW_K) * 0.5f)
/* Non-split scenes: FIT aspect (240×160 → 360×240, margin 20) on top;
 * bottom mirror = unchanged fill. */
#define FIT_K (240.0f / (float)FRAME_H)
#define FIT_TOP_OX ((400.0f - (float)FRAME_W * FIT_K) * 0.5f)
/* PPU fallback: 240-wide buffer = the art alone (without the 8 canvas
 * px), same k ⇒ same screen position as the native path (A/B comparable). */
#define PPU_BAND_W ((float)FRAME_W * VIEW_K)
#define PPU_TOP_OX ((400.0f - PPU_BAND_W) * 0.5f)
#define PPU_BOT_OX ((320.0f - PPU_BAND_W) * 0.5f)

/* R2 §1.1/§1.2 — presentation of the non-split scenes. Two regimes:
 * MENUS (mainState == STATE_OPTIONS) = CONTINUOUS canvas through the
 * hinge, fixed: the top screen carries lines 0..239 (GBA window
 * 0..159 + continuation 160..239 where the port panel lives, lines
 * 152..183), the bottom screen carries 240..447 — jvppbport
 * PortRenderBegin model. R3a: STATE_TITLE shares this canvas (EXIT row
 * at line 176, outside the GBA window). R3b: STATE_FIELD_SELECT too (2
 * portrait thumbnails, 48..232). OTHER SCENES = SCREEN modes (PORT_VIEW_*).
 * The board (split) path is never concerned. */
#define GBA_VIEW_OX ((400.0f - (float)FRAME_W) * 0.5f)  /* margin 80 top */
#define GBA_VIEW_OY ((240.0f - (float)FRAME_H) * 0.5f)  /* margin 40 (view 1) */
#define GBA_CONT_DY (-240.0f)   /* canvas line 240 → bottom screen y 0 (view 2) */
#define GBA_CONT_TOP_H 240      /* top of view 2: lines 0..239 */
#define GBA_CONT_H 256          /* bottom of view 2: 240..255 (32×32 cards) */
/* BgCook_Render adds +8 texels to height (bg_cook_3ds.c H = height + 8):
 * on the bottom screen these 8 px spill PAST line 31 of the 32×32 card
 * and wrap to line 0 → the "OPTIONS" title reappeared as a banner
 * (bug 3.3). We ask 8 px less: the cook starts again at 256 = exactly
 * the 240..255 continuation. Non-cooked fallback: an 8 px strip instead
 * of 16 (no wrap — degraded path). */
#define GBA_CONT_DRAW_H (GBA_CONT_H - 8)
#define GBA_CONT_OX ((320.0f - (float)FRAME_W) * 0.5f)  /* margin 40 bottom */

static uint32_t* sFrame;             /* ≥232 lines: 160 scenes + band 0 */
static uint32_t* sFrameBand1;        /* 216 lines: band 1 (A4) */

/* --- CPU blit fallback (only if the GPU did not start) ---------------
 * CF. A3: LCD framebuffer in PORTRAIT (gfx.h "240 wide and 400
 * tall"), the controller reads fb[X * w + col] with col = w-1-Y.
 */
static void blitTop(const uint32_t* src) {
    u16 w = 0, h = 0;
    uint8_t* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!fb) return;
    for (u32 X = 0; X < h; X++) {
        u32 sx = X * FRAME_W / h;
        const uint32_t* colsrc = src + sx;
        uint8_t* line = fb + X * (u32)w * 3;
        for (u32 Y = 0; Y < w; Y++) {
            u32 sy = Y * FRAME_H / w;
            uint32_t p = colsrc[sy * FRAME_W];
            u32 col = w - 1 - Y;
            line[col * 3 + 0] = (uint8_t)(p >> 16); /* B */
            line[col * 3 + 1] = (uint8_t)(p >> 8);  /* G */
            line[col * 3 + 2] = (uint8_t)(p);       /* R */
        }
    }
}

/* --- GPU state (Phase C) ---------------------------------------------- */

static int sGpuReady;                 /* 0 → CPU blit fallback */
/* Exported for the GDB probe: live native/PPU toggle (set var
 * gPortNativeGpu=0) — the internal PPU vs GPU diff without an external
 * oracle. */
volatile int gPortNativeGpu;           /* Axis R: native quads (else PPU) */
/* SCREEN modes (`gPortView`) — R2 §1.1 + part 3 (board). Two readings
 * depending on the scene; the MENUS are fixed to the 2-screen
 * continuous canvas anyway (STATE_OPTIONS), so only the board and the
 * other non-split scenes consume them:
 *   0 CURRENT       menus: uniform 360×240 at 1.5× (the old FIT = the
 *                   DEFAULT, byte-unchanged); board: jvppbport k
 *                   240/232 (D15, unchanged);
 *   1 PIXEL-PERFECT menus: 240×160 identically centered + black bottom
 *                   (TMC DISPLAY_PIXEL_PERFECT); board: 1:1 table on
 *                   both screens;
 *   2 STRETCHED     menus: 400×240 fills the screen, distorted aspect
 *                   (TMC ASPECT_STRETCH); board: fills the bottom width
 *                   while cropping the launch chute (see boardGeom);
 *   3 GBA+          board only: top = native GBA camera, bottom = bonus
 *                   screen (score/high/caught, TMC model) — still to be
 *                   wired up, falls back to CURRENT for now.
 * The board (split) path ignores all this in CURRENT mode; the
 * historical 0/1 keep their byte-to-byte rendering (existing `view=`
 * cfg). */
#define PORT_VIEW_UPSCALE       0 /* menus: 360×240; board: CURRENT */
#define PORT_VIEW_PIXEL_PERFECT 1
#define PORT_VIEW_STRETCHED     2
#define PORT_VIEW_GBA_PLUS      3 /* board only (R2 part 3) */
volatile int gPortView;

/* Perf probes (GDB :34567) — moved here so the overlays below can read
 * them. Averages over 120 frames, µs. */
volatile uint32_t gPortPerfFrameUs;
volatile uint32_t gPortPerfRenderUs;
volatile uint32_t gPortPerfBlitUs;
volatile uint32_t gPortPresentCount;

/* R6: raw (non-averaged) samples of the last presentation, µs. The pacing
 * decision needs the per-frame value, not the 120-frame average, and the
 * band split localises the cost inside the GPU present. */
volatile uint32_t gPortRawFrameUs;
volatile uint32_t gPortRawRenderUs;
volatile uint32_t gPortRawBlitUs;
volatile uint32_t gPortRawBand0Us; /* FrameBegin -> end of band 0 */
volatile uint32_t gPortRawBand1Us; /* end band 0 -> end band 1 */
volatile uint32_t gPortRawEndUs;   /* end band 1 -> C3D_FrameEnd wait */
volatile uint32_t gPortPerfBand0Us;
volatile uint32_t gPortPerfBand1Us;
volatile uint32_t gPortPerfEndUs;
volatile uint32_t gPortPerfScene0Us; /* band 0: GpuRender_DrawScene only */
volatile uint32_t gPortPerfHud0Us;   /* band 0: GpuRender_DrawHudBoard */
volatile uint32_t gPortPerfPhoto0Us; /* band 0: table-photo pass */
volatile uint32_t gPortStatsBand0;  /* gPortGpuStats right after band 0's DrawScene */
volatile uint32_t gPortPerfGpuWaitUs; /* C3D_FrameBegin(SYNCDRAW): previous frame's GPU work */

/* --- R2 step 4: LCD grid (filter 2) -----------------------------------
 * One overlay per screen: an 8×8 tile (lines every 4 px, alpha 64)
 * repeated with WRAP REPEAT → 2 draws/frame instead of 320
 * C2D_DrawRectSolid. NEAREST for the grid (it must stay sharp); the
 * atlas and fonts are never touched. The PPU fallback has no grid
 * (degraded path, as with the SCREEN modes). */
static C3D_Tex sGridTex;
static int sGridReady;

/* Morton 8×8 (bits x0,y0,x1,y1,x2,y2) — same order as the atlas. */
static uint32_t gridMorton(unsigned x, unsigned y) {
    return (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2)
         | ((x & 4u) << 2) | ((y & 4u) << 3);
}

static int gridInit(void) {
    uint32_t px[64];
    unsigned x, y;
    if (sGridReady)
        return 1;
    if (!C3D_TexInit(&sGridTex, 8, 8, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&sGridTex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sGridTex, GPU_REPEAT, GPU_REPEAT);
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            int line = (x & 3) == 0 || (y & 3) == 0;
            /* RGBA8 little-endian = 0xAABBGGRR: here black RGB. */
            px[gridMorton(x, y)] = line ? 0x40000000u : 0u;
        }
    }
    memcpy(sGridTex.data, px, sizeof(px));
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sGridTex.data,
                             sizeof(px));
    sGridReady = 1;
    return 1;
}

static void gridDraw(C3D_RenderTarget *target, int w, int h) {
    C2D_Image img = {
        .tex = &sGridTex,
        .subtex = &(Tex3DS_SubTexture){
            .width = (u16)w,
            .height = (u16)h,
            .left = 0.0f,
            .top = (float)h / 8.0f,     /* UV → repeated every 8 px */
            .right = (float)w / 8.0f,
            .bottom = 0.0f,
        },
    };
    C2D_SceneBegin(target);
    C2D_DrawImageAt(img, 0.0f, 0.0f, 0.5f, NULL, 1.0f, 1.0f);
}

/* --- R2 step 5: gyro = console tilt (accelerometer) -------------------
 * hidAccelRead (accelerometer, NOT hidGyroRead = °/s) → presentation
 * tilt of ±3 px added to wobX/tiltY. Hysteresis ±80 mg (≈40 raw at
 * 512 raw/g) so it does not shake when at rest — threshold and sign to
 * be recalibrated on console (shortcut: Azahar has no accelerometer,
 * it reads 0).
 * Default OFF: the HID service is not even enabled. */
#define GYRO_RAW_PER_G 512
#define GYRO_HYST_RAW  40
#define GYRO_MAX_PX    3
static int sAccelOn;
static int sAccRawX, sAccRawY;
static int sGyroX, sGyroY;

static int clampTilt(int v) {
    return v > GYRO_MAX_PX ? GYRO_MAX_PX
                           : (v < -GYRO_MAX_PX ? -GYRO_MAX_PX : v);
}

static void gyroUpdate(void) {
    accelVector v;

    if (!gPortConfig.gyro) {
        if (sAccelOn) {
            HIDUSER_DisableAccelerometer();
            sAccelOn = 0;
        }
        sGyroX = sGyroY = 0;
        return;
    }
    if (!sAccelOn) {
        HIDUSER_EnableAccelerometer();
        sAccelOn = 1;
    }
    hidAccelRead(&v);
    if (v.x - sAccRawX > GYRO_HYST_RAW)
        sAccRawX = v.x - GYRO_HYST_RAW;
    else if (sAccRawX - v.x > GYRO_HYST_RAW)
        sAccRawX = v.x + GYRO_HYST_RAW;
    if (v.y - sAccRawY > GYRO_HYST_RAW)
        sAccRawY = v.y - GYRO_HYST_RAW;
    else if (sAccRawY - v.y > GYRO_HYST_RAW)
        sAccRawY = v.y + GYRO_HYST_RAW;
    sGyroX = clampTilt(sAccRawX * GYRO_MAX_PX / GYRO_RAW_PER_G);
    sGyroY = clampTilt(-sAccRawY * GYRO_MAX_PX / GYRO_RAW_PER_G);
}

/* --- R2 step 5: rumble → brief visual shake ---------------------------
 * No motor on 3DS: the GBP pattern becomes a presentation oscillation
 * for N frames (table from the pc/input.c model Input_RumblePattern:
 * 1 = light 3 f flipper, 12 = big 30 f…).
 * Option SECOUSSE (shake) = OFF by default → strict no-op.
 * Called by Port_RumblePattern() (patches.json hook on PlayRumble). */
static int sRumbleFrames;
static int sRumbleX, sRumbleY;

void Port_RumblePattern(int pattern) {
    static const u8 kFrames[16] = {
        0, 3, 0, 0, 0, 0, 18, 5, 10, 26, 0, 14, 30, 12, 0, 0
    };
    if (!gPortConfig.rumble || pattern < 0 || pattern > 15)
        return;
    if (kFrames[pattern] > (u8)sRumbleFrames)
        sRumbleFrames = kFrames[pattern];
}

static void rumbleTick(void) {
    if (!gPortConfig.rumble)
        sRumbleFrames = 0;
    if (sRumbleFrames > 0) {
        sRumbleFrames--;
        sRumbleX = (sRumbleFrames & 1) ? 2 : -2;
        sRumbleY = (sRumbleFrames & 1) ? -1 : 1;
    } else {
        sRumbleX = sRumbleY = 0;
    }
}

/* --- R2 step 5: showfps (probes gPortPerfFrameUs / gPortGpuDrops) -----
 * citro2d system font (same usage as lang_select.c), re-parsed every
 * frame: ~12 glyphs, negligible. */
static C2D_TextBuf sFpsBuf;
static C2D_Text sFpsText;

static void fpsDraw(C3D_RenderTarget *target) {
    uint32_t fps = gPortPerfFrameUs ? 1000000u / gPortPerfFrameUs : 0;
    char s[40];

    if (!sFpsBuf)
        sFpsBuf = C2D_TextBufNew(64);
    if (!sFpsBuf)
        return;
    snprintf(s, sizeof(s), "%u fps  d%u", (unsigned)fps,
             (unsigned)gPortGpuDrops);
    C2D_TextBufClear(sFpsBuf);
    if (!C2D_TextParse(&sFpsText, sFpsBuf, s))
        return;
    C2D_SceneBegin(target);
    C2D_DrawText(&sFpsText, C2D_WithColor, 4.0f, 4.0f, 0.5f, 0.4f, 0.4f,
                 C2D_Color32(255, 240, 0, 255));
}

/* --- R3a: EXIT row of the title menu (word "EXIT" under the box) ------
 * The {visible, y} state is set by Port_TitleExitDraw() (called by the
 * game DURING the logic, outside the C3D frame — no C2D on that side,
 * see title_layout_3ds.c). Read + ack here, every frame: the game
 * re-sets the state as long as the box is open, so a stale state does
 * not survive the menu closing.
 * Geometry: the row of the title table sits on the canvas line returned by
 * Port_TitleExitTake (title_layout_3ds.c, layouts.c TitleExitLayout) — under
 * the hinge, i.e. on the BOTTOM screen. (x, y) -> top (x + GBA_VIEW_OX, y)
 * or bottom (x + GBA_CONT_OX, y - 240), the same centring as the engine.
 * Same pattern as fpsDraw() (system
 * citro2d font, re-parsing 4 glyphs/frame = negligible). */
#if PORT_R3_TITLE_EXIT
static C2D_TextBuf sExitBuf;
static C2D_Text sExitText;

static void titleExitDraw(C3D_RenderTarget *top, C3D_RenderTarget *bot) {
    int y;
    float w;
    float ox;
    C3D_RenderTarget *target;

    if (!Port_TitleExitTake(&y))
        return;
    if (!sExitBuf)
        sExitBuf = C2D_TextBufNew(32);
    if (!sExitBuf)
        return;
    C2D_TextBufClear(sExitBuf);
    if (!C2D_TextParse(&sExitText, sExitBuf, "EXIT"))
        return;
    C2D_TextGetDimensions(&sExitText, 0.4f, 0.4f, &w, NULL);
    /* Canvas 256x448 cut at the hinge: lines 0..239 top screen, 240..447
     * bottom. The EXIT row of the title table lands below the hinge, so the
     * word must follow the row on its own screen. dx 8 of the pieces gives
     * GBA_VIEW_OX (72+8) / GBA_CONT_OX (32+8): same centring as the engine. */
    if (y >= GBA_CONT_TOP_H) {
        target = bot;
        ox = GBA_CONT_OX;
        y -= GBA_CONT_TOP_H;
    } else {
        target = top;
        ox = GBA_VIEW_OX;
    }
    C2D_SceneBegin(target);
    /* canvas (120 - width/2, y) -> screen (+ ox on x). */
    C2D_DrawText(&sExitText, C2D_WithColor,
                 ox + 120.0f - w * 0.5f, (float)y, 0.5f,
                 0.4f, 0.4f, C2D_Color32(0xFF, 0xFF, 0xFF, 255));
}
#endif /* PORT_R3_TITLE_EXIT */

/* --- R2 part 3: GBA+ mode — bonus screen (bottom, TMC model) ----------
 * The top carries the native GBA window (see the branch in the split);
 * the bottom becomes an information panel: SCORE (gMain scoreHi/scoreLo),
 * HIGH SCORE (best of the 2×8 save entries) and CAUGHT
 * (gBoardConfig.caughtSpeciesCount — pokémon caught on the board).
 * citro2d system font, same usage as lang_select.c. */
static C2D_TextBuf sBonusBuf;
static C2D_Text sBonusText[3];

static void bonusPanelDraw(C3D_RenderTarget *target) {
    static const char *const kLabel[3] = { "SCORE", "HIGH SCORE", "CAUGHT" };
    uint32_t val[3];
    char s[48];
    int i;

    val[0] = gCurrentPinballGame
                 ? (uint32_t)gCurrentPinballGame->scoreHi * 100000000u
                       + (uint32_t)gCurrentPinballGame->scoreLo
                 : 0;
    val[1] = 0;
    for (i = 0; i < 2; i++) {
        int j;
        for (j = 0; j < NUM_HIGH_SCORES; j++) {
            uint32_t v =
                (uint32_t)gMain_saveData.highScores[i][j].data.parts.scoreHi
                    * 100000000u
                + (uint32_t)gMain_saveData.highScores[i][j].data.parts.scoreLo;
            if (v > val[1])
                val[1] = v;
        }
    }
    val[2] = (uint32_t)(uint16_t)gBoardConfig.caughtSpeciesCount;

    if (!sBonusBuf)
        sBonusBuf = C2D_TextBufNew(160);
    if (!sBonusBuf)
        return;

    C2D_SceneBegin(target);
    C2D_TargetClear(target, C2D_Color32(0x10, 0x1B, 0x2E, 255));
    C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 48.0f,
                      C2D_Color32(0x1A, 0x27, 0x40, 255));
    C2D_TextBufClear(sBonusBuf);
    for (i = 0; i < 3; i++) {
        snprintf(s, sizeof(s), "%s  %lu", kLabel[i], (unsigned long)val[i]);
        if (!C2D_TextParse(&sBonusText[i], sBonusBuf, s))
            continue;
        C2D_DrawText(&sBonusText[i], C2D_WithColor | C2D_AlignCenter,
                     160.0f, 64.0f + (float)i * 52.0f, 0.5f, 0.55f, 0.55f,
                     C2D_Color32(0xFF, 0xFF, 0xFF, 255));
    }
}

/* Flag read by the A4 patch (patches.json → all_board_process2.c):
 * 1 = let the native GBA camera follow the ball (GBA+ mode), 0 =
 * A4 neutralization (absolute world + wobble) that makes the board
 * possible in split. Set at the head of the presentation → effect on
 * the next frame (the game runs before the presentation). */
volatile int gPortCameraNative;
static int sFallbackCleared;          /* fallback: bottom clear done */
static u32 sPhotoTick;                /* R3a/R3b: photo cadence — 2 passes
                                       * per tick (bands 0 then 1), outside
                                       * bonus) */
static C3D_Tex sFrameTex;             /* 512×256 container (GX mandates 512×256) */
static C3D_Tex sBandTex1;             /* band 1 container (2 textures = zero
                                       * race between transfers/draws) */
static Tex3DS_SubTexture sFrameSubtex;/* 240×160 region (non-split scenes) */
static Tex3DS_SubTexture sBand0Subtex;/* 240×232 region */
static Tex3DS_SubTexture sBand1Subtex;/* 240×216 region */
/* R3e: GBA popup window (jvppbport PortPopupWindow) capture — VRAM 256×256
 * RGBA8 tex + offscreen C2D render target, filled by GpuRender_CaptureRoulette
 * during the roulettes; blitted as one window over the split bands. */
static C3D_Tex sTexPopup;
static C3D_RenderTarget* sTgtPopup;
static int sPopupReady;            /* 0 = not tried, 1 = ready, -1 = OOM */
static C3D_RenderTarget* sTargetTop;
static C3D_RenderTarget* sTargetBot;

/* Linear → tiled transfer, identical to TMC TextureTransfer(). */
static const u32 sTransferFlags =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

/* ABGR de-swizzle: the port buffer stores red in the low-weight byte
 * (= the texel's alpha channel). 3 TEV stages (TMC
 * ConfigureAbgrTextureEnv) rebuild R, G, B. The output alpha is forced
 * opaque (constant 255): otherwise the red channel would drive
 * transparency and pixels without red would become transparent. */
static void configureAbgrTexEnv(void) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    C3D_TexEnvSrc(env, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(env, C2D_Color32(255, 0, 0, 255));

    env = C3D_GetTexEnv(1);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_B, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MULTIPLY_ADD);
    C3D_TexEnvColor(env, C2D_Color32(0, 255, 0, 255));

    env = C3D_GetTexEnv(2);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_G, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MULTIPLY_ADD);
    C3D_TexEnvColor(env, C2D_Color32(0, 0, 255, 255));
}

void Platform3DS_Presenter_Exit(void) {
    /* Clean shutdown (N3DS beta 2026-11-09: crash at HOME) — emerald's
     * order (3ds_video.c:11327): deleting the render target WAITS for
     * in-flight GPU commands before any release; then VRAM textures,
     * C2D, atlas (linear heap), C3D. gfxExit() must never kill GSP
     * with an active command list. */
    if (!sGpuReady)
        return;
    if (sTargetTop) { C3D_RenderTargetDelete(sTargetTop); sTargetTop = NULL; }
    if (sTargetBot) { C3D_RenderTargetDelete(sTargetBot); sTargetBot = NULL; }
    C3D_TexDelete(&sFrameTex);
    C3D_TexDelete(&sBandTex1);
    if (sPopupReady == 1) { /* R3e: popup window capture */
        C3D_TexDelete(&sTexPopup);
        C3D_RenderTargetDelete(sTgtPopup);
        sTgtPopup = NULL;
        sPopupReady = 0;
    }
    if (sGridReady) { /* R2: LCD grid texture (filter 2) */
        C3D_TexDelete(&sGridTex);
        sGridReady = 0;
    }
    if (sFpsBuf) {
        C2D_TextBufDelete(sFpsBuf);
        sFpsBuf = NULL;
    }
    if (sAccelOn) { /* R2: do not leave the accelerometer on */
        HIDUSER_DisableAccelerometer();
        sAccelOn = 0;
    }
    C2D_Fini();
    GpuRender_Exit();
    C3D_Fini();
    sGpuReady = 0;
}

static int gpuInit(void) {
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        printf("PHASE_C: C3D_Init KO, CPU blit fallback\n");
        return 0;
    }
    if (!C2D_Init(12288)) {  /* emerald budget (MAX_DRAWS): ~1000 quads/screen */
        printf("PHASE_C: C2D_Init KO, CPU blit fallback\n");
        C3D_Fini();
        return 0;
    }
    C2D_Prepare();
    /* 512×256 container: destination mandated by GX (PLAN §5.3);
     * the useful region is described by the subtexture. Failure is
     * fatal for the top screen (PLAN §5.3) → blit fallback. */
    if (!C3D_TexInitVRAM(&sFrameTex, 512, 256, GPU_RGBA8)) {
        printf("PHASE_C: TexInitVRAM KO, CPU blit fallback\n");
        C2D_Fini();
        C3D_Fini();
        return 0;
    }
    if (!C3D_TexInitVRAM(&sBandTex1, 512, 256, GPU_RGBA8)) {
        printf("PHASE_C: TexInitVRAM(2) KO, CPU blit fallback\n");
        C3D_TexDelete(&sFrameTex);
        C2D_Fini();
        C3D_Fini();
        return 0;
    }
    C3D_TexSetFilter(&sFrameTex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sFrameTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&sBandTex1, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sBandTex1, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    /* Subtextures: useful region inside the 512×256 container, TMC
     * formula (sourceY = 0). 3 geometries: 160 scenes / band 0 (232) /
     * band 1 (216). */
    sFrameSubtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = FRAME_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)FRAME_H / 256.0f,
    };
    sBand0Subtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = BAND0_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)BAND0_H / 256.0f,
    };
    sBand1Subtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = BAND1_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)BAND1_H / 256.0f,
    };

    sTargetTop = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    sTargetBot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (!sTargetTop || !sTargetBot) {
        printf("PHASE_C: CreateScreenTarget KO, CPU blit fallback\n");
        C3D_TexDelete(&sFrameTex);
        C2D_Fini();
        C3D_Fini();
        return 0;
    }

    configureAbgrTexEnv(); /* first frame already de-swizzled */
    return 1;
}

/* --- R2 part 3: geometry of the SCREEN modes on the BOARD (split) -----
 * Hard constraint: the screens have different widths (400 / 320), so
 * only a COMMON horizontal mapping (same sx + same ox) avoids shifting
 * the lanes at the hinge — and it forces one of the two screens to
 * crop or keep an empty strip.
 *
 *  0 CURRENT: uniform k 240/232 (D15) — default, unchanged.
 *  1 PIXEL-PERFECT: 1:1, ox = (400-256)/2 = 72 (centered on the top;
 *     the bottom crops 8 px = the outer border of the chute), bands
 *     vertically centered.
 *  2 STRETCHED: sx = 320/232 ≈ 1.379 → the bottom exactly fills its
 *     width by showing only columns 0..232: it crops ONLY the launch
 *     chute (cols 232..256 measured on upstream/img = slide rail + mechanism
 *     + right border). As long as the ball is in the chute
 *     (ballInLaunchChute / launcherCharging) we return to sx = 320/256
 *     (no cropping) → the launch stays visible on both screens, then
 *     the chute snaps back in game.
 *     ox = 0 (flush left on BOTH bands = aligned), sy = VIEW_K (same
 *     distortion on both sides + 16.5 px bottom band as in CURRENT,
 *     extended by the pink clear).
 *  3 GBA+: outside the split (see the wiring below) — for now it falls
 *     back to CURRENT. */
static void boardGeom(int band, float *sx, float *sy, float *ox, float *oy) {
    float screenW = band ? 320.0f : 400.0f;

    if (gPortView == PORT_VIEW_PIXEL_PERFECT) {
        *sx = 1.0f;
        *sy = 1.0f;
        *ox = (screenW - (float)TABLE_W) * 0.5f;
        *oy = (240.0f - (float)(band ? BAND1_H : BAND0_H)) * 0.5f;
        return;
    }
    if (gPortView == PORT_VIEW_STRETCHED) {
        int chute = gCurrentPinballGame != NULL
                    && (gCurrentPinballGame->ballInLaunchChute
                        || gCurrentPinballGame->launcherCharging);
        /* 320/208 ≈ 1.538: the bottom keeps only columns 24..232 =
         * 24 columns of decor border on the left + 232..256 (launch
         * chute) on the right — the only 2 croppable zones (upstream/img:
         * the top of the table and the chute are already off-screen).
         * During the launch we return to 320/256 = nothing cropped, the
         * chute and the slide rail stay visible. */
        *sx = chute ? 320.0f / (float)TABLE_W : 320.0f / 208.0f;
        *sy = VIEW_K;
        /* CENTERING PER SCREEN: the 2 LCDs are centered on the shell, so
         * their centers coincide in device coordinates — centering the
         * table on EACH screen = continuous table at the hinge. Flushing
         * left (ox = 0, the 1st version's mistake) shifts the table by
         * 40 px on the bottom screen = broken lanes + empty strip right
         * of the top. */
        *ox = (screenW - (float)TABLE_W * *sx) * 0.5f;
        *oy = 0.0f;
        return;
    }
    /* CURRENT (default, and GBA+ as long as the latter is not wired up) */
    *sx = VIEW_K;
    *sy = VIEW_K;
    *ox = band ? VIEW_BOT_OX : VIEW_TOP_OX;
    *oy = 0.0f;
}

/* R3e: GBA popup window (jvppbport PortPopupWindow). Lazy VRAM tex + offscreen
 * render target (same recipe as the layout engines / pokedex). */
static int popupWindowInit(void) {
    if (sPopupReady)
        return sPopupReady == 1;
    if (!C3D_TexInitVRAM(&sTexPopup, 256, 256, GPU_RGBA8)) {
        sPopupReady = -1;
        return 0;
    }
    C3D_TexSetFilter(&sTexPopup, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sTexPopup, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    sTgtPopup = C3D_RenderTargetCreateFromTex(&sTexPopup, GPU_TEXFACE_2D, 0, -1);
    if (!sTgtPopup) {
        C3D_TexDelete(&sTexPopup);
        sPopupReady = -1;
        return 0;
    }
    sPopupReady = 1;
    return 1;
}

/* Blit content lines [c0,c1) of sTexPopup (the framed GBA window, top subtexture
 * = 1 - line/texH, v-flip as in lvBlitHalf) as one image at (ox,oy) scaled by
 * VIEW_K, onto tgt. */
static void popupWindowBlit(C3D_RenderTarget *tgt, float ox, float oy,
                            int c0, int c1) {
    Tex3DS_SubTexture sub;
    C2D_Image img;

    if (c1 <= c0)
        return;
    sub = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = (u16)(c1 - c0),
        .left = 0.0f,
        .top = 1.0f - (float)c0 / (float)sTexPopup.height,
        .right = (float)FRAME_W / (float)sTexPopup.width,
        .bottom = 1.0f - (float)c1 / (float)sTexPopup.height,
    };
    img = (C2D_Image){ .tex = &sTexPopup, .subtex = &sub };
    C2D_SceneBegin(tgt);
    C2D_DrawImageAt(img, ox, oy, 0.5f, NULL, VIEW_K, VIEW_K);
}

/* --- Presentation ------------------------------------------------------ */

/* Perf instrumentation (Phase PERF, before optimizing — TMC rule).
 * All: svcGetSystemTick (268 MHz → µs = ticks/268).
 *   frame  = interval between 2 presentations (game + render + vsync)
 *   render = PPU rasterizer
 *   blit   = cache flush + GX transfer + C2D draws + C3D_FrameEnd
 *            (waiting for the GPU — it was 23.5 ms in CPU blit)
 * Sliding average over 120-frame chunks published in the
 * gPortPerf*. Integers only (no floating point, PRATIQUES §4). */
void Platform_PresentFrame(void) {
    static int sBound = 0;
    static u64 sPrevFrame = 0;
    static unsigned sLogCount = 0;
    static uint32_t sSumFrame, sSumRender, sSumBlit;
    static uint32_t sSumBand0, sSumBand1, sSumEnd;
    static uint32_t sSumScene0, sSumHud0, sSumPhoto0;
    static uint32_t sSumGpuWait;
    u64 t0, t1, t2, frameUs;
    u64 tB = 0, tC = 0, tD = 0, tE = 0, tG = 0;

    /* R2 part 3: the native camera exists only for GBA+ mode (the A4
     * patch all_board_process2.c reads this flag). Set here, it takes
     * effect on the next frame — the game runs before the
     * presentation. */
    gPortCameraNative = (gPortView == PORT_VIEW_GBA_PLUS);

    if (!sBound) {
        /* Allocation BEFORE set_output_buffer: the PPU writes into it
         * from the first frame (even in the blit fallback). */
        sFrame = (uint32_t*)linearMemAlign(BAND0_BYTES, 128);
        sFrameBand1 = (uint32_t*)linearMemAlign(BAND1_BYTES, 128);
        if (!sFrame || !sFrameBand1) {
            /* Linear OOM: cannot render — message visible on stdout
             * (probe) rather than a crash with no diagnosis. */
            printf("PHASE_C: linearMemAlign KO (%d+%d bytes)\n",
                   BAND0_BYTES, BAND1_BYTES);
            fflush(stdout);
            while (aptMainLoop()) svcSleepThread(1000000000ll);
        }
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
        sBound = 1;
        sGpuReady = gpuInit();
        gPortNativeGpu = sGpuReady && GpuRender_Init();
        if (!sGpuReady) {
            /* A3 fallback: single black fill on the 2 bottom buffers. */
            u16 w = 0, h = 0;
            uint8_t* fb;
            for (int i = 0; i < 2; i++) {
                fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
                if (fb) memset(fb, 0, (u32)w * h * 3);
                gfxFlushBuffers();
                gfxSwapBuffers();
            }
        }
    }

    t0 = svcGetSystemTick();
    frameUs = sPrevFrame ? (t0 - sPrevFrame) / 268 : 0;
    sPrevFrame = t0;
    ++gPortPresentCount;

    /* Bands: shared by both render paths. */
    const int split = port_BoardSplit_Active();
    const int native = sGpuReady && gPortNativeGpu;

    /* Wobble tilt Y (jvppbport PortTableWobble model): the GBA camera
     * stays neutralized (absolute world, process2 patch) but tiltYOffset
     * is kept in cameraYOffset → world-anchored sprites oscillate; this
     * tilt is also carried by the VOFS of the 2 bands so the BG moves at
     * the same rhythm (authentic GBA: bgOffsets[1..3] follow the tilt,
     * bgOffsets[0] = HUD never — it does not wobble).
     * The X (tilt + shake) already travels through the game's HOFS,
     * untouched. */
    int tiltY = (split && gCurrentPinballGame)
                    ? gCurrentPinballGame->tiltYOffset : 0;
    /* Wobble X (Whiscash tilt + shake): the band BG is painted at
     * scroll 0 (canvas = 32 columns) → from the game HOFS
     * (cameraBaseX + tiltX + shakeX, process2:160) we keep only the
     * wobble; cameraBaseX (0..16 window pan) is carried over to the
     * sprites by GpuRender_DrawScene (sObjXOff). */
    int wobX = (split && gCurrentPinballGame)
                   ? (gCurrentPinballGame->tiltXOffset
                      + gCurrentPinballGame->screenShakeX) : 0;

    /* R2 step 5: gyro (±3 px, accel) + rumble shake — these two
     * options are OFF by default ⇒ null terms and the board path is
     * strictly unchanged ("default = exact vanilla" rule). These
     * offsets are consumed only by the split path. */
    gyroUpdate();
    rumbleTick();
    tiltY += sGyroY + sRumbleY;
    wobX += sGyroX + sRumbleX;

    /* --- Software render(s) ---------------------------------------------
     * A4 (split active): 2 passes — top band (232 lines, VOFS =
     * origin 0, HUD cut) then bottom band (216, VOFS = 232, HUD
     * anchored: game VOFS − 232 ⇒ 352 → 120). gIoMem is saved then
     * restored: the game never sees our values. Otherwise: the GBA
     * window of 160 as is (non-board scenes, bonus).
     * During the render, the PPU reads the registers via
     * virtuappu_mode1_io_read* (PRATIQUES §6) — our writes are done
     * beforehand, in a single window with no game running. */
    if (split && !native) {
        u16* io = (u16*)gIoMem;
        u16 savedDispcnt = io[0];
        u16 savedVofs[4] = { io[0x12 >> 1], io[0x16 >> 1],
                             io[0x1a >> 1], io[0x1e >> 1] };
        /* CORRECTED PANEL (2026-11-08): the « force BG3 » actually
         * touched io[0x0C>>1] = BG2CNT (0x0C = BG2!) and showed the
         * ramps layer at priority 3 → ball above the lanes
         * (native priorities: BG3=3, BG2=2, BG1=1 — see
         * SetupDisplayRegistersForField). The fallback stays faithful
         * to the GBA registers (it is the pixel oracle). */

        /* Band 0: world 0..231 (+ wobble tilt). */
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
        virtuappu_registers.frame_height = BAND0_H;
        io[0x16 >> 1] = (u16)(tiltY & 0x1FF);
        io[0x1a >> 1] = (u16)(tiltY & 0x1FF);
        io[0x1e >> 1] = (u16)(tiltY & 0x1FF);
        io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
        port_BoardSplit_Fill(BOARD_BAND_TOP);
        port_BoardSplit_RestageOam(BOARD_BAND_TOP);
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);

        /* Band 1: world 232..447 + HUD (+ wobble tilt). */
        virtuappu_mode1_set_output_buffer(sFrameBand1, FRAME_W);
        virtuappu_registers.frame_height = BAND1_H;
        io[0x16 >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x1a >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x1e >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x12 >> 1] = (u16)((savedVofs[0] - BOARD_SPLIT_Y) & 0x1FF);
        io[0] = (u16)(savedDispcnt | (u16)MODE1_DISP_BG0_ON);
        port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
        port_BoardSplit_RestageOam(BOARD_BAND_BOTTOM);
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);

        /* Full restore for the game. */
        io[0] = savedDispcnt;
        io[0x12 >> 1] = savedVofs[0];
        io[0x16 >> 1] = savedVofs[1];
        io[0x1a >> 1] = savedVofs[2];
        io[0x1e >> 1] = savedVofs[3];
        virtuappu_registers.frame_height = 0;
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
    } else {
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);
    }
    t1 = svcGetSystemTick();

    if (sGpuReady) {
        const int topH = split ? BAND0_H : FRAME_H;

        /* TMC order: FrameBegin first — the transfer must be QUEUED
         * in the active frame (outside a frame it is synchronous and
         * blocks on gspWaitForPPF). SYNCDRAW = wait for the previous
         * GPU frame (citro3d renderqueue). */
        /* R6 60 fps fix: flags=0 skips the C3D_FRAME_SYNCDRAW wait on the previous frame's GPU-queue sync (~16.5 ms/present, pinned 30 fps); the present stays VBlank-locked — beta limit: a present overrunning one period re-quantizes to 2 VBlanks. */
        C3D_FrameBegin(0);
        tG = svcGetSystemTick(); /* GPU wait for the previous frame ends here */

        /* R3c: scores relayout textures — lazy init OUTSIDE the frame
         * (citro3d VRAM allocation), only on the scores screens;
         * OOM → sHsInit -1 and we fall back to the classic scene. */
        if (sHsInit == 0 && (gMain.mainState == STATE_SCORES_MAIN
                             || gMain.mainState == STATE_SCORES_IDLE))
            sHsInit = HighScoresLayout_Init() ? 1 : -1;

        if (native) {
            /* Axis R: native quads from the atlas — no GX transfer and
             * no CPU rasterization (the render_frame calls are kept). */
            GpuRender_BeginFrame();
            C2D_Prepare();
            /* Emerald (Flat2D): the 2D composes in submission order,
             * z=0/0.5 mixed → C2D_Prepare's GEQUAL depth test would
             * only arbitrate at random. */
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            if (split && gPortView == PORT_VIEW_GBA_PLUS) {
                /* --- R2 part 3: GBA+ mode ------------------------------
                 * Top = the game's native GBA window (camera restored
                 * via gPortCameraNative, NO register touched here);
                 * bottom = bonus screen (bonusPanelDraw). We just compose
                 * the canvas into gVram (Fill of the 2 bands) so the
                 * window reads the table — WITHOUT RestageOam: with the
                 * camera restored, the game's OAM is already in screen
                 * coordinates, exactly what the legacy render wants. */
                port_BoardSplit_Fill(BOARD_BAND_TOP);
                port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                    400.0f / (float)FRAME_W,
                                    240.0f / (float)FRAME_H,
                                    0.0f, 0.0f, 0);
                bonusPanelDraw(sTargetBot);
            } else if (PokedexLayout_Active()) {
                /* R3d — full-height pokédex: the module composes the
                 * background of the 2 screens (page/background/drawer
                 * captures + portraits); below, the game's OBJ layer
                 * comes back ON TOP in GBA coordinates (header
                 * portrait, popups, page arrows, icons). */
                u16* ioDex = (u16*)gIoMem;
                u16 savedDexDispcnt = ioDex[0];

                /* Background BEFORE any masking: the module's slow
                 * captures read DISPCNT in gIoMem. */
                PokedexLayout_Draw(sTargetTop, sTargetBot);

                /* Background under the OBJs only: DrawScene's backdrop
                 * rect must not cover the relayout, and only sprites
                 * must come through (R3c scores model). */
                gPortSceneBackdrop = 0;
                ioDex[0] = savedDexDispcnt & ~(u16)0x0F00;
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                ioDex[0] = savedDexDispcnt;
                gPortSceneBackdrop = 1;
            } else if (BonusLayout_Active()
                       && BonusLayout_Draw(sTargetTop, sTargetBot)) {
                /* R3a deliverable 3 — BONUS BOARDS: ONE layout table (photo
                 * of the table dimmed 77/256 + 2 px frame + GBA piece at
                 * (8,254)) transcribed verbatim — jvppbport
                 * layouts.c L1031-1090. Gate = same dispatch as the
                 * reference (L1125: GAME + selectedField >=
                 * FIELD_BONUS_START). Placed BEFORE the split branch: a
                 * bonus board loads via SetupDisplayRegistersForField →
                 * port_BoardSplit_Set(0) (outside RUBY/SAPPHIRE,
                 * patches.json L337) — it would otherwise take the
                 * "classic scenes" branch; only the transition frame
                 * (split still active) is also covered. */
            } else if (split) {
                /* Registers per band PLACED then IMMEDIATE draw: DrawScene
                 * reads gIoMem/gVram/gOamMem — the fill and the restaging
                 * must PRECEDE the draw of their band (both fills before
                 * the frame left band 1 overwriting band 0's OAM staging
                 * = board sprites missing, and both draws read the game
                 * registers = identical screens). */
                u16* io = (u16*)gIoMem;
                u16 savedDispcnt = io[0];
                u16 savedVofs[4] = { io[0x12 >> 1], io[0x16 >> 1],
                                     io[0x1a >> 1], io[0x1e >> 1] };
                u16 savedHofs[3] = { io[0x14 >> 1], io[0x18 >> 1],
                                     io[0x1c >> 1] };
                /* CORRECTED PANEL (2026-11-08): the old code forced
                 * io[0x0C>>1] to priority 3 thinking it touched BG3CNT —
                 * 0x0C = **BG2CNT**! BG2 = the RAMPS layer (charblock
                 * 1 = BG_VRAM_ADDR_RUBY_RAMP_TILES, native priority 2): the
                 * "under-ramps" ball (priority 3, process7.c:77-85)
                 * tied → OBJ won → ball ABOVE the lanes.
                 * BG3 (composed table) is already at native priority 3
                 * (SetupDisplayRegistersForField): the game's priorities
                 * are authoritative, as in jvppbport (Composite: OBJ > BG0..3 on
                 * a tie) — no forcing. */
                /* HOFS BG1-3 = wobble X alone: the canvas shows the 32
                 * columns at scroll 0 (cameraBaseX removed — see wobX). */
                io[0x14 >> 1] = (u16)(wobX & 0x1FF);
                io[0x18 >> 1] = (u16)(wobX & 0x1FF);
                io[0x1c >> 1] = (u16)(wobX & 0x1FF);

                /* Band 0: world 0..231 (VOFS origin 0 + wobble tilt).
                 * BG0 cut: the HUD is no longer sampled by the band, it
                 * is extracted (GpuRender_DrawHudBoard). */
                io[0x16 >> 1] = (u16)(tiltY & 0x1FF);
                io[0x1a >> 1] = (u16)(tiltY & 0x1FF);
                io[0x1e >> 1] = (u16)(tiltY & 0x1FF);
                io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                port_BoardSplit_Fill(BOARD_BAND_TOP);
                /* Axis S: no RestageOam in native — DrawScene reads
                 * spriteGroups/gOamBuffer directly (world window 0..231).
                 * The OAM staging stays for the PPU fallback above. */
                /* SCREEN modes on the board (R2 part 3): geometry per
                 * band — common X = lanes aligned at the hinge. The
                 * clear goes through the table background in STRETCHED
                 * (pink strip right of the top instead of black). */
                float sx0, sy0, ox0, oy0, sx1, sy1, ox1, oy1;
                boardGeom(0, &sx0, &sy0, &ox0, &oy0);
                boardGeom(1, &sx1, &sy1, &ox1, &oy1);

                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(0, BAND0_H, TABLE_W, sx0, sy0,
                                    ox0, oy0, 0);
                tD = svcGetSystemTick();
                gPortStatsBand0 = gPortGpuStats;
                /* Timer (rows 11-12 → (216,8)): game DISPCNT restored
                 * for the gate, window = top band. */
                io[0] = savedDispcnt;
                GpuRender_DrawHudBoard(0, BAND0_H, sx0, sy0, ox0, oy0, 0);
                tE = svcGetSystemTick();

                /* --- TABLE PHOTO (option A) — 2 passes / tick (R3b) ---
                 * HERE gVram/registers/OAM are still those of band 0
                 * (band 1 restaging starts below): a 2nd pass of the
                 * SAME draws = the image of band 0. Cadence:
                 * !BonusLayout_Active() — the SAME guard as the dim on
                 * the bonus side, never a refresh during the bonus (the
                 * R1 tiles re-written by the bonus board would overwrite
                 * the photo) — sampled ONCE per frame: band 1 consumes
                 * the same `photoTick` below (whole table in the same
                 * frame). The photo lives PER FIELD
                 * (TablePhoto_Capture handles the 0/1).
                 * shortcut: turn everything off = prefix the condition with `0 &&`.
                 * ORDER MATTERS: Capture switches the current target to
                 * the photo, the following draws go into it, then
                 * C2D_SceneBegin(sTargetTop) RESTORES it at once — band 1
                 * and the rest of the frame must start from the right
                 * one. */
                const int photoTick =
                    !BonusLayout_Active() && (sPhotoTick++ % 30 == 0);
                if (photoTick) {
                    /* DISPCNT identical to pass 1: DrawScene WITHOUT BG0
                     * (band HUD layer, extracted by DrawHudBoard), then
                     * HudBoard WITH BG0 (gate timer reads the BG0 map). */
                    io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                    if (TablePhoto_Capture(gMain.selectedField)) {
                        /* PHOTO GEOMETRY, not screen geometry: sx/sy =
                         * VIEW_K and ox = TABLE_PHOTO_OX (67.59) for BOTH
                         * bands — VIEW_BOT_OX re-centers on the bottom
                         * screen, the photo itself must form ONE table. */
                        GpuRender_DrawScene(0, BAND0_H, TABLE_W, VIEW_K,
                                            VIEW_K, TABLE_PHOTO_OX, 0.0f, 0);
                        io[0] = savedDispcnt;
                        GpuRender_DrawHudBoard(0, BAND0_H, VIEW_K, VIEW_K,
                                               TABLE_PHOTO_OX, 0.0f, 0);
                    } else {
                        io[0] = savedDispcnt;
                    }
                    C2D_SceneBegin(sTargetTop);
                }

                /* R6 perf stamp: end of band 0 (draws + photo pass). */
                tB = svcGetSystemTick();

                /* Band 1: world 232..447 (board: 232 + wobble tilt).
                 * BG0 cut too: score + right pieces extracted from the
                 * map (rows 62-63) at hudY+144, no more VOFS sampling
                 * (the old "off" score disappears). */
                io[0x16 >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0x1a >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0x1e >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                /* Same X mapping as the top (aligned seam);
                 * top-aligned → bottom margin ~16.5 px (the ball slides
                 * via port_BoardSplit_DrainFall), pink in STRETCHED. */
                GpuRender_DrawScene(BOARD_SPLIT_Y, BAND1_H, TABLE_W, sx1,
                                    sy1, ox1, oy1, 1);
                io[0] = savedDispcnt;
                GpuRender_DrawHudBoard(BOARD_SPLIT_Y, BAND1_H, sx1, sy1,
                                       ox1, oy1, 1);

                /* --- R3b: BAND 1 of the photo, same tick frame ---
                 * gVram/OAM/VOFS are still those of band 1 (the next
                 * restaging is the restore); pass 0 did the clear on the
                 * current tick → CaptureBand1 does NOT clear, it only
                 * writes the bottom half. Same oxPhoto as band 0 (and
                 * above all NOT ox1 = VIEW_BOT_OX), offset in y by
                 * TABLE_PHOTO_OY1 (232·VIEW_K = 240): the 2 bands align
                 * → ONE continuous table. */
                if (photoTick) {
                    io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                    if (TablePhoto_CaptureBand1(gMain.selectedField)) {
                        GpuRender_DrawScene(BOARD_SPLIT_Y, BAND1_H, TABLE_W,
                                            VIEW_K, VIEW_K, TABLE_PHOTO_OX,
                                            TABLE_PHOTO_OY1, 1);
                        io[0] = savedDispcnt;
                        GpuRender_DrawHudBoard(BOARD_SPLIT_Y, BAND1_H, VIEW_K,
                                               VIEW_K, TABLE_PHOTO_OX,
                                               TABLE_PHOTO_OY1, 1);
                    } else {
                        io[0] = savedDispcnt;
                    }
                    C2D_SceneBegin(sTargetBot); /* current target = photo */
                }

                /* R6 perf stamp: end of band 1 (draws + photo pass). */
                tC = svcGetSystemTick();

                /* Full restore for the game. */
                io[0] = savedDispcnt;
                io[0x12 >> 1] = savedVofs[0];
                io[0x16 >> 1] = savedVofs[1];
                io[0x1a >> 1] = savedVofs[2];
                io[0x1e >> 1] = savedVofs[3];
                io[0x14 >> 1] = savedHofs[0];
                io[0x18 >> 1] = savedHofs[1];
                io[0x1c >> 1] = savedHofs[2];

                /* R3e — GBA popup window over the split table (jvppbport
                 * PortPopupWindow): during the area roulette / center-hole
                 * bonus the game frames the GBA screen at the camera; the
                 * split above drew the whole table, so composite the framed
                 * GBA screen (BG0 backdrop + reel OBJ, captured by
                 * GpuRender_CaptureRoulette) as ONE window ON TOP. The window
                 * sits at the REAL camera (cameraYOffset is neutralized to ~0
                 * in the port, so use cameraBaseY+scroll). Rows crossing
                 * BOARD_SPLIT_Y split: top band → top screen, bottom band →
                 * bottom screen. Native-only (inside the `if (native)` chain);
                 * the PPU fallback keeps the un-framed bands. */
                if (gCurrentPinballGame
                    && gCurrentPinballGame->portraitDisplayState
                           == PORTRAIT_DISPLAY_MODE_ROULETTE) {
                    /* R3e: sample only the picture's 32 interior rows of the
                     * capture. The captured 8px frame ring (32x8/8x32 sprites)
                     * carries the blend-ghost neighbours that the port cannot
                     * alpha out (no BLDCNT), so blitting it leaks a green strip
                     * above/below the picture. A real 1px border is drawn below.
                     * Texture row = world - reelY0; texture col already carries
                     * cameraBaseX (sObjXOff), so the blit origin is plain VIEW_*_OX. */
                    const int reelY0 = 300 - 80; /* capture world Y of texture row 0 */
                    const int frameY0 =
                        300 - gCurrentPinballGame->cameraYOffset - 8; /* BORDERS baseY */
                    const int wy = frameY0 + 8;   /* interior top (48x32 portrait) */
                    const int wy1 = frameY0 + 40; /* 32 picture rows */
                    const int topY1 = wy1 < BOARD_SPLIT_Y ? wy1 : BOARD_SPLIT_Y;
                    const int botY0 = wy > BOARD_SPLIT_Y ? wy : BOARD_SPLIT_Y;
                    if (popupWindowInit()
                        && GpuRender_CaptureRoulette(&sTexPopup, sTgtPopup)) {
                        if (topY1 > wy)
                            popupWindowBlit(sTargetTop, VIEW_TOP_OX,
                                            (float)wy * VIEW_K,
                                            wy - reelY0,
                                            wy - reelY0 + (topY1 - wy));
                        if (wy1 > botY0)
                            popupWindowBlit(sTargetBot, VIEW_BOT_OX,
                                            (float)(botY0 - BOARD_SPLIT_Y) * VIEW_K,
                                            wy - reelY0 + (botY0 - wy),
                                            wy - reelY0 + (wy1 - wy));
                        /* 1px synthesized border around the interior picture. */
                        const float kx = VIEW_K;
                        const float bx = VIEW_BOT_OX
                            + (float)(96 - gCurrentPinballGame->cameraXOffset
                                      + gCurrentPinballGame->cameraBaseX) * kx;
                        const float by = (float)(wy - BOARD_SPLIT_Y) * kx;
                        const float bw = 48.0f * kx, bh = 32.0f * kx;
                        C2D_SceneBegin(sTargetBot);
                        C2D_DrawRectSolid(bx - 1.0f, by - 1.0f, 0.5f,
                                          bw + 2.0f, 1.0f, C2D_Color32(0, 0, 0, 255));
                        C2D_DrawRectSolid(bx - 1.0f, by + bh, 0.5f,
                                          bw + 2.0f, 1.0f, C2D_Color32(0, 0, 0, 255));
                        C2D_DrawRectSolid(bx - 1.0f, by - 1.0f, 0.5f,
                                          1.0f, bh + 2.0f, C2D_Color32(0, 0, 0, 255));
                        C2D_DrawRectSolid(bx + bw, by - 1.0f, 0.5f,
                                          1.0f, bh + 2.0f, C2D_Color32(0, 0, 0, 255));
                    }
                }
            } else if (gMain.mainState == STATE_TITLE
                       && TitleLayout_Draw(sTargetTop, sTargetBot)) {
                /* R3a — TITLE SCREEN: one layout table (layouts.c sTitleLayout
                 * + TitleExitLayout) REPLACES the whole vanilla scene, like
                 * field select / pokedex. Drawing done in the condition;
                 * false = OOM → the canvas branch below (vanilla) takes
                 * over, still readable. */
            } else if (gMain.mainState == STATE_OPTIONS
                       || gMain.mainState == STATE_TITLE) {
                /* R2 §1.2 — MENUS FIXED ON THE 2 SCREENS: the Options
                 * screen is always on a continuous canvas through the
                 * hinge (top = lines 0..239, bottom = 240..447), no view
                 * flip. The port panel (options_panel_3ds.c) lives in the
                 * 152..183 continuation and must stay visible at all
                 * times. R3a deliverable 2: the TITLE screen joins this
                 * canvas — the EXIT row (TITLE_EXIT_Y 176) is OUTSIDE the
                 * GBA window (0..159), hence invisible in "classic
                 * scenes" (FRAME_H 160 lines): it lives in the 160..239
                 * continuation. R3b: STATE_FIELD_SELECT joins this canvas
                 * in turn — 2 portrait thumbnails (H 184) spill out of
                 * the GBA window 0..159. Only these 3 mainState change
                 * branch; the 3 SCREEN modes stay those of the other
                 * non-split scenes.
                 * jvppbport PortRenderBegin model; the board (split) is
                 * never concerned. */
                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                GpuRender_DrawScene(-1, GBA_CONT_DRAW_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_CONT_OX, GBA_CONT_DY, 0);
            } else if (gMain.mainState == STATE_FIELD_SELECT
                       && FieldSelectLayout_Draw(sTargetTop, sTargetBot)) {
                /* R3b — FIELD SELECT: the layout table REPLACES the whole
                 * scene (PortRenderBegin ppu.c L1145 does the same), so
                 * no vanilla scene is rendered beforehand. Drawing done
                 * in the condition; false = OOM → we fall back to the
                 * following branches (classic scene). */
            } else if (sHsInit == 1
                       && (gMain.mainState == STATE_SCORES_MAIN
                           || gMain.mainState == STATE_SCORES_IDLE)
                       && HighScoresLayout_Draw(sTargetTop, sTargetBot)) {
                /* R3c — TWO STACKED LISTS: ONE layout table on the engine's
                 * 256x448 canvas. LvDraw clears and composes the two screen
                 * targets itself, re-centred ox 72 (top) / 32 (bottom) —
                 * never a common ox (memory: broken corridors at the hinge).
                 * Compute(256,448) puts the hinge in the inter-list gap:
                 * Ruby list 41..233 with its black line 237..239, Sapphire
                 * bar 243..247. false = OOM → the vanilla branches below. */
                u16* io = (u16*)gIoMem;
                u16 savedDispcnt = io[0];

                /* Game OBJ on top (START popup, page arrows, entry
                 * cursor): vanilla scene without BG0..3 nor background
                 * — the backdrop rect would be painted AFTER the
                 * relayout and erase it. Sprites in GBA coords (0..159)
                 * = top screen only, same transform as the canvas
                 * (ox 80). */
                gPortSceneBackdrop = 0;
                io[0] = savedDispcnt & ~(u16)0x0F00;
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                io[0] = savedDispcnt;
                gPortSceneBackdrop = 1;
            } else {
                /* Classic scenes: the 3 SCREEN modes (R2 §1.1). */
                const int pixelPerfect = (gPortView == PORT_VIEW_PIXEL_PERFECT);

                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                if (gPortView == PORT_VIEW_STRETCHED) {
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                        400.0f / (float)FRAME_W,
                                        240.0f / (float)FRAME_H,
                                        0.0f, 0.0f, 0);
                } else if (pixelPerfect) {
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W, 1.0f, 1.0f,
                                        GBA_VIEW_OX, GBA_VIEW_OY, 0);
                } else { /* UPSCALE: uniform 1.5×, exact aspect */
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W, FIT_K, FIT_K,
                                        FIT_TOP_OX, 0.0f, 0);
                }
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                if (!pixelPerfect) {
                    /* Fill mirror (unchanged since phase C).
                     * In PIXEL-PERFECT the bottom stays black: the image
                     * is neither resized nor duplicated. */
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                        320.0f / (float)FRAME_W,
                                        240.0f / (float)FRAME_H,
                                        0.0f, 0.0f, 0);
                }
            }
        } else {

        /* PPU fallback (GPU not started): single "whole screen"
         * geometry — neither SCREEN modes nor menu canvas (shortcut: the
         * Options panel does not appear in fallback; accepted
         * degradation, this path only triggers on GPU init failure). */
        /* D-cache clean: the PPU wrote the buffer in cacheable memory,
         * the GPU DMA reads physical memory. Store (clean) is enough —
         * no invalidation for a single reader (TMC pattern). */
        svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sFrame,
                                 (u32)topH * FRAME_W * 4);

        C3D_SyncDisplayTransfer((u32*)sFrame, GX_BUFFER_DIM(FRAME_W, topH),
                                (u32*)sFrameTex.data, GX_BUFFER_DIM(512, 256),
                                sTransferFlags);

        C2D_Prepare();

        /* Top screen: band 0 centered at the uniform scale VIEW_K
         * (side margin 75.9 = same art position as native);
         * non-split scene = FIT aspect 1.5× (unchanged). */
        C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(sTargetTop);
        {
            C2D_Image img = { .tex = &sFrameTex,
                              .subtex = split ? &sBand0Subtex : &sFrameSubtex };
            C2D_DrawParams topParams = {
                .pos = { .x = 0.0f, .y = 0.0f, .w = 400.0f, .h = 240.0f },
                .center = { 0.0f, 0.0f },
                .depth = 0.0f,
                .angle = 0.0f,
            };
            if (split) {
                topParams.pos.x = PPU_TOP_OX;
                topParams.pos.w = PPU_BAND_W;
                topParams.pos.h = (float)BAND0_H * VIEW_K;
            }
            C2D_DrawImage(img, &topParams, NULL);
        }
        configureAbgrTexEnv();

        /* Bottom screen: band 1 (dedicated texture — transfers after
         * the top's draws, FIFO safe); otherwise the mirror of the
         * classic scenes (the A7/D8 HUD will replace it either way). */
        C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(sTargetBot);
        if (split) {
            svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sFrameBand1,
                                     BAND1_BYTES);
            C3D_SyncDisplayTransfer((u32*)sFrameBand1,
                                    GX_BUFFER_DIM(FRAME_W, BAND1_H),
                                    (u32*)sBandTex1.data, GX_BUFFER_DIM(512, 256),
                                    sTransferFlags);
            {
                C2D_Image img = { .tex = &sBandTex1, .subtex = &sBand1Subtex };
                /* Same k as the top: seam aligned, not distorted;
                 * top-aligned → bottom margin 16.5 px under the drain. */
                C2D_DrawParams botParams = {
                    .pos = { .x = PPU_BOT_OX, .y = 0.0f, .w = PPU_BAND_W,
                             .h = (float)BAND1_H * VIEW_K },
                    .center = { 0.0f, 0.0f },
                    .depth = 0.0f,
                    .angle = 0.0f,
                };
                C2D_DrawImage(img, &botParams, NULL);
            }
        } else {
            C2D_Image img = { .tex = &sFrameTex, .subtex = &sFrameSubtex };
            C2D_DrawParams botParams = {
                .pos = { .x = 0.0f, .y = 0.0f, .w = 320.0f, .h = 240.0f },
                .center = { 0.0f, 0.0f },
                .depth = 0.0f,
                .angle = 0.0f,
            };
            C2D_DrawImage(img, &botParams, NULL);
        }
        configureAbgrTexEnv();

        } /* end !gPortNativeGpu */

        /* R2 steps 4/5 — overlays: LCD grid (filter 2) + showfps.
         * Native path only: the PPU fallback leaves the TEV
         * environment in ABGR mode, a C2D draw there would be wrongly
         * colored (and that path carries neither SCREEN modes nor
         * canvas, cf. below). */
        if (gPortNativeGpu) {
            if (gPortConfig.filter == 2 && gridInit()) {
                gridDraw(sTargetTop, 400, 240);
                gridDraw(sTargetBot, 320, 240);
            }
            if (gPortConfig.showfps)
                fpsDraw(sTargetTop);
#if PORT_R3_TITLE_EXIT
            titleExitDraw(sTargetTop, sTargetBot);
#endif
        }

        /* C3D_FrameEnd(0): FLUSH skips the linear heap flush (citro3d
         * source: "if (!(flags & GX_CMDLIST_FLUSH)) GSPGPU_FlushDataCache
         * heap") — the atlas and citro2d geo live there; without a flush
         * the GPU reads stale texels. Identical to emerald (GetTileSlot). */
        C3D_FrameEnd(0);
    } else {
        blitTop(sFrame);
        if (!sFallbackCleared) {
            u16 w = 0, h = 0;
            uint8_t* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
            if (fb) memset(fb, 0, (u32)w * h * 3);
            sFallbackCleared = 1;
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
    }
    t2 = svcGetSystemTick();

    sSumFrame += (uint32_t)frameUs;
    sSumRender += (uint32_t)((t1 - t0) / 268);
    sSumBlit += (uint32_t)((t2 - t1) / 268);
    gPortRawFrameUs = (uint32_t)frameUs;
    gPortRawRenderUs = (uint32_t)((t1 - t0) / 268);
    gPortRawBlitUs = (uint32_t)((t2 - t1) / 268);
    gPortRawBand0Us = tB ? (uint32_t)((tB - t1) / 268) : 0;
    gPortRawBand1Us = tC ? (uint32_t)((tC - tB) / 268) : 0;
    gPortRawEndUs = tC ? (uint32_t)((t2 - tC) / 268) : 0;
    sSumBand0 += gPortRawBand0Us;
    sSumBand1 += gPortRawBand1Us;
    sSumEnd += gPortRawEndUs;
    sSumScene0 += tD ? (uint32_t)((tD - t1) / 268) : 0;
    sSumHud0 += tE ? (uint32_t)((tE - tD) / 268) : 0;
    sSumPhoto0 += tB ? (uint32_t)((tB - tE) / 268) : 0;
    sSumGpuWait += tG ? (uint32_t)((tG - t1) / 268) : 0;
    if (++sLogCount >= 120) {
        gPortPerfFrameUs = sSumFrame / 120;
        gPortPerfRenderUs = sSumRender / 120;
        gPortPerfBlitUs = sSumBlit / 120;
        gPortPerfBand0Us = sSumBand0 / 120;
        gPortPerfBand1Us = sSumBand1 / 120;
        gPortPerfEndUs = sSumEnd / 120;
        gPortPerfScene0Us = sSumScene0 / 120;
        gPortPerfHud0Us = sSumHud0 / 120;
        gPortPerfPhoto0Us = sSumPhoto0 / 120;
        gPortPerfGpuWaitUs = sSumGpuWait / 120;
        printf("PERF frame_us=%u render_us=%u blit_us=%u band0_us=%u band1_us=%u end_us=%u scene0_us=%u hud0_us=%u photo0_us=%u gpuwait_us=%u gpu=%d\n",
               gPortPerfFrameUs, gPortPerfRenderUs, gPortPerfBlitUs,
               gPortPerfBand0Us, gPortPerfBand1Us, gPortPerfEndUs,
               gPortPerfScene0Us, gPortPerfHud0Us, gPortPerfPhoto0Us,
               gPortPerfGpuWaitUs, sGpuReady);
        fflush(stdout);
        sLogCount = 0;
        sSumFrame = sSumRender = sSumBlit = 0;
        sSumBand0 = sSumBand1 = sSumEnd = 0;
        sSumScene0 = sSumHud0 = sSumPhoto0 = 0;
        sSumGpuWait = 0;
    }
}
