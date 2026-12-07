/*
 * gpu_render_3ds.c — native Pica200 render engine (Axe R).
 *
 * Replaces CPU rasterization (VirtuaPPU) with a direct GPU compositor,
 * emerald-3ds model (upstream/emerald-3ds/3ds_port/src/3ds_video.c) :
 *   - 1024x1024 RGBA5551 atlas (linear heap), 16384 8x8 slots, Morton order,
 *     overwritten at C3D_FrameEnd (no per-tile flush) ;
 *   - tiles decoded 4/8 bpp + palette on demand ; invalidation via
 *     memcmp of the bytes + palette bank version (gVram/gPltt are the
 *     source of truth — the gba_mem hooks keep them up to date) ;
 *   - BG : one textured quad per tile from the atlas (flips = negative
 *     scale ; the quad extends |scale|·8 from pos — citro2d
 *     uses fabs, the swapped UV does the flip) ;
 *   - OBJ : 8x8 cells, affine = M⁻¹ (GBA samples src = c + M·(dst−c)),
 *     exact diagonal in axis-aligned quads, rotation via C2D angle
 *     (approximation without shearing) ; signed Y wrap (y >= height → −256) ;
 *   - GBA order : priority 3→0, by BG3..BG0 priority then OBJ.
 *
 * Inputs : gIoMem (registers), gVram (tiles + tilemaps), gOamMem, gPltt —
 * exactly the VirtuaPPU sources. The split (board_split) prepares
 * gVram/gOamMem per band between two DrawScene ; atlas slots are
 * namespaced by "page" to avoid re-decoding between the two bands.
 *
 * Known limits (VirtuaPPU fallback kept) : no WIN0/1 windows,
 * no OBJ window, no mosaic, no targeted BLDCNT blending (the BLDY
 * fades and mid-frame register shops stay on the PPU).
 */

#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <string.h>

#include "gpu_render_3ds.h"
#include "bg_cook_3ds.h" /* R1 : BG baking per band (fallback = drawBg) */
#include "port/gba_mem.h"
#include "port/board_split.h" /* port_BoardSplit_DrainFall (ball off table) */
#include "global.h"
#include "types.h"
#include "main.h" /* gMain, gOamBuffer, spriteGroups (absolute world, Axe S) */
#include "constants/board/center_screen_states.h" /* PORTRAIT_DISPLAY_MODE_ROULETTE */
#include "constants/fields.h"            /* FIELD_RUBY, MAIN_FIELD_COUNT */
#include "constants/sprite_groups.h"     /* SG_*_SPOINK_LAUNCHER */
#include "constants/palette_mappings.h"  /* PAL_IX_SPOINK */

extern const struct SpriteSetTableEntry gFieldSpriteSets[];
extern const Palette gFieldVariant_Pals[][6];

#define ATLAS_SIZE 1024
#define CACHE_COUNT 16384
#define HASH_COUNT 32768
#define PAL_IDS 36 /* 0-15 BG, 16-31 OBJ, 32 BG256, 33 OBJ256, 34-35 private OBJ */
#define PAL_PRIV_EGG 34     /* private bank: hatch cave / egg (slot 11) */
#define PAL_PRIV_SPOINK 35  /* private bank: Spoink launcher (slot 11) */

/* Value congruent to `value` (mod `period`) closest to `near`
 * (jvppbport staticview.c Nearest) — the wrapped u8/u9 tile offsets
 * (tile left/above its group) come out 512/256 too far. */
static int NearestMod(int value, int near, int period) {
    int diff = (value - near) % period;

    if (diff < -period / 2)
        diff += period;
    else if (diff >= period / 2)
        diff -= period;
    return near + diff;
}

typedef struct {
    uint32_t key;
    uint8_t bytes[64];
    uint32_t palVersion;
    uint8_t valid, visible;
} Tile;

/* Transform of the current scene : canvas → screen translation (set by
 * GpuRender_DrawScene) and X delta of table sprites (P0 : the table is
 * painted at scroll 0 over 32 columns, but sprite writes are
 * `world − cameraXOffset` with cameraXOffset = cameraBaseX + tiltX +
 * shakeX — the GBA window pan (cameraBaseX ∈ [0,16], process2:148)
 * is therefore removed from the BG and carried over here to keep sprites
 * and art aligned in world coordinates. 0 on the legacy path (screen = world). */
static float sTx, sTy;
static int sObjXOff;
static int sCanvasW;   /* canvas width (X clip of table sprites) */

static C3D_Tex sAtlas;
static int sAtlasReady;
static Tile sTiles[CACHE_COUNT];
static uint16_t sHash[HASH_COUNT];
static uint32_t sUsed;
static uint8_t sMorton[64];
static uint16_t sPal[512];      /* gPltt mirror */
static uint16_t sTexPal[512 + 2 * 16]; /* RGBA5551 + 2 private OBJ banks */
static uint32_t sPalVersion[PAL_IDS];
static int sOverflowWarned;

/* GDB probes : stdout sent from Azahar doesn't reach the host log. */
volatile uint32_t gPortGpuStats;    /* cells << 16 | visible (last scene) */
volatile uint32_t gPortGpuDispcnt;  /* DISPCNT read by the last scene */
volatile uint32_t gPortGpuDrops;    /* draws rejected by citro2d quad buffer */
/* R3c : the GBA background (backdrop rect) is the FIRST draw of the scene —
 * a presenter that composes a layer first (score relayout) must be able
 * to call DrawScene afterwards for the OBJ layer alone without the
 * background overwriting its composition. Default 1 = vanilla behavior. */
volatile int gPortSceneBackdrop = 1;
static uint32_t sStatCells, sStatVis;

static uint16_t rd16(const void* base, uint32_t off) {
    return *(const uint16_t*)((const uint8_t*)base + off);
}

/* BGR555 GBA -> RGBA5551 PICA (emerald-3ds formula, lossless). */
static uint16_t toRGBA5551(uint16_t c) {
    return (uint16_t)(((c & 31) << 11) | ((c & 0x3e0) << 1) | ((c >> 9) & 0x3e) | 1);
}

static uint32_t paletteBase(unsigned palId) {
    if (palId < 16) return palId * 16;
    if (palId < 32) return 256 + (palId - 16) * 16;
    if (palId >= PAL_PRIV_EGG) return 512 + (palId - PAL_PRIV_EGG) * 16;
    return palId == 32 ? 0 : 256;
}

static void updatePalette(void) {
    unsigned bank;
    int bgChanged = 0, objChanged = 0;
    for (bank = 0; bank < 32; bank++) {
        /* gBgPltt/gObjPltt = the two contiguous halves of the palette block. */
        const uint16_t* src = (bank < 16 ? gBgPltt : gObjPltt) + (bank & 15) * 16;
        if (memcmp(sPal + bank * 16, src, 32) == 0) continue;
        unsigned i;
        for (i = 0; i < 16; i++) {
            uint16_t p = src[i];
            sPal[bank * 16 + i] = p;
            sTexPal[bank * 16 + i] = toRGBA5551(p);
        }
        sPalVersion[bank]++;
        if (bank < 16) bgChanged = 1; else objChanged = 1;
    }
    if (bgChanged) sPalVersion[32]++;
    if (objChanged) sPalVersion[33]++;
}

/* Slot 11 is shared: the game swaps hatch cave/egg vs Spoink colors by
 * camera (UpdateSpoinkAnimation). The whole-table view shows both at once,
 * so OBJs in that slot get a private bank keyed by their owner group
 * (jvppbport staticview.c FixSharedPalette). Only while the slot really
 * holds one of the two (or its 2/5 pause-dimmed form) — not during fades. */
static int sPrivMatch;

static void setPrivateBank(int bank, const uint16_t *src) {
    uint32_t base = paletteBase((unsigned)bank);
    unsigned i;
    int changed = 0;
    for (i = 0; i < 16; i++) {
        uint16_t v = toRGBA5551(src[i]);
        if (sTexPal[base + i] != v) { sTexPal[base + i] = v; changed = 1; }
    }
    if (changed) sPalVersion[bank]++; /* atlas cache key = palette version */
}

static void updatePrivatePalette(void) {
    const uint16_t *egg, *spoink, *slot;
    uint16_t eggDim[16], spoinkDim[16];
    unsigned i;

    sPrivMatch = 0;
    if (!gCurrentPinballGame || gMain.selectedField >= MAIN_FIELD_COUNT)
        return;
    egg = gFieldVariant_Pals[gMain.selectedField][gCurrentPinballGame->paletteDimmingIx * 2];
    spoink = gFieldVariant_Pals[gMain.selectedField][gCurrentPinballGame->paletteDimmingIx * 2 + 1];
    slot = gObjPltt + PAL_IX_SPOINK * 16;
    /* Ambiguous banks (identical colors) → keep the shared slot. */
    if (memcmp(slot, egg, 32) == 0 && memcmp(slot, spoink, 32) == 0)
        return;
    if (memcmp(slot, egg, 32) != 0 && memcmp(slot, spoink, 32) != 0) {
        for (i = 0; i < 16; i++) {
            eggDim[i] = RGB5(RGB5_GET_R(egg[i]) * 2 / 5,
                             RGB5_GET_G(egg[i]) * 2 / 5,
                             RGB5_GET_B(egg[i]) * 2 / 5);
            spoinkDim[i] = RGB5(RGB5_GET_R(spoink[i]) * 2 / 5,
                                RGB5_GET_G(spoink[i]) * 2 / 5,
                                RGB5_GET_B(spoink[i]) * 2 / 5);
        }
        if (memcmp(slot, eggDim, 32) != 0 && memcmp(slot, spoinkDim, 32) != 0)
            return; /* fade/flash: no private override */
        setPrivateBank(PAL_PRIV_EGG, eggDim);
        setPrivateBank(PAL_PRIV_SPOINK, spoinkDim);
    } else {
        setPrivateBank(PAL_PRIV_EGG, egg);
        setPrivateBank(PAL_PRIV_SPOINK, spoink);
    }
    sPrivMatch = 1;
}

/* BG baking (R1) : palette mirror already converted to RGBA5551 + BG
 * version (incremented by updatePalette above = palette invalidation). */
const uint16_t* GpuRender_TexPal(void) { return sTexPal; }
uint32_t GpuRender_BgPalVersion(void) { return sPalVersion[32]; }

/*
 * Resolves a tile to its atlas slot, decodes if bytes or palette
 * have changed. -1 = fully transparent tile (nothing to draw).
 */
static int getTileSlot(uint32_t addr, unsigned palId, int c256, int page) {
    unsigned bytes = c256 ? 64 : 32;
    sStatCells++;    uint32_t key = ((addr >> 5) * 2u + (unsigned)page) * PAL_IDS + palId + 1u;
    unsigned hash = (unsigned)(key * 2654435761u) & (HASH_COUNT - 1);

    while (sHash[hash] && sTiles[sHash[hash] - 1].key != key)
        hash = (hash + 1) & (HASH_COUNT - 1);
    if (!sHash[hash]) {
        if (sUsed == CACHE_COUNT) {
            /* No reset mid-frame : the quads already submitted
             * are still sampling these slots. The budget (16384) comfortably
             * covers Pinball (~2000 distinct tiles). */
            if (!sOverflowWarned) {
                sOverflowWarned = 1;
                printf("GPU_RENDER: atlas full\n");
                fflush(stdout);
            }
            return -1;
        }
        sHash[hash] = (uint16_t)(++sUsed);
        memset(&sTiles[sUsed - 1], 0, sizeof(Tile));
        sTiles[sUsed - 1].key = key;
    }
    Tile* tile = &sTiles[sHash[hash] - 1];
    if (!tile->valid || memcmp(tile->bytes, gVram + addr, bytes) != 0
        || tile->palVersion != sPalVersion[palId]) {
        uint16_t* dest = (uint16_t*)sAtlas.data + (unsigned)(sHash[hash] - 1) * 64;
        uint32_t base = paletteBase(palId);
        memcpy(tile->bytes, gVram + addr, bytes);
        tile->visible = 0;
        if (c256) {
            for (unsigned pixel = 0; pixel < 64; pixel++) {
                unsigned idx = tile->bytes[pixel];
                dest[sMorton[pixel]] = idx ? sTexPal[base + idx] : 0;
                if (idx) tile->visible = 1;
            }
        } else {
            /* L3 : décode 4bpp par paires d'octets — 2 pixels/byte, la branche
             * c256 quitte la boucle (plus de ternaire par pixel), on supprime la
             * division pixel/2 et le shift variable (pixel&1)*4. */
            for (unsigned b = 0; b < 32; b++) {
                unsigned byte = tile->bytes[b];
                unsigned p = b * 2;
                unsigned lo = byte & 15, hi = byte >> 4;
                dest[sMorton[p]] = lo ? sTexPal[base + lo] : 0;
                if (lo) tile->visible = 1;
                dest[sMorton[p + 1]] = hi ? sTexPal[base + hi] : 0;
                if (hi) tile->visible = 1;
            }
        }
        tile->valid = 1;
        tile->palVersion = sPalVersion[palId];
    }
    if (!tile->visible) return -1;
    sStatVis++;
    return (int)(sHash[hash] - 1);
}

/* Subtex built in the caller's frame : the pointer must stay
 * alive during C2D_DrawImageAt (emerald : sub local to the call site — a
 * pointer into slotImage's frame would be overwritten = null UVs). */
static C2D_Image slotImage(int slot, Tex3DS_SubTexture* sub) {
    unsigned tx = ((unsigned)slot & 127) * 8, ty = ((unsigned)slot >> 7) * 8;
    *sub = (Tex3DS_SubTexture){8, 8, tx / (float)ATLAS_SIZE,
        1.0f - ty / (float)ATLAS_SIZE, (tx + 8) / (float)ATLAS_SIZE,
        1.0f - (ty + 8) / (float)ATLAS_SIZE};
    C2D_Image img = {&sAtlas, sub};
    return img;
}

/*
 * 8x8 tile in GBA coordinates -> target (scale sx,sy). Flips = negative
 * scale (citro2d extends the quad |scale|·8 from pos : C2Di_CalcQuad
 * uses fabs — the swapped UV does the flip, not the position).
 */
static int sGeomDrops;

/* A rejected draw = citro2d quad buffer full (shared by both
 * screens, zeroed at every FrameEnd) : reported once. */
static void trackDraw(int ok) {
    if (!ok && !sGeomDrops) {
        printf("GPU_RENDER: C2D quad budget exhausted\n");
        fflush(stdout);
    }
    if (!ok) sGeomDrops++;
}

static void drawTile(int slot, float gx, float gy, int flipX, int flipY,
                     float sx, float sy) {
    Tex3DS_SubTexture sub;
    C2D_Image img = slotImage(slot, &sub);
    trackDraw(C2D_DrawImageAt(img, gx * sx + sTx, gy * sy + sTy, 0.5f, NULL,
                              flipX ? -sx : sx, flipY ? -sy : sy));
}

static uint32_t textMapOffset(unsigned x, unsigned y, unsigned size) {
    unsigned width = (size & 1) ? 64 : 32;
    unsigned height = (size & 2) ? 64 : 32;
    x &= width - 1;
    y &= height - 1;
    return (((y / 32) * (width / 32) + x / 32) * 1024
            + (y & 31) * 32 + (x & 31)) * 2;
}

static void drawBg(int bg, int height, int width, float sx, float sy, int page) {
    uint16_t control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    unsigned size = control >> 14;
    unsigned map = ((control >> 8) & 31) * 0x800;
    unsigned chars = ((control >> 2) & 3) * 0x4000;
    int c256 = (control & 128) != 0;
    int scrollX = rd16(gIoMem, 0x10 + (unsigned)bg * 4) & 511;
    int scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;
    int y, x;

    for (y = -1; y * 8 <= height; ++y) {
        int py = y * 8 - (scrollY & 7);
        unsigned row, rowBase;
        if (py + 8 <= 0 || py >= height) continue;
        row = (unsigned)(y + scrollY / 8);
        rowBase = map + textMapOffset(0, row, size);
        for (x = -1; x * 8 <= width; ++x) {
            int px = x * 8 - (scrollX & 7);
            unsigned column, addr, index;
            uint16_t entry;
            int slot;
            if (px + 8 <= 0 || px >= width) continue;
            column = (unsigned)(x + scrollX / 8) & ((size & 1) ? 63u : 31u);
            entry = rd16(gVram, rowBase + (column & 31) * 2 + (column >> 5) * 2048);
            index = entry & 1023;
            addr = chars + index * (c256 ? 64u : 32u);
            if (addr + (c256 ? 64u : 32u) > 0x10000) continue;
            slot = getTileSlot(addr, c256 ? 32u : (entry >> 12), c256, page);
            if (slot < 0) continue;
            drawTile(slot, (float)px, (float)py, (entry & 1024) != 0,
                     (entry & 2048) != 0, sx, sy);
        }
    }
}

static const uint8_t sObjSize[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

/* Draws a single OAM entry. matBase = source of affine matrices
 * (gOamBuffer for absolute world, gOamMem for legacy). oy is
 * provided by the caller : local to band/target, world Y already resolved. */
static void drawOneObj(uint16_t a0, uint16_t a1, uint16_t a2, int oy,
                       const uint16_t *matBase, int map1d,
                       float sx, float sy, int page, int grpBaseX, int privPal) {
    unsigned affineMode, shape, sizeb, tileNum, palId, palNum;
    int w, h, ox, c256, cyy, cxx;

    affineMode = (a0 >> 8) & 3;
    if (affineMode == 2) return;                /* disabled */
    if (((a0 >> 10) & 3) == 2) return;          /* OBJ window : unhandled */
    shape = a0 >> 14;
    sizeb = a1 >> 14;
    if (shape == 3) return;
    w = sObjSize[shape][sizeb][0];
    h = sObjSize[shape][sizeb][1];
    c256 = (a0 & 0x2000) != 0;
    tileNum = a2 & 0x3FF;
    palNum = (a2 >> 12) & 15;
    palId = c256 ? 33 : 16 + palNum;
    if (privPal && !c256) palId = (unsigned)privPal;
    ox = a1 & 511;
    /* World X : OAM u9 wrap brought back near the group base (mod 512)
     * — jvppbport Nearest rule : a tile left of its group
     * (pause x=-0x10, cave x=-0x18) comes out 512 too far if we keep
     * the raw wrapped value. P0 : + cameraBaseX delta (the writes
     * include the GBA window pan, the BG is painted at scroll 0). */
    ox = NearestMod(ox, grpBaseX, 512) + sObjXOff;

    if (affineMode & 1) {
        unsigned m = (a1 >> 9) & 31;
        float pa = (int16_t)matBase[m * 16 + 3] / 256.0f;
        float pb = (int16_t)matBase[m * 16 + 7] / 256.0f;
        float pc = (int16_t)matBase[m * 16 + 11] / 256.0f;
        float pd = (int16_t)matBase[m * 16 + 15] / 256.0f;
        float det = pa * pd - pb * pc;
        float d00, d01, d10, d11, cx, cy;
        int w2, h2;
        if (det < 1e-6f && det > -1e-6f) return;
        /* GBA : src = center + M·(dst−center) => display = M⁻¹ */
        d00 = pd / det; d01 = -pb / det; d10 = -pc / det; d11 = pa / det;
        w2 = (affineMode == 3) ? w * 2 : w;
        h2 = (affineMode == 3) ? h * 2 : h;
        cx = (float)ox + w2 / 2.0f;
        cy = (float)oy + h2 / 2.0f;
        for (cyy = 0; cyy < h / 8; cyy++) {
            for (cxx = 0; cxx < w / 8; cxx++) {
                unsigned t = tileNum + (unsigned)(cyy
                    * (map1d ? (w / 8) * (c256 ? 2 : 1) : 32)
                    + cxx * (c256 ? 2 : 1));
                unsigned addr = 0x10000 + (t & 1023) * 32;
                int slot;
                float dx, dy, px, py;
                if (addr + (c256 ? 64u : 32u) > 0x18000) continue;
                slot = getTileSlot(addr, palId, c256, page);
                if (slot < 0) continue;
                dx = (float)(cxx * 8 + 4) - w / 2.0f;
                dy = (float)(cyy * 8 + 4) - h / 2.0f;
                px = cx + d00 * dx + d01 * dy;
                py = cy + d10 * dx + d11 * dy;
                /* Canvas clip [0, width) : like RenderSprites jvppbport
                 * (screenX outside canvas → skip) — otherwise a sprite at
                 * negative world X bleeds into the black margins. */
                if (px < 0.0f || px >= (float)sCanvasW) continue;
                if (d01 == 0.0f && d10 == 0.0f) {
                    /* Diagonal : exact, axis-aligned quads. Extent =
                     * |scale|·8 from pos (fabs on citro2d side) → offset
                     * centered on the absolute value. */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    trackDraw(C2D_DrawImageAt(img, px * sx + sTx
                                    - 4 * fabsf(d00) * sx,
                                    py * sy + sTy - 4 * fabsf(d11) * sy,
                                    0.5f, NULL,
                                    d00 * sx, d11 * sy));
                } else {
                    /* Rotation : angle + scale (shear ignored). */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    float sxs = sqrtf(d00 * d00 + d10 * d10) * sx;
                    float sys = sqrtf(d01 * d01 + d11 * d11) * sy;
                    float ang = atan2f(sy * d10, sx * d00);
                    trackDraw(C2D_DrawImageAtRotated(img, px * sx + sTx,
                                           py * sy + sTy, 0.5f,
                                           -ang, NULL, sxs, sys));
                }
            }
        }
    } else {
        int fx = (a1 & 0x1000) != 0, fy = (a1 & 0x2000) != 0;
        for (cyy = 0; cyy < h / 8; cyy++) {
            for (cxx = 0; cxx < w / 8; cxx++) {
                unsigned tx = (unsigned)(fx ? w / 8 - 1 - cxx : cxx);
                unsigned ty = (unsigned)(fy ? h / 8 - 1 - cyy : cyy);
                unsigned t = tileNum + (unsigned)(ty
                    * (map1d ? (w / 8) * (c256 ? 2 : 1) : 32)
                    + tx * (c256 ? 2 : 1));
                unsigned addr = 0x10000 + (t & 1023) * 32;
                int slot;
                int cxp;
                if (addr + (c256 ? 64u : 32u) > 0x18000) continue;
                slot = getTileSlot(addr, palId, c256, page);
                if (slot < 0) continue;
                cxp = ox + cxx * 8;
                if (cxp < 0 || cxp >= sCanvasW) continue; /* clip canvas */
                drawTile(slot, (float)cxp, (float)(oy + cyy * 8),
                         fx, fy, sx, sy);
            }
        }
    }
}

/* --- native HUD (P1 — jvppbport ppu.c TakeHudPixels/DrawHud model) ------
 *
 * On GBA, VCountIntr (main.c) sets BG0VOFS=352 → the BG0 map
 * rows 62-63 (score + right-side coins) fall on screen lines 144..159,
 * and VBlank restores VOFS=80 → timer (rows 11-12, columns 25-28)
 * on lines 8..23. In split, the single VOFS sampling only showed
 * arbitrary rows : score wrong, timer invisible (item 5,
 * ARCHITECTURE §5.5).
 *
 * Here : cells are read directly in the BG0 map (any
 * VOFS, as they do) and redrawn at their TABLE position :
 *   score → (8 + col·8 + shift, hudY + 144 + row·8), with
 *           hudY = cameraScrollMaxY − 80 (the bottom of the table when
 *           the camera is at its lowest) and shifts +8 (columns 17..28) /
 *           +4 (column 29, the bolt) — jvppbport constants ;
 *   timer → (HUD_TIMER_X=216, 8) if eventTimerType active.
 * Called after each DrawScene with its window : the timer lands in the
 * top band, the score in the bottom band.
 */
#define HUD_SCORE_MAP_ROW 62
#define HUD_RIGHT_MAP_COL 17
#define HUD_RIGHT_SHIFT 8
#define HUD_BOLT_MAP_COL 29
#define HUD_BOLT_SHIFT 4
#define HUD_TIMER_MAP_ROW 11
#define HUD_TIMER_MAP_COL 25
#define HUD_TIMER_W 32
#define HUD_TIMER_X (256 - 8 - HUD_TIMER_W)  /* 216 : table top-right corner */
#define HUD_TIMER_Y 8

/* One map cell → atlas quad in screen coordinates (cx, cy). */
static void drawMapCell(unsigned map, unsigned size, unsigned chars,
                        unsigned col, unsigned row, float cx, float cy,
                        float sx, float sy, int c256, int page) {
    uint16_t entry = rd16(gVram, map + textMapOffset(col, row, size));
    unsigned index = entry & 1023;
    unsigned addr;
    int slot;
    Tex3DS_SubTexture sub;
    C2D_Image img;

    if (!index) return;                          /* empty cell */
    addr = chars + index * (c256 ? 64u : 32u);
    if (addr + (c256 ? 64u : 32u) > 0x10000u) return;
    slot = getTileSlot(addr, c256 ? 32u : (entry >> 12), c256, page);
    if (slot < 0) return;
    img = slotImage(slot, &sub);
    trackDraw(C2D_DrawImageAt(img, cx, cy, 0.6f, NULL,
               (entry & 1024) ? -(float)sx : sx,
               (entry & 2048) ? -(float)sy : sy));
}

void GpuRender_DrawHudBoard(int worldY0, int height, float sx, float sy,
                            float ox, float oy, int page) {
    uint16_t dispcnt = rd16(gIoMem, 0x00);
    uint16_t bg0cnt;
    unsigned map, chars, size;
    int c256, r, col;
    struct PinballGame *g = gCurrentPinballGame;

    if (!(dispcnt & 0x0100u)) return;            /* BG0 off : nothing to draw */
    bg0cnt = rd16(gIoMem, 0x08);                 /* BG0CNT */
    size = bg0cnt >> 14;
    map = ((bg0cnt >> 8) & 31) * 0x800;
    chars = ((bg0cnt >> 2) & 3) * 0x4000;
    c256 = (bg0cnt & 128) != 0;

    /* Y = (CANVAS position − band origin) × scale + translation :
     * DrawScene transforms coords LOCAL to the band (the VOFS carries
     * the world origin). Without the − worldY0, the score (canvas 420 in
     * the bottom band) landed at 434 px = below the screen — HUD
     * invisible (bug of 2026-11-08). The window check guarantees the
     * element is inside. */

    /* Timer (top band : screen lines 8..23 at VOFS 80). */
    if (g != NULL && g->eventTimerType != EVENT_TIMER_MODE_NONE
        && worldY0 <= HUD_TIMER_Y
        && HUD_TIMER_Y + 16 <= worldY0 + height) {
        for (r = 0; r < 2; r++) {
            unsigned row = (unsigned)(HUD_TIMER_MAP_ROW + r);
            float cy = (float)(HUD_TIMER_Y + r * 8 - worldY0) * sy + oy;
            for (col = HUD_TIMER_MAP_COL; col < HUD_TIMER_MAP_COL + 4; col++) {
                float cx = (float)(HUD_TIMER_X
                                   + (col - HUD_TIMER_MAP_COL) * 8) * sx + ox;
                drawMapCell(map, size, chars, (unsigned)col, row, cx, cy,
                            sx, sy, c256, page);
            }
        }
    }

    /* Score + right-side coins (bottom band : hudY+144..+159). */
    if (g != NULL) {
        int hudY = gBoardConfig.fieldLayout.cameraScrollMaxY - 80;
        if (worldY0 <= hudY + 144 && hudY + 160 <= worldY0 + height) {
            for (r = 0; r < 2; r++) {
                unsigned row = (unsigned)(HUD_SCORE_MAP_ROW + r);
                float cy = (float)(hudY + 144 + r * 8 - worldY0) * sy + oy;
                for (col = 0; col < 30; col++) {   /* screen columns 0..29 */
                    float cx = (float)(8 + col * 8) * sx + ox;
                    if (col >= HUD_BOLT_MAP_COL)
                        cx += (float)HUD_BOLT_SHIFT * sx;
                    else if (col >= HUD_RIGHT_MAP_COL)
                        cx += (float)HUD_RIGHT_SHIFT * sx;
                    drawMapCell(map, size, chars, (unsigned)col, row, cx, cy,
                                sx, sy, c256, page);
                }
            }
        }
    }
}

/* Legacy : GBA OAM (gOamMem) for non-split scenes, screen = world. */
static void drawObjs(int prio, int height, float sx, float sy, int page) {    uint16_t dispcnt = rd16(gIoMem, 0x00);
    int map1d = (dispcnt & 0x0040) != 0;
    int i;

    for (i = 127; i >= 0; --i) {
        uint16_t a0 = gOamMem[i * 4], a1 = gOamMem[i * 4 + 1], a2 = gOamMem[i * 4 + 2];
        int oy;
        if (((a2 >> 10) & 3) != (unsigned)prio) continue;
        oy = a0 & 255;
        if (oy >= height) oy -= 256;            /* GBA signed Y wrap */
        drawOneObj(a0, a1, a2, oy, gOamMem, map1d, sx, sy, page, 120, 0);
    }
}

/* Axe S : OBJ world straight from game structs (gOamBuffer +
 * spriteGroups), world window [worldY0, worldY0+height). No staging
 * or capping : the 3DS chews the ~360 active sprites as-is.
 * World Y = gOamBuffer[id].y (written EVERY FRAME by the entity's
 * process — bumpers/multi-part screens position by id, not by
 * group) + page baseY & ~0xFF (rebuilds the GBA u8 : world ball 362
 * → buffer 106 + 256 ; parks baseY 600 naturally outside the window). */
static struct {
    uint16_t a0, a1, a2;
    int16_t oy;
    int baseX;
    uint8_t used;
    uint8_t privPal; /* private OBJ bank override (0 = shared) */
} sObjWin[512];

/* Roulette popup capture: when set, buildObjWindow keeps ONLY the framed
 * window's sprite groups (the reel + its frame), so the table sprites never
 * bleed into the captured GBA window. */
static int sObjCapture;
static const int sCaptureGrpIds[] = {
    FIELD_SG_MAIN_BOARD_PORTRAIT_BORDERS,
    FIELD_SG_PORTRAIT0_TRIM,
    FIELD_SG_PORTRAIT1_TRIM,
    FIELD_SG_MAIN_BOARD_PORTRAIT,
    FIELD_SG_PORTRAIT1,
};
/* fieldSpriteGroups is indexed by FIELD_SG_*, but buildObjWindow iterates
 * gMain.spriteGroups[i] — a DIFFERENT index space (main.h:95: field groups live
 * at backing indices like 70/74/11/22). Match the GROUP POINTER, not the loop
 * index, or the capture keeps the wrong groups and the band guard drops the
 * wrong ones (reel left band-staged as a bare strip, window empty). */
static int isCaptureGrp(const struct SpriteGroup *grp) {
    unsigned i;
    for (i = 0; i < sizeof(sCaptureGrpIds) / sizeof(sCaptureGrpIds[0]); ++i)
        if (grp == gMain.fieldSpriteGroups[sCaptureGrpIds[i]])
            return 1;
    return 0;
}

/* Value congruent to `value` (mod `period`) closest to `near`
 * (jvppbport staticview.c Nearest) : the game keeps the tile offsets
 * as unsigned u8/u9 (LoadSpriteSets) → a tile above/left
 * of its group comes out 256/512 too far. The raw reconstruction
 * « y + (baseY & ~0xFF) » breaks on groups with negative offsets
 * (HatchCave y=-0x20, pause y=-0x10) and on unaligned baseY (221) :
 * half the sprite ended up in the other band (Germignon cut,
 * corridor/cave offsets). */
static void buildObjWindow(int worldY0, int height) {
    int i, j, id;
    const int drainFall = port_BoardSplit_DrainFall(); /* jvppbport : ball off table */
    /* Owner of the Spoink bank: the other slot-11 users (hatch cave,
     * machine segment) get the egg bank. */
    const struct SpriteGroup *spoinkGrp = &gMain.spriteGroups[
        gMain.selectedField == FIELD_RUBY ? SG_RUBY_SPOINK_LAUNCHER
                                          : SG_SAPPHIRE_SPOINK_LAUNCHER];
    /* BALL SAVE: the game writes the banner/Latios at GBA screen coordinates
     * (baseY = 20 + slideY), assuming the GBA camera is locked at the bottom.
     * On the whole-table canvas that camera is neutralized, so the sprites
     * land at the top of the table while the ball stays at world Y ~372.
     * Add the camera back (exactly what jvppbport's PortPopupWindow does):
     * Latios' baseY = slideY+20+posY/100 then becomes the ball's own world
     * Y = slideY+372+posY/100 — the ball sits in its claws. */
    int ballSaveCamY = 0;
    int ballSave = gCurrentPinballGame
        && (gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER);
    if (ballSave)
        ballSaveCamY = gCurrentPinballGame->cameraYViewport;
    memset(sObjWin, 0, sizeof(sObjWin));
    for (i = 0; i < (int)gFieldSpriteSets[gMain.selectedField].numSpriteSets; i++) {
        const struct SpriteGroup *grp = &gMain.spriteGroups[i];
        int count, followBall;
        if (!grp->active) continue;
        if (sObjCapture && !isCaptureGrp(grp)) continue; /* capture: reel groups only */
        /* The TRIM ghosts sit above/below the frame (267/333 - tilt) and are
         * ST_OAM_OBJ_BLEND on GBA — they blend out, but the port has no BLDCNT
         * emulation, so drop them from the capture or they spill past the frame. */
        if (sObjCapture
            && (grp == gMain.fieldSpriteGroups[FIELD_SG_PORTRAIT0_TRIM]
                || grp == gMain.fieldSpriteGroups[FIELD_SG_PORTRAIT1_TRIM]))
            continue;
        /* Roulette: the reel is composited ONLY in the popup window, so drop it
         * from the band staging — otherwise it draws a second time as a bare
         * stacked strip around the framed window. */
        if (!sObjCapture && gCurrentPinballGame
            && gCurrentPinballGame->portraitDisplayState == PORTRAIT_DISPLAY_MODE_ROULETTE
            && isCaptureGrp(grp)) continue;
        followBall = ballSave
            && (grp == &gMain.spriteGroups[SG_BALL_SAVE_BANNER]
                || grp == &gMain.spriteGroups[SG_BALL_SAVE_LATI]
                || grp == &gMain.spriteGroups[SG_BALL_SAVE_LATI_ARM]);
        count = gFieldSpriteSets[gMain.selectedField].spriteSets[i]->count;
        if (count > MAX_SPRITES_IN_GROUP) count = MAX_SPRITES_IN_GROUP;
        for (j = 0; j < count; j++) {
            const uint16_t *src;
            int oy;
            id = grp->oam[j].oamId;
            if (id >= 512) continue;
            src = (const uint16_t *)&gOamBuffer[id];
            /* World Y : the OAM written value (u8 wrap) brought back near
             * the group base (mod 256) — jvppbport Nearest rule. Anchor by
             * entry if the draw set a tile base (bumpers). */
            {
                int anch = gPortEntryBaseY[id];
                int baseY = anch != PORT_ANCHOR_NONE ? anch : grp->baseY;
                oy = NearestMod((int)(src[0] & 0xFF), baseY, 256);
                /* Screen-space OBJ + the locked camera = its table position. */
                if (followBall) oy += ballSaveCamY;
            }
            if (grp == gMain.fieldSpriteGroups[FIELD_SG_BALL])
                oy += drainFall;
            if (oy < worldY0 || oy >= worldY0 + height) continue;
            sObjWin[id].a0 = src[0];
            sObjWin[id].a1 = src[1];
            sObjWin[id].a2 = src[2];
            sObjWin[id].oy = (int16_t)oy;
            { /* X anchor per entry (same as Y) for Nearest X (u9 wrap) */
                int ax = gPortEntryBaseX[id];
                sObjWin[id].baseX = ax != PORT_ANCHOR_NONE ? ax : grp->baseX;
            }
            if (sPrivMatch && ((src[2] >> 12) & 15) == PAL_IX_SPOINK)
                sObjWin[id].privPal = grp == spoinkGrp
                    ? PAL_PRIV_SPOINK : PAL_PRIV_EGG;
            sObjWin[id].used = 1;
        }
    }
    (void)worldY0;
}

static void drawStagedObjs(int prio, int worldY0, float sx, float sy, int page) {
    int id, map1d = (rd16(gIoMem, 0x00) & 0x0040) != 0;
    for (id = 511; id >= 0; --id) {
        if (!sObjWin[id].used) continue;
        if (((sObjWin[id].a2 >> 10) & 3) != (unsigned)prio) continue;
        drawOneObj(sObjWin[id].a0, sObjWin[id].a1, sObjWin[id].a2,
                   (int)sObjWin[id].oy - worldY0,
                   (const uint16_t *)gOamBuffer, map1d, sx, sy, page,
                   sObjWin[id].baseX, sObjWin[id].privPal);
    }
}

void GpuRender_Exit(void) {
    /* Clean exit (N3DS beta) : free the atlas (linear heap) — called
     * AFTER C2D_Fini/GPU wait, emerald order (3ds_video.c). */
    if (sAtlasReady) {
        C3D_TexDelete(&sAtlas);
        sAtlasReady = 0;
    }
    BgCook_Exit(); /* baked textures (linear heap) — before C3D_Fini */
}

bool GpuRender_Init(void) {
    unsigned i;
    if (!C3D_TexInit(&sAtlas, ATLAS_SIZE, ATLAS_SIZE, GPU_RGBA5551))
        return false;
    sAtlasReady = 1;
    C3D_TexSetFilter(&sAtlas, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sAtlas, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    for (i = 0; i < 64; i++) {
        unsigned x = i & 7, y = i / 8;
        sMorton[i] = (uint8_t)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
            | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
    }
    memset(sHash, 0, sizeof(sHash));
    memset(sTiles, 0, sizeof(sTiles));
    sUsed = 0;
    memset(sPal, 0xFF, sizeof(sPal));   /* forces the first updatePalette */
    memset(sPalVersion, 0, sizeof(sPalVersion));
    BgCook_Init();  /* R1 : failure → internal per-tile fallback, not fatal */
    return true;
}

void GpuRender_BeginFrame(void) {
    /* Atlas full (long sessions : varied scenes × pages × banks) :
     * full reset, safe here because SYNCDRAW has waited for the
     * previous frame — without it, getTileSlot() refuses every slot =
     * bare background. */
    if (sUsed < CACHE_COUNT) return;
    memset(sHash, 0, sizeof(sHash));
    memset(sTiles, 0, sizeof(sTiles));
    sUsed = 0;
    sOverflowWarned = 0;
}

void GpuRender_DrawScene(int worldY0, int height, int width, float sx,
                         float sy, float ox, float oy, int page) {
    uint16_t dispcnt, c0;
    int prio, bg;

    sStatCells = sStatVis = 0;
    sTx = ox;
    sTy = oy;
    sCanvasW = width;
    /* Table sprite X delta = cameraBaseX (GBA window pan removed from
     * the BG at scroll 0) ; 0 on the legacy path (non-split scenes : GBA
     * window). */
    sObjXOff = (worldY0 >= 0 && gCurrentPinballGame)
                   ? gCurrentPinballGame->cameraBaseX : 0;
    updatePalette();
    updatePrivatePalette();

    /* Background = color 0 of the BG palette (GBA backdrop) — skippable :
     * gPortSceneBackdrop = 0 → the scene only adds OBJ/BG on top of
     * what the presenter already composed (R3c, score relayout). */
    if (gPortSceneBackdrop) {
        c0 = gBgPltt[0];
        C2D_DrawRectSolid(ox, oy, 0.0f, width * sx, height * sy,
            C2D_Color32((uint8_t)(((c0 & 31) << 3) | ((c0 & 31) >> 2)),
                        (uint8_t)(((((c0 >> 5) & 31) << 3) | (((c0 >> 5) & 31) >> 2))),
                        (uint8_t)(((((c0 >> 10) & 31) << 3) | (((c0 >> 10) & 31) >> 2))),
                        255));
    }

    dispcnt = rd16(gIoMem, 0x00);
    if (worldY0 >= 0 && (dispcnt & 0x1000u))
        buildObjWindow(worldY0, height);   /* 1× per band, not per priority */
    for (prio = 3; prio >= 0; prio--) {
        for (bg = 3; bg >= 0; bg--) {
            if (!(dispcnt & (0x0100u << bg))) continue;
            if ((rd16(gIoMem, 0x08 + (unsigned)bg * 2) & 3) != (unsigned)prio)
                continue;
            /* R1 : 1 quad per baked layer (split bands AND
             * legacy GBA window — the grid shows on the latter,
             * hardware 1:1) — per-tile fallback if not cookable (toggle,
             * 512 map, OOM). */
            if (!BgCook_Render(bg, worldY0, height, width, sx, sy, ox, oy))
                drawBg(bg, height, width, sx, sy, page);
        }
        if (dispcnt & 0x1000u) {
            if (worldY0 >= 0)
                drawStagedObjs(prio, worldY0, sx, sy, page);
            else
                drawObjs(prio, height, sx, sy, page);
        }
    }
    gPortGpuStats = (sStatCells << 16) | (sStatVis & 0xFFFF);
    gPortGpuDispcnt = dispcnt;
    gPortGpuDrops = (uint32_t)sGeomDrops;
}

/* Roulette popup capture: composite the GBA center screen (the roulette's
 * framed window, 240x160) into the caller's RGBA8 texture, over the split
 * table. Two passes into one target: BG0 (the window backdrop + dark band)
 * at its own VOFS (legacy worldY0=-1, screen coords), then the reel OBJ
 * staged with worldY0 = the REAL camera so oy-worldY0 maps the neutralized-
 * camera reel (world ~300) back to screen coords. sObjCapture restricts OBJ
 * to the reel groups so table sprites never bleed in. Palette refreshes
 * inside GpuRender_DrawScene (rule #12). Returns 1 on success. */
int GpuRender_CaptureRoulette(C3D_Tex *tex, C3D_RenderTarget *tgt) {
    u16 *io = (u16 *)gIoMem;
    u16 savedDispcnt = io[0];
    int savedBackdrop = gPortSceneBackdrop;
    int savedCooked = gPortCooked;
    int realCamY = 0;

    if (!tex || !tgt)
        return 0;
    if (gCurrentPinballGame)
        realCamY = gCurrentPinballGame->cameraBaseY + gCurrentPinballGame->cameraScrollOffset;

    sObjCapture = 1;
    gPortSceneBackdrop = 0;
    gPortCooked = 0;
    C2D_TargetClear(tgt, 0);
    C2D_SceneBegin(tgt);
    io[0] = (u16)((savedDispcnt & ~0x1F00u) | (0x01u << 8)); /* BG0 only */
    GpuRender_DrawScene(-1, 160, 240, 1.0f, 1.0f, 0.0f, 0.0f, 0);
    io[0] = (u16)((savedDispcnt & ~0x1F00u) | (0x10u << 8)); /* OBJ only */
    /* Reel neutralized world Y during ROULETTE (portrait var1 =
     * rouletteSubOffset + 300 - cameraYOffset). Center the capture's 160-tall
     * window on it: worldY0 = reelY - height/2 — with the old realCamY the reel
     * groups at 267-364 fall outside [realCamY, realCamY+160) and the window is
     * empty (bare strip of table sprites, no frame/reel). */
    const int reelY0 = 300 - 80; /* reel neutralized world Y, minus half height */
    GpuRender_DrawScene(reelY0, 160, 240, 1.0f, 1.0f, 0.0f, 0.0f, 0);
    io[0] = savedDispcnt;
    gPortSceneBackdrop = savedBackdrop;
    gPortCooked = savedCooked;
    sObjCapture = 0;
    return 1;
}
