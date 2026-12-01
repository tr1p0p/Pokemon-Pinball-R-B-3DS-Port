/*
 * bg_cook_3ds.c — BG baking per band (lane R1, arch/11 §3, milestone 0.6).
 *
 * PROBLEM : the native path draws 1 8×8 quad per tile (~1700 quads/
 * band). Each quad is fractionally scaled k=240/232 ≈ 1.0345
 * with UVs at the edges without half-texel inset → visible seams between
 * quads (« grid » N3DS beta, H1) + CPU cost on the presentation side (H2).
 *
 * SOLUTION : compose each BG layer into ONE 256×256 RGBA5551 texture
 * (linear heap, Morton order like the atlas) and display it in 1 to 4
 * quads. A single quad = no internal edge = no seam possible (emerald-3ds
 * argument : 1:1 offscreen rendering then scale once per layer).
 *
 * GBA semantics reproduced identically from drawBg() (same gVram
 * inputs, same textMapOffset addressing, same flips/palette/clip) :
 * the A/B gPortCooked 0↔1 must be pixel-identical apart from seam
 * artifacts. The per-tile path remains the full fallback.
 *
 * DIRTINESS PER LINE (rowKey model from upstream/pokepinballrsEU/pc/ppu.c) :
 *   key = FNV(BGCNT + tilemap row entries + bytes of the referenced
 *   tiles + BG palette version) tagged with the row index ;
 *   only a row whose key changes is re-baked. Re-reading the content each
 *   frame covers ALL VRAM writes (routed by
 *   gba_ResolveCopyDest/RouteVram or direct) without hooking anything :
 *   the layer cannot go stale through a missed write path.
 *   Q6 guard : Spheal/Kyogre rewrite BG3 per frame → the dirty BG3
 *   rows are re-cooked every frame (accepted cost, measured via
 *   gPortCookMade/gPortCookChecked).
 *
 * SCROLL = INTEGER texel offset (GBA scroll is in whole pixels) :
 * the texture stores rows at absolute address (texel row = GBA row
 * & 255), the tiltY wobble brings window rows in/out by their key —
 * no scroll re-cooking. UV wrap is resolved by cutting into segments
 * (edge quads), without depending on the sampler's REPEAT mode.
 *
 * VIEWS : 2 split bands (board ruby/sapphire) + 1 legacy view (GBA
 * window 240×160 : intro/menus AND bonus boards — port_BoardSplit_Set(0)
 * outside ruby/sapphire, this is THE path where the grid shows on
 * hardware). The baked legacy view reads the same gIoMem registers at
 * the same time as drawBg() → strictly identical semantics, including
 * BG0 at game VOFS (the mid-frame VCountIntr only concerns STATE_GAME_MAIN
 * and the split cuts BG0 anyway). Mosaic/blend stay unhandled on
 * the native side, exactly like the per-tile path (known issue 04 §3).
 *
 * Limits (per-tile fallback, see header) : 512-wide map, canvas > 256.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "bg_cook_3ds.h"
#include "gpu_render_3ds.h" /* GpuRender_TexPal / GpuRender_BgPalVersion */
#include "config_3ds.h"     /* gPortConfig.filter — R2 step 4 */
#include "port/board_split.h"
#include "port/gba_mem.h" /* gIoMem, gVram */

#define COOK_TEXSIZE 256   /* 256 map columns × 256 rows (mod 256) */
#define COOK_BG_COUNT 4    /* BG0..BG3 */
#define COOK_VIEW_BANDS 2  /* views 0/1 : split bands (board) */
#define COOK_VIEW_LEGACY 2 /* view 2 : GBA window 240 (menus + bonus) */
#define COOK_VIEW_COUNT 3
#define COOK_ROWS 32       /* COOK_TEXSIZE/8 : key index = row & 31 */

/* Toggle + probe counters (GDB :34567). */
extern volatile int gPortView; /* presenter_3ds.c, live PORT_VIEW_* */
volatile int gPortCooked = 1;
volatile uint32_t gPortCookChecked;
volatile uint32_t gPortCookMade;
volatile uint32_t gPortCookQuads;
volatile uint32_t gPortCookDrops;

typedef struct {
    uint16_t tag;    /* GBA row index (0..63), 0xFFFF = empty */
    uint32_t hash;   /* FNV key of the row (entries + tiles + pal) */
} CookRowKey;

typedef struct {
    C3D_Tex tex;
    CookRowKey key[COOK_ROWS];
} CookLayer;

static CookLayer sLayers[COOK_VIEW_COUNT][COOK_BG_COUNT];
static int sReady;
static uint8_t sMorton[64];

/* --- addresses (pure copies of the gpu_render_3ds.c helpers) ------------ */

static uint16_t rd16(const void* base, uint32_t off) {
    return *(const uint16_t*)((const uint8_t*)base + off);
}

/* Byte offset of a text map cell — same as textMapOffset() of
 * gpu_render_3ds.c (GBA layout : screenblocks 0x400). */
static uint32_t textMapOffset(unsigned x, unsigned y, unsigned size) {
    unsigned width = (size & 1) ? 64 : 32;
    unsigned height = (size & 2) ? 64 : 32;
    x &= width - 1;
    y &= height - 1;
    return (((y / 32) * (width / 32) + x / 32) * 1024
            + (y & 31) * 32 + (x & 31)) * 2;
}

/* Map entry address for column `col` — same as the fetch in
 * drawBg() (32-column block, 2048-byte offset beyond). */
static uint32_t mapEntryOff(unsigned rowBase, unsigned col) {
    return rowBase + (col & 31) * 2u + (col >> 5) * 2048u;
}

/* --- FNV-1a key of a map row ------------------------------------------- */

#define FNV_INIT 2166136261u
#define FNV_PRIME 16777619u

static uint32_t fnvWord(uint32_t h, uint32_t w) {
    return (h ^ w) * FNV_PRIME;
}

static uint32_t rowHash(int bg, unsigned r, uint16_t control, uint32_t palVer) {
    unsigned size = control >> 14;
    unsigned mapCols = (size & 1) ? 64u : 32u; /* the game = 256 wide */
    unsigned map = ((control >> 8) & 31u) * 0x800u;
    unsigned chars = ((control >> 2) & 3u) * 0x4000u;
    int c256 = control & 128;
    unsigned bytes = c256 ? 64u : 32u;
    unsigned rowBase = map + textMapOffset(0, r, size);
    uint32_t h = FNV_INIT;
    unsigned c;

    /* BGCNT (charbase/screenbase/size/c256) + BG palette version :
     * a layout or palette change re-bakes the row. */
    h = fnvWord(h, control);
    h = fnvWord(h, palVer);
    for (c = 0; c < mapCols; c++) {
        unsigned entry = rd16(gVram, mapEntryOff(rowBase, c));
        unsigned addr = chars + (entry & 1023u) * bytes;
        h = fnvWord(h, entry);
        if (addr + bytes <= 0x10000u) {
            /* Bytes of the referenced tile : the game's art writes
             * (lights, anims, ring) change the row even if the map
             * is stable. Aligned 32/64-byte reads (chars 0x4000, index*32). */
            const uint32_t* w = (const uint32_t*)(gVram + addr);
            unsigned n = bytes / 4u, i;
            for (i = 0; i < n; i++) h = fnvWord(h, w[i]);
        }
    }
    return h;
}

/* --- baking one row (8 texel lines × 256 columns) ----------------------- */

static void cookRow(CookLayer* ly, int bg, unsigned r, uint16_t control) {
    unsigned size = control >> 14;
    unsigned map = ((control >> 8) & 31u) * 0x800u;
    unsigned chars = ((control >> 2) & 3u) * 0x4000u;
    int c256 = control & 128;
    unsigned bytes = c256 ? 64u : 32u;
    unsigned rowBase = map + textMapOffset(0, r, size);
    const uint16_t* pal = GpuRender_TexPal();
    uint16_t* tex = (uint16_t*)ly->tex.data;
    unsigned bx, k, px;

    (void)bg;
    /* 32 8×8 blocks per row : direct GBA decode (4/8 bpp, flips,
     * palette) — index 0 pixel = transparent (0 = alpha 0 in
     * RGBA5551, like the atlas). */
    for (bx = 0; bx < 32; bx++) {
        unsigned entry = rd16(gVram, mapEntryOff(rowBase, bx));
        unsigned addr = chars + (entry & 1023u) * bytes;
        int inRange = addr + bytes <= 0x10000u;
        unsigned base = c256 ? 0u : (entry >> 12) * 16u;
        int hf = (entry & 1024) != 0, vf = (entry & 2048) != 0;

        for (k = 0; k < 8; k++) {
            unsigned t = (r * 8u + k) & (COOK_TEXSIZE - 1u);
            unsigned py = vf ? 7u - k : k;
            unsigned by = t >> 3, ty = t & 7u;
            uint16_t* blk = tex + (by * (COOK_TEXSIZE / 8) + bx) * 64u;
            for (px = 0; px < 8; px++) {
                unsigned tx = hf ? 7u - px : px;
                unsigned idx = 0;
                if (inRange) {
                    if (c256)
                        idx = gVram[addr + py * 8u + tx];
                    else
                        idx = (gVram[addr + py * 4u + (tx >> 1)]
                               >> ((tx & 1u) * 4u)) & 15u;
                }
                blk[sMorton[ty * 8u + px]] = idx ? pal[base + idx] : 0;
            }
        }
    }
}

/* --- preparation : only re-cooks rows whose key changes --------------- */

static void cookPrepare(int bg, int view, int height) {
    CookLayer* ly = &sLayers[view][bg];
    uint16_t control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    unsigned size = control >> 14;
    unsigned mapRows = (size & 2) ? 64u : 32u;
    int scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;
    unsigned nLines = (unsigned)height + ((gPortView == 1) ? 0u : 8u); /* +8 (non-1:1 only) : anti-gap margin under
                                             * the k = 240/232 scale */
    uint32_t palVer = GpuRender_BgPalVersion();
    unsigned prev = 0xFFFFFFFFu;
    unsigned i;

    for (i = 0; i < nLines; i++) {
        unsigned line = (unsigned)(scrollY + (int)i) & 511u;
        unsigned r = (line >> 3) % mapRows;
        CookRowKey* k;
        uint32_t h;
        if (r == prev) continue;   /* same row : one key per row */
        prev = r;
        k = &ly->key[r & (COOK_ROWS - 1u)];
        gPortCookChecked++;
        h = rowHash(bg, r, control, palVer);
        /* Window < 32 rows : two rows with the same index differ by
         * 32 — the row tag detects the arrival of another row. */
        if (k->tag == (uint16_t)r && k->hash == h) continue;
        cookRow(ly, bg, r, control);
        k->tag = (uint16_t)r;
        k->hash = h;
        gPortCookMade++;
    }
}

/* --- drawing : UV windows cut into segments (wrap without REPEAT) ------ */

int BgCook_Render(int bg, int worldY0, int height, int width,
                  float sx, float sy, float ox, float oy) {
    CookLayer* ly;
    uint16_t control;
    int scrollX, scrollY, view;
    int H, t0, u0, nys, nxs, yi, xi;

    if (!gPortCooked || !sReady) return 0;
    if (bg < 0 || bg >= COOK_BG_COUNT) return 0;
    if (width <= 0 || width > COOK_TEXSIZE) return 0;
    control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    if (control & 0x4000u) return 0;           /* 512-wide map */

    /* View : split bands (0/1) or legacy GBA window (2). */
    if (worldY0 < 0)
        view = COOK_VIEW_LEGACY;
    else
        view = (worldY0 == 0) ? BOARD_BAND_TOP : BOARD_BAND_BOTTOM;
    ly = &sLayers[view][bg];
    cookPrepare(bg, view, height);

    /* R2 step 4 — sampling filter PER TEXTURE (baked layers
     * only ; the font/sprite atlas stays NEAREST elsewhere,
     * text must stay sharp. NEAREST = default = unchanged rendering. The
     * LCD grid (filter 2) is a presenter-side overlay. */
    {
        GPU_TEXTURE_FILTER_PARAM f =
            (gPortConfig.filter != 0) ? GPU_LINEAR : GPU_NEAREST;
        C3D_TexSetFilter(&ly->tex, f, f);
    }

    scrollX = rd16(gIoMem, 0x10 + (unsigned)bg * 4) & 511;
    scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;

    H = height + ((gPortView == 1) ? 0 : 8); /* no overdraw at 1:1 */
    t0 = scrollY & (COOK_TEXSIZE - 1);  /* first texel row of the window */
    u0 = scrollX & (COOK_TEXSIZE - 1);  /* first texel column (256 map) */

    /* Y : [t0, min(t0+H,256)) on screen [0, rowsA) ; if wrap, [0, t0+H-256)
     * on screen [rowsA, H). X : [u0, min(u0+W,256)) on [0, colsA) ; if
     * wrap, [0, u0+W-256) on [colsA, W). Adjacent edges are computed by
     * the same floating expression = exactly joined seam. */
    nys = (t0 + H <= COOK_TEXSIZE) ? 1 : 2;
    nxs = (u0 + width <= COOK_TEXSIZE) ? 1 : 2;

    for (yi = 0; yi < nys; yi++) {
        int ya, yb, ey;
        if (yi == 0) {
            ya = t0;
            yb = (nys == 1) ? t0 + H : COOK_TEXSIZE;
            ey = 0;
        } else {
            ya = 0;
            yb = t0 + H - COOK_TEXSIZE;
            ey = COOK_TEXSIZE - t0;
        }
        for (xi = 0; xi < nxs; xi++) {
            int xa, xb, ex;
            Tex3DS_SubTexture sub;
            C2D_Image img;
            if (xi == 0) {
                xa = u0;
                xb = (nxs == 1) ? u0 + width : COOK_TEXSIZE;
                ex = 0;
            } else {
                xa = 0;
                xb = u0 + width - COOK_TEXSIZE;
                ex = COOK_TEXSIZE - u0;
            }
            /* Subtex oriented normally (top > bottom, like the atlas) :
             * texel row = (1 - v) * 256. */
            sub = (Tex3DS_SubTexture){
                (u16)(xb - xa), (u16)(yb - ya),
                (float)xa / (float)COOK_TEXSIZE,
                1.0f - (float)ya / (float)COOK_TEXSIZE,
                (float)xb / (float)COOK_TEXSIZE,
                1.0f - (float)yb / (float)COOK_TEXSIZE,
            };
            img.tex = &ly->tex;
            img.subtex = &sub;
            gPortCookQuads++;
            if (!C2D_DrawImageAt(img, ox + (float)ex * sx,
                                 oy + (float)ey * sy, 0.5f, NULL, sx, sy))
                gPortCookDrops++;
        }
    }
    return 1;
}

/* --- life cycle --------------------------------------------------------- */

bool BgCook_Init(void) {
    unsigned v, bg, i;
    for (i = 0; i < 64; i++) {
        unsigned x = i & 7, y = i / 8;
        sMorton[i] = (uint8_t)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
                               | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
    }
    for (v = 0; v < COOK_VIEW_COUNT; v++) {
        for (bg = 0; bg < COOK_BG_COUNT; bg++) {
            CookLayer* ly = &sLayers[v][bg];
            if (!C3D_TexInit(&ly->tex, COOK_TEXSIZE, COOK_TEXSIZE,
                             GPU_RGBA5551)) {
                printf("BG_COOK: TexInit KO (view %u bg %u) — per-tile fallback\n",
                       v, bg);
                fflush(stdout);
                BgCook_Exit();
                return false;
            }
            C3D_TexSetFilter(&ly->tex, GPU_NEAREST, GPU_NEAREST);
            C3D_TexSetWrap(&ly->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            memset(ly->key, 0xFF, sizeof(ly->key)); /* tag 0xFFFF = empty */
        }
    }
    sReady = 1;
    return true;
}

void BgCook_Exit(void) {
    unsigned v, bg;
    for (v = 0; v < COOK_VIEW_COUNT; v++) {
        for (bg = 0; bg < COOK_BG_COUNT; bg++) {
            CookLayer* ly = &sLayers[v][bg];
            if (ly->tex.data) {
                C3D_TexDelete(&ly->tex);
                memset(&ly->tex, 0, sizeof(ly->tex));
            }
        }
    }
    sReady = 0;
}