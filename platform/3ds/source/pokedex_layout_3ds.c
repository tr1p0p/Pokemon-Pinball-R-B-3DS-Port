/*
 * pokedex_layout_3ds.c — full-height Pokédex (lane R3d, arch/11 §3,
 * milestone 0.7).
 *
 * MIRROR of JVPPBPort `src/pokedex.c` L2575-2793 (captures) and
 * `JVPPBPort/src/layouts.c` L729-1029 (DexLayout), adapted to the 3DS
 * 240×447 canvas (top 0..239 + bottom 240..447 through the hinge,
 * SCORES_CANVAS_H pattern presenter_3ds.c L87).
 *
 * Two phases:
 *   1. Port_DexCapturePages(int) — called BY THE GAME at init (hook
 *      patches.json, gate PORT_R3_TITLE_EXIT), OUTSIDE the C3D frame:
 *      REPLAYS the EU game's printing code as-is (PrintDexNumbersFromListPosition
 *      / PrintString) then RESTORES the game's VRAM and buffers
 *      (strict save/restore, PortCaptureSecondPage mechanism jvppbport
 *      L2588-2626). NO rendering here: the hook must not touch
 *      C3D — the pages are rendered by PokedexLayout_Draw, which replays,
 *      renders, then restores (the replay only does RAM/VRAM).
 *   2. PokedexLayout_Draw — INSIDE the C3D frame: RENDERS the wanted GBA
 *      regions into off-screen targets (port recipe:
 *      C3D_TexInitVRAM pow2 + C3D_RenderTargetCreateFromTex — see
 *      table_photo_3ds.c / layout_engine_3ds.c), then recomposes the backdrop of
 *      both screens (live header, 36 px rows with
 *      portraits, Seen/Own at the bottom, long bar + knob, cursor,
 *      drawer). The "captures" are therefore GPU renders of the scene with
 *      the right layers: no homegrown pixel decoder anymore (the old dexPixel
 *      read a stale palette and rendered sList to zero).
 *      The game's OBJ layer (header portrait, popups, arrows)
 *      is repainted by the presenter on top (HOOKS_R3D.md): here
 *      only the game's cursor and knob are parked (parked off-screen
 *      via attr0 affine=2 — see dexParkGroup), their GBA position
 *      no longer matching the 36 px rows.
 *
 * citro2d conventions taken from the presenter (high_scores_layout_3ds.c):
 * capture targets in VRAM pow2 (RGBA8, "top > bottom" subtextures
 * like table_photo_3ds: content drawn in (0,0,w,h) occupies the top band
 * of the texture), portraits alone in linear heap (u32 0xAARRGGBB,
 * PICA order like PortCaptureBgMap R3c), svcStoreProcessDataCache before
 * each portrait upload, C2D_DrawImageAt / RectSolid quads in
 * canvas coordinates. No per-frame allocation.
 *
 * EU base: nothing is copied from the glyph sheets or the texts —
 * everything goes through the EU game's functions. Backdrop capture: GPU render of
 * the requested GBA region (layers masked in DISPCNT), y0 = starting screen
 * line.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "pokedex_layout_3ds.h"

#include "port/gba_mem.h"   /* gIoMem, gVram, gOamMem */
#include "global.h"         /* SPECIES_DEX_*, STATE_POKEDEX */
#include "types.h"           /* struct SpriteGroup, OamDataSimple */
#include "main.h"            /* gMain, gOamBuffer, spriteGroups, gBG0TilemapBuffer */
#include "gpu_render_3ds.h"  /* GpuRender_DrawScene + gPortSceneBackdrop */
#include "bg_cook_3ds.h"     /* gPortCooked : cooking paused during our renders */
#include "constants/characters.h"
#include "constants/mem_layout/pokedex.h"

/* --- Game API (the game does not expose everything; see src/pokedex.c) -------------- */

extern void PrintDexNumbersFromListPosition(s16 listPosition);
extern void PrintDexDescription(s16 species, u32 page);
extern const u16 gDexInfoWindowEmptyTextRowTiles[];
extern const u16 gDexInfoWindowMiddleRowTiles[];
extern const u16 gDexInfoWindowBottomRowTiles[];
extern const u8 *gMonPortraitGroupGfx[];
typedef u16 DexPalette[16];
extern const DexPalette *gMonPortraitGroupPals[];

extern s16 gPokedexFlags[232];            /* src/pokedex.c L102 */
extern s16 gPokedexListPosition;
extern s16 gPokedexSelectedMon;
extern s16 gPokedexCursorOffset;
extern s16 gPokedexListEntryCount;
extern s16 gPokedexInfoWindowSlideStep;
extern s16 gPokedexNumSeen;
extern s16 gPokedexNumOwned;
extern s8 gPokedexDescriptionPage;
extern u16 gPokedexVramBuffer[0x400];     /* mirror of the game's BG2 map */
/* Language-resolved sprite sets of the dex (pokedex.c L207): the group's
 * oam[] only holds `set->count` fresh ids (LoadSpriteSets), so the exact
 * per-language count (6/3/4… pieces, rom_2.s) is read here. */
extern const struct SpriteSet *gPokedexSpriteSets[];

/* Local enum from pokedex.c (PokedexStates): values not exposed. */
#define DEX_ST_LOAD   0   /* LoadPokedexGraphics in progress */
#define DEX_ST_3      3   /* drawer opening */
#define DEX_ST_4      4   /* drawer closing */
#define DEX_ST_5      5   /* drawer open */
/* GBA line of the START:TRANSMISSION prompt: baseY 148 + set y 0
 * (pokedex.c L1390-1391, rom_2.s — y=0 in every language). */
#define DEX_PROMPT_Y 148
/* States where the list is browsed (layouts.c L766): 0,1,2,12. */
#define DEX_LIST_STATES ((1 << 0) | (1 << 1) | (1 << 2) | (1 << 12))
/* Game: ENTRIES_SHOWN_COUNT / DEX_TEXT_PAGES (src/pokedex.c L15-17). */
#define DEX_ENTRIES 5
#define DEX_TEXT_PAGES_MAX 2

#define DEX_VRAM_OFF(addr) ((unsigned)((addr) - 0x06000000u))
#define DEX_MAP_SIZE MEM_SIZE_OF_TILEMAP_256_BY_256

/* --- Capture state -----------------------------------------------------
 * The pixel buffers disappeared with dexPixel: the content lives in the
 * VRAM targets (sTex*), rendered in PokedexLayout_Draw. Only the drawer's
 * line count (geometry) remains here. */

static int sDrawerH = DEX_DRAWER_TEXT_H + DEX_DRAWER_END;

/* VRAM/RAM saves for the replays (strict save/restore). */
static u16 sSaveMap1[0x400];                 /* BG1 map (0x800 bytes) */
static u16 sSaveMap2[0x400];                 /* BG2 map (0x800 bytes) */
static u16 sSaveBg0[32 * 0x40];              /* gBG0TilemapBuffer */
static u8 sSaveTiles[SIZE_OF_VRAM_POKEDEX_TEXT_TILES]; /* charblock 1 */

/* --- Capture state ----------------------------------------------------- */

static int sBackValid;
static int sHeadValid;
static s16 sPagesPos = -1;
static s16 sHeadMon = -1;
static s16 sHeadSeen = -1;
static s16 sHeadOwned = -1;
static s16 sDrawerMon = -1;
static unsigned sNs;   /* atlas name space of the frame (see dexRender) */

/* --- Textures (VRAM for the render targets, linear heap for the
 * portraits) ---------------------------------------------------------------- */

typedef struct DexTex
{
    C3D_Tex tex;
    C3D_RenderTarget *tgt;   /* off-screen target; NULL = linear heap */
    uint32_t *px;            /* = tex.data, MORTON (portraits only; the
                              * GPU never reads a separate linear buffer —
                              * high_scores_layout_3ds.c L47-48/L166) */
    int w, h;
    int ready;
} DexTex;

static DexTex sTexBack;    /* 256×128: 240×80 backdrop */
static DexTex sTexList;    /* 256×128: 240×80 list */
static DexTex sTexPages;   /* 256×128: pages 1+ (160×80 stacked) */
static DexTex sTexHead;    /* 256×128: 240×80 header */
static DexTex sTexWhole;   /* 256×128: whole 240×80 GBA screen */
static DexTex sTexDrawer;  /* 256×128: 240×112 drawer */
static DexTex sTexPort;    /* 64×512: stacked 48×32 portraits */
static int sInited, sFailed;
static int sTexDrawerPic = -1;   /* 0 = empty, 1 = text */

/* The target must hold all the stacked content (otherwise silent cropping). */
_Static_assert(DEX_PAGE_H * (DEX_PAGES - 1) <= 128, "sTexPages too small");
_Static_assert(DEX_DRAWER_MAX_H <= 128, "sTexDrawer too small");

/* --- Portraits: cache by (row, mark) ----------------------------- */

typedef struct DexPort
{
    s16 entry;   /* -1 = nothing to show */
    s16 mark;    /* gPokedexFlags[entry] at decode time */
    uint32_t px[DEX_PORTRAIT_W * DEX_PORTRAIT_H];
} DexPort;

static DexPort sPorts[DEX_ROWS];

/* --- Composition window (current screen) ----------------------------- */

static int sWinX, sWinY0, sWinY1;

/* ======================================================================== */
/* Capture: off-screen GPU render (replaces dexPixel/dexCapture — the        */
/* homegrown decoder read a stale palette; the rendered scene is authoritative). */
/* ======================================================================== */

/* Atlas name spaces: the slot key is ((addr>>5)*2 + page)*PAL_IDS
 * + palId. Two name spaces DEX_NS_STRIDE (0x1000) apart can only
 * overlap on tiles 16*0x1000 = 64 KB apart, i.e. more than
 * the BG address space (0..0x10000): each frame capture therefore has
 * ITS OWN slots. Without this, two VRAM states rendered in the same frame
 * overwrite each other — the GPU reads the atlas at end of frame, last state wins over
 * ALL quads already submitted (the list pages would replace one another). */
#define DEX_NS_STRIDE 0x1000

/*
 * Renders the GBA region [y0, y0+h) of the `mask` layers (bit n = BGn, bit 4 =
 * OBJ) into the off-screen target, placed at line `dstY` of the texture
 * (`clear` = clear the target first: successive pieces of one
 * texture). Recipe from the presenter's branches / lvRender
 * (layout_engine_3ds.c L77-101):
 *   DISPCNT filtered to the wanted layers → backdrop masked (the backdrop rect
 *   would otherwise cover it) → clear → draw → IMMEDIATE RESTORE.
 * BG cooking is paused during the render: its texture is shared by
 * (view, window) with no notion of frame, it would be rewritten between two
 * VRAM states — the per-tile fallback is pixel-identical (bg_cook_3ds.h).
 */
static void dexRender(DexTex *t, unsigned mask, int y0, int h, int w,
                      int dstY, int clear)
{
    u16 *io = (u16 *)gIoMem;
    u16 saved = io[0];
    int savedBackdrop = gPortSceneBackdrop;
    int savedCooked = gPortCooked;

    if (!t->ready || !t->tgt)
        return;
    sNs += DEX_NS_STRIDE;
    gPortCooked = 0;
    io[0] = (u16)((saved & ~0x1F00u) | ((mask & 0x1Fu) << 8));
    gPortSceneBackdrop = 0;
    if (clear)
        C2D_TargetClear(t->tgt, 0);
    C2D_SceneBegin(t->tgt);
    /* World window [0, y0+h) shifted by dstY − y0: line y0 lands at
     * dstY, everything above leaves the view (cropped). */
    GpuRender_DrawScene(-1, y0 + h, w, 1.0f, 1.0f, 0.0f,
                        (float)(dstY - y0), (int)sNs);
    io[0] = saved;
    gPortSceneBackdrop = savedBackdrop;
    gPortCooked = savedCooked;
}

static void dexPushMap1(void)
{
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           gBG0TilemapBuffer, DEX_MAP_SIZE);
}

static void dexPushMap2(void)
{
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           gPokedexVramBuffer, DEX_MAP_SIZE);
}

/* ======================================================================== */
/* Captures: off-screen renders (everything restores what they touch)           */
/* ======================================================================== */

/* BG3 backdrop (stripes, watermark, frame, GBA bar): lines 80..159, rendered
 * once — the dex backdrop is static. The bar is read from it by a blit
 * (columns 12..15, lines 5..75) and its column erased by a blit of
 * stripes (see dexCompose steps 1b/6). */
static void dexCaptureBackdrop(void)
{
    dexRender(&sTexBack, 1u << 3, DEX_HEADER_H, DEX_PAGE_H, DEX_CANVAS_W, 0,
              1);
    sBackValid = 1;
}

/* Replay of the list pages (PortCaptureSecondPage): position +5k,
 * reprinted by the EU game, (BG1 render), restore. Page 0 is 240
 * wide (it also contains Seen/Own, columns 160..239); the next ones are
 * 160 wide, stacked in sTexPages.
 *
 * render = 0: OUTSIDE the frame (game hook) — pure RAM/VRAM swap, no C3D
 * call; render = 1: INSIDE the frame, each page is rendered into its target
 * before the restore (it is the only way to have the printed map under
 * the engine's eyes). */
static void dexReplayPages(int render)
{
    int pos = gPokedexListPosition, page, i;

    if (pos < 0)
        pos = 0;
    memcpy(sSaveBg0, gBG0TilemapBuffer, sizeof(sSaveBg0));
    memcpy(sSaveMap1, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveTiles, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           SIZE_OF_VRAM_POKEDEX_TEXT_TILES);

    for (page = 0; page < DEX_PAGES; page++)
    {
        int p = pos + page * DEX_ENTRIES;

        if (page > 0 && p >= gPokedexListEntryCount)
            break;   /* nothing left to show beyond this */
        gPokedexListPosition = p;
        PrintDexNumbersFromListPosition(p);
        /* PrintCaughtBallFromListPosition is static in the game: we redo
         * its single line via PrintString (display.c), identical in EU. */
        for (i = 0; i < DEX_ENTRIES; i++)
            PrintString(gPokedexFlags[p + i] == SPECIES_DEX_CAUGHT
                                ? CHAR_BALL_CAUGHT : CHAR_BALL_NOT_CAUGHT,
                        1, 4, 10 + i * 2, 2, 2);
        dexPushMap1();
        if (render)
        {
            if (page == 0)
                dexRender(&sTexList, 1u << 1, DEX_HEADER_H, DEX_PAGE_H,
                          DEX_CANVAS_W, 0, 1);
            else
                dexRender(&sTexPages, 1u << 1, DEX_HEADER_H, DEX_PAGE_H,
                          DEX_PAGE_W, (page - 1) * DEX_PAGE_H, page == 1);
        }
    }

    gPokedexListPosition = pos;
    memcpy(gBG0TilemapBuffer, sSaveBg0, sizeof(sSaveBg0));
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           sSaveMap1, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           sSaveTiles, SIZE_OF_VRAM_POKEDEX_TEXT_TILES);
    if (render)
        sPagesPos = pos;
}

/* Drawer: lines 10..17 placed in both maps = empty drawer frame
 * (PortCaptureDrawer pattern jvppbport L2663-2705). */
static void dexDrawerFrame(void)
{
    uint16_t *bg1 = (uint16_t *)(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP));
    uint16_t *bg2 = (uint16_t *)(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP));
    int y, i;

    for (y = 10; y <= 17; y++)
    {
        for (i = 0; i < 0x20; i++)
        {
            bg1[0x20 * y + i] = gDexInfoWindowEmptyTextRowTiles[i];
            bg2[0x20 * y + i] = y < 17 ? gDexInfoWindowMiddleRowTiles[i]
                                       : gDexInfoWindowBottomRowTiles[i];
        }
    }
}

/* Drawer content to show: empty during the opening slide,
 * text afterwards (old dexUploadDrawer). */
static int dexDrawerPic(void)
{
    return gMain.subState == DEX_ST_3 ? 0 : 1;
}

/* Drawer: empty frame then text page by page via PrintDexDescription
 * (PortCaptureDrawerText L2709-2721), rendered into sTexDrawer. pic = rendered
 * content (0 = empty during the slide, 1 = text): the texture is redone
 * when (mon, pic) changes. */
static void dexCaptureDrawer(int mon, int pic)
{
    int pages = mon < BONUS_SPECIES_START ? DEX_TEXT_PAGES_MAX : 1;
    int endY = DEX_HEADER_H + DEX_DRAWER_TEXT_H;   /* map line 16 = 128 */
    int i;

    /* The game has not always pushed its buffers (init hook): we push
     * before saving, so the restore yields the game's state. */
    dexPushMap1();
    dexPushMap2();
    memcpy(sSaveMap1, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveMap2, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveTiles, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           SIZE_OF_VRAM_POKEDEX_TEXT_TILES);

    sDrawerH = pages * DEX_DRAWER_TEXT_H + DEX_DRAWER_END;

    if (pic)
    {
        /* Bottom-up: the legacy render has no top clip (drawBg paints world
         * lines [0, y0+h) at dstY − y0), so a band drawn at dstY > 0 bleeds
         * the header over the bands above it — top-down leaves the header
         * fragments and the current page in every page slot. Each render
         * repaints the bleed of the one before; the band goes FIRST with the
         * drawer's empty rows in the maps (its content, like the reference's
         * copy of sDrawerEmpty), the game's rows restored for the pages. */
        dexDrawerFrame();
        dexRender(&sTexDrawer, (1u << 1) | (1u << 2), endY, DEX_DRAWER_END,
                  DEX_CANVAS_W, pages * DEX_DRAWER_TEXT_H, 1);
        memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
               sSaveMap1, DEX_MAP_SIZE);
        memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
               sSaveMap2, DEX_MAP_SIZE);
        for (i = pages - 1; i >= 0; i--)
        {
            PrintDexDescription(mon, i);
            dexRender(&sTexDrawer, (1u << 1) | (1u << 2), DEX_HEADER_H,
                      DEX_DRAWER_TEXT_H, DEX_CANVAS_W, i * DEX_DRAWER_TEXT_H,
                      0);
        }
    }
    else
    {
        /* Closed drawer: put its rows in (PortCaptureDrawer L2687-2695),
         * render the band then the empty page `pages` times (bottom-up). */
        dexDrawerFrame();
        dexRender(&sTexDrawer, (1u << 1) | (1u << 2), endY, DEX_DRAWER_END,
                  DEX_CANVAS_W, pages * DEX_DRAWER_TEXT_H, 1);
        for (i = pages - 1; i >= 0; i--)
            dexRender(&sTexDrawer, (1u << 1) | (1u << 2), DEX_HEADER_H,
                      DEX_DRAWER_TEXT_H, DEX_CANVAS_W, i * DEX_DRAWER_TEXT_H,
                      0);
    }

    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           sSaveMap1, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           sSaveMap2, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           sSaveTiles, SIZE_OF_VRAM_POKEDEX_TEXT_TILES);
    /* The game's state (current drawer page) is reprinted over the
     * restore: the game must not see anything change. */
    PrintDexDescription(mon, gPokedexDescriptionPage);

    sDrawerMon = mon;
    sTexDrawerPic = pic;
}

/* Live header: lines 0..79, BG1|BG2|BG3. */
static void dexCaptureHead(void)
{
    dexRender(&sTexHead, (1u << 1) | (1u << 2) | (1u << 3), 0, DEX_HEADER_H,
              DEX_CANVAS_W, 0, 1);
    sHeadMon = gPokedexSelectedMon;
    sHeadSeen = gPokedexNumSeen;
    sHeadOwned = gPokedexNumOwned;
    sHeadValid = 1;
}

/* Window mode (popups): the whole GBA screen, without BG3 (short bar/backdrop
 * replaced by the port's long bar) — rendered every frame, the content
 * is live. */
static void dexCaptureWhole(void)
{
    dexRender(&sTexWhole, (1u << 1) | (1u << 2), DEX_HEADER_H, DEX_PAGE_H,
              DEX_CANVAS_W, 0, 1);
}

/* ======================================================================== */
/* Portraits (PortDexPortrait jvppbport L2746-2793)                          */
/* ======================================================================== */

static void dexDecodePortrait(int entry, int state, uint32_t *out)
{
    uint32_t argb[16];
    const u16 *pal;
    const u8 *gfx;
    int i, x, y;

    gfx = gMonPortraitGroupGfx[entry / 15] + (entry % 15) * 0x300;
    pal = state == SPECIES_DEX_SEEN ? gMonPortraitGroupPals[0][15]
                                    : gMonPortraitGroupPals[entry / 15][entry % 15];
    for (i = 0; i < 16; i++)
    {
        u32 r = pal[i] & 31, g = (pal[i] >> 5) & 31, b = (pal[i] >> 10) & 31;

        if (state == SPECIES_DEX_SHARED || state == SPECIES_DEX_SHARED_AND_SEEN)
        {
            /* Darkening via DarkenPalette(..., 0xE). */
            r -= (r * 0xE) >> 5;
            g -= (g * 0xE) >> 5;
            b -= (b * 0xE) >> 5;
        }
        argb[i] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16)
                | (((g << 3) | (g >> 2)) << 8) | ((b << 3) | (b >> 2));
    }
    /* 48×32 px in 16×16 blocks of 2×2 tiles, 3 blocks wide. */
    for (y = 0; y < DEX_PORTRAIT_H; y++)
    {
        for (x = 0; x < DEX_PORTRAIT_W; x++)
        {
            int tile = (y / 16 * 3 + x / 16) * 4 + (y / 8 % 2) * 2 + x / 8 % 2;
            u8 pair = gfx[tile * 32 + (y % 8) * 4 + (x % 8) / 2];
            int c = x % 2 ? pair >> 4 : pair & 15;

            out[y * DEX_PORTRAIT_W + x] = c ? argb[c] : 0;
        }
    }
}

/* Morton 8×8 (bits x0,y0,x1,y1,x2,y2): the PICA reads tex.data tiled,
 * never linear — same order as hsMorton (high_scores_layout_3ds.c
 * L123-144) and the presenter's gridMorton (L215-219). */
static uint32_t dexMorton(int x, int y)
{
    return (uint32_t)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
                      | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
}

/* One texel of the (pow2, 8×8-blocked) portrait texture. */
static void dexTexPut(uint32_t *tex, int texW, int x, int y, uint32_t c)
{
    tex[((unsigned)(y >> 3) * (unsigned)(texW >> 3) + (unsigned)(x >> 3)) * 64
        + dexMorton(x, y)] = c;
}

/* Lazy decode of the visible portraits, invalidated by (entry, mark). */
static void dexPortraits(void)
{
    int row, pos = gPokedexListPosition, dirty = 0;

    for (row = 0; row < DEX_ROWS; row++)
    {
        int e = pos + row, st;
        DexPort *p = &sPorts[row];

        if (e < 0 || e >= gPokedexListEntryCount || e >= 232)
        {
            if (p->entry != -1)
            {
                p->entry = -1;
                dirty = 1;
            }
            continue;
        }
        st = gPokedexFlags[e];
        if (st == SPECIES_DEX_UNSEEN)
        {
            if (p->entry != -1)
            {
                p->entry = -1;
                dirty = 1;
            }
            continue;
        }
        if (p->entry == e && p->mark == st)
            continue;
        dexDecodePortrait(e, st, p->px);
        p->entry = e;
        p->mark = st;
        dirty = 1;
    }
    if (!dirty || !sTexPort.ready)
        return;
    for (row = 0; row < DEX_ROWS; row++)
    {
        DexPort *p = &sPorts[row];
        int x, r;

        if (p->entry < 0)
            continue;
        for (r = 0; r < DEX_PORTRAIT_H; r++)
            for (x = 0; x < DEX_PORTRAIT_W; x++)
                dexTexPut(sTexPort.px, sTexPort.w, x, row * DEX_PORTRAIT_H + r,
                          p->px[r * DEX_PORTRAIT_W + x]);
    }
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (uintptr_t)sTexPort.px,
                             DEX_ROWS * DEX_PORTRAIT_H * sTexPort.w * 4);
}

/* ======================================================================== */
/* Game state → geometry (mirror of layouts.c)                               */
/* ======================================================================== */

static int dexDrawerOpen(void)
{
    return gMain.subState >= DEX_ST_3 && gMain.subState <= DEX_ST_5;
}

/* Popups (transfer, deletion...): the whole GBA screen, 16 lines per
 * row, no portraits (layouts.c L800-808 + whole branch L930-944). */
static int dexWhole(void)
{
    return ((DEX_LIST_STATES >> (gMain.subState & 31)) & 1) == 0
            && !dexDrawerOpen();
}

static int dexTrackH(void)
{
    return DEX_ROWS * DEX_ROW_H - 2 * DEX_BAR_TOP - 2;
}

/* Top of the knob from the canvas (layouts.c L854-859). */
static int dexKnobOffset(void)
{
    int last = gPokedexListEntryCount > 1 ? gPokedexListEntryCount - 1 : 1;
    int sel = gPokedexSelectedMon;

    if (sel < 0)
        sel = 0;
    if (sel > last)
        sel = last;
    return DEX_BAR_TOP + 1 + (dexTrackH() - 3) * sel / last;
}

/* Parked cursor = the game must not show it at its GBA position
 * (PortDexCursorParked layouts.c L905-908, without the offset>=5 case — the game
 * never goes past 4 here). */
static int dexCursorParked(void)
{
    return !dexWhole() || gPokedexCursorOffset >= 5;
}

/* Parked knob = it must follow the long bar (PortDexKnobLine L864-869):
 * in the GBA window alone it stays at its original place. */
static int dexKnobParked(void)
{
    return !(dexWhole() && 80 + dexKnobOffset() + 8 <= 240);
}

/* Drawer height shown during the slide (layouts.c L819-835). */
static int dexDrawerShown(void)
{
    int end, shown;

    switch (gMain.subState)
    {
    case DEX_ST_3:
        end = (gPokedexInfoWindowSlideStep + 10) * 8;
        break;
    case DEX_ST_4:
        end = gPokedexInfoWindowSlideStep < 1 ? 144
                                              : (19 - gPokedexInfoWindowSlideStep) * 8;
        break;
    default:
        return sDrawerH;
    }
    shown = (end - 80) * sDrawerH / 64;
    return shown < 0 ? 0 : shown > sDrawerH ? sDrawerH : shown;
}

/* Parking a game sprite: attr0 bits 8-9 = affine mode 2 → not displayed
 * (drawOneObj gpu_render_3ds.c L288). Writes into gOamMem (legacy path read by
 * the OBJ overlay) AND gOamBuffer (the vblank DMA does not undo it). */
static void dexParkId(u16 id)
{
    if (id >= 512)
        return;
    if (id < 128)
        gOamMem[id * 4] |= 0x0200;
    ((u16 *)&gOamBuffer[id])[0] |= 0x0200;
}

static void dexParkGroup(int grp, int park)
{
    if (!park)
        return;
    dexParkId(gMain.spriteGroups[grp].oam[0].oamId);
}

/* START:TRANSMISSION prompt + completion badge ("medal") — the two
 * sprites the reference keeps out of the relayout: DexLayout draws OBJ
 * only in the header / cursor / knob / totals pieces (layouts.c L924-979),
 * so these, placed by the game at GBA lines 148 and 84 (pokedex.c
 * L1388-1413), fall outside every piece it draws; the reference also
 * forces the prompt's group off in game code (jvppbport pokedex.c L1150,
 * "no link cable"). The presenter's OBJ pass draws EVERY sprite at GBA
 * coordinates (presenter_3ds.c L893-896), so they are parked here
 * instead: the prompt on both blink frames, the badge only outside whole
 * mode (whole = the GBA screen shown as-is, where the reference shows it
 * too).
 *
 * LoadSpriteSets recompacts the OAM ids of the ACTIVE groups only
 * (util.c L76-91), and RenderPokedexSprites clears the prompt group's
 * `active` at the end (pokedex.c L1433) : at Draw time a group that is
 * not loaded carries STALE ids, and parking those would disable another
 * sprite. Hence: prompt ids are parked only when their attr0 y is the
 * prompt line (fresh ids always are; a stale id lands on a y148 slot
 * only if that slot IS the prompt), badge ids only while its `active`
 * survives to Draw (L1434 does not clear group8). */
static void dexParkHeaderSprites(void)
{
    int f, j;

    for (f = 0; f < 2; f++)   /* both blink frames (PRESS_START_0/1) */
    {
        const struct SpriteGroup *g =
                &gMain.spriteGroups[SG_POKEDEX_PRESS_START_0 + f];
        const struct SpriteSet *set =
                gPokedexSpriteSets[SG_POKEDEX_PRESS_START_0 + f];
        int n;

        if (!set)
            continue;
        n = set->count > MAX_SPRITES_IN_GROUP ? MAX_SPRITES_IN_GROUP
                                              : set->count;
        for (j = 0; j < n; j++)
        {
            u16 id = g->oam[j].oamId;

            if (id < 512
                && (((u16 *)&gOamBuffer[id])[0] & 0xFF) == DEX_PROMPT_Y)
                dexParkId(id);
        }
    }
    if (gMain.spriteGroups[SG_POKEDEX_COMPLETION_BADGE].active
        && !dexWhole())
    {
        const struct SpriteGroup *g =
                &gMain.spriteGroups[SG_POKEDEX_COMPLETION_BADGE];
        const struct SpriteSet *set =
                gPokedexSpriteSets[SG_POKEDEX_COMPLETION_BADGE];
        int n;

        if (!set)
            return;
        n = set->count > MAX_SPRITES_IN_GROUP ? MAX_SPRITES_IN_GROUP
                                              : set->count;
        for (j = 0; j < n; j++)   /* ids fresh: the group is loaded */
            dexParkId(g->oam[j].oamId);
    }
}

/* ======================================================================== */
/* Textures                                                                  */
/* ======================================================================== */

/* Linear heap texture (CPU → GPU): portraits decoded by the game.
 * px = tex.data (NOT a side buffer: citro3d allocates the texture's
 * memory, the GPU only ever reads that — the old linearMemAlign buffer
 * was never seen by the texture, so no portrait reached the screen).
 * NEAREST: 1:1 blits, sharp, no blend with the transparent neighbour
 * (high_scores_layout_3ds.c L162-164). */
static int dexTexMake(DexTex *t, int w, int h)
{
    if (!C3D_TexInit(&t->tex, (u16)w, (u16)h, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&t->tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->px = (uint32_t *)t->tex.data;   /* the GPU reads HERE */
    if (!t->px)
    {
        C3D_TexDelete(&t->tex);
        return 0;
    }
    memset(t->px, 0, (size_t)w * (size_t)h * 4);   /* never raw heap shown */
    t->tgt = NULL;
    t->w = w;
    t->h = h;
    t->ready = 1;
    return 1;
}

/* Off-screen render target: VRAM pow2 (C3D_TexInitVRAM requires pow2) +
 * RenderTarget without a depth buffer (the native presenter runs with
 * C3D_DepthTest(false, ...) → unnecessary). Same recipe as table_photo_3ds.c
 * L47-70 and layout_engine_3ds.c L29-42; content drawn by C2D in
 * (0,0,w,h) occupies the top band of the texture (top subtexture = 1). */
static int dexTexTarget(DexTex *t, int w, int h)
{
    if (!C3D_TexInitVRAM(&t->tex, (u16)w, (u16)h, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->tgt = C3D_RenderTargetCreateFromTex(&t->tex, GPU_TEXFACE_2D, 0, -1);
    if (!t->tgt)
    {
        C3D_TexDelete(&t->tex);
        return 0;
    }
    t->px = NULL;
    t->w = w;
    t->h = h;
    t->ready = 1;
    return 1;
}

static int dexTexInit(void)
{
    if (sInited)
        return 1;
    if (!dexTexTarget(&sTexBack, 256, 128) || !dexTexTarget(&sTexList, 256, 128)
        || !dexTexTarget(&sTexPages, 256, 128) || !dexTexTarget(&sTexHead, 256, 128)
        || !dexTexTarget(&sTexWhole, 256, 128) || !dexTexTarget(&sTexDrawer, 256, 128)
        || !dexTexMake(&sTexPort, 64, 512))
    {
        sFailed = 1;   /* OOM (VRAM or heap) → Active() = 0 → classic scenes */
        return 0;
    }
    sInited = 1;
    return 1;
}

/* ======================================================================== */
/* Composition                                                               */
/* ======================================================================== */

/* Flat panel: a single texel of the backdrop stretched over the whole window (it is
 * the old sBack[0] as a quad). Degenerate UV at the texel center: with the
 * LINEAR filter, a real extension would blend the texel's neighbor over the
 * right half of the panel. */
static void dexTint(const DexTex *t, int sx, int sy, int dx, int dy, int dw,
                    int dh, float z)
{
    Tex3DS_SubTexture sub;
    C2D_Image img;
    float u, v;
    int vy0, vy1;

    if (!t->ready)
        return;
    vy0 = dy < sWinY0 ? sWinY0 : dy;
    vy1 = dy + dh > sWinY1 ? sWinY1 : dy + dh;
    if (vy1 <= vy0)
        return;
    u = ((float)sx + 0.5f) / (float)t->w;
    v = 1.0f - ((float)sy + 0.5f) / (float)t->h;
    sub = (Tex3DS_SubTexture){1, 1, u, v, u, v};
    img.tex = (C3D_Tex *)&t->tex;
    img.subtex = &sub;
    C2D_DrawImageAt(img, (float)(sWinX + dx), (float)(vy0 - sWinY0), z, NULL,
                    (float)dw, (float)(vy1 - vy0));
}

/* Image with vertical clipping against the current screen's window. */
static void dexImg(const DexTex *t, int sx, int sy, int sw, int sh,
                   int dx, int dy, int dw, int dh, float z)
{
    int vy0, vy1, vsy, vsh;
    C2D_Image img;
    Tex3DS_SubTexture sub;

    if (!t->ready)
        return;
    vy0 = dy < sWinY0 ? sWinY0 : dy;
    vy1 = dy + dh > sWinY1 ? sWinY1 : dy + dh;
    if (vy1 <= vy0)
        return;
    /* proportional source cut (exact when sh == dh) */
    vsy = sy + (vy0 - dy) * sh / dh;
    vsh = sy + (vy1 - dy) * sh / dh - vsy;
    if (vsh < 1)
        vsh = 1;
    if (vsy + vsh > t->h)
        vsh = t->h - vsy;
    if (vsh < 1)
        return;
    sub = (Tex3DS_SubTexture){
        (u16)sw, (u16)vsh,
        (float)sx / (float)t->w,
        1.0f - (float)vsy / (float)t->h,
        (float)(sx + sw) / (float)t->w,
        1.0f - (float)(vsy + vsh) / (float)t->h,
    };
    img.tex = (C3D_Tex *)&t->tex;
    img.subtex = &sub;
    C2D_DrawImageAt(img, (float)(sWinX + dx), (float)(vy0 - sWinY0), z, NULL,
                    (float)dw / (float)sw, (float)(vy1 - vy0) / (float)vsh);
}

static void dexRect(int x, int y, int w, int h, u32 c2dColor, float z)
{
    int vy0 = y < sWinY0 ? sWinY0 : y;
    int vy1 = y + h > sWinY1 ? sWinY1 : y + h;

    if (vy1 <= vy0)
        return;
    C2D_DrawRectSolid((float)(sWinX + x), (float)(vy0 - sWinY0), z,
                      (float)w, (float)(vy1 - vy0), c2dColor);
}

/* One screen window (ox = horizontal margin, [y0,y1) in canvas coordinates). */
static void dexCompose(int ox, int y0, int y1)
{
    int whole = dexWhole(), pos = gPokedexListPosition, row, page;
    int entryCount = gPokedexListEntryCount;
    int trackY = 80 + DEX_BAR_TOP + 1, trackH = dexTrackH();
    int sel = gPokedexCursorOffset;

    sWinX = ox;
    sWinY0 = y0;
    sWinY1 = y1;

    /* 0. flat panel: color of the backdrop corner (images[1]/[2] pattern). */
    dexTint(&sTexBack, 0, 0, 0, 0, DEX_CANVAS_W, DEX_CANVAS_H, 0.05f);

    /* 1. game backdrop: last 80 lines of the canvas. */
    dexImg(&sTexBack, 0, 0, 240, DEX_PAGE_H, 0, DEX_CANVAS_H - DEX_PAGE_H,
           240, DEX_PAGE_H, 0.10f);

    /* 1b. erased GBA bar column (the old pixel copy of
     * dexCaptureBackdrop): the adjacent stripe band (x 17..22) is
     * shifted onto x 11..16 — source and dest are both 6 → texel to texel. */
    dexImg(&sTexBack, 17, 0, 6, DEX_PAGE_H, 11, DEX_CANVAS_H - DEX_PAGE_H,
           6, DEX_PAGE_H, 0.11f);

    /* 2. frame edges (BG3 columns) stretched from the top of the list to the bottom. */
    dexImg(&sTexBack, 0, 0, 5, 1, 0, 80, 5, DEX_CANVAS_H - 80, 0.15f);
    dexImg(&sTexBack, 235, 0, 5, 1, 235, 80, 5, DEX_CANVAS_H - 80, 0.15f);

    /* 3. live header (GBA lines 0..79) — the game's header sprites
     * (portrait, animation, icons) arrive via the OBJ overlay at the same
     * place. */
    dexImg(&sTexHead, 0, 0, 240, DEX_HEADER_H, 0, 0, 240, DEX_HEADER_H, 0.20f);

    if (sel < 0)
        sel = 0;
    if (sel >= DEX_ROWS)
        sel = DEX_ROWS - 1;

    if (whole)
    {
        /* 4a. window mode: the whole GBA screen (without BG3), then the next
         * pages at 16 lines per row (layouts.c L930-944). */
        dexImg(&sTexWhole, 0, 0, 240, DEX_PAGE_H, 0, 80, 240, DEX_PAGE_H, 0.30f);
        for (page = 1; page < DEX_PAGES; page++)
        {
            int avail = entryCount - (pos + page * DEX_ENTRIES);
            int h;

            if (avail <= 0)
                break;
            h = (DEX_ROWS - page * DEX_ENTRIES) * DEX_LINE_H;
            if (h > DEX_PAGE_H)
                h = DEX_PAGE_H;
            if (h > avail * DEX_LINE_H)
                h = avail * DEX_LINE_H;
            dexImg(&sTexPages, 0, (page - 1) * DEX_PAGE_H, DEX_PAGE_W, h,
                   0, 80 + page * DEX_PAGE_H, DEX_PAGE_W, h, 0.30f);
        }
    }
    else
    {
        /* 4b. 36 px rows: text of the captured pages (page 0 live via
         * sList — recaptured on every scroll), portraits on the right. */
        for (row = 0; row < DEX_ROWS; row++)
        {
            int e = pos + row;
            int dy = 80 + row * DEX_ROW_H + DEX_TEXT_Y;

            if (e < 0 || e >= entryCount)
                break;
            if (row < DEX_ENTRIES)
                dexImg(&sTexList, 0, row * DEX_LINE_H, DEX_PAGE_W, DEX_LINE_H,
                       0, dy, DEX_PAGE_W, DEX_LINE_H, 0.30f);
            else
            {
                page = row / DEX_ENTRIES;
                dexImg(&sTexPages,
                       0, (row % DEX_ENTRIES) * DEX_LINE_H
                              + (page - 1) * DEX_PAGE_H,
                       DEX_PAGE_W, DEX_LINE_H, 0, dy, DEX_PAGE_W, DEX_LINE_H,
                       0.30f);
            }
        }
        /* portraits: drop shadow then image (silhouette if seen but not caught) */
        for (row = 0; row < DEX_ROWS; row++)
        {
            int e = pos + row;
            int dy = 80 + row * DEX_ROW_H + DEX_PORTRAIT_Y;

            if (sPorts[row].entry < 0 || e >= entryCount)
                continue;
            dexRect(DEX_PORTRAIT_X + DEX_SHADOW, dy + DEX_SHADOW,
                    DEX_PORTRAIT_W, DEX_PORTRAIT_H, C2D_Color32(0, 0, 0, 0x70),
                    0.34f);
            dexImg(&sTexPort, 0, row * DEX_PORTRAIT_H, DEX_PORTRAIT_W,
                   DEX_PORTRAIT_H, DEX_PORTRAIT_X, dy, DEX_PORTRAIT_W,
                   DEX_PORTRAIT_H, 0.35f);
        }
        /* cursor: the game keeps its hand at its GBA coordinates, which do
         * not follow the 36 px rows — homegrown marker in its place. */
        if (dexCursorParked())
        {
            int cy = 80 + sel * DEX_ROW_H + DEX_TEXT_Y;

            if (!(dexDrawerOpen() && cy < 80 + dexDrawerShown()))
            {
                C2D_DrawTriangle(sWinX + 3.0f, (float)(cy - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90),
                                 sWinX + 3.0f, (float)(cy + DEX_LINE_H - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90),
                                 sWinX + 14.0f,
                                 (float)(cy + DEX_LINE_H / 2 - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90), 0.50f);
                C2D_DrawTriangle(sWinX + 3.0f, (float)(cy + 1 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255),
                                 sWinX + 3.0f,
                                 (float)(cy + DEX_LINE_H - 1 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255),
                                 sWinX + 13.0f,
                                 (float)(cy + DEX_LINE_H / 2 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255), 0.51f);
            }
        }
    }

    /* 5. Seen/Own (bottom of the canvas, source = columns 160..239 of sList). */
    dexImg(&sTexList, 160, DEX_TOTALS_SRC_Y, 80, DEX_TOTALS_H,
           160, DEX_TOTALS_DST_Y, 80, DEX_TOTALS_H, 0.40f);

    /* 6. long bar: exact caps + stretched track (layouts.c L997-1002),
     * read in the rendered backdrop — the GBA bar is there at columns 12..15,
     * lines 5..75 (DEX_BAR_TOP, DEX_BAR_H): the old copy of the column
     * to x=240 disappeared with the CPU buffers. */
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP, DEX_BAR_W, 1, DEX_BAR_X,
           trackY - 1, DEX_BAR_W, 1, 0.45f);
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP + 1, DEX_BAR_W, 1, DEX_BAR_X,
           trackY, DEX_BAR_W, trackH, 0.45f);
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP + DEX_BAR_H - 1, DEX_BAR_W, 1,
           DEX_BAR_X, trackY + trackH, DEX_BAR_W, 1, 0.45f);

    /* 7. knob on the bar (if parked), clipped by the drawer. */
    if (dexKnobParked())
    {
        int ky = 80 + dexKnobOffset();

        if (!(dexDrawerOpen() && ky < 80 + dexDrawerShown()))
            dexRect(DEX_BAR_X - 4, ky, 16, 8, C2D_Color32(0xE8, 0xE8, 0xF0, 255),
                    0.50f);
    }

    /* 8. drawer (layouts.c L1003-1024): open = all the text
     * stacked; sliding = bottom anchored to the drawer bottom, top padded. */
    if (dexDrawerOpen())
    {
        int shown = dexDrawerShown();
        const DexTex *t = &sTexDrawer;   /* content chosen by dexCaptureDrawer */

        if (gMain.subState == DEX_ST_5)
            dexImg(t, 0, 0, 240, sDrawerH, 0, 80, 240, sDrawerH, 0.60f);
        else if (shown > 0)
        {
            int end = shown < DEX_DRAWER_END ? shown : DEX_DRAWER_END;

            if (shown > end)
                dexImg(t, 0, 0, 240, shown - end, 0, 80, 240, shown - end, 0.60f);
            dexImg(t, 0, sDrawerH - end, 240, end, 0, 80 + shown - end, 240, end,
                   0.60f);
        }
    }
}

/* ======================================================================== */
/* Entry points                                                           */
/* ======================================================================== */

int PokedexLayout_Active(void)
{
    if (gMain.mainState != STATE_POKEDEX)
        return 0;
    if (sFailed)
        return 0;
    if (!sInited && !dexTexInit())
        return 0;
    return 1;
}

void PokedexLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    if (sFailed || !sInited)
        return;

    /* Captures = GPU renders into off-screen targets: never during
     * loading (VRAM half ready, subState 0). Everything is save/restore,
     * no thread — the render happens HERE, in the C3D frame (the game's hook
     * only does the replay). */
    if (gMain.subState != DEX_ST_LOAD)
    {
        int pic = dexDrawerPic();

        sNs = 0;   /* frame atlas name spaces (see dexRender) */
        if (!sBackValid)
            dexCaptureBackdrop();
        if (sPagesPos != gPokedexListPosition)
            dexReplayPages(1);
        if (!sHeadValid || sHeadMon != gPokedexSelectedMon
            || sHeadSeen != gPokedexNumSeen || sHeadOwned != gPokedexNumOwned)
            dexCaptureHead();
        if (sDrawerMon != gPokedexSelectedMon
            || (gPokedexSelectedMon >= 0 && sTexDrawerPic != pic))
            dexCaptureDrawer(gPokedexSelectedMon, pic);
        if (dexWhole())
            dexCaptureWhole();
        if (!dexWhole())
            dexPortraits();
    }

    /* The game's sprites (cursor, knob) do not follow the 36 px
     * rows: park them off-screen, the module draws its own. Never
     * during loading: the oamIds are still those of the previous
     * screen. */
    if (gMain.subState != DEX_ST_LOAD)
    {
        dexParkGroup(SG_POKEDEX_CURSOR_HAND, dexCursorParked());
        dexParkGroup(SG_POKEDEX_SCROLL_INDICATOR, dexKnobParked());
        dexParkHeaderSprites();
    }

    C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(top);
    dexCompose(80, 0, 240);

    C2D_TargetClear(bot, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(bot);
    dexCompose(40, 240, DEX_CANVAS_H);
}

void Port_DexCapturePages(int backdrop)
{
    /* called by the game at init (src/pokedex.c hook R3d): outside the C3D frame,
     * NO C3D/C2D call allowed here. Only the pushes and the
     * replay remain (pure RAM/VRAM): the pages are rendered in
     * PokedexLayout_Draw, in the frame — it replays, renders, restores. */
    /* The game pushes its maps right after the hook: we do it ourselves
     * so the replay reads the right map. */
    dexPushMap1();
    dexPushMap2();

    if (backdrop)
        sBackValid = 0;   /* (re)capture of the backdrop = Draw's job */
    dexReplayPages(0);
}
