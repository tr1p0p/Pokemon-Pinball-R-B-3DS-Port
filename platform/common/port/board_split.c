/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A4 — splitting the board into 2 bands (see docs/a4_vram_budget.md).
 *
 * The game runs unchanged (GBA camera active; culling replaced by
 * "everything in the field visible" via patches.json). This module rebuilds,
 * pass by pass, what the PPU must display:
 *
 *   port_BoardSplit_Fill(band)       deduplicated tile pools (BG3+BG1)
 *                                    + maps re-encoded to linear
 *                                    indices -> gVram, then merge of the
 *                                    shadow (light) writes;
 *   port_BoardSplit_RestageOam(band) gOamBuffer (world) -> compacted gOamMem
 *                                    with Y local to the band;
 *
 * Sources (evidence: docs/a4_vram_budget.md, a4_budget_vram.py):
 *   - static art: gBoardBGTileBuffer (lines 0..31) / ...Alt (32..63),
 *     1 line = 1024 B = 32 tiles; BG1: lines 22..31 (gVram 0xD800);
 *   - cell art (d,c) = line_ram[d][c]; map entry flips
 *     preserved (compensating flip after canonicalization);
 *   - measured budget: 25,120 B (top band) / 17,376 B (bottom band)
 *     for 32,768 B of char blocks 2-3 — wide margin.
 *
 * PITFALLS:
 *   - map/art originals read BEFORE overwriting (snapshots): the game only
 *     rewrites these zones when loading the field, which arms the dirty;
 *   - write gVram LIVE (never via gba_MemCopy): the adapter
 *     would set the dirty again on our own writes;
 *   - affine matrices: renumbered into free slots after
 *     packing (otherwise a packed sprite overwrites the matrix);
 *   - ring streaming %22 neutralized (patch UpdateScrollingBackgroundTiles)
 *     and dynamic writes routed to the shadow (gba_mem.c).
 */
#include "board_split.h"

#include <string.h>

#include "global.h"
#include "types.h"
#include "main.h" /* gMain, gOamBuffer (512 slots, patch A4) */
#include "gba_mem.h"

/* As in all_board_process0_sprite_init.c: local declaration,
 * not in a header. */
extern const struct SpriteSetTableEntry gFieldSpriteSets[];

/* Game RAM symbols (EWRAM, [32 * 0x400] bytes). */
extern u8 gBoardBGTileBuffer[32 * 0x400];
extern u8 gBoardBGTileBufferAlt[32 * 0x400];

#define BOARD_ROWS 56
#define MAP_U16 2048            /* 32 cols x 64 rows */
#define LINE_BYTES 1024

/* gVram regions (offsets from 0x06000000). */
#define VRAM_BG3_MAP 0x0000u    /* screenbase 0 */
#define VRAM_BG0_MAP 0x2000u    /* screenbase 4 (HUD — outside dirty) */
#define VRAM_BG1_MAP 0x3000u    /* screenbase 6 */
#define VRAM_POOL 0x8000u       /* char blocks 2-3: pools per pass */
#define VRAM_BG1_SRC 0xD800u    /* BG1 tiles lines 22..31 (source) */

/* 1023 = useful ceiling: the map entry carries the idx on 10 bits and 1023
 * slots ALWAYS leave at least 1 bucket free in sHt[1024] (100 %
 * load = infinite probing). Measured 785 max + shadow slots. */
#define POOL_MAX_TILES 1023
#define OAM_SLOTS 128

/* Shadow key: patched BG_ADDR_FOR_BOARD_WRAP = 0x06020000 + d*1024 + x*32
 * (d = map row = y_Board + 1). Routed here by gba_mem.c. */
#define SHADOW_KEY_BASE 0x06020000u
#define SHADOW_BYTES (BOARD_ROWS * LINE_BYTES)   /* 56 KB */

/* --- state -------------------------------------------------------------- */

static int sActive;
static unsigned sPoolsDirty = 3;       /* bit per band */
static int sOrigValid;                 /* snapshots: 0=capture, -1=verify, 1=ok */

static u8 sPage[BOARD_BAND_COUNT][POOL_MAX_TILES * 32];
static u16 sPoolCount[BOARD_BAND_COUNT];
static u16 sHt[BOARD_BAND_COUNT][1024];
static u16 sOrig3[MAP_U16], sOrig1[MAP_U16];
static u16 sMap3[BOARD_BAND_COUNT][MAP_U16];
static u16 sMap1[BOARD_BAND_COUNT][MAP_U16];
static u8 sBg1Src[10 * LINE_BYTES];
static u8 sShadow[SHADOW_BYTES];
static int sCurBand;             /* band being built (Reencode) */
static int sLastFillBand = -1;   /* last band filled (gVram check) */
static u64 sBg1ArtDirty[5];      /* bits 0..319: modified BG1 art tiles */
static int ZoneMapsPristine(int zone); /* re-capture guard (defined below) */

/* BG1 sources in ROM (linked into the ELF, cf. data/board_data/*.inc). */
extern const u8 gRubyBoardBG1Tiles[];
extern const u8 gSapphireBoardBG1Tiles[];

/* Per-OAM-entry anchors (see board_split.h) — written by the game's draw
 * loops, read by buildObjWindow (native) and RestageOam (PPU). */
int16_t gPortEntryBaseX[512];
int16_t gPortEntryBaseY[512];

void port_ClearEntryAnchors(void) {
    memset(gPortEntryBaseX, 0x7F, sizeof(gPortEntryBaseX));
    memset(gPortEntryBaseY, 0x7F, sizeof(gPortEntryBaseY));
}

/* Diagnostics read via GDB (perf_probe): OAM packed per band, rebuilds. */
volatile unsigned gPortOamBandCount[BOARD_BAND_COUNT];
volatile unsigned gPortSplitRebuilds;
/* Safety nets (session 2026-10-29): pool saturated (cells degraded to tile
 * zero) + re-capture attempts from our own encoded maps
 * (root of the "BG noise" — refused by ZoneMapsPristine). */
volatile unsigned gPortSplitPoolOom;
volatile unsigned gPortSplitRecaptures;
volatile unsigned gPortSplitPoolCount[BOARD_BAND_COUNT];

/* --- control API -------------------------------------------------------- */

void port_BoardSplit_Set(int active) {
    if (active && !sActive) {
        sPoolsDirty = 3;
        sOrigValid = -1;               /* verify gVram on next build */
        /* Shadow never purged between two boards: cells from the previous
         * board survived in the merge (= fake '8 px shift' near
         * the cave). Field loading = full rewrite of the dynamic
         * layers by the game, like the GBA VRAM reload. */
        memset(sShadow, 0, sizeof(sShadow));
    }
    if (!active) {
        sOrigValid = -1;               /* inactive: re-check on re-activation */
    }
    sActive = active;
}

int port_BoardSplit_Active(void) {
    /* The split only makes sense on a board screen: the game state is
     * authoritative. Menu screens (intro/title/scores) that follow a board
     * never go through SetupDisplayRegistersForField — without this gate, the
     * split stayed active, their VRAM writes (BG2 high score tilemap
     * @0x0000) were routed into the store and the screen showed
     * garbage as soon as it appeared (post-game corruption). */
    return sActive && (gMain.mainState == STATE_GAME_MAIN
                       || gMain.mainState == STATE_GAME_IDLE);
}

/* Markers: NEVER re-capture here (paid bug — the re-capture read
 * the already-encoded pool = "flickering layer"). Single capture on the
 * first build; the game's post-capture writes go into the
 * store via port_BoardSplit_RouteVram (gba_mem.c). */
void port_BoardSplit_MarkPoolsDirty(void) { sPoolsDirty = 3; }
void port_BoardSplit_MarkArtDirty(void) { sPoolsDirty = 3; }

void port_BoardSplit_NoteShadowWrite(uint32_t key) {
    (void)key;   /* the shadow merge replays on every fill (no gate) */
}

int port_BoardSplit_IsShadowKey(uint32_t addr) {
    return addr >= SHADOW_KEY_BASE && addr < SHADOW_KEY_BASE + SHADOW_BYTES;
}

uint8_t* port_BoardSplit_ShadowPtr(uint32_t key) {
    return &sShadow[key - SHADOW_KEY_BASE];
}

/* Routes game writes/reads to the RAM store (post-capture):
 * BG3 map zone (0x0000..0x1000), BG1 map (0x3000..0x4000), BG1 art
 * (0xD800..0x10000). The BG3 ring (0x8000..0xD800) is never read by
 * BuildBand -> neither routed nor dirty. NULL = normal gVram path. */
#ifndef GBA_VRAM_START
#define GBA_VRAM_START 0x06000000u   /* local mirror (gba_mem.c does not export it) */
#endif
uint8_t* port_BoardSplit_RouteVram(uint32_t addr) {
    if (!port_BoardSplit_Active() || sOrigValid <= 0) return NULL;
    if (addr >= GBA_VRAM_START && addr < GBA_VRAM_START + 0x1000u) {
        return (uint8_t*)sOrig3 + (addr - GBA_VRAM_START);
    }
    if (addr >= GBA_VRAM_START + 0x3000u && addr < GBA_VRAM_START + 0x4000u) {
        return (uint8_t*)sOrig1 + (addr - GBA_VRAM_START - 0x3000u);
    }
    if (addr >= GBA_VRAM_START + 0xD800u && addr < GBA_VRAM_START + 0x10000u) {
        return sBg1Src + (addr - GBA_VRAM_START - 0xD800u);
    }
    return NULL;
}

/* WRITE marking (called by gba_mem.c on the Dest side ONLY — a
 * read must never arm a rebuild: paid 10 FPS bug). Precision
 * per map row -> per band (a full rebuild = ~50 ms). */
void port_BoardSplit_MarkWriteAt(uint32_t addr) {
    uint32_t off;
    if (addr < GBA_VRAM_START) { sPoolsDirty = 3; return; }
    off = addr - GBA_VRAM_START;
    if (off < 0x1000u || (off >= 0x3000u && off < 0x4000u)) {
        uint32_t base = (off < 0x1000u) ? off : off - 0x3000u;
        uint32_t row = base >> 6;              /* 64 B per map row */
        sPoolsDirty |= 1u << ((row < (BOARD_SPLIT_Y / 8)) ? 0 : 1);
    } else if (off >= 0xD800u && off < 0x10000u) {
        /* BG1 art: the anims (slingshot/progress) do a DmaCopy16
         * every frame — TARGETED handling (ApplyBg1Art), definitely not a
         * full rebuild (measurement: 6490 rebuilds = 10 FPS). Window of
         * 10 tiles (≥ 0x200) to cover copies of 0x20..0xC0. */
        uint32_t t = (off - 0xD800u) >> 5;
        int k;
        for (k = 0; k < 10 && t + (uint32_t)k < 320u; k++) {
            uint32_t u = t + (uint32_t)k;
            sBg1ArtDirty[u >> 6] |= (u64)1 << (u & 63u);
        }
    }
}

/* --- tile canonicalization (group {t, h, v, hv}) ------------------------ */

/* REAL GBA flips: the renderer applies the pixel mirror (pix0 = LOW
 * nibble of byte 0). PAID BUG (2026-10-29): the "nibble only"
 * (flipH) and "reverses the first 16 bytes" (flipV) versions formed a
 * self-consistent canonicalization group BUT it was not the GBA
 * group → pool + entries consistent with each other, wrong on screen
 * (55% of cells = "massive BG noise" on PPU and native). */
static void flipH(u8* t) {
    for (int r = 0; r < 8; r++) {
        u8* p = t + r * 4;
        u8 a = p[0], b = p[1], c = p[2], d = p[3];
        p[0] = (u8)((d << 4) | (d >> 4));
        p[1] = (u8)((c << 4) | (c >> 4));
        p[2] = (u8)((b << 4) | (b >> 4));
        p[3] = (u8)((a << 4) | (a >> 4));
    }
}

static void flipV(u8* t) {
    for (int r = 0; r < 4; r++) {
        u8* p = t + r * 4, * q = t + (7 - r) * 4;
        u8 tmp;
        for (int k = 0; k < 4; k++) {
            tmp = p[k]; p[k] = q[k]; q[k] = tmp;
        }
    }
}

static void canonOf(const u8* t, u8* out) {
    u8 v[3][32];
    int best = 0;
    memcpy(out, t, 32);
    memcpy(v[0], t, 32); flipH(v[0]);
    memcpy(v[1], t, 32); flipV(v[1]);
    memcpy(v[2], t, 32); flipH(v[2]); flipV(v[2]);
    if (memcmp(v[0], out, 32) < 0) { memcpy(out, v[0], 32); best = 1; }
    if (memcmp(v[1], out, 32) < 0) { memcpy(out, v[1], 32); best = 2; }
    if (memcmp(v[2], out, 32) < 0) { memcpy(out, v[2], 32); best = 3; }
    (void)best;
}

/* Flips (h,v) such that apply_f(rep) == t. */
static void flipsToGet(const u8* rep, const u8* t, int* h, int* v) {
    u8 w[32];
    *h = 0; *v = 0;
    memcpy(w, rep, 32); if (memcmp(w, t, 32) == 0) return;
    *h = 1; *v = 0; memcpy(w, rep, 32); flipH(w); if (memcmp(w, t, 32) == 0) return;
    *h = 0; *v = 1; memcpy(w, rep, 32); flipV(w); if (memcmp(w, t, 32) == 0) return;
    *h = 1; *v = 1; memcpy(w, rep, 32); flipH(w); flipV(w);
}

/* --- pool (linear-probe hashing) --------------------------------------- */

/* 0xFFFF = OOM. NEVER 0: slot 0 is the reserved transparent tile
 * (BuildBand) — landing back there displayed tile 0 in a loop ("stray 8×8
 * tiles in regions"). Saturation is tested BEFORE probing:
 * otherwise, at 100% load, the loop never finds an empty bucket again. */
static u16 PoolFindOrAdd(int band, const u8* tile) {
    u16 h = 0;
    for (int i = 0; i < 32; i++) h = (u16)(h * 3 + tile[i]);
    h &= 1023;
    if (sPoolCount[band] >= POOL_MAX_TILES) {
        for (;;) {
            u16 e = sHt[band][h];
            if (e == 0) return 0xFFFF;
            if (memcmp(&sPage[band][(e - 1) * 32], tile, 32) == 0) return (u16)(e - 1);
            h = (u16)((h + 1) & 1023);
        }
    }
    for (;;) {
        u16 e = sHt[band][h];
        if (e == 0) break;
        if (memcmp(&sPage[band][(e - 1) * 32], tile, 32) == 0) return (u16)(e - 1);
        h = (u16)((h + 1) & 1023);
    }
    {
        u16 slot = sPoolCount[band];
        memcpy(&sPage[band][slot * 32], tile, 32);
        sPoolCount[band] = (u16)(slot + 1);
        sHt[band][h] = (u16)(slot + 1);
        return slot;
    }
}

/* Re-encodes an entry (idx+flips+pal): source art already pixel-final. */
static u16 Reencode(u16 entry, const u8* art, u8* work) {
    u8 rep[32];
    int h, v;
    memcpy(work, art, 32);
    if (entry & (1u << 10)) flipH(work);
    if (entry & (1u << 11)) flipV(work);
    canonOf(work, rep);
    {
        u16 slot = PoolFindOrAdd(sCurBand, rep);
        if (slot == 0xFFFF) {
            gPortSplitPoolOom++;
            slot = 0;           /* cell -> tile zero: invisible, never garbage */
        }
        flipsToGet(rep, work, &h, &v);
        return (u16)((entry & 0xF000u) | slot | ((u16)h << 10) | ((u16)v << 11));
    }
}

/* --- per-band build ----------------------------------------------------- */

/* gVram is a HYBRID: lines 0..28 of BG3/BG1 = last write of
 * band 0, lines 29..63 = band 1 (each copies its own range). A
 * full-map compare gave a false mismatch -> pool re-capture ->
 * terrain with mixed tiles (paid bug). */
static int StoreMatchesGvram(void) {
    const size_t sp = (size_t)(BOARD_SPLIT_Y / 8) * 64u;   /* 29 rows */
    const size_t total = (size_t)MAP_U16 * 2u;
    if (memcmp(&gVram[VRAM_BG3_MAP], sMap3[0], sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG3_MAP] + sp, ((const u8*)sMap3[1]) + sp,
               total - sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG1_MAP], sMap1[0], sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG1_MAP] + sp, ((const u8*)sMap1[1]) + sp,
               total - sp) != 0) return 0;
    return 1;
}

/* TARGETED re-encode of the BG1 cells pointing at modified
 * art tiles (anim written live into sBg1Src by the route): a few
 * cells, not the 1792 of a rebuild.
 * INVERSION (perf 2026-10-29): the original loop was
 * O(dirty tiles × cells) per fill — since the indicator gates were
 * opened (~150 art DMA/frame instead of ~7) it cost
 * ~25 ms/frame (FPS 30 → 20). Equivalent O(cells): each cell has
 * at most one t (idx-704), the result is identical. */
static void ApplyBg1Art(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    u8 work[32];
    u16 d, c;
    sCurBand = band;
    for (d = lo; d < hi; d++) {
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig1[d * 32 + c];
            u16 idx = entry & 0x3FF;
            u16 t;
            if (idx < 704) continue;
            t = (u16)(idx - 704);
            if (t >= 320) continue;
            if (!(sBg1ArtDirty[t >> 6] & ((u64)1 << (t & 63)))) continue;
            sMap1[band][d * 32 + c] =
                Reencode(entry, &sBg1Src[t * 32], work);
        }
    }
}

static void BuildBand(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    u8 work[32];
    u16 d, c;

    if (sOrigValid < 0) {
        /* Inactive since the last fill: gVram may carry a new
         * terrain load — OR the store stayed fresh thanks to the route
         * (writes go to the store, gVram does not move). Comparison
         * by RANGES (cf. StoreMatchesGvram). */
        if (sLastFillBand >= 0 && StoreMatchesGvram()) {
            sOrigValid = 1;
        } else {
            sOrigValid = 0;
        }
    }
    if (!sOrigValid) {
        /* Re-capture PER ZONE, protected by the invariant: the old code
         * re-captured both zones as soon as ONE DIFFERED — the other
         * picked up gVram = our encoded maps → sOrig poisoned → BG
         * noise in regions. If a zone is not pristine, we keep the
         * store (it holds the real game writes routed here). */
        if (ZoneMapsPristine(0)) {
            memcpy(sOrig3, &gVram[VRAM_BG3_MAP], MAP_U16 * 2);
        } else {
            gPortSplitRecaptures++;
        }
        if (ZoneMapsPristine(1)) {
            memcpy(sOrig1, &gVram[VRAM_BG1_MAP], MAP_U16 * 2);
        } else {
            gPortSplitRecaptures++;
        }
        sOrigValid = 1;
    }
    {   /* BG1: capture from THE ROM, never gVram — from the first fill on,
         * the pool covers 0xD800 (gVram re-capture = corrupted top rails
         * = "glitched frame edge"). */
        static int sBg1Field = -1;
        int f = gMain.selectedField;
        if (f != sBg1Field) {
            const u8* src = NULL;
            if (f == FIELD_RUBY)
                src = (const u8*)gRubyBoardBG1Tiles + 704 * 32;
            else if (f == FIELD_SAPPHIRE)
                src = (const u8*)gSapphireBoardBG1Tiles + 704 * 32;
            if (src != NULL) {
                memcpy(sBg1Src, src, sizeof(sBg1Src));
                sBg1Field = f;
            }
        }
    }

    sPoolCount[band] = 0;
    memset(sHt[band], 0, sizeof(sHt[band]));
    memset(sPage[band], 0, sizeof(sPage[band]));
    /* Reserved slot 0 = zero tile (transparent): OOM safety net, hash of a
     * null tile = 0 → sHt[0] = slot+1 = 1. */
    sPoolCount[band] = 1;
    sHt[band][0] = 1;

    sCurBand = band;

    /* BG3 (playfield): art = line_ram[d][c], flips = entry. */
    for (d = lo; d < hi; d++) {
        const u8* line = (d < 32) ? &gBoardBGTileBuffer[d * LINE_BYTES]
                                  : &gBoardBGTileBufferAlt[(d - 32) * LINE_BYTES];
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig3[d * 32 + c];
            sMap3[band][d * 32 + c] = Reencode(entry, &line[c * 32], work);
        }
    }
    /* Rows outside the band: keep the original (never read). */
    for (d = 0; d < BOARD_ROWS; d++) {
        if (d >= lo && d < hi) continue;
        sMap3[band][d * 32 + 0] = sOrig3[d * 32 + 0];
        for (c = 1; c < 32; c++) {
            sMap3[band][d * 32 + c] = sOrig3[d * 32 + c];
        }
    }

    /* BG1 (barriers/rails): art = snapshot lines 22..31, by idx. */
    for (d = lo; d < hi; d++) {
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig1[d * 32 + c];
            u16 idx = entry & 0x3FF;
            if (idx < 704) {                 /* empty cell: keep */
                sMap1[band][d * 32 + c] = entry;
                continue;
            }
            sMap1[band][d * 32 + c] =
                Reencode(entry, &sBg1Src[(idx - 704) * 32], work);
        }
    }
    for (d = 0; d < BOARD_ROWS; d++) {
        if (d >= lo && d < hi) continue;
        for (c = 0; c < 32; c++) sMap1[band][d * 32 + c] = sOrig1[d * 32 + c];
    }
}

/* --- gVram fill per pass ------------------------------------------------ */

/* Does gVram hold THE GAME's tilemaps (and not our encoded maps)?
 * Invariants measured on ruby AND sapphire (data/board_data + binaries
 * graphics/stage/<field>/{bg3,bg1}_tilemap.bin):
 *   BG3: idx == ((d+10)%22)*32 + c on the 56 board rows, 0 beyond;
 *   BG1: idx >= 704 everywhere (704 = transparent zero tile).
 * A "pool slot" entry (= our own write) would fail the
 * invariant: re-capturing from there = sOrig = encoded pool → art
 * de-indexed in regions = the "BG noise". Refused: we keep the store. */
static int ZoneMapsPristine(int zone) {
    const u16* map = (const u16*)&gVram[zone ? VRAM_BG1_MAP : VRAM_BG3_MAP];
    int d, c;
    for (d = 0; d < 64; d++) {
        for (c = 0; c < 32; c++) {
            u16 idx = map[d * 32 + c] & 0x3FFu;
            if (zone) {
                if (idx < 704) return 0;
            } else {
                u16 expect = (d < BOARD_ROWS) ? (u16)(((d + 10) % 22) * 32 + c) : 0;
                if (idx != expect) return 0;
            }
        }
    }
    return 1;
}

void port_BoardSplit_Fill(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    const size_t mapOff = (size_t)lo * 64u;
    const size_t mapEnd = (band == BOARD_BAND_TOP)
        ? (size_t)hi * 64u : (size_t)MAP_U16 * 2u;
    int row;

    /* BG1 anims (slingshot/progress) written every frame -> targeted. */
    ApplyBg1Art(band);

    if (sPoolsDirty & (1u << band)) {
        BuildBand(band);
        sPoolsDirty &= ~(1u << band);
        gPortSplitRebuilds++;
    }

    /* Pool + map range ALWAYS copied: the VRAM pool is shared
     * between bands (different layouts); the map copy is limited to the
     * lines of this band (a full map overwrote the other band). */
    memcpy(&gVram[VRAM_POOL], sPage[band], (size_t)sPoolCount[band] * 32);
    memcpy(&gVram[VRAM_BG3_MAP] + mapOff, ((const u8*)sMap3[band]) + mapOff,
           mapEnd - mapOff);
    memcpy(&gVram[VRAM_BG1_MAP] + mapOff, ((const u8*)sMap1[band]) + mapOff,
           mapEnd - mapOff);
    sLastFillBand = band;

    /* Merge of shadow writes (lights/traps): cell -> pool slot,
     * over ALL non-empty cells on every fill — it must replay
     * after every rebuild (the memcpy above overwrites the already
     * merged cells), hence no bit gate here. */
    for (row = lo; row < hi; row++) {
        u16 c;
        for (c = 0; c < 32; c++) {
            const u8* cell = &sShadow[row * LINE_BYTES + c * 32];
            int nz = 0;
            int i;
            for (i = 0; i < 32; i++) { if (cell[i]) { nz = 1; break; } }
            if (!nz) continue;
            {
                u16 slot = PoolFindOrAdd(band, cell);
                u16* mapE = &((u16*)&gVram[VRAM_BG3_MAP])[row * 32 + c];
                if (slot == 0xFFFF) {
                    /* Saturation: leave the terrain cell (never
                     * rewrite slot 0 = the OOM safety net). */
                    gPortSplitPoolOom++;
                    continue;
                }
                memcpy(&gVram[VRAM_POOL + slot * 32], cell, 32);
                *mapE = (u16)((*mapE & 0xF000u) | slot);
                /* Mirror in sMap3: the inactivity check compares gVram
                 * against the last writes — without this, a shadow merge =
                 * false mismatch = pool re-capture. */
                sMap3[band][row * 32 + c] = *mapE;
            }
        }
    }
    gPortSplitPoolCount[band] = sPoolCount[band];

    /* Both bands applied the bits (fill = band 0 then 1). */
    if (band != BOARD_BAND_TOP) {
        int b;
        for (b = 0; b < 5; b++) sBg1ArtDirty[b] = 0;
    }
}

/* --- world OAM -> per-band local OAM ----------------------------------
 *
 * gOamBuffer holds the entries loaded by LoadSpriteSets (up to
 * ~364 with culling removed) in world Y (baseY = world; camera
 * neutralized to 0 on the fields, A4 patches). Each pass repacks its
 * entries into gOamMem (128 slots) with
 * y_local = yOffset + baseY − band origin. Entries outside the
 * band are simply absent (mode 2 pre-fill = disabled).
 *
 * Affine matrices: the matrix field (attr1 bits 9..13) indexes 32 B in
 * the entry pool — the matrices are copied into the RESERVED
 * area, entries 96..127 (8 matrices), and the field is renumbered.
 */

/* --- Drain: the ball leaves the table (model jvppbport DrainFall) -----
 *
 * The game parks the ball at the drain (ballDrainY = 448) for ~80 frames
 * before the end of a game. On GBA, the camera hid that area; here the
 * ball would stay frozen at the bottom edge of the screen. As in jvppbport
 * (staticview.c DrainFall): accelerated fall added to the display Y —
 * the ball exits through the bottom of the band (clip) during the delay.
 * Reset as soon as the ball comes back up or on ball saver.
 * Advances 1×/game frame: callable from both renderers, N times per frame. */
int port_BoardSplit_DrainFall(void) {
    static int fall, speed;   /* 1/16 px */
    static uint32_t sFrame = 0xFFFFFFFFu;
    int y = gCurrentPinballGame->ballStates[0].positionQ0.y;

    if (sFrame != gMain.systemFrameCount) {
        sFrame = gMain.systemFrameCount;
        if (y < gBoardConfig.fieldLayout.ballDrainY
            || (gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER)) {
            fall = 0;
            speed = 48;        /* DRAIN_START_SPEED : 1/16 px/frame */
        } else if (fall < BOARD_HEIGHT * 16) {
            fall += speed;
            speed += 4;        /* DRAIN_GRAVITY : 1/16 px/frame² */
        }
    }
    return fall / 16;
}

/* Value congruent to `value` (mod `period`) closest to `near`
 * (jvppbport staticview.c Nearest) — the naive signed reconstruction
 * breaks on piece offsets outside their u8 page (cave with
 * negative offsets, unaligned bases). */
static int NearestMod(int value, int near, int period) {
    int diff = (value - near) % period;

    if (diff < -period / 2)
        diff += period;
    else if (diff >= period / 2)
        diff -= period;
    return near + diff;
}

void port_BoardSplit_RestageOam(int band) {
    const int origin = BOARD_BAND_ORIGIN_Y(band);
    const int drainFall = port_BoardSplit_DrainFall();
    const int height = (band == BOARD_BAND_TOP) ? BOARD_BAND_TOP_HEIGHT
                                                : BOARD_BAND_BOTTOM_HEIGHT;
    /* Reserved matrix blocks 24..31 = entries 96..127 (also read by the GPU).
     * shortcut: a sprite straddling the Y=232 seam (straddle Pinball-NS)
     * gets staged into one band only -> cleanly cut; to handle if
     * ball-save shows it. */
    const int matBase = 24;   /* matrix block 24..31 = entries 96..127 */
    const int matMax = 8;     /* available blocks 24..31 */
    u8 covered[512];
    u8 matSeen[32];
    struct { u16 id; s16 wy; } keep[OAM_SLOTS];
    int kept = 0, matCount = 0, i, j, m, pass;

    /* Pre-fill: the 128 slots start disabled (attr0 mode 2). */
    for (i = 0; i < OAM_SLOTS * 4; i++) gOamMem[i] = 0;
    for (i = 0; i < OAM_SLOTS; i++) gOamMem[i * 4] = 0x0200;
    memset(covered, 0, sizeof(covered));
    memset(matSeen, 0, sizeof(matSeen));

    /* Phase 1: collect the band's sprites + distinct matrices.
     * yOffset is stored 0..255 by LoadSpriteSets (raw GBA byte) but
     * the template can be negative (centered anchor): without sign-extension
     * these sprites jump +256 px in absolute world (outside band = invisible). */
    /* Two passes: first the baseY≠0 groups (board entities anchored
     * in absolute world — bumpers, ball, flippers…), then baseY=0 (statics
     * at the top of the screen). With the camera neutralized, cameraYViewport is frozen:
     * all of UpdateFrameProcess0's gates stay open → 364
     * active groups, ~239 candidates in band 0 > 128 slots — the bumpers
     * (i=62/84) were ejected at the end of the index behind the statics. */
    for (pass = 0; pass < 2; pass++) {
    for (i = 0; i < (int)gFieldSpriteSets[gMain.selectedField].numSpriteSets; i++) {
        struct SpriteGroup* grp = &gMain.spriteGroups[i];
        int count = gFieldSpriteSets[gMain.selectedField].spriteSets[i]->count;
        if (!grp->active) continue;
        if ((grp->baseY != 0) != (pass == 0)) continue;
        if (count > MAX_SPRITES_IN_GROUP) count = MAX_SPRITES_IN_GROUP;
        for (j = 0; j < count; j++) {
            u16 id = grp->oam[j].oamId;
            int wy;
            const u16* src;
            if (id >= 512) continue;
            covered[id] = 1;
            {   /* per-entry anchor: piece with a clean base (bumpers) → the
                 * written OAM value + the piece's base; otherwise template. */
                int anch = gPortEntryBaseY[id];
                wy = (anch != PORT_ANCHOR_NONE)
                   ? NearestMod((int)(gOamBuffer[id].y & 0xFF), anch, 256)
                   : NearestMod((int)(s16)(s8)(grp->oam[j].yOffset & 0xFF), grp->baseY, 256);
            }
            if (grp == gMain.fieldSpriteGroups[FIELD_SG_BALL])
                wy += drainFall;   /* fall off the table (jvppbport) */
            if (wy < origin || wy >= origin + height) continue;
            if (kept >= OAM_SLOTS) break;
            src = (const u16*)&gOamBuffer[id];
            /* "Parked" sprite (GBA convention: x≥256 → negative wrap,
             * off-screen): do not consume a slot — the cap of 96
             * saturated before the late groups (bumpers i≈62/84). */
            {
                static const u8 sObjW[3][4] = {
                    {8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32} };
                int shape = src[0] >> 14;
                int ox = src[1] & 0x1FF;
                if (shape == 3) continue;
                if (ox >= 256) ox -= 512;
                if (ox + sObjW[shape][(src[1] >> 14) & 3] <= 0 || ox >= 240)
                    continue;
            }
            if (((src[0] >> 8) & 3) == 1) matSeen[(src[1] >> 9) & 0x1F] = 1;
            keep[kept].id = id;
            keep[kept].wy = (s16)wy;
            kept++;
        }
    }
    } /* pass */
    for (m = 0; m < 32; m++)
        if (matSeen[m] && matCount < matMax) matCount++;
    /* Dynamic cap: we only reserve the matrix blocks actually
     * used (the fixed 96 ejected the ends of the lists — bumpers,
     * ball — by saturating band 0). */
    {
        const int spriteCap = OAM_SLOTS - matCount * 4;
        int slot = 0;
        int affineCount = 0;
        struct { u16 slot; u16 m; } affines[OAM_SLOTS];
        u16 matNew[32];
        memset(matNew, 0xFF, sizeof(matNew));

        /* Phase 2: copy into slots + matrix renumbering. */
        for (i = 0; i < kept && slot < spriteCap; i++) {
            u16 id = keep[i].id;
            const u16* src = (const u16*)&gOamBuffer[id];
            memcpy(&gOamMem[slot * 4], src, 8);
            gOamMem[slot * 4] =
                (u16)((gOamMem[slot * 4] & 0xFF00) | (u16)(keep[i].wy - origin));
            if (((src[0] >> 8) & 3) == 1) {
                affines[affineCount].slot = (u16)slot;
                affines[affineCount].m = (u16)((src[1] >> 9) & 0x1F);
                affineCount++;
            }
            slot++;
        }
        /* Matrices: reserved area = blocks 24..31 (entries 96..127).
         * nm must stay ≤ 31, else nm<<9 overflows into the size bits
         * (14-15) of attr1 (paid bug: noisy 64x64 affine sprites). */
        {
            int matAlloc = 0;
            for (i = 0; i < affineCount; i++) {
                u16 mm = affines[i].m;
                u16 nm = matNew[mm];
                if (nm == 0xFFFF) {
                    if (matAlloc >= matMax) {
                        gOamMem[affines[i].slot * 4] |= 0x0200;
                        continue;
                    }
                    nm = (u16)(matBase + matAlloc);
                    memcpy(&gOamMem[nm * 16], &((const u8*)gOamBuffer)[mm * 32], 32);
                    matNew[mm] = nm;
                    matAlloc++;
                }
                {
                    u16* a1 = &gOamMem[affines[i].slot * 4 + 1];
                    *a1 = (u16)((*a1 & ~0x3E00u) | (nm << 9));
                }
            }
            if (matAlloc > matCount) matCount = matAlloc;
        }

        /* Diag: entries consumed (sprites + 4 per matrix) out of 128. */
        gPortOamBandCount[band] = (unsigned)(slot + matCount * 4);
    }
}
